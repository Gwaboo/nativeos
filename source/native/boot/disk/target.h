// Pre-handoff only. The formatter has no whole-disk handle or GPT write API.
typedef struct {
    void *ctx;
    int (*transfer)(void *,int,uint32_t,unsigned,uint8_t *);
    int (*sync)(void *);
    uint32_t sectors,hidden,serial,bytes;
} InstallSink;
typedef struct {
    const char *path;
    const void *data;
    unsigned bytes;
} InstallFile;
const char *install_fat(InstallSink *,const InstallFile *,uint8_t *scratch);
