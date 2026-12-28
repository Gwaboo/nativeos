// Read only. Leave thermal limits, sensor enable and watchdog policy to firmware.
static void sensors_report(Report *r){
    uint64_t v[12]={0};UINT8 brand[48];
    if(lab_telemetry(1,v,brand)){
        for(unsigned i=1;i<=2;i++)if((v[i]>>31)&&(v[0]>=((v[i]>>16)&127))){
            SAY(i==1?"CPU core 0 ":"CPU package ");DEC(v[0]-((v[i]>>16)&127));SAY(" C | ");
        }
        ENDL();
    }
    if(dell_skylake(cpu_leaf(0,0),cpu_leaf(1,0))){
        UINT32 shift=(cpu_counter(0x606)>>8)&31;
        UINT64 start=ticks();UINT32 first=cpu_counter(0x611);
        if(clock_ready){clock_arm(hz/50);clock_wait(1);clock_arm(0);}
        else waitms(20);
        UINT32 diff=(UINT32)cpu_counter(0x611)-first;
        UINT64 elapsed=ticks()-start;
        if(shift<=24&&elapsed>hz/1000&&diff<1000000){
            UINT64 mw=((UINT64)diff*hz/elapsed*1000)>>shift;
            SAY("RAPL package ");DEC(mw);SAY(" mW over ");DEC(elapsed*1000/hz);SAY(" ms\r\n");
        }else SAY("RAPL sample unavailable\r\n");
    }
    Device *d=pci_class(0x118000);
    volatile UINT8 *p=mapped(d,0,12);
    SAY("PCH ");
    if(d&&(d->id==0xa2b18086||d->id==0xa1318086)&&p&&(p[8]&1)){
        unsigned raw=(*(volatile UINT16*)p)&0x1ff;
        if(raw>=100&&raw<=400){DEC((raw-100)/2);SAY(raw&1?".5 C":" C");}
        else SAY("invalid reading");
    }else SAY("unavailable");
    SAY(" | SMBIOS cooling devices ");DEC(cooling_count);SAY(" | temperature probes ");DEC(probe_count);
    if(fan_nominal){SAY(" | nominal fan RPM ");DEC(fan_nominal);}
    SAY("\r\nLive fan RPM unavailable\r\n");
}
static void watch_report(Report *r){
    SAY("ACPI WDAT ");SAY(has_wdat?"present":"absent");SAY(" | ");
    Device *d=pci_class(0x0c0500);
    if(d&&(d->id==0xa2a38086||d->id==0xa1238086)){
        UINT16 a=pci_read(d->key,0x50)&0xfffe;
        if((pci_read(d->key,0x54)&256)&&a>=0x100&&!(a&31)){
            UINT16 control=io16(a+8);
            if(control!=65535){
                SAY("Intel TCO ");SAY(control&0x800?"halted":"running");
                SAY(" | initial ticks ");DEC(io16(a+0x12)&1023);SAY(" | read only\r\n");return;
            }
        }
    }
    SAY("No supported watchdog resource enabled\r\n");
}
static void sata_report(Report *r){
    unsigned count=0;
    for(unsigned i=0;i<device_count;i++){
        Device *d=devices+i;
        if(d->class_rev>>8!=0x010601)continue;
        count++;bdf(r,d);SAY(" AHCI ");
        volatile UINT8 *p=mapped(d,5,0x100);
        if(!p||!(mm32(p,4)>>31)){SAY("inactive\r\n");continue;}
        UINT32 pi=mm32(p,12);
        SAY("ports ");HEX(pi,8);ENDL();
        for(unsigned j=0;j<32;j++)if((pi>>j)&1){
            unsigned off=0x100+j*128;
            if(off+0x2c>d->length[5])break;
            UINT32 status=mm32(p,off+0x28);
            SAY("  Port ");DEC(j);SAY(" ");
            if((status&15)==3){SAY("link Gen");DEC(status>>4&15);SAY(" signature ");HEX(mm32(p,off+0x24),8);}
            else SAY("no active link");
            ENDL();
        }
    }
    if(!count)SAY("No AHCI controller\r\n");
}
