static const char *const locations[]={"/","/workspace","/efi","/usb","/usb2","/usb3","/usb4","/usb5","/usb6","/usb7","/usb8"};

enum { FILE_SIDE_STEP=33, FILE_LOCATIONS=sizeof locations/sizeof locations[0] };
enum { CREATE_DIR, RENAME_ITEM, REMOVE_ITEM, PAGE_PREV, PAGE_NEXT, FILE_BUTTONS };
static const Button file_buttons[FILE_BUTTONS]={
    {SIDE+15,CONTENT_Y+6,112},{SIDE+132,CONTENT_Y+6,92},{SIDE+229,CONTENT_Y+6,78},
    {-201,CONTENT_Y+6,98},{-98,CONTENT_Y+6,75}
};
static Bounds file_dialog(Bounds b){
    return (Bounds){b.x+b.w/2-270,b.y+b.h/2-80,540,160};
}
enum { DIALOG_CANCEL,DIALOG_APPLY,DIALOG_BUTTONS };
static const Button dialog_buttons[DIALOG_BUTTONS]={{314,110,88},{410,110,110}};
static void draw_files(Bounds b){
    char path[100];const char *view=browser.path;
    unsigned n=str_count(view);
    if(n>96){append_text(append_text(path,"..."),view+n-93);view=path;}
    nav(b,view,"Refresh");
    int x=b.x+SIDE+15,y=b.y+CONTENT_Y,edge=b.x+b.w-18;
    for(int i=0;i<FILE_LOCATIONS;i++){
        const char *s=i?locations[i]:"This PC";
        if(i>=3&&!browser_drives[i-3])continue;
        Bounds r=side_rect(b,i,FILE_SIDE_STEP);
        side_button(r.x,r.y,s,same_text(browser.path,locations[i]));
    }
    begin_layer();
    if(browser.mode==FILE_VIEW){
        label(x,y+28,edge,19,DESK_ACCENT,browser.items[browser.sel].name);
    }else{
        paint_button(b,file_buttons[CREATE_DIR],"New folder",0);
        paint_button(b,file_buttons[RENAME_ITEM],"Rename",0);
        paint_button(b,file_buttons[REMOVE_ITEM],"Delete",0);
        paint_button(b,file_buttons[PAGE_PREV],"Previous",browser.page>0);
        paint_button(b,file_buttons[PAGE_NEXT],"Next",browser.more);
    }
    int rows=file_rows();
    for(int j=0;j<rows;j++){
        int idx=j+browser.offset,yy=b.y+LIST_Y+j*32;
        if(browser.mode==FILE_VIEW){
            if(idx<browser.lines)label(x,yy+21,edge-10,16,FG,browser.preview[idx]);
            continue;
        }
        if(idx>=browser.count)break;
        Item *f=browser.items+idx;
        if(idx==browser.sel)box(x-4,yy,edge-x-4,31,DESK_SEL);
        if(f->dir){box(x+6,yy+8,8,4,0xe59539);box(x+6,yy+11,17,12,apps[APP_FILES].color);}
        else{box(x+8,yy+7,13,17,BLUE);box(x+10,yy+12,9,2,DESK_BAR);}
        char name[54];
        copy_text(name,sizeof name,f->name);
        if(f->name[0]&&str_count(f->name)>=sizeof name)append_text(name+50,"...");
        label(x+35,yy+21,edge-205,17,FG,name);
        label(edge-194,yy+21,edge-120,15,DESK_DIM,f->dir?"Folder":"File");
        if(!f->dir){
            char val[40];
            if(f->size<1024)append_text(number(val,(unsigned)f->size)," B");
            else if(f->size<(1ULL<<20))append_text(number(val,(unsigned)(f->size>>10))," KiB");
            else capacity(val,f->size,f->size<(1ULL<<30));
            label(edge-112,yy+21,edge-6,15,DESK_DIM,val);
        }
    }
    scrollbar(edge,b.y+LIST_Y,rows*32,browser.offset,browser.mode==FILE_VIEW?browser.lines:browser.count,rows);
    statusbar(b,browser.status);
    if(browser.mode>=FILE_PATH){
        static const char *const prompts[]={"Open folder","New folder","Rename","Delete permanently?"};
        Bounds dialog=file_dialog(b);x=dialog.x;y=dialog.y;
        box(x-1,y-1,dialog.w+2,dialog.h+2,DESK_EDGE);box(x,y,dialog.w,dialog.h,DESK_BAR);
        label(x+20,y+35,x+522,20,FG,prompts[browser.mode-FILE_PATH]);
        box(x+18,y+53,504,36,BG);
        draw_edit(browser.editor,browser.edit,x+26,y+78,x+515,17,
                  browser.mode!=FILE_REMOVE&&!browser.cancel&&foreground()==APP_FILES);
        paint_button(dialog,dialog_buttons[DIALOG_CANCEL],"Cancel",browser.cancel);
        paint_button(dialog,dialog_buttons[DIALOG_APPLY],browser.mode==FILE_REMOVE?"Delete":"OK",!browser.cancel);
    }
}

static void file_click(Bounds b,int x,int y,int right){
    int xx=x-b.x,yy=y-b.y;
    if(browser.mode>=FILE_PATH){
        int action=button_at(file_dialog(b),dialog_buttons,DIALOG_BUTTONS,x,y);
        if(action==DIALOG_CANCEL)browser.mode=FILE_LIST;
        if(action==DIALOG_APPLY)file_apply();
        return;
    }
    if(yy<CONTENT_Y){
        switch(nav_at(b,x,y)){
        case NAV_BACK:file_history(-1);break;
        case NAV_NEXT:file_history(1);break;
        case NAV_UP:file_up();break;
        case NAV_PATH:file_prompt(FILE_PATH);break;
        case NAV_ACTION:file_list();break;
        }
        return;
    }
    if(xx<SIDE){
        int i=side_at(b,x,y,FILE_SIDE_STEP,FILE_LOCATIONS);
        if(i>=0&&(i<3||browser_drives[i-3]))file_go(locations[i]);
        return;
    }
    int rows=file_rows();
    if(xx>=b.w-25&&yy>=LIST_Y&&yy<LIST_Y+rows*32){
        desk.drag=DRAG_SCROLL;desk.owner=APP_FILES;
        int count=browser.mode==FILE_VIEW?browser.lines:browser.count;
        browser.offset=count<=rows?0:(yy-LIST_Y)*(count-rows)/(rows*32);
        return;
    }
    if(browser.mode==FILE_VIEW){file_up();return;}
    if(yy<LIST_Y){
        switch(button_at(b,file_buttons,FILE_BUTTONS,x,y)){
        case CREATE_DIR:file_prompt(FILE_MKDIR);break;
        case RENAME_ITEM:file_prompt(FILE_RENAME);break;
        case REMOVE_ITEM:file_prompt(FILE_REMOVE);break;
        case PAGE_PREV:file_page(-1);break;
        case PAGE_NEXT:file_page(1);break;
        }
        return;
    }
    int row=(yy-LIST_Y)/32;
    if(row>=rows||browser.offset+row>=browser.count){if(right)popup(MENU_FOLDER,x,y,APP_FILES);return;}
    browser.sel=browser.offset+row;
    unsigned long long now=ui_ms();
    desk.last_win=-1;
    if(right){popup(MENU_FILE,x,y,APP_FILES);desk.last_row=-1;}
    else if(desk.last_row==browser.sel&&now-desk.last_click<450){
        desk.last_row=-1;file_open();
    }else{desk.last_row=browser.sel;desk.last_click=now;}
}
