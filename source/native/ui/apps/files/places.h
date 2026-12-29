// Names in the shell are independent of stable storage paths.
#define HOME_PATH "/workspace"
#define DESKTOP_PATH HOME_PATH "/Desktop"
#define TRASH_PATH HOME_PATH "/Trash"
static const char *const mounts[]={HOME_PATH,"/efi","/usb","/usb2","/usb3","/usb4","/usb5","/usb6","/usb7","/usb8"};
static const char *const personal[]={"Desktop","Documents","Downloads","Music","Pictures","Videos","Trash"};
enum { MOUNTS=sizeof mounts/sizeof mounts[0], PERSONAL=sizeof personal/sizeof personal[0],
       DRIVE_STEP=90,DESK_FILES=16 };
typedef struct {
    int mounted,rw;
    uint64_t total,available;
} DriveView;
static DriveView file_devices[MOUNTS];
static void refresh_devices(void);
static struct {
    Item items[DESK_FILES];
    int count,ready;
    unsigned revision;
} folder;
extern unsigned ws_revision(unsigned);
extern int volume_space(unsigned,uint64_t*,uint64_t*);
static int under_path(const char *s,const char *base){
    if(!begins(s,base))return 0;
    s+=str_count(base);
    return !*s||*s=='/';
}
static int mount_id(const char *s){
    for(int i=0;i<MOUNTS;i++)if(under_path(s,mounts[i]))return i;
    return -1;
}
static int computer(void){return same_text(browser.path,"/");}
static int row_height(void){return computer()?DRIVE_STEP:32;}
// The virtual roots and volume_space both read cached metadata, even
// while another client owns the volume. Never open a directory here.
static DriveView drive_view(unsigned i){
    unsigned a[3];
    DriveView d={0};
    if(!ws_stat(mounts[i],0,a)){
        d.mounted=1;
        d.rw=i!=1&&(a[1]&0222);
        volume_space(i,&d.total,&d.available);
    }
    return d;
}
static void personal_path(char *p,int i){
    append_text(append_text(p,HOME_PATH "/"),personal[i]);
}
static int standard_place(const char *s){
    char path[64];
    for(int i=0;i<PERSONAL;i++){
        personal_path(path,i);if(same_text(s,path))return 1;
    }
    return 0;
}
static int next_item(unsigned h,Item *item){
    unsigned a[3];
    int r=ws_next(h,item->name,a);
    if(r)return r;
    item->name[sizeof item->name-1]=0;
    item->size=((uint64_t)a[2]<<32)|a[0];
    item->dir=(a[1]&0170000)==0040000;
    return 0;
}
static void refresh_desktop(void){
    unsigned h,rev=ws_revision(0);
    if((folder.ready&&rev==folder.revision)||!ws_idle())return;
    folder.ready=1;folder.count=0;folder.revision=rev;
    desk.icon=-1;desk.dirty=1;
    if(ws_open(DESKTOP_PATH,64,&h))return;
    while(folder.count<DESK_FILES&&!next_item(h,folder.items+folder.count))folder.count++;
    ws_close(h);
}
// Run once after storage discovery, never from a paint callback.
static void places_start(void){
    refresh_devices();
    if(!file_devices[0].rw||!ws_idle())return;
    for(int i=0;i<PERSONAL;i++){
        char path[64];unsigned a[3];
        personal_path(path,i);
        if(ws_stat(path,0,a)==2)ws_change(14,path,NULL);
    }
    refresh_desktop();
}
static void display_path(char *out,const char *path){
    if(same_text(path,"/"))append_text(out,"Computer");
    else if(under_path(path,HOME_PATH))append_text(append_text(out,"Home"),path+sizeof HOME_PATH-1);
    else if(under_path(path,"/efi"))append_text(append_text(out,"EFI System"),path+4);
    else copy_text(out,PATH_CAP,path);
}
enum { ICON_LEFT=7,ICON_TOP=15,ICON_DX=94,ICON_DY=82,ICON_W=82,ICON_H=65 };
static int desktop_rows(Bounds area){return clamp_value((area.h*3/4-4)/ICON_DY,1,32);}
static int desktop_entries(void){return DESKTOP_ICONS+folder.count;}
static Bounds icon_bounds(int id){
    int rows=desktop_rows(desktop_area());
    return (Bounds){ICON_LEFT+ICON_DX*(id/rows),ICON_TOP+ICON_DY*(id%rows),ICON_W,ICON_H};
}
static int icon_at(Bounds area,int x,int y){
    x=(x-area.x)*3/4-ICON_LEFT;
    y=(y-area.y)*3/4-ICON_TOP;
    if(x<0||y<0||x%ICON_DX>=ICON_W||y%ICON_DY>=ICON_H)return -1;
    int rows=desktop_rows(area),row=y/ICON_DY,id=x/ICON_DX*rows+row;
    return row<rows&&id<desktop_entries()?id:-1;
}
static int file_read_link(const char *path,char *dst){
    unsigned h,n=0;
    if(!ws_idle()||ws_open(path,1,&h))return 0;
    int r=ws_io(h,0,0,(uint8_t *)dst,PATH_CAP,&n);
    if(ws_close(h)||r>1||!n||n>=PATH_CAP)return 0;
    while(n&&(dst[n-1]=='\r'||dst[n-1]=='\n'))n--;
    dst[n]=0;
    for(unsigned i=0;i<n;i++)if(dst[i]<32||dst[i]>126)return 0;
    return under_path(dst,HOME_PATH);
}
static int is_shortcut(const char *name){
    unsigned n=str_count(name);
    return n>5&&same_text(name+n-5,".link");
}
static void desktop_open(int id);
