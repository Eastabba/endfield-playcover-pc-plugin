#import <Foundation/Foundation.h>
#include <sys/mman.h>
#include <libkern/OSCacheControl.h>
#include <dlfcn.h>
#include <unistd.h>
#include <cstring>
#include <cassert>
#include <cstdio>
#define ULog(...) std::fprintf(stderr,__VA_ARGS__)
#include "../UFRNativeTrace.hpp"
using Tail=void(*)(uintptr_t,uintptr_t,uintptr_t,uintptr_t,uintptr_t,uintptr_t);
static void* original=nullptr;
static unsigned intercepted=0,received=0;
static uintptr_t seen[6]{};
static void Receive(uintptr_t a,uintptr_t b,uintptr_t c,uintptr_t d,uintptr_t e,uintptr_t f) {
    const uintptr_t args[]={a,b,c,d,e,f};memcpy(seen,args,sizeof(args));++received;
}
static void Replacement(uintptr_t a,uintptr_t b,uintptr_t c,uintptr_t d,uintptr_t e,uintptr_t f) {
    ++intercepted;((Tail)original)(a,b,c,d,e,f);
}
int main() {@autoreleasepool {
    constexpr uint32_t code[]={0xf9400806u,0xf9400000u,0xd61f00c0u,0xd65f03c0u};
    mach_vm_address_t allocation=0;assert(mach_vm_allocate(mach_task_self(),&allocation,getpagesize(),VM_FLAGS_ANYWHERE)==KERN_SUCCESS);
    memcpy((void*)allocation,code,sizeof(code));sys_icache_invalidate((void*)allocation,sizeof(code));
    assert(!mprotect((void*)allocation,getpagesize(),PROT_READ|PROT_EXEC));
    uintptr_t payload=0x7777;uintptr_t handle[]={(uintptr_t)&payload,0,(uintptr_t)Receive};
    auto tail=(Tail)allocation;tail((uintptr_t)handle,1,2,3,4,5);
    assert(received==1&&intercepted==0&&seen[0]==(uintptr_t)&payload&&seen[5]==5);
    assert(!ufr_trace_exact_render_tail12((void*)(allocation+4),(void*)Replacement,&original));assert(original==nullptr);
    assert(ufr_trace_exact_render_tail12((void*)allocation,(void*)Replacement,&original));
    assert(*(const uint32_t*)(allocation+12)==code[3]);
    for(unsigned i=0;i<1000;i++) {
        tail((uintptr_t)handle,i+1,i+2,i+3,i+4,i+5);
        assert(seen[0]==(uintptr_t)&payload);
        for(unsigned j=1;j<6;j++)assert(seen[j]==i+j);
    }
    assert(received==1001&&intercepted==1000);
    assert(ufr_trace_exact_render_tail12((void*)allocation,(void*)Replacement,&original));
    std::puts("PASS exact HG tail12: six argument forwarding, original indirect dispatch, next function unchanged, bad entry refused, idempotence; no GPU");
}}
