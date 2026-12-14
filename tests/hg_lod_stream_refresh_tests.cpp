#include "../UFRHGLODStreamingRefresh.hpp"
#include <cstdio>
#include <cstdlib>
#include <climits>

static int32_t offset;
static unsigned calls,invalidations;
static uint32_t receivedTag;
static unsigned rejectedRestores;
static int32_t recoveryTarget;
static void setter(uint32_t tag,int32_t value)
{
    receivedTag=tag;++calls;
    if(rejectedRestores && value==recoveryTarget){--rejectedRestores;return;}
    if(value!=offset){offset=value;++invalidations;}
}
static bool read_offset(const void*,uint32_t tag,int32_t* value)
{
    if(tag>=35 || !value) return false;
    *value=offset;return true;
}
static void require(bool ok,const char* text)
{
    if(!ok){std::fprintf(stderr,"FAIL: %s\n",text);std::exit(1);}
}
int main()
{
    offset=0;setter(6,0);
    require(invalidations==0,"same-value original setter does not refresh streaming");
    require(ufr_hg_stream_refresh_pair(setter,6,offset),"changed/restored original API pair executes");
    require(offset==0 && receivedTag==6 && calls==3 && invalidations==2,
        "zero offset restored exactly and both calls force the original invalidation path");
    const int32_t originals[]={-3,2,INT_MIN,INT_MAX};
    for(int32_t original:originals){
        offset=original;unsigned previous=calls,dirty=invalidations;
        require(ufr_hg_stream_refresh_pair(setter,6,original),"nonzero offset refresh executes");
        require(offset==original && calls==previous+2 && invalidations==dirty+2,
            "nonzero and boundary offsets restore without arithmetic overflow");
    }
    unsigned previous=calls;
    require(!ufr_hg_stream_refresh_pair(nullptr,6,0),"missing original API is refused");
    require(!ufr_hg_stream_refresh_pair(setter,35,0),"unidentified art tag is refused");
    require(calls==previous,"refused refresh never calls the original");
    UFRHGStreamRecovery recovery;
    const void* systemA=&recoveryTarget;
    offset=0;recoveryTarget=0;rejectedRestores=2;
    require(!ufr_hg_stream_refresh_recoverable(setter,read_offset,systemA,6,recovery),
        "a failed original-offset write cannot claim success");
    require(recovery.pending && recovery.saved==0 && offset==1,
        "failed restoration retains original offset and system identity");
    previous=calls;
    require(!ufr_hg_stream_refresh_recoverable(setter,read_offset,systemA,6,recovery),
        "another failed restoration remains pending");
    require(calls==previous+1 && recovery.saved==0 && offset==1,
        "retry only restores the original target without adopting the temporary offset");
    previous=calls;
    require(ufr_hg_stream_refresh_recoverable(setter,read_offset,systemA,6,recovery),
        "the same system eventually restores the original target");
    require(offset==0 && !recovery.pending && calls==previous+1,
        "recovery completes with one restore call and no unnecessary new pair");
    offset=0;rejectedRestores=1;
    require(!ufr_hg_stream_refresh_recoverable(setter,read_offset,systemA,6,recovery),
        "second interrupted pair retains recovery");
    const void* systemB=&receivedTag;offset=2;previous=calls;
    require(ufr_hg_stream_refresh_recoverable(setter,read_offset,systemB,6,recovery),
        "replacement system starts from its own actual offset");
    require(offset==2 && calls==previous+2 && !recovery.pending,
        "old system restoration is discarded rather than written into its replacement");
    previous=calls;
    require(!ufr_hg_stream_refresh_recoverable(setter,read_offset,nullptr,6,recovery),
        "unidentified system is refused");
    require(calls==previous,"unidentified system makes no native writes");
    std::puts("PASS: same-value short circuit, paired native refresh, exact offsets and bounds");
}
