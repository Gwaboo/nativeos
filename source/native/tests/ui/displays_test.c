#include "desktop_fixture.h"
static void mouse_at(int x,int y,int down){
    mouse_event((UiInput){.x=x,.y=y,.buttons=down});
}
static void click_rect(Bounds r){
    int x=r.x+r.w/2,y=r.y+r.h/2;
    mouse_at(x,y,1);mouse_at(x,y,0);
}
static Bounds body(void){return settings_body(desk.windows[APP_SETTINGS].b);}
static void redraw(void){
    desktop_draw();assert(panel_valid&&desk.errors==0);
}
static void test_layout(void){
    char value[64];
    assert(displays.count==4&&!displays.selected);
    display_mode(value,displays.list);
    assert(!strcmp(value,"1920 x 1080   16:9   EDID 60 Hz"));
    assert(!strcmp(display_role(displays.list+2),"Mirrored"));
    assert(!strcmp(display_role(displays.list+3),"Connected, inactive"));
    DisplayMap map=display_map(body());
    assert(map.active==2);
    Bounds a=map.tile[0],b=map.tile[1];
    // One scale factor for both dimensions.
    assert(a.w>b.w&&a.h>b.h&&abs(9*a.w-16*a.h)<14&&abs(3*b.w-4*b.h)<5);
    for(int i=0;i<4;i++){
        Bounds t=map.tile[i];
        assert(contains(map.area,t.x,t.y)&&contains(map.area,t.x+t.w-1,t.y+t.h-1));
    }
    click_rect(button_rect(body(),display_buttons[DISP_DETECT]));assert(mock_detected==1);
    click_rect(map.tile[2]);assert(displays.selected==2&&!desk.drag);
    key_event(HID_M,0);assert(!mock_applied);
    click_rect(map.tile[3]);assert(displays.selected==3&&!desk.drag);
    key_event(HID_ENTER,0);assert(!mock_applied);
    click_rect(b);assert(displays.selected==1&&!mock_applied);
    int x=b.x+b.w/2,y=b.y+b.h/2;
    mouse_at(x,y,1);assert(desk.drag==DRAG_MONITOR&&!local_mouse((UiInput){0}));
    mouse_at(a.x-b.w/2,y,1);assert(!mock_applied);
    redraw();
    key_event(HID_ESC,0);mouse_at(x,y,0);assert(!desk.drag&&!mock_applied);
    mouse_at(x,y,1);mouse_at(a.x-b.w/2,y,0);
    assert(!desk.drag&&mock_applied==1&&mock_outputs[1].x==-1280&&!mock_outputs[1].y);
    assert(displays.list[1].x==-1280);
    key_event(HID_UP,MOD_SHIFT);assert(mock_outputs[1].y==-960);
    key_event(HID_RIGHT,MOD_SHIFT);assert(mock_outputs[1].x==1920&&!mock_outputs[1].y);
    key_event(HID_RIGHT,0);assert(displays.selected==2);
    key_event(HID_LEFT,0);assert(displays.selected==1);
    mock_refused=1;
    key_event(HID_M,0);assert(displays.message&&mock_outputs[0].primary);
    mock_refused=0;
    click_rect(button_rect(display_controls(body(),map),display_buttons[DISP_MAKE]));
    assert(mock_outputs[1].primary&&!mock_outputs[0].primary&&!mock_outputs[1].x);
    assert(mock_outputs[0].x==-1920&&!displays.message);
    puts("PASS proportional display map, physical edges, mouse capture, keyboard docking and primary selection");
}
static void test_hotplug(void){
    DisplayMap map=display_map(body());
    Bounds a=map.tile[0];
    mouse_at(a.x+8,a.y+8,1);assert(desk.drag==DRAG_MONITOR);
    unsigned old=mock_applied;
    mock_outputs[0]=mock_outputs[1];mock_heads=1;mock_revision++;
    device_sync();mouse_at(a.x+120,a.y+8,0);
    assert(!desk.drag&&mock_applied==old&&!displays.selected&&displays.count==1);
    assert(displays.list[0].id==11&&displays.list[0].primary);
    nav_open(GO_SETTINGS+SEC_DEVICES);
    uint64_t k=HW_MONITOR_KEY|11;
    tree_index(&manager.tree,k);
    assert(tree_value(&manager.tree)==k&&device_monitor(k));
    char name[48];device_label(k,name,sizeof name);assert(!strcmp(name,"DisplayPort B"));
    redraw();
    mock_outputs[1]=mock_outputs[0];mock_outputs[0].id=54;
    mock_outputs[0].primary=0;mock_outputs[0].active=0;mock_heads=2;mock_revision++;
    device_sync();assert(tree_value(&manager.tree)==k);
    mock_heads=1;mock_revision++;device_sync();
    assert(!device_monitor(k)&&tree_value(&manager.tree)==HW_MONITORS);
    mock_heads=0;mock_revision++;device_sync();
    assert(!displays.count);redraw();
    nav_open(GO_SETTINGS+SEC_DISPLAY);redraw();
    key_event(HID_M,0);key_event(HID_RIGHT,0);assert(mock_applied==old);
    puts("PASS pending drag cancelled on detach, stable monitor IDs, Device Manager and empty display state");
}
static void test_scale(void){
    mock_outputs[0]=(UiMonitor){.id=1,.width=1080,.height=1920,.primary=1,.active=1};
    mock_heads=1;
    Damage portrait=display_density(100);
    assert(portrait.w==1080&&abs(9*portrait.w-16*portrait.h)<=8);
    mock_heads=0;
    screen.width=1920;display_reflow();
    Bounds area=desktop_area();
    assert(displays.scale==100&&area.w==2560);
    Window *w=desk.windows+APP_SETTINGS;
    w->b.x=area.w-w->b.w;w->b.y=area.h-w->b.h;
    desktop_mouse(900,300,0,0);
    key_event(HID_EQUAL,0);
    assert(displays.scale==125&&desktop_width==2048);
    assert(desk.queue[desk.head].x>=grid_x(900)-1&&desk.queue[desk.head].x<=grid_x(900)+1);
    assert(w->b.x+w->b.w<=desktop_width&&w->b.y+w->b.h<=task_y);
    key_event(HID_F10,0);key_event(HID_KP_PLUS,0);
    assert(w->full&&w->b.w==desktop_area().w&&displays.scale==150);
    key_event(HID_KP_PLUS,0);assert(displays.scale==150);
    key_event(HID_F10,0);assert(!w->full&&w->b.x+w->b.w<=desktop_area().w);
    key_event(HID_KP_MINUS,0);key_event(HID_MINUS,0);assert(displays.scale==100);
    w->b=(Bounds){40,20,WIN_MIN_W,WIN_MIN_H};
    mock_heads=DISPLAY_MAX;
    for(unsigned i=0;i<DISPLAY_MAX;i++)mock_outputs[i]=(UiMonitor){.id=i+1,.name="HDMI"};
    mock_revision++;device_sync();redraw();
    DisplayMap map=display_map(body());
    for(unsigned i=0;i<DISPLAY_MAX;i++){
        Bounds t=map.tile[i];
        assert(contains(map.area,t.x,t.y)&&contains(map.area,t.x+t.w-1,t.y+t.h-1));
    }
    puts("PASS desktop scaling, queued input remap, maximized restore and eight outputs at minimum window size");
}
int main(void){
    screen=(Display){calloc(3200*1080,4),3200,1080,3200,0};
    uint32_t *arena=malloc(canvas_bytes());assert(screen.pixels&&arena);
    canvas_init(arena);
    mock_outputs[0]=(UiMonitor){10,1920,1080,60,0,0,1,1,1,0,"DisplayPort A"};
    mock_outputs[1]=(UiMonitor){11,1280,960,60,1920,0,0,1,1,0,"DisplayPort B"};
    mock_outputs[2]=(UiMonitor){12,1920,1080,60,0,0,0,1,0,1,"HDMI C"};
    mock_outputs[3]=(UiMonitor){.id=13,.name="HDMI D"};
    mock_heads=4;mock_revision++;
    desktop_start();nav_open(GO_SETTINGS+SEC_DISPLAY);redraw();
    test_layout();test_hotplug();test_scale();
    free(screen.pixels);free(arena);
}
