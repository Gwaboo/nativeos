static void usb_panel(void){
    UINT8 list[HW_USB_LIMIT];unsigned count=0;
    for(unsigned j=0;j<xc.used;j++){
        XSlot *s=xc.slots_used[j];
        if(!s)continue;
        if(s->cls==8&&!s->retiring)list[count++]=j;
    }
    unsigned page=count>2?((ticks()/hz)/6)%((count+1)/2):0;
    for(unsigned row=2;row<=3;row++){
        unsigned index=page*2+row-2;
        panel.total[row]=panel.available[row]=0;
        panel.drive[row]=panel.state[row]=0;
        if(index>=count)continue;
        XSlot *s=xc.slots_used[list[index]];
        panel.drive[row]=s->port;panel.total[row]=s->capacity;
        panel.state[row]=s->ejected?4:s->ready?2:1;
        for(unsigned k=0;k<X_MOUNTS;k++)if(s==usb_disk[k]){
            if(volume_space(k+2,&panel.total[row],&panel.available[row])){
                panel.drive[row]=k+1;panel.state[row]=usb_writable(k)?3:0;
            }
        }
    }
}
