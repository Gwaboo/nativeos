// QEMU Standard VGA. BAR0 is dedicated VRAM. BAR2 exposes the Bochs
// DISPI registers as 16-bit words. Keep the mode selected by firmware.
// https://www.qemu.org/docs/master/specs/standard-vga.html
enum {
    BGA_ID=0,BGA_WIDTH=1,BGA_HEIGHT=2,BGA_BPP=3,BGA_ENABLE=4,
    BGA_PITCH=6,BGA_ROWS=7,BGA_X=8,BGA_Y=9,BGA_MEMORY_64K=10
};
static volatile uint16_t *bochs_y;
static uint16_t bochs_rows;

static int bochs_start(Device *d,uint64_t *distance){
    bochs_y=NULL;
    if(!d||!distance||!d->assigned||d->id!=0x11111234||!policy.root||
       (d->class_rev>>8!=0x030000&&d->class_rev>>8!=0x038000)||
       (d->bar[0]&15)!=8||(d->bar[2]&15)||d->length[2]!=4096||
       !(pci_read(d->key,4)&2))return 0;
    uint64_t vram=pci_base(d,0),mmio=pci_base(d,2);
    if(vram<0x100000||vram!=(uintptr_t)screen.pixels||mmio<0x100000||
       ((mmio|vram)&4095)||!cache_mmio(mmio,4096)||
       (mmio>=vram&&mmio-vram<d->length[0]))return 0;
    if(!screen.width||!screen.height||screen.red_first||screen.pitch<screen.width||
       screen.pitch>16000||screen.height>12000)return 0;
    if((d->class_rev&255)>=2){
        volatile uint32_t *ext=(volatile uint32_t *)(uintptr_t)(mmio+0x600);
        if(ext[0]<8||ext[1]!=0x1e1e1e1e)return 0;
    }
    volatile uint16_t *regs=(volatile uint16_t *)(uintptr_t)(mmio+0x500);
    uint16_t id=regs[BGA_ID];
    // Check for a live linear framebuffer, with capability-query mode off.
    if(id<0xb0c0||id>0xb0c5||(regs[BGA_ENABLE]&0x43)!=0x41||
       regs[BGA_WIDTH]!=screen.width||regs[BGA_HEIGHT]!=screen.height||
       regs[BGA_PITCH]!=screen.pitch||regs[BGA_BPP]!=32||
       regs[BGA_X]||regs[BGA_Y])return 0;
    uint64_t bytes=(uint64_t)screen.pitch*screen.height*4;
    uint64_t capacity=(uint64_t)regs[BGA_MEMORY_64K]<<16;
    if(capacity>d->length[0]||bytes*2>capacity||regs[BGA_ROWS]<2*screen.height)return 0;
    *distance=bytes;
    bochs_rows=screen.height;
    bochs_y=regs+BGA_Y;
    return 1;
}

// The compositor has fenced its framebuffer stores. Panning changes
// scanout immediately in QEMU, without requiring a vblank interrupt.
static int bochs_present(unsigned page){
    if(!bochs_y||page>1)return 0;
    uint16_t offset=page?bochs_rows:0;
    *bochs_y=offset;
    return *bochs_y==offset;
}
