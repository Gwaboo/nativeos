extern unsigned usb_volume_type(unsigned);
static const char *usb_format(unsigned k){
    unsigned t=usb_volume_type(k);
    return t==1?"FAT12":t==2?"FAT16":t==3?"FAT32":t==4?"exFAT":t==5?"NTFS":"unknown";
}
static void usb_report(Report *r,int start){
    Device *d=pci_class(0x0c0330);
    volatile UINT8 *p=mapped(d,0,0x500);
    if(!p){SAY("No accessible xHCI controller\r\n");return;}
    unsigned n=mm32(p,4)>>24;
    if(!n||p[0]<32||(p[0]&3)||p[0]+0x400+16*n>d->length[0]){SAY("Invalid xHCI resources\r\n");return;}
    if(start)usb_online();
    SAY("xHCI ");bdf(r,d);SAY(" | ports ");DEC(n);
    if(xc.state==10){SAY(" | running | slot limit ");DEC(xc.slots);}
    else if(!xc.state)SAY(" | passive");
    else{SAY(" | stopped at stage ");DEC(xc.state);}
    SAY(" | ");SAY(xc.mode==2?"MSI-X":xc.mode?"MSI":"no MSI");SAY(" IRQs ");DEC(usb_irqs);ENDL();
    SAY("Changes ");DEC(xc.changes);SAY(" | attached ");DEC(xc.attached);SAY(" | released ");DEC(xc.removed);
    if(xc.last_port){SAY(" | last port ");DEC(xc.last_port);SAY(xc.last_connected?" connected":" disconnected");}
    if(xc.quarantined){SAY(" | quarantined ");DEC(xc.quarantined);}
    ENDL();
    for(unsigned i=1;i<=n;i++){
        UINT32 st=mm32(p,p[0]+0x400+(i-1)*16);
        if(!(st&1))continue;
        SAY("  Port ");DEC(i);SAY(" speed ID ");DEC((st>>10)&15);
        if(xc.root&&i<=xc.ports&&xc.root[i].due)SAY(" settling");
        if(xc.root&&i<=xc.ports&&xc.root[i].waiting)SAY(" waiting for slot");
        for(unsigned depth=0;depth<=USB_HOPS;depth++)for(unsigned j=0;j<xc.used;j++){
            XSlot *s=xc.slots_used[j];
            if(!s)continue;
            if(s->port!=i||usb_depth(s->route)!=depth)continue;
            if(s->route){
                ENDL();SAY("    Port ");DEC(i);
                for(unsigned path=s->route;path;path>>=4){SAY(".");DEC(path&15);}
                SAY(" speed ID ");DEC(s->speed);
            }
            SAY(" ");HEX(s->vid,4);SAY(":");HEX(s->pid,4);
            if(s->cls==3){
                if(s->protocol&1){SAY(" keyboard | local actions ");DEC(s->keys);}
                if(s->mouse){
                    MouseInput *m=s->mouse;
                    SAY(m->layout.count?" mouse HID":" mouse boot");
                    SAY(" | interval us ");DEC(m->interval_us);
                    SAY(" | reports/s ");DEC(m->rate);
                    SAY(" | reports ");DEC(m->reports);SAY(" | ignored ");DEC(m->rejected);
                    SAY(" | queued buffers ");DEC(m->depth);
                }
            }
            else if(s->cls==9){SAY(" hub | ports ");DEC(s->ports);}
            else if(s->cls==8){
                SAY(" storage | MiB ");DEC(s->capacity>>20);
                if(!s->ready||s->diag){SAY(" phase ");DEC(s->phase);SAY(" sense ");HEX(s->sense,6);}
                if(s->stalls){SAY(" recovered stalls ");DEC(s->stalls);}
                if(s->writes){SAY(" writes ");DEC(s->writes);SAY(" max ms ");DEC(s->slowest);}
                if(s->failed_io){
                    SAY(s->failed_io==2?" write":" read");SAY(" LBA ");DEC(s->failed_lba);
                    SAY(" stage ");DEC(s->failed_phase&15);
                    SAY(s->failed_result==1?" sense ":" transport ");HEX(s->failed_result==1?s->sense:s->diag,6);
                }
                for(unsigned k=0;k<X_MOUNTS;k++)if(s==usb_disk[k]){
                    SAY(" /usb");if(k)DEC(k+1);SAY(usb_writable(k)?" read-write ":" read-only ");SAY(usb_format(k));
                    if(!usb_writable(k)){
                        SAY(" (");SAY(usb_readonly_reason(k));
                        if(!s->writable){
                            SAY(" | ");SAY(s->protection==2?"write protected":s->protection==1?"flush unsupported":"mode unknown");
                            SAY(" | mode ");HEX(s->mode,8);SAY(" sense ");HEX(s->sense,6);
                        }
                        SAY(")");
                    }else SAY(s->cache==2?" | write-through":" | sync");
                    uint64_t total=0,free_bytes=0;
                    if(volume_space(k+2,&total,&free_bytes)){
                        SAY(" | free ");DEC(free_bytes>>20);SAY(" / ");DEC(total>>20);SAY(" MiB");
                    }
                }
            }
            SAY(s->ejected?" ejected":s->ready?" ready":" unbound");if(s->diag){SAY(" code ");DEC(s->diag);}
        }
        ENDL();
    }
}
