#include <cstdio>
#include <cassert>
#include <pthread.h>
struct mach_timespec_t {unsigned sec; int tv_nsec;};
enum {KERN_SUCCESS=0,KERN_ABORTED=1,KERN_OPERATION_TIMED_OUT=2,INTFLAG_ETHER=4};
static unsigned ss_head=48,ss_tail,signals,calls;
static int int_ack, expected_ns, early_calls;
#define SS_LOAD(x) __atomic_load_n(&(x),__ATOMIC_ACQUIRE)
static void SetInterruptFlag(int f){assert(f==INTFLAG_ETHER);}
static void TriggerInterrupt(){++signals;}
static int semaphore_timedwait(int,mach_timespec_t);
#include "wake.inc"
static int semaphore_timedwait(int,mach_timespec_t t){
    if(t.tv_nsec!=100000000) {
        assert(t.tv_nsec==expected_ns && ++early_calls==1);
        assert(calls==0);
        return KERN_OPERATION_TIMED_OUT;
    }
    assert(t.tv_nsec==100000000);
    switch(++calls){
    case 1:return KERN_ABORTED;
    case 2:return KERN_OPERATION_TIMED_OUT;
    case 3:if(ss_pending==1) assert(ss_claim()); assert(!ss_claim());return KERN_OPERATION_TIMED_OUT;
    default:ss_pending=0;return KERN_SUCCESS;
    }
}
int main(){
    assert(!ss_claim()); ss_pending=1;
    assert(ss_wait_irq(false)==0 && signals==1 && calls==4 && !ss_claim());
    for(unsigned us=1000; us>=250; us/=2) {
    expected_ns=us*1000; early_calls=0; ss_retry_us=us; ss_early_count=0;
    calls=signals=0; ss_pending=1;
    // Early retry, then ordinary watchdog. Simulate completion after early retry.
    assert(ss_wait_irq(true)==0 && signals==2 && ss_early_count==1);
    assert(early_calls==1); early_calls=0; calls=signals=0; ss_pending=2;
    assert(ss_wait_irq(true)==0 && signals==0 && ss_early_count==1);
    assert(early_calls==1); printf("Verified %u us and 100 ms fallback\n",us);
    }
    puts("Simulated interrupt retry and duplicate guard OK");
}
