#include <cassert>
#include <cstdio>
#include <thread>
#include <cstdint>
using uint32=uint32_t;
#include "../../SheepShaver/src/kpx_cpu/src/cpu/spcflags.hpp"
int main(){
    constexpr auto ret=SPCFLAG_CPU_EXEC_RETURN, irq=SPCFLAG_CPU_TRIGGER_INTERRUPT;
    unsigned old=ret, stale=old;
    old &= ~ret;
    old = stale | irq;
    assert(old & ret);
    puts("Model: delayed interrupt store restores cleared return bit");
    basic_spcflags flags;
    assert(flags.empty());
    for(int i=0;i<10000;i++){
        flags.init(ret);
        std::thread t([&]{flags.set(irq);});
        flags.clear(ret);
        t.join();
        assert(flags.get()==irq);
    }
    puts("Patched header: 10000 concurrent flag tests passed");
}
