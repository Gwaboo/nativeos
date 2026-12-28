static void queue_input(UiInput e){
    unsigned next=(desk.tail+1)%INPUT_QUEUE;
    if(!e.key&&!e.wheel&&desk.head!=desk.tail){
        UiInput *p=desk.queue+(desk.tail+INPUT_QUEUE-1)%INPUT_QUEUE;
        // Keep the original press and release coordinates when a batch
        // contains motion as well as a button transition.
        unsigned prior=(desk.tail+INPUT_QUEUE-2)%INPUT_QUEUE;
        int stable=(desk.head+1)%INPUT_QUEUE==desk.tail ? desk.buttons==p->buttons :
            !desk.queue[prior].key&&desk.queue[prior].buttons==p->buttons;
        if(stable&&!p->key&&!p->wheel&&p->buttons==e.buttons){*p=e;return;}
    }
    if(next==desk.head){desk.drops++;desk.buttons=desk.drag=0;desk.head=desk.tail;}
    desk.queue[desk.tail]=e;desk.tail=next;
}
static void desktop_key(unsigned key,unsigned mods){queue_input((UiInput){.key=key,.mods=mods});}
static void desktop_mouse(int x,int y,int buttons,int wheel){
    queue_input((UiInput){0,0,grid_x(x),grid_y(y),buttons,wheel});
}
