// One navigation strip and sidebar, shared bounds for drawing and clicks.
// A page describes its location and rows. Only the page interprets actions.
typedef struct {
    const char *action;
    int rows;
    void (*location)(char *);
    int (*row)(int,char *,int *);
    void (*select)(int);
    void (*button)(int);
} NavPane;
enum { NAV_TITLE=72 };
static int nav_rows(const NavPane *pane,Bounds b){
    return clamp_value((b.h-CONTENT_Y-30-SIDE_TOP)/SIDE_STEP,0,pane->rows);
}
static void nav_draw(const NavPane *pane,Bounds b){
    char path[PATH_CAP+8],name[NAV_TITLE];
    pane->location(path);
    unsigned n=str_count(path);
    nav(b,n>64?path+n-64:path,pane->action);
    for(int i=0;i<nav_rows(pane,b);i++){
        int selected=0;
        if(!pane->row(i,name,&selected))break;
        Bounds r=side_rect(b,i,SIDE_STEP);
        side_button(r.x,r.y,name,selected);
    }
}
static int nav_click(const NavPane *pane,Bounds b,int x,int y){
    if(y<b.y+CONTENT_Y){
        int action=nav_at(b,x,y);
        if(action>=0)pane->button(action);
        return 1;
    }
    if(x>=b.x+SIDE)return 0;
    int i=side_at(b,x,y,SIDE_STEP,nav_rows(pane,b));
    if(i>=0){
        int selected=0;char name[NAV_TITLE];
        if(pane->row(i,name,&selected))pane->select(i);
    }
    return 1;
}
