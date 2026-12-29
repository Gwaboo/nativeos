#ifndef NATIVE_UI_DISPLAYS_H
#define NATIVE_UI_DISPLAYS_H
// Snapshot of connected outputs. Coordinates are signed pixels relative
// to the primary. Connector IDs survive rescans and array reordering.
enum {DISPLAY_MAX=8};
typedef struct {
    unsigned id,width,height,hz;
    int x,y,primary,active,selectable,mirrored;
    char name[32];
} UiMonitor;
static unsigned ui_display_revision(void);
static unsigned ui_monitors(UiMonitor *out);
static int ui_arrange(const UiMonitor *out,unsigned count);
static void ui_detect(void);
// Unlike UiMonitor coordinates this rectangle is in framebuffer pixels.
static int ui_primary_rect(Damage *out);
#endif
