// Visible state. The desktop never touches MMIO or DMA memory.
#ifndef NATIVE_SOUND_CONTROL_H
#define NATIVE_SOUND_CONTROL_H
enum { SOUND_OUTPUT, SOUND_INPUT, SOUND_PORTS=6 };
typedef struct {
    const char *label[SOUND_PORTS];
    unsigned count,selected,level,muted;
} SoundChannel;
typedef struct {
    SoundChannel channels[2];
    const char *status;
    unsigned peak,playing,listening;
} SoundControl;
static SoundControl sound={.channels={{.level=30},{.level=50,.muted=1}},.status="No HD Audio controller"};
enum { SOUND_OPEN,SOUND_PREVIEW,SOUND_VOLUME,SOUND_MUTE,SOUND_SELECT,SOUND_CLOSE };
static void sound_action(unsigned action,unsigned input,unsigned value);
#endif
