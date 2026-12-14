// Bounded HG stream-offset recovery state and function types.
#pragma once
#include <cstdint>

using UFRHGStreamOffsetSet = void(*)(uint32_t,int32_t);
using UFRHGStreamOffsetRead = bool(*)(const void*,uint32_t,int32_t*);
struct UFRHGStreamRecovery {
    const void* system=nullptr;
    uint32_t tag=0;
    int32_t saved=0;
    bool pending=false;
};
// The inspected streaming setter invalidates cached view positions only when
// its value changes. A paired real API call preserves the requested offset.
static bool ufr_hg_stream_refresh_pair(UFRHGStreamOffsetSet setter,uint32_t tag,int32_t saved)
{
    if(!setter || tag>=35) return false;
    // Use only the game's observed valid offsets 0/1 for the temporary
    // value, so even an unusual original cannot overflow in saved+1.
    const int32_t temporary=saved==0 ? 1 : 0;
    setter(tag,temporary);
    setter(tag,saved);
    return true;
}

// The caller serializes this state and validates the real system before use.
// A failed restore must retain its original target across subsequent ticks.
static bool ufr_hg_stream_refresh_recoverable(UFRHGStreamOffsetSet setter,
    UFRHGStreamOffsetRead read,const void* system,uint32_t tag,UFRHGStreamRecovery& recovery)
{
    if(!setter || !read || !system || tag>=35) return false;
    if(recovery.pending && recovery.system!=system) recovery={};
    int32_t actual;
    if(recovery.pending){
        setter(recovery.tag,recovery.saved);
        if(!read(system,recovery.tag,&actual) || actual!=recovery.saved) return false;
        recovery.pending=false;return true;
    }
    if(!read(system,tag,&actual)) return false;
    recovery={system,tag,actual,true};
    ufr_hg_stream_refresh_pair(setter,tag,recovery.saved);
    if(!read(system,tag,&actual) || actual!=recovery.saved) return false;
    recovery.pending=false;return true;
}
