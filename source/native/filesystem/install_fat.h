// All I/O here precedes ExitBootServices. Unmount and clear the temporary
// volume even on errors, before the normal desktop can open drive 0.
static int install_file(const InstallFile *v,int verify,BYTE *scratch){
    FIL f;
    if(f_open(&f,v->path,verify?FA_READ:FA_CREATE_NEW|FA_WRITE)!=FR_OK)return 0;
    int ok=1;
    if(!verify){
        UINT done=0;
        ok=f_write(&f,v->data,v->bytes,&done)==FR_OK&&done==v->bytes&&f_sync(&f)==FR_OK;
    }else{
        ok=f_size(&f)==v->bytes;
        for(unsigned off=0;ok&&off<v->bytes;){
            UINT n=v->bytes-off,done=0;
            if(n>65536)n=65536;
            ok=f_read(&f,scratch,n,&done)==FR_OK&&done==n&&!memcmp(scratch,(const BYTE*)v->data+off,n);
            off+=n;
        }
    }
    return f_close(&f)==FR_OK&&ok;
}
const char *install_fat(InstallSink *t,const InstallFile *files,BYTE *buf){
    if(ready||format_target||t->sectors<131072)return "Invalid installation volume";
    format_target=t;
    unsigned spc=1;
    while(spc<64&&t->sectors/spc>=196608)spc*=2;
    MKFS_PARM opt={.fmt=FM_FAT32|FM_SFD,.n_fat=2,.au_size=spc*512};
    const char *err="FAT32 format failed";
    if(f_mkfs("0:",&opt,buf,65536)!=FR_OK)goto done;
    // The superfloppy option prevents FatFs from creating a second MBR.
    // Fill the actual partition offset and the label in both boot records.
    if(disk_read(0,buf,0,1)!=RES_OK||buf[50]!=6||buf[51]||buf[16]!=2)goto done;
    for(unsigned i=0;i<4;i++){
        buf[28+i]=(BYTE)(t->hidden>>(8*i));
        buf[67+i]=(BYTE)(t->serial>>(8*i));
    }
    memcpy(buf+71,"NATIVEOS   ",11);
    if(disk_write(0,buf,6,1)!=RES_OK||disk_write(0,buf,0,1)!=RES_OK||
       disk_ioctl(0,CTRL_SYNC,NULL)!=RES_OK||f_mount(&fs,"0:",1)!=FR_OK||
       fs.volbase||fs.fs_type!=FS_FAT32||f_setlabel("0:NATIVEOS")!=FR_OK)goto done;
    err="Creating installation directories failed";
    if(f_mkdir("0:/workspace")||f_mkdir("0:/EFI")||
       f_mkdir("0:/EFI/NativeOS")||f_mkdir("0:/EFI/BOOT"))goto done;
    err="Copy or flush failed";
    for(const InstallFile *v=files;v->path;v++)
        if(v->bytes&&!install_file(v,0,buf))goto done;
    err="Installation readback failed";
    if(disk_ioctl(0,CTRL_SYNC,NULL)!=RES_OK||f_mount(NULL,"0:",0)!=FR_OK||
       f_mount(&fs,"0:",1)!=FR_OK||fs.volbase||fs.fs_type!=FS_FAT32)goto done;
    char label[16]={0};DWORD id;
    if(f_getlabel("0:",label,&id)!=FR_OK||memcmp(label,"NATIVEOS",9)||id!=t->serial)goto done;
    for(const InstallFile *v=files;v->path;v++)
        if(v->bytes&&!install_file(v,1,buf))goto done;
    err=NULL;
done:
    f_mount(NULL,"0:",0);
    format_target=NULL;
    return err;
}
