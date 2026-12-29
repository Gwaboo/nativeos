static void usb_panel(void){
    unsigned count=0;
    for(unsigned j=0;j<xhost_count;j++)for(unsigned i=0;i<xhosts[j].used;i++){
        XSlot *s=xhosts[j].slots_used[i];
        if(s&&s->cls==USB_STORAGE&&!s->retiring)count++;
    }
    unsigned page=count>2?((ticks()/hz)/6)%((count+1)/2):0;
    XSlot *visible[2]={0};
    unsigned n=0;
    for(unsigned j=0;j<xhost_count;j++)for(unsigned i=0;i<xhosts[j].used;i++){
        XSlot *s=xhosts[j].slots_used[i];
        if(!s||s->cls!=USB_STORAGE||s->retiring)continue;
        if(n/2==page)visible[n%2]=s;
        n++;
    }
    for(unsigned row=2;row<=3;row++){
        panel.total[row]=panel.available[row]=0;
        panel.drive[row]=panel.state[row]=0;
        XSlot *s=visible[row-2];
        if(!s)continue;
        panel.drive[row]=s->port;panel.total[row]=s->capacity;
        panel.state[row]=s->ejected?4:s->ready?2:1;
        for(unsigned k=0;k<X_MOUNTS;k++)if(s==usb_disk[k]){
            if(volume_space(k+2,&panel.total[row],&panel.available[row])){
                panel.drive[row]=k+1;panel.state[row]=usb_writable(k)?3:0;
            }
        }
    }
}
