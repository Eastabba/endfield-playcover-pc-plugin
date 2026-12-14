#define UFR_TESTING 1
#include "../UnityFPSResolutionUnlocker.mm"

extern "C" void ufr_test_water_far(void*, unsigned*, unsigned*, unsigned*, unsigned*, uint32_t*, void*);
extern "C" char ufr_test_water_far_site, ufr_test_water_far_continue,
    ufr_test_water_far_initialize, ufr_test_water_far_throw, ufr_test_water_far_return, ufr_test_water_far_end;
__asm__(
    ".text\n.p2align 2\n_ufr_test_water_far:\n"
    "stp d11,d10,[sp,#-0x50]!\nstp d9,d8,[sp,#0x10]\n"
    "stp x22,x21,[sp,#0x20]\nstp x20,x19,[sp,#0x30]\nstp x29,x30,[sp,#0x40]\n"
    "add x29,sp,#0x40\nmov x20,x6\n"
    "ldr w8,[x1]\nadd w8,w8,#1\nstr w8,[x1]\ncmp x1,x1\n"
    ".globl _ufr_test_water_far_site\n_ufr_test_water_far_site:\n"
    "mov x21,x0\nldr x8,[x20,#0x40]\n"
    "cbz x8,Lwater_far_initialize\ncbz x21,Lwater_far_throw\n"
    ".globl _ufr_test_water_far_continue\n_ufr_test_water_far_continue:\n"
    "ldr w8,[x2]\nadd w8,w8,#1\nstr w8,[x2]\nb _ufr_test_water_far_return\n"
    ".globl _ufr_test_water_far_initialize\n_ufr_test_water_far_initialize:\nLwater_far_initialize:\n"
    "ldr w8,[x3]\nadd w8,w8,#1\nstr w8,[x3]\nb _ufr_test_water_far_return\n"
    ".globl _ufr_test_water_far_throw\n_ufr_test_water_far_throw:\nLwater_far_throw:\n"
    "ldr w8,[x4]\nadd w8,w8,#1\nstr w8,[x4]\n"
    ".globl _ufr_test_water_far_return\n_ufr_test_water_far_return:\n"
    "mrs x8,nzcv\nstr w8,[x5]\n"
    "ldp x29,x30,[sp,#0x40]\nldp x20,x19,[sp,#0x30]\nldp x22,x21,[sp,#0x20]\n"
    "ldp d9,d8,[sp,#0x10]\nldp d11,d10,[sp],#0x50\nret\n"
    ".globl _ufr_test_water_far_end\n_ufr_test_water_far_end:\n"
);
static void require(bool ok, const char* reason)
{
    if (!ok) { fprintf(stderr,"FAIL: %s\n",reason); exit(1); }
}
int main(void)
{
    @autoreleasepool {
        std::atomic<bool> stopping{false};
        struct WaterData { uint8_t prefix[0x40]; void* sectors; } data = {};
        unsigned before=0, normal=0, initialize=0, thrown=0; uint32_t flags=0;
        mach_vm_address_t page=0;
        require(mach_vm_allocate(mach_task_self(),&page,getpagesize(),VM_FLAGS_ANYWHERE)==KERN_SUCCESS,
                "anonymous far-branch fixture page");
        uintptr_t source=(uintptr_t)ufr_test_water_far;
        size_t bytes=(uintptr_t)&ufr_test_water_far_end-source;
        require(bytes<(size_t)getpagesize(),"bounded far fixture");
        memcpy((void*)page,(void*)source,bytes); sys_icache_invalidate((void*)page,bytes);
        require(mprotect((void*)page,getpagesize(),PROT_READ|PROT_EXEC)==0,"fixture is RX");
        auto run=(decltype(&ufr_test_water_far))page;
        uintptr_t site=page+(uintptr_t)&ufr_test_water_far_site-source;
        uintptr_t continuation=page+(uintptr_t)&ufr_test_water_far_continue-source;
        uintptr_t initTarget=page+(uintptr_t)&ufr_test_water_far_initialize-source;
        uintptr_t throwTarget=page+(uintptr_t)&ufr_test_water_far_throw-source;
        uintptr_t epilogue=page+(uintptr_t)&ufr_test_water_far_return-source;
        require((site & 7) == 4,"fixture matches the real site's 4-mod-8 literal alignment");
        require(site<continuation && continuation<initTarget && initTarget<throwTarget && throwTarget<epilogue,
                "fixture branch target order");
        run(nullptr,&before,&normal,&initialize,&thrown,&flags,&data);
        require(before==1 && initialize==1 && normal==0 && thrown==0,"original null with no sectors goes to initialize");
        uint32_t saved[4]; memcpy(saved,(void*)site,sizeof(saved));
#ifdef UFR_WATER_FAR_GUARD
        // Force an actual >128 MiB separation: this test cannot accidentally
        // pass by using a reachable B instead of the production absolute jump.
        void* island=ufr_allocate_within(site+(1ULL<<30),1ULL<<25);
        require(island!=nullptr,"far-only island allocation");
        uint32_t impossible=0;
        require(!ufr_arm64_branch(site,(uintptr_t)island,&impossible),"fixture island is beyond B range");
        uint32_t code[28]={},jump[4]={0x58000050u,0xd61f0200u,0,0};
        require(ufr_water_build_far_null_guard(continuation,initTarget,throwTarget,epilogue,&stopping,code),
                "production far builder");
        memcpy(island,code,sizeof(code)); sys_icache_invalidate(island,sizeof(code));
        require(mprotect(island,getpagesize(),PROT_READ|PROT_EXEC)==0,"far island is RX");
        uintptr_t destination=(uintptr_t)island; memcpy(jump+2,&destination,sizeof(destination));
        require(patch_code_bytes((void*)site,jump,4),"absolute four-instruction patch installed");
#endif
        run(nullptr,&before,&normal,&initialize,&thrown,&flags,&data);
        require(before==2 && initialize==1 && normal==0 && thrown==0,
                "far null guard preserves the prefix and returns before initialization");
        require(flags==0x60000000u,"far null branch preserves NZCV");
        run((void*)1,&before,&normal,&initialize,&thrown,&flags,&data);
        require(before==3 && initialize==2 && normal==0 && flags==0x60000000u,
                "non-null config without sectors replays original initialize branch");
        data.sectors=(void*)1;
        run((void*)1,&before,&normal,&initialize,&thrown,&flags,&data);
        require(before==4 && normal==1 && flags==0x60000000u,"non-null config with sectors continues original body");
        run(nullptr,&before,&normal,&initialize,&thrown,&flags,&data);
        require(before==5 && thrown==0 && normal==1 && flags==0x60000000u,"null with existing sectors also takes normal return");
        stopping.store(true,std::memory_order_release);
        run(nullptr,&before,&normal,&initialize,&thrown,&flags,&data);
        require(before==6 && thrown==1 && flags==0x60000000u,"termination replays original null-exception branch");
        data.sectors=nullptr;
        run(nullptr,&before,&normal,&initialize,&thrown,&flags,&data);
        require(before==7 && initialize==3 && flags==0x60000000u,"termination replays original no-sectors initialize branch");
        require(patch_code_bytes((void*)site,saved,4),"all four original instructions restored");
        run(nullptr,&before,&normal,&initialize,&thrown,&flags,&data);
        require(before==8 && initialize==4,"rollback restores original branch behavior");
#ifdef UFR_WATER_FAR_GUARD
        mach_vm_deallocate(mach_task_self(),(mach_vm_address_t)island,getpagesize());
#endif
        mach_vm_deallocate(mach_task_self(),page,getpagesize());
        puts("PASS: actual >128MiB absolute null/non-null/sector/termination branches, prefix, NZCV and four-instruction rollback");
    }
    return 0;
}
