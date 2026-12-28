// Independent pointer tests. Gaps must never trigger a neighboring action.
#include "desktop_fixture.h"

static void check_controls(Bounds b){
    for(int i=0;i<FILE_BUTTONS;i++){
        Bounds r=button_rect(b,file_buttons[i]);
        assert(r.x>=b.x+SIDE && r.x+r.w<=b.x+b.w);
        assert(button_at(b,file_buttons,FILE_BUTTONS,r.x,r.y)==i);
        assert(button_at(b,file_buttons,FILE_BUTTONS,r.x+r.w-1,r.y+r.h-1)==i);
        assert(button_at(b,file_buttons,FILE_BUTTONS,r.x+r.w,r.y)==-1);
        assert(button_at(b,file_buttons,FILE_BUTTONS,r.x,r.y+r.h)==-1);
    }
    for(int i=0;i<NAV_BUTTONS;i++){
        Bounds r=button_rect(b,nav_buttons[i]);
        assert(nav_at(b,r.x+r.w/2,r.y+r.h/2)==i);
        assert(nav_at(b,r.x-1,r.y)==-1);
    }
    Bounds field=nav_field(b);
    assert(nav_at(b,field.x+1,field.y+1)==NAV_PATH);
    Bounds body=settings_body(b);
    for(int i=0;i<SETTING_ACTIONS;i++){
        Bounds r=button_rect(body,settings_actions[i].bounds);
        assert(r.x>=body.x && r.y>=body.y);
        assert(r.x+r.w<=body.x+body.w && r.y+r.h<=body.y+body.h);
        for(int j=0;j<i;j++)if(settings_actions[i].section==settings_actions[j].section){
            Bounds t=button_rect(body,settings_actions[j].bounds);
            assert(r.x>=t.x+t.w || t.x>=r.x+r.w || r.y>=t.y+t.h || t.y>=r.y+r.h);
        }
    }
    desk.section=SEC_CPU;
    desk.last_target=2200;
    // Gaps either side of the Max button previously changed the requested speed.
    settings_click(b,body.x+244,body.y+160);
    settings_click(b,body.x+350,body.y+160);
    assert(desk.last_target==2200);
    settings_click(b,body.x+250,body.y+160);
    assert(desk.last_target==PLATFORM_FREQ_MAX);
    settings_click(b,body.x+50,body.y+160);
    assert(desk.last_target==PLATFORM_FREQ_MAX-PLATFORM_FREQ_STEP);
    settings_click(b,body.x+150,body.y+160);
    assert(desk.last_target==PLATFORM_FREQ_MAX);
    for(int i=0;i<SECTIONS;i++){
        Bounds r=side_rect(b,i,SETTINGS_SIDE_STEP);
        settings_click(b,r.x+12,r.y+6);
        assert(desk.section==i);
        assert(side_at(b,r.x,r.y+r.h,SETTINGS_SIDE_STEP,SECTIONS)==-1);
    }
    file_go("/workspace");
    file_click(b,b.x+SIDE+20,b.y+CONTENT_Y+10,0);
    assert(browser.mode==FILE_MKDIR);
    Bounds dialog=file_dialog(b);
    file_click(b,dialog.x+406,dialog.y+118,0);
    assert(browser.mode==FILE_MKDIR);
    file_click(b,dialog.x+320,dialog.y+118,0);
    assert(browser.mode==FILE_LIST);
    assert(!opened);
}
int main(void){
    check_controls((Bounds){10,51,WIN_MIN_W,WIN_MIN_H});
    check_controls(apps[APP_SETTINGS].initial);
    check_controls((Bounds){0,0,2560,1406});
    puts("PASS shared control bounds, inactive gaps, toolbar, sidebar and modal dispatch");
}
