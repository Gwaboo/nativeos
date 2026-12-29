#include "drivers/wifi/networks.h"
static const Button scan_button={-112,0,112};
static unsigned wireless_rows(Bounds b){return clamp_value((b.h-44)/32,1,WLAN_LIMIT);}
static Scroll wireless_scroll(Bounds b){
    return scroll_rows(b,b.y+44,32,wireless_rows(b),wlan.count,&wlan.top,0);
}
static int wireless_key(int key,int mods){
    if(key==HID_ENTER||key==HID_KP_ENTER||key==HID_R){
        if(!(mods&KEY_REPEAT))wifi_load(WIFI_UI_SCAN);
        return 1;
    }
    if(!wlan.count)return 0;
    Scroll s=wireless_scroll(settings_body(desk.windows[APP_SETTINGS].b));
    if(key==HID_UP||key==HID_DOWN||key==HID_PAGE_UP||key==HID_PAGE_DOWN){
        int step=key==HID_UP||key==HID_DOWN?1:s.rows;
        int i=(int)wlan.selected+(key==HID_UP||key==HID_PAGE_UP?-step:step);
        i=clamp_value(i,0,wlan.count-1);wlan.selected=i;
        if(i<s.top)scroll_to(s,i);
        if(i>=s.top+s.rows)scroll_to(s,i-s.rows+1);
        return 1;
    }
    return 0;
}
static void wireless_click(Bounds b,int x,int y){
    if(contains(button_rect(b,scan_button),x,y)){wifi_load(WIFI_UI_SCAN);return;}
    if(!hit(x,y,b.x,b.y+44,b.w,wireless_rows(b)*32))return;
    unsigned row=wireless_scroll(b).top+(y-b.y-44)/32;
    if(row<wlan.count)wlan.selected=row;
}
static int draw_wireless(Bounds b){
    int end=b.x+b.w;
    if(!body_row){
        label(b.x,b.y+20,end-120,17,FG,ui_wifi_status());
        paint_button(b,scan_button,"Scan",0);
    }
    if(!wlan.count){
        label(b.x,b.y+76,end,17,DESK_DIM,"No networks listed");return 1;
    }
    Scroll scroll=wireless_scroll(b);
    unsigned first=scroll.top;
    if(scroll.limit)end-=26;
    for(unsigned r=body_row;r<wireless_rows(b)&&first+r<wlan.count;r++){
        unsigned i=first+r;
        WlanEntry *a=wlan.list+i;
        int y=b.y+44+32*r;
        if(i==wlan.selected)box(b.x,y,end-b.x,30,DESK_SEL);
        label(b.x+8,y+21,end-188,17,FG,a->name);
        char channel[24];
        number(append_text(channel,"Ch "),a->channel);
        label(end-176,y+21,end-98,16,DESK_DIM,channel);
        label(end-92,y+21,end,16,DESK_DIM,a->privacy?"Protected":"Open");
        if(body_pause(r+1))return 0;
    }
    scroll_draw(scroll);
    return 1;
}
