// Segment 0 configuration access. The key already selects bus, device and function.
#ifndef NATIVE_PCI_CONFIG_H
#define NATIVE_PCI_CONFIG_H
static UINT32 pci_read(UINT32 key,unsigned off){
    UINT32 data=key|(off&252);
    __asm__ volatile("outl %0,%w1"::"a"(data),"d"(0xcf8):"memory");
    __asm__ volatile("inl %w1,%0":"=a"(data):"d"(0xcfc):"memory");
    return data;
}
static void pci_write16(UINT32 key,unsigned off,UINT16 val){
    pci_read(key,off);
    __asm__ volatile("outw %w0,%w1"::"a"(val),"d"(0xcfc+(off&2)):"memory");
}
static inline void pci_write32(UINT32 key,unsigned off,UINT32 val){
    pci_read(key,off);
    __asm__ volatile("outl %0,%w1"::"a"(val),"d"(0xcfc):"memory");
}
#endif
