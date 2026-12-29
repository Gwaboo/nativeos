// Allocate only EFI loader code, before the final memory map is taken.
// This image inherits firmware mappings. Never make data pages executable,
// rewrite permissions or run an installed app through an NX mapping.
static uint8_t *elapsed_pages;
static unsigned elapsed_reserve(void){
    EFI_PHYSICAL_ADDRESS base=0;
    if(EFI_ERROR(BS->AllocatePages(AllocateAnyPages,EfiLoaderCode,ELAPSED_SLOTS,&base)))return 0;
    elapsed_pages=(uint8_t *)(uintptr_t)base;
    return ELAPSED_SLOTS;
}
static uint8_t *elapsed_page(unsigned slot){
    if(!elapsed_pages||slot>=ELAPSED_SLOTS)return NULL;
    uintptr_t addr=(uintptr_t)elapsed_pages+APP_PAGE*slot;
    uint64_t table,cr4,mask=UINT64_C(0x000ffffffffff000);
    __asm__ volatile("mov %%cr3,%0; mov %%cr4,%1":"=r"(table),"=r"(cr4));
    if((cr4&(1u<<12))||addr>>47)return NULL;
    for(unsigned shift=39;shift>=12;shift-=9){
        table&=mask;
        if(!table||table>>47)return NULL;
        uint64_t entry=((const uint64_t *)(uintptr_t)table)[(addr>>shift)&511];
        if((entry&3)!=3||entry>>63)return NULL;
        if(shift==12||(entry&128)){
            if(shift==39||(entry&mask)>>shift!=addr>>shift)return NULL;
            return (uint8_t *)addr;
        }
        table=entry;
    }
    return NULL;
}
