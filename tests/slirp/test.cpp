#include <unistd.h>
#include <sys/time.h>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <cassert>
#include <cerrno>
#include <thread>
#include <vector>
typedef unsigned char uint8;
#include <fcntl.h>
static int slirp_output_fd;
#include "rx.inc"
static void check_rx(){
    int f[2]; assert(pipe(f)==0); slirp_output_fd=f[1];
    assert(fcntl(f[0],F_SETFL,O_NONBLOCK)==0);
    uint8 p[1514]={},q[1514];
    for(int i=0;i<257;i++) ss_push(p,42);
    assert(ss_drops==1 && ss_peak==256);
    for(int i=0;i<256;i++) assert(ss_pop(f[0],q)==42);
    assert(ss_pop(f[0],q)==-1);
    std::thread consumer([&](){
        for(int i=0;i<50000;i++){
            int n;
            while((n=ss_pop(f[0],q))<0) std::this_thread::yield();
            assert(n==14+i%1501);
            int seq; memcpy(&seq,q,4); assert(seq==i && q[n-1]==uint8(i));
        }
    });
    for(int i=0;i<50000;i++){
        while(SS_LOAD(ss_head)-SS_LOAD(ss_tail)>=256) std::this_thread::yield();
        int n=14+i%1501; memcpy(p,&i,4); p[n-1]=i; ss_push(p,n);
    }
    consumer.join(); assert(ss_drops==1);
    close(f[0]); close(f[1]); puts("RX ring OK");
}
#include "libslirp.h"
extern "C" const char *PrefsFindStringC(const char *, int) { return NULL; }
extern "C" int tcp_sndspace,tcp_rcvspace;
static int replies;
int slirp_can_output() { return 1; }
void slirp_output(const uint8 *pkt,int n) {
    assert(n==42 && pkt[21]==2);
    assert(pkt[5]==(replies&255));
    ++replies;
}
#include "worker.inc"
extern "C" void check_gate(unsigned, unsigned);
extern "C" int ss_tick_due(unsigned,int);
int main() {
    alarm(8);
    check_rx();
    ss_drops=ss_peak=0;
    assert(slirp_init()==0);
    ss_tick_due(0,0); unsigned ticks=0;
    for(unsigned ms=5;ms<=10000;ms+=5) ticks+=ss_tick_due(ms,1);
    assert(ticks==(getenv("SS_SLIRP_TIMER")?20:2000));
    if(getenv("SS_SLIRP_TIMER")) { ss_tick_due(~0u-200,0); assert(!ss_tick_due(298,1) && ss_tick_due(299,1)); }
    printf("Synthetic 10 seconds: %u TCP ticks\n",ticks);
    int want=getenv("SS_SLIRP_BIG")?65536:8192;
    unsigned capacity=getenv("SS_SLIRP_DEEP")?262144:want;
    assert(tcp_sndspace==capacity && tcp_rcvspace==want);
    unsigned high=getenv("SS_SLIRP_HIGH")!=NULL;
    check_gate(capacity,high);
    ss_high=0;
    ss_occupancy=0;
    int f[2]; assert(pipe(f)==0);
    std::thread t(ss_batch_loop,f[0]);
    std::vector<uint8> all;
    for(int i=0;i<8192;++i){
        int n=42+i%1475;
        size_t at=all.size();
        all.resize(at+sizeof n+n);
        memcpy(&all[at],&n,sizeof n);
        uint8 *p=&all[at+sizeof n];
        p[6]=2; p[11]=i; p[12]=8; p[13]=6; p[21]=1;
        p[38]=10; p[40]=2; p[41]=2;
    }
    size_t pos=0;
    while(pos<all.size()) {
        size_t n=pos<100?1:7919;
        if(n>all.size()-pos) n=all.size()-pos;
        ssize_t k=write(f[1],&all[pos],n); assert(k>0);
        pos+=k;
        if(pos<8) usleep(500);
    }
    if(getenv("SS_SLIRP_STATS")) { usleep(1100000); }
    close(f[1]); t.join(); close(f[0]); assert(replies==8192);
    assert(ss_high==high);
    printf("%d ordered replies, host buffer=%u guest buffer=%d threshold=%u bytes\n",replies,capacity,want,ss_limit(capacity));
}
