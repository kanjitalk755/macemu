#include <slirp.h>
#include <assert.h>
extern unsigned ss_gate,ss_flight,ss_high,ss_tcp_track;
void check_gate(unsigned cap, unsigned high) {
    struct socket s={0};
    struct tcpcb tp={0};
    unsigned stop=high?cap*7/8:cap/2;
    int old=link_up;
    link_up=1;
    ss_high=high;
    ss_tcp_track=1;
    s.so_tcpcb=&tp;
    s.so_state=SS_ISFCONNECTED;
    s.s=5;
    s.so_snd.sb_datalen=cap;
    s.so_next=tcb.so_next;
    tcb.so_next=&s;
    for(int i=-1;i<=1;i++){
        fd_set r,w,x;
        FD_ZERO(&r); FD_ZERO(&w); FD_ZERO(&x);
        int top=-1;
        s.so_snd.sb_cc=stop+i;
        tp.snd_max=i+1;
        slirp_select_fill(&top,&r,&w,&x);
        assert(!!FD_ISSET(s.s,&r)==(i<0));
        assert(ss_gate==(i>=0) && ss_flight==(i>=0));
    }
    tcb.so_next=s.so_next;
    link_up=old;
    ss_tcp_track=0;
}
