// Bounds and identity rules shared by the UI replay probe and its fixtures.
#pragma once
#include <cstdint>
#include <cmath>

namespace UFRUIReplayPolicy {
constexpr uint64_t SnapshotBudget = 96ull*1024*1024;
constexpr uint64_t SingleResourceLimit = 32ull*1024*1024;
constexpr unsigned CommandLimit = 512;
inline bool bindingRange(uint64_t start, uint64_t count, uint64_t limit) {
    return start <= limit && count <= limit-start;
}
inline bool bufferRange(uint64_t size, uint64_t offset, uint64_t length) {
    return offset <= size && length <= size-offset;
}
inline bool indexRange(uint64_t size, uint64_t offset, uint64_t count, unsigned type) {
    if (type > 1) return false;
    const uint64_t stride=type?4:2;
    return count <= UINT64_MAX/stride && bufferRange(size,offset,count*stride);
}
struct Pass {
    uint64_t width,height,format,samples,store,load;
    bool depth,stencil,visibility,counters,resolve;
};
// Accept only the render-pass shape captured from the real replay boundary.
inline bool mirrorPass(const Pass& p) {
    return p.width==3024 && p.height==1890 && p.format==80 && p.samples==1 &&
           p.store==1 && p.load==2 && !p.depth && !p.stencil && !p.visibility &&
           !p.counters && !p.resolve;
}
inline bool resourceSnapshotBytes(uint64_t bytes, uint64_t used) {
    return bytes && bytes<=SingleResourceLimit && used<=SnapshotBudget && bytes<=SnapshotBudget-used;
}
inline bool requestIdentity(double requestedPID,uint32_t currentPID,double age) {
    return currentPID && std::isfinite(requestedPID) && requestedPID==double(currentPID) &&
           std::isfinite(age) && age>=0 && age<=8;
}
}
