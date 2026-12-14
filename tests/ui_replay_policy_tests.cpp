#include "../tools/UFRUIReplayPolicy.hpp"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cmath>

int main() {
    using namespace UFRUIReplayPolicy;
    assert(bindingRange(0, 31, 31));
    assert(bindingRange(31, 0, 31));
    assert(!bindingRange(31, 1, 31));
    assert(!bindingRange(UINT64_MAX, 2, 31));
    assert(!bindingRange(1, UINT64_MAX, 31));
    assert(bufferRange(1024, 1020, 4));
    assert(!bufferRange(1024, 1021, 4));
    assert(!bufferRange(1024, UINT64_MAX, 1));
    assert(!bufferRange(1024, 1, UINT64_MAX));
    assert(indexRange(1024, 1000, 12, 0)); // 12 uint16 indices
    assert(indexRange(1024, 1000, 6, 1)); // 6 uint32 indices
    assert(!indexRange(1024, 1000, 7, 1));
    assert(!indexRange(1024, 1000, UINT64_MAX, 1));
    assert(!indexRange(1024, 1000, 6, 2));
    Pass p{3024,1890,80,1,1,2,false,false,false,false,false};
    assert(mirrorPass(p));
    auto bad=p; bad.load=1; assert(!mirrorPass(bad)); // Load needs PRE-pass state.
    bad=p; bad.store=0; assert(!mirrorPass(bad));
    bad=p; bad.depth=true; assert(!mirrorPass(bad));
    bad=p; bad.stencil=true; assert(!mirrorPass(bad));
    bad=p; bad.visibility=true; assert(!mirrorPass(bad));
    bad=p; bad.counters=true; assert(!mirrorPass(bad));
    bad=p; bad.resolve=true; assert(!mirrorPass(bad));
    bad=p; bad.samples=4; assert(!mirrorPass(bad));
    assert(resourceSnapshotBytes(1024, 0));
    assert(!resourceSnapshotBytes(UINT64_MAX, 0));
    assert(!resourceSnapshotBytes(1024, SnapshotBudget));
    assert(!resourceSnapshotBytes(0, 0));
    assert(requestIdentity(1234,1234,0));
    assert(requestIdentity(1234,1234,8));
    assert(!requestIdentity(1234.5,1234,1));
    assert(!requestIdentity(1235,1234,1));
    assert(!requestIdentity(0,0,1));
    assert(!requestIdentity(NAN,1234,1));
    assert(!requestIdentity(1234,1234,NAN));
    assert(!requestIdentity(1234,1234,INFINITY));
    assert(!requestIdentity(1234,1234,-.001));
    assert(!requestIdentity(1234,1234,8.001));
    puts("PASS: UI replay overflow, index extent, attachment pre-state and resource budget guards");
}
