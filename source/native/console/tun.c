// Isolated Linux test harness for the exact freestanding SSH/TCP library.
#include <unistd.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <fcntl.h>
#include <linux/if_tun.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <sys/random.h>
#include <poll.h>
#include <assert.h>
static int fd;
extern void console_run(uint32_t ip, const unsigned char *keys,const unsigned char *seed);
uint64_t lab_time(void){struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts);return ts.tv_sec*1000ULL+ts.tv_nsec/1000000;}
int lab_read(unsigned char *buf){
 struct pollfd p={.fd=fd,.events=POLLIN}; if(poll(&p,1,1)<=0)return 0;
 int n=read(fd,buf,1500);return n>=40 && buf[9]==6?n:0;
}
void lab_send(const unsigned char *pkt,size_t len){assert(write(fd,pkt,len)==(ssize_t)len);}
void lab_stats(uint32_t *s){s[0]=0xc0000202;s[2]=1920;s[3]=1080;s[4]=1000;}
void lab_display(uint32_t id){if(id>=2)fprintf(stderr,"display %u\n",id);}
void lab_fault(void){abort();}
int main(void){
 unsigned char keys[64],seed[32];
 assert(read(0,keys,64)==64 && getrandom(seed,32,0)==32);
 fd=open("/dev/net/tun",O_RDWR);
 struct ifreq ifr={.ifr_name="labtun",.ifr_flags=IFF_TUN|IFF_NO_PI};
 assert(fd>=0 && ioctl(fd,TUNSETIFF,&ifr)==0);
 console_run(0xc0000202,keys,seed);
 return 1;
}
