// Match the supported PCI function before touching device registers.
enum {RTL_ID=0x816810ec,RTL_REV=0x15,RTL_XID=0x541};
static inline int rtl_candidate(UINT32 id,UINT32 rev){
    return id==RTL_ID&&rev==(0x02000000u|RTL_REV);
}
