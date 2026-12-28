// Walk firmware PCI handles before Native takes ownership.
typedef int (*PciVisitor)(EFI_PCI_IO_PROTOCOL*,UINTN,UINTN,UINTN,UINTN,UINT32*);
static inline int rtl_candidate(UINT32 id,UINT32 rev){
    return id==0x816810ec&&rev==0x02000015;
}
static EFI_STATUS visit_pci(PciVisitor visit){
    EFI_HANDLE *all=NULL;UINTN n=0;
    EFI_STATUS s=BS->LocateHandleBuffer(ByProtocol,&PciIoProtocol,NULL,&n,&all);
    if(EFI_ERROR(s))return s;
    for(UINTN i=0;i<n;i++){
        EFI_PCI_IO_PROTOCOL *p;
        UINTN seg,b,d,f; UINT32 cfg[12];
        if(EFI_ERROR(BS->HandleProtocol(all[i],&PciIoProtocol,(VOID**)&p))||
           EFI_ERROR(p->GetLocation(p,&seg,&b,&d,&f))||
           EFI_ERROR(p->Pci.Read(p,EfiPciIoWidthUint32,0,12,cfg)))continue;
        if(!visit(p,seg,b,d,f,cfg)){s=EFI_ABORTED;break;}
    }
    FreePool(all);return s;
}
