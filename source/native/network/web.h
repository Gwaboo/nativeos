// The network executor owns the transfer, the desktop owns disk changes.
// The command accepts only a user-initiated request for our fixed catalogue.
#include "https/client.h"
static UINT8 web_body[STORE_LIMIT];
static unsigned web_length;
static void web_info(const char *s){
    store_status=s;
    refresh_status=1;
}
static void web_request(void){
    if(!web_online||!web_network()){web_info("Download needs Ethernet, DHCP with DNS and CPU entropy.");return;}
    if(web_pending||web_active||web_length||store_busy){web_info("An update is already in progress.");return;}
    web_pending=1;
    web_info("Checking GitHub Pages over HTTPS...");
}
unsigned lab_web_start(void){
    if(!web_pending)return 0;
    web_pending=0;
    web_active=1;
    return wired_route.dns;
}
void lab_web_finish(unsigned failure){
    outbound=(WebRoute){0};
    web_active=web_pending=0;
    if(!failure){
        unsigned size=0;
        const UINT8 *data=native_tls_result(&size);
        if(!size||size>sizeof web_body)failure=4;
        else{
            cp(web_body,data,size);
            web_length=size;
            web_info("Download complete. Checking signature...");
        }
    }
    native_tls_clear();
    if(failure)web_info(failure==1?"No route to the server. Check DHCP and the gateway.":
        failure==2?"Could not resolve GitHub Pages. Check DNS.":
        failure==3?"Connection interrupted. Offline catalogue retained.":
        failure==5?"Download timed out. Offline catalogue retained.":
        "HTTPS check failed. Check the clock and network.");
}
static void web_commit(void){
    store_download(web_body,web_length);
    web_length=0;
    refresh_status=1;
}
