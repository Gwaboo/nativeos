#include "platform/inventory.h"
typedef struct {
    unsigned id,address,cls,revision,msi,msix,irq,ports;
    const char *driver,*status;
} PciInfo;
typedef struct {
    unsigned port,down,vid,pid,cls,protocol,ready,ejected,ports,speed,diag,mount,writable;
    uint64_t capacity;
    const char *format;
} UsbInfo;
static unsigned hw_pci_count(void);
static unsigned hw_cores(void);
static unsigned hw_load(unsigned);
static PciInfo hw_pci(unsigned);
static UsbInfo hw_usb(unsigned);

enum { HW_ROOT=1,HW_CPU,HW_RAM,HW_DISPLAY,HW_NET,HW_STORAGE,HW_USB,HW_SOUND,HW_SYSTEM,
       HW_CORE=32,HW_DIMM=64,HW_PCI=128,HW_PORT=256 };
_Static_assert(TREE_CAP>=HW_PCI_LIMIT+HW_USB_LIMIT+MODULE_LIMIT+4+HW_SYSTEM,"hardware tree");
static const char *const device_groups[]={"","Computer","Processors","Memory","Display adapters",
    "Network adapters","Storage controllers","USB controllers","Audio","System devices"};
static struct {
    Tree tree;
    unsigned media,usb,counts[HW_SYSTEM+1];
} manager;
static int hardware_group(unsigned cls){
    if((cls>>8)==0x0c03)return HW_USB;
    switch(cls>>16){
    case 1:return HW_STORAGE;
    case 2:return HW_NET;
    case 3:return HW_DISPLAY;
    case 4:return HW_SOUND;
    default:return HW_SYSTEM;
    }
}
static unsigned port_key(UsbInfo u){return HW_PORT+(u.port<<8)+u.down;}
static UsbInfo port_info(unsigned key){
    for(unsigned j=0;j<HW_USB_LIMIT;j++){
        UsbInfo u=hw_usb(j);
        if(u.port&&port_key(u)==key)return u;
    }
    return (UsbInfo){0};
}
static Bounds device_area(Bounds b){
    int w=b.w-SIDE-28;
    return (Bounds){b.x+SIDE+10,b.y+CONTENT_Y+60,clamp_value(w/2,253,480),b.h-CONTENT_Y-96};
}
static Scroll device_scroll(Bounds b){return tree_scroll(&manager.tree,device_area(b));}
static void device_usb(Tree *t){
    for(unsigned i=0;i<HW_USB_LIMIT;i++){
        UsbInfo u=hw_usb(i);
        if(!u.port||u.down)continue;
        tree_add(t,port_key(u),3,1);manager.usb++;
        if(u.cls!=9)continue;
        for(unsigned j=0;j<HW_USB_LIMIT;j++){
            UsbInfo child=hw_usb(j);
            if(child.port==u.port&&child.down){
                tree_add(t,port_key(child),4,0);manager.usb++;
            }
        }
    }
}
// Rebuild the index only on entry / topology changes. Port paths are
// stable across xHCI slot reuse. Preserve open branches and selection.
static void device_refresh(void){
    Tree *t=&manager.tree;
    Tree old=*t;
    unsigned selected=tree_value(&old);
    manager.media=ui_media();manager.usb=0;t->count=0;
    tree_add(t,HW_ROOT,0,1);
    for(int g=HW_CPU;g<=HW_SYSTEM;g++){
        int start=t->count;
        tree_add(t,g,1,g==HW_USB);
        if(g==HW_CPU){
            for(unsigned i=0;i<hw_cores();i++)tree_add(t,HW_CORE+i,2,0);
        }else if(g==HW_RAM){
            for(unsigned i=0;i<hardware.count;i++)tree_add(t,HW_DIMM+i,2,0);
        }else for(unsigned i=0;i<hw_pci_count();i++){
            PciInfo p=hw_pci(i);
            if(hardware_group(p.cls)!=g)continue;
            tree_add(t,HW_PCI+i,2,1);
            if(g==HW_USB&&p.ports)device_usb(t);
        }
        manager.counts[g]=t->count-start-1;
        if(!manager.counts[g]&&g!=HW_RAM)t->count--;
    }
    for(int i=0;i<t->count;i++)if(tree_branch(t,i)){
        for(int j=0;j<old.count;j++)if(old.nodes[j].key==t->nodes[i].key){
            t->nodes[i].open=old.nodes[j].open;break;
        }
    }
    tree_index(t,selected);
    if(selected>=HW_PORT&&tree_value(t)!=selected)tree_index(t,HW_USB);
    Bounds area=device_area(desk.windows[APP_SETTINGS].b);
    if(selected&&old.selected>=old.offset&&old.selected<old.offset+area.h/TREE_PITCH)
        tree_reveal(t,area);
    else device_scroll(desk.windows[APP_SETTINGS].b);
    desk.dirty=1;
}
static char *hw_hex(char *p,unsigned value,int digits){
    while(digits--)*p++="0123456789ABCDEF"[(value>>(digits*4))&15];
    *p=0;return p;
}
static char *hw_pair(char *p,unsigned a,unsigned b){
    p=hw_hex(p,a,4);*p++=':';return hw_hex(p,b,4);
}
static void hw_address(char *s,unsigned a){
    char *p=hw_hex(s,a>>16,2);*p++=':';p=hw_hex(p,a>>11&31,2);
    *p++='.';number(p,a>>8&7);
}
static const char *device_model(void){return *model_name?model_name:"Computer";}
static const char *device_pci_type(PciInfo p){
    if(p.id==0x816810ec)return "Realtek Ethernet";
    if(p.id==0x24fd8086)return "Intel Wireless";
    if(p.id==0x19128086)return "Intel Graphics";
    switch(p.cls>>8){
    case 0x0108:return "NVMe controller";
    case 0x0106:return "SATA controller";
    case 0x0200:return "Ethernet";
    case 0x0280:return "Network adapter";
    case 0x0300:return "Display adapter";
    case 0x0403:return "HD Audio";
    case 0x0600:return "Host bridge";
    case 0x0601:return "LPC bridge";
    case 0x0604:return "PCI bridge";
    case 0x0c03:return p.cls==0x0c0330?"USB xHCI":"USB controller";
    case 0x0c05:return "SMBus";
    default:return "PCI device";
    }
}
static const char *device_usb_type(UsbInfo u){
    if(u.cls==3&&u.protocol==2)return "Mouse";
    if(u.cls==3&&u.protocol==1)return "Keyboard";
    if(u.cls==9)return "Hub";
    if(u.cls==8)return "Storage";
    return "USB device";
}
static unsigned device_label(unsigned key,char *out,unsigned cap){
    char buf[80],*p=buf;
    unsigned color=FG;
    if(key==HW_ROOT)copy_text(p,sizeof buf,device_model());
    else if(key<=HW_SYSTEM)append_text(p,device_groups[key]);
    else if(key<HW_DIMM)number(append_text(p,"Core "),key-HW_CORE);
    else if(key<HW_PCI){
        MemoryModule *m=hardware.modules+key-HW_DIMM;
        if(*m->slot)append_text(p,m->slot);else number(append_text(p,"Module "),key-HW_DIMM+1);
    }else if(key<HW_PORT){
        PciInfo d=hw_pci(key-HW_PCI);
        const char *name=device_pci_type(d);
        p=append_text(p,name);
        if(same_text(name,"PCI device"))hw_pair(append_text(p,"  "),d.id,d.id>>16);
        if((d.cls>>8)==0x0604)hw_address(append_text(p,"  "),d.address);
        color=d.driver?GREEN:DESK_DIM;
    }else{
        UsbInfo u=port_info(key);
        p=number(append_text(p,"Port "),u.port);
        if(u.down)p=number(append_text(p,"."),u.down);
        append_text(append_text(p,"   "),device_usb_type(u));
        color=u.ejected?DESK_DIM:u.ready?GREEN:WARM;
    }
    copy_text(out,cap,buf);return color;
}
#include "properties.h"
static void draw_devices(Bounds b){
    int x=b.x+SIDE+18,y=b.y+CONTENT_Y,end=b.x+b.w-18;
    Bounds area=device_area(b);
    char summary[60];
    char *p=number(summary,hw_pci_count());
    p=number(append_text(p," PCI   /   "),manager.usb);append_text(p," USB");
    label(x,y+36,end-165,23,FG,"Device Manager");
    label(end-142,y+35,end,16,DESK_DIM,summary);
    box(x,y+49,end-x,1,DESK_EDGE);
    begin_layer();
    tree_draw(&manager.tree,area,device_label);
    int split=area.x+area.w;
    emit_op(dx(split),dy(area.y),clamp_value(px(1),1,4),dy(area.y+area.h)-dy(area.y),FILL,0,display_color(DESK_EDGE));
    begin_layer();
    device_properties((Bounds){split+18,area.y,end-split-18,area.h},tree_value(&manager.tree));
    statusbar(b,"Up / Down  Select     Left / Right  Fold or expand     Tab  Settings");
}
