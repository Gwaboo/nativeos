#ifndef NATIVE_WLAN_NETWORKS
#define NATIVE_WLAN_NETWORKS
// Only printable names reach the desktop. Never emit beacon data on SSH.
enum { WLAN_LIMIT=32 };
typedef struct {char name[33];unsigned channel,privacy;} WlanEntry;
static struct {WlanEntry list[WLAN_LIMIT];unsigned count,selected;int top;} wlan;
static void wifi_load(int);
#endif
