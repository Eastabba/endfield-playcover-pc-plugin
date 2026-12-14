#include "../UFRWwisePCMedia.hpp"
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <future>
#include <iostream>
#include <thread>

// Fault injection belongs to this independent executable, not the registry.
static thread_local size_t allocationFailureIndex = SIZE_MAX;
static thread_local size_t allocationAttempt = 0;
void* operator new(std::size_t bytes) {
    if (allocationFailureIndex != SIZE_MAX && allocationAttempt++ == allocationFailureIndex) throw std::bad_alloc();
    if (void* memory = std::malloc(bytes ? bytes : 1)) return memory;
    throw std::bad_alloc();
}
void operator delete(void* memory) noexcept { std::free(memory); }
void* operator new[](std::size_t bytes) { return ::operator new(bytes); }
void operator delete[](void* memory) noexcept { std::free(memory); }
struct AllocationFailure {
    explicit AllocationFailure(size_t index) { allocationAttempt = 0; allocationFailureIndex = index; }
    ~AllocationFailure() { allocationFailureIndex = SIZE_MAX; }
};

static void check(bool ok, const char* reason) {
    if (!ok) { std::cerr << "FAIL: " << reason << '\n'; std::exit(1); }
}

static constexpr uint8_t iosA[] = {0x52, 0x49, 0x46, 0x46, 1, 2, 3, 4};
static constexpr uint8_t iosB[] = {0x52, 0x49, 0x46, 0x46, 5, 6, 7, 8};
static constexpr uint8_t pcA[] = {0x52, 0x49, 0x46, 0x46, 9, 10};
static constexpr uint8_t pcB[] = {0x52, 0x49, 0x46, 0x46, 11, 12, 13};

struct MatchContext {
    ufrpcmedia::Registry* registry = nullptr;
    unsigned calls = 0;
    bool allowAnyID = false;
    bool enabled = true;
    uint32_t claimedSize = 0;
    const void* overridePC = nullptr;
};
static ufrpcmedia::Replacement match(uint32_t id, const void* bytes, uint32_t size, void* rawContext) {
    auto& context = *static_cast<MatchContext*>(rawContext);
    ++context.calls;
    if (context.registry) (void)context.registry->stats(); // Provider executes outside registry's operation lock.
    if (!context.enabled) return {};
    if (size == sizeof(iosA) && (id == 101 || context.allowAnyID) && !std::memcmp(bytes, iosA, size))
        return {context.overridePC ? context.overridePC : pcA, context.claimedSize ? context.claimedSize : uint32_t(sizeof(pcA))};
    if (id == 202 && size == sizeof(iosB) && !std::memcmp(bytes, iosB, size)) return {pcB, sizeof(pcB)};
    return {};
}

struct Call {
    const ufrpcmedia::SourceSettings* array;
    uint32_t count;
    std::vector<ufrpcmedia::SourceSettings> values;
};
struct Node {
    uint32_t id;
    const void* bytes;
    uint32_t size;
    bool busy = false;
};
struct FakeNative {
    std::vector<Call> sets, unsets;
    std::vector<Node> nodes;
    int nextSet = 1;
    bool rollbackExistingOnSetFailure = false;
    int nextUnset = 0;
    bool twoPassUnset = false;
    bool makeIdleOnRetry = false;
    ufrpcmedia::Remaining* observations = nullptr;
    uint32_t observationSequence = 0;
    uint32_t inexactIndex = UINT32_MAX;
    bool snapshotExact = true;
    bool inexactAfterNative = false;
    uint32_t snapshotUnknownID = 0;
    const void* snapshotUnknownBytes = nullptr;
    unsigned snapshotCalls = 0;
    bool blockSet = false;
    bool enteredSet = false, releaseSet = false;
    std::mutex blockMutex;
    std::condition_variable blockCondition;
    std::atomic<unsigned> nativeUnsets{0};

    static Call capture(const ufrpcmedia::SourceSettings* settings, uint32_t count) {
        Call call{settings, count, {}};
        if (settings && count) {
            call.values.resize(count);
            std::memcpy(call.values.data(), settings, size_t(count) * sizeof(*settings));
        }
        return call;
    }
    int set(const ufrpcmedia::SourceSettings* settings, uint32_t count) {
        sets.push_back(capture(settings, count));
        if (blockSet) {
            std::unique_lock<std::mutex> lock(blockMutex);
            enteredSet = true;
            blockCondition.notify_all();
            blockCondition.wait(lock, [&] { return releaseSet; });
        }
        if (!settings) return 31;
        if (!count) return 1;
        if (nextSet != 1) {
            const int result = nextSet; nextSet = 1;
            if (rollbackExistingOnSetFailure) {
                for (uint32_t i = 0; i < count; ++i) {
                    auto found = std::find_if(nodes.rbegin(), nodes.rend(), [&](const Node& node) {
                        return node.id == settings[i].sourceID && node.bytes == settings[i].pMediaMemory;
                    });
                    if (found != nodes.rend() && !found->busy) nodes.erase(std::next(found).base());
                    if (observations) {
                        const auto remaining = std::count_if(nodes.begin(), nodes.end(), [&](const Node& node) {
                            return node.id == settings[i].sourceID && node.bytes == settings[i].pMediaMemory;
                        });
                        observations[i] = {uint32_t(remaining), ++observationSequence, true};
                    }
                }
            }
            return result;
        }
        for (uint32_t i = 0; i < count; ++i)
            if (!settings[i].pMediaMemory || !settings[i].uMediaSize) return 31;
        for (uint32_t i = 0; i < count; ++i)
            nodes.push_back({settings[i].sourceID, settings[i].pMediaMemory, settings[i].uMediaSize, false});
        if (inexactAfterNative) snapshotExact = false;
        return 1;
    }
    int unset(const ufrpcmedia::SourceSettings* settings, uint32_t count) {
        ++nativeUnsets;
        unsets.push_back(capture(settings, count));
        if (!settings) return 31;
        if (nextUnset) { const int result = nextUnset; nextUnset = 0; return result; }
        auto pass = [&] {
            bool busy = false;
            for (uint32_t i = 0; i < count; ++i) {
                const bool idExists = std::any_of(nodes.begin(), nodes.end(), [&](const Node& node) {
                    return node.id == settings[i].sourceID;
                });
                // Native prepends each Set node, then matches the first pointer.
                auto found = std::find_if(nodes.rbegin(), nodes.rend(), [&](const Node& node) {
                    return node.id == settings[i].sourceID && node.bytes == settings[i].pMediaMemory;
                });
                if (found != nodes.rend()) {
                    if (found->busy) busy = true;
                    else nodes.erase(std::next(found).base());
                }
                if (observations && idExists) {
                    const auto remaining = std::count_if(nodes.begin(), nodes.end(), [&](const Node& node) {
                        return node.id == settings[i].sourceID && node.bytes == settings[i].pMediaMemory;
                    });
                    observations[i] = {uint32_t(remaining), ++observationSequence, i != inexactIndex};
                }
            }
            return busy;
        };
        const bool firstBusy = pass();
        if (!twoPassUnset || !firstBusy) return firstBusy ? 99 : 1;
        if (makeIdleOnRetry) for (auto& node : nodes) node.busy = false;
        return pass() ? 99 : 1;
    }
    ufrpcmedia::Remaining snapshot(uint32_t id, const void* bytes) {
        ++snapshotCalls;
        const auto remaining = std::count_if(nodes.begin(), nodes.end(), [&](const Node& node) {
            return node.id == id && node.bytes == bytes;
        });
        const bool exact = snapshotExact && !(id == snapshotUnknownID && bytes == snapshotUnknownBytes);
        return {uint32_t(remaining), 0, exact};
    }
};
static FakeNative* native = nullptr;
static int nativeSet(const ufrpcmedia::SourceSettings* settings, uint32_t count) { return native->set(settings, count); }
static int nativeUnset(const ufrpcmedia::SourceSettings* settings, uint32_t count) { return native->unset(settings, count); }
static ufrpcmedia::Remaining nativeSnapshot(uint32_t id, const void* bytes, void*) { return native->snapshot(id, bytes); }

static void passthroughTests() {
    MatchContext context;
    ufrpcmedia::Registry registry(match, &context);
    context.registry = &registry;
    FakeNative fake; native = &fake;
    uint8_t wrong[sizeof(iosA)]; std::memcpy(wrong, iosA, sizeof(wrong)); wrong[7] ^= 1;
    const ufrpcmedia::SourceSettings unknown[] = {{303, iosA, sizeof(iosA)}, {101, wrong, sizeof(wrong)},
                                                {101, pcA, sizeof(pcA)}, {101, iosA, sizeof(iosA) - 1}};
    const auto saved = std::array<uint8_t, sizeof(unknown)>{};
    auto original = saved;
    std::memcpy(original.data(), unknown, sizeof(unknown));
    check(registry.set(unknown, 4, nativeSet) == 1 && fake.sets.back().array == unknown,
          "unknown IDs, wrong bytes, already-PC media and wrong sizes preserve original array identity");
    check(!std::memcmp(original.data(), unknown, sizeof(unknown)), "passthrough never mutates original settings");
    check(!registry.stats().retainedSources && !registry.stats().retainedBytes, "passthrough allocates no retained PC payloads");
    const unsigned matches = context.calls;
    const ufrpcmedia::SourceSettings invalid[] = {{101, iosA, sizeof(iosA)}, {202, nullptr, sizeof(iosB)}};
    check(registry.set(invalid, 2, nativeSet) == 31 && fake.sets.back().array == invalid && context.calls == matches,
          "invalid payload batch is delegated to native without provider reads or settings rewriting");
    check(registry.set(nullptr, 0, nativeSet) == 31 && fake.sets.back().array == nullptr,
          "null settings including count0 preserve native argument validation");
    check(registry.set(unknown, 0, nativeSet) == 1 && fake.sets.back().array == unknown,
          "nonnull count0 remains original native call");
    check(registry.unset(nullptr, 0, nativeUnset) == 31 && fake.unsets.back().array == nullptr,
          "null unset preserves original native pointer/count");
    check(registry.unset(unknown, 0, nativeUnset) == 1 && fake.unsets.back().array == unknown,
          "count0 unset preserves original native pointer/count");
    check(registry.unset(unknown, 4, nativeUnset) == 1 && fake.unsets.back().array == unknown,
          "unset never creates a mapping from known media bytes alone");
}

static void identityAndLifetimeTests() {
    MatchContext context;
    ufrpcmedia::Registry registry(match, &context);
    context.registry = &registry;
    FakeNative fake; native = &fake;
    std::array<uint8_t, sizeof(iosA)> otherIOS;
    std::memcpy(otherIOS.data(), iosA, sizeof(iosA));
    ufrpcmedia::SourceSettings settings[3];
    std::memset(settings, 0xa5, sizeof(settings));
    settings[0].sourceID = 101; settings[0].pMediaMemory = iosA; settings[0].uMediaSize = sizeof(iosA);
    settings[1].sourceID = 101; settings[1].pMediaMemory = otherIOS.data(); settings[1].uMediaSize = sizeof(iosA);
    settings[2].sourceID = 999; settings[2].pMediaMemory = iosB; settings[2].uMediaSize = sizeof(iosB);
    std::array<uint8_t, sizeof(settings)> saved;
    std::memcpy(saved.data(), settings, sizeof(settings));
    check(registry.set(settings, 3, nativeSet) == 1 && fake.sets.back().array != settings,
          "converted Set uses a private temporary settings array");
    const void* first = fake.sets.back().values[0].pMediaMemory;
    const void* second = fake.sets.back().values[1].pMediaMemory;
    check(first != second && first != iosA && second != otherIOS.data() && first != pcA && second != pcA,
          "same media ID with distinct original pointers has distinct owned replacement addresses");
    check(!(reinterpret_cast<uintptr_t>(first) % 64) && !(reinterpret_cast<uintptr_t>(second) % 64),
          "each retained PC allocation is independently 64-byte aligned");
    check(!std::memcmp(first, pcA, sizeof(pcA)) && !std::memcmp(second, pcA, sizeof(pcA)) &&
          fake.sets.back().values[0].uMediaSize == sizeof(pcA), "native sees exact PC bytes and PC size");
    check(!std::memcmp(&fake.sets.back().values[2], &settings[2], sizeof(settings[2])),
          "mixed batch preserves every byte of unknown settings entries");
    check(!std::memcmp(settings, saved.data(), sizeof(settings)), "converted Set leaves every original field and padding byte unchanged");
    check(registry.set(settings, 1, nativeSet) == 1 && fake.sets.back().values[0].pMediaMemory == first && fake.nodes.size() == 4,
          "duplicate Set reuses the stable pointer while native creates another node");
    check(registry.stats().retainedSources == 2 && registry.stats().retainedBytes == 128,
          "duplicates consume no additional pointer or aligned-byte budget");
    settings[0].uMediaSize = 0; // Unset does not read/compare this field in the verified native ABI.
    settings[1].uMediaSize = 0xffffffffu;
    std::array<uint8_t, sizeof(settings)> beforeUnset;
    std::memcpy(beforeUnset.data(), settings, sizeof(settings));
    fake.nodes.back().busy = true;
    check(registry.unset(settings, 3, nativeUnset) == 99 && fake.nodes.size() == 2,
          "native busy99 can coexist with partial release of the same batch");
    check(registry.stats().activeRegistrations == 4,
          "legacy Unset without observer conservatively retains all identities on aggregate99");
    check(fake.unsets.back().values[0].pMediaMemory == first && fake.unsets.back().values[1].pMediaMemory == second &&
          fake.unsets.back().values[0].uMediaSize == sizeof(pcA) && fake.unsets.back().values[1].uMediaSize == sizeof(pcA),
          "Unset translates exact original pointer identity independently of caller size");
    check(!std::memcmp(settings, beforeUnset.data(), sizeof(settings)), "Unset private array leaves original settings unchanged");
    check(!std::memcmp(first, pcA, sizeof(pcA)) && !std::memcmp(second, pcA, sizeof(pcA)) && registry.stats().retainedSources == 2,
          "partial busy release never frees or invalidates any retained payload/mapping");
    for (auto& node : fake.nodes) node.busy = false;
    check(registry.unset(settings, 2, nativeUnset) == 1 && fake.nodes.size() == 1,
          "retry uses retained replacement identity after native partial release");
    check(registry.unset(settings, 1, nativeUnset) == 1 && fake.nodes.empty(),
          "each repeated Set node requires its own native Unset");
    check(registry.stats().retainedSources == 2 && !std::memcmp(first, pcA, sizeof(pcA)),
          "successful Unset never guesses the end of a borrowed replacement lifetime");
    const void* afterDestruction;
    {
        MatchContext scopedContext;
        ufrpcmedia::Registry scoped(match, &scopedContext);
        const ufrpcmedia::SourceSettings one{101, iosA, sizeof(iosA)};
        scoped.set(&one, 1, nativeSet);
        afterDestruction = fake.sets.back().values[0].pMediaMemory;
    }
    check(!std::memcmp(afterDestruction, pcA, sizeof(pcA)), "published PC payload remains valid even after registry destruction");
}

static void failedSetTests() {
    for (int failure : {31, 52}) {
        MatchContext context;
        ufrpcmedia::Registry registry(match, &context);
        FakeNative fake; native = &fake;
        const ufrpcmedia::SourceSettings one{101, iosA, sizeof(iosA)};
        fake.nextSet = failure;
        check(registry.set(&one, 1, nativeSet) == failure && fake.nodes.empty(), "failed Set preserves native return and rollback ownership");
        const void* retained = fake.sets.back().values[0].pMediaMemory;
        check(retained != iosA && !std::memcmp(retained, pcA, sizeof(pcA)) && registry.stats().retainedSources == 1,
              "failed Set keeps its stable PC allocation without pretending a native registration exists");
        check(registry.unset(&one, 1, nativeUnset) == 1 && fake.unsets.back().array == &one,
              "Unset cannot translate a never-successful Set cache entry");
        check(registry.set(&one, 1, nativeSet) == 1 && fake.sets.back().values[0].pMediaMemory == retained,
              "successful retry reuses the exact failed-attempt allocation");
        fake.nextSet = failure;
        check(registry.set(&one, 1, nativeSet) == failure && fake.nodes.size() == 1,
              "fixture failed duplicate returns the original native error");
        check(registry.stats().activeRegistrations == 1, "failed duplicate adds no successful Set identity");
        check(registry.unset(&one, 1, nativeUnset) == 1 && fake.unsets.back().values[0].pMediaMemory == retained && fake.nodes.empty(),
              "later failed duplicate cannot erase successful pointer translation");
    }
}

static void reusedPointerRegressionTests() {
    MatchContext context;
    ufrpcmedia::Registry registry(match, &context);
    FakeNative fake; native = &fake;
    std::array<uint8_t, sizeof(iosA)> storage;
    std::memcpy(storage.data(), iosA, sizeof(iosA));
    ufrpcmedia::SourceSettings source{101, storage.data(), uint32_t(storage.size())};
    check(registry.set(&source, 1, nativeSet) == 1, "known initial bytes register PC payload");
    const void* pc = fake.sets.back().values[0].pMediaMemory;
    check(registry.unset(&source, 1, nativeUnset) == 1 && fake.nodes.empty(), "initial PC registration completes");
    storage.back() ^= 0x80;
    check(registry.set(&source, 1, nativeSet) == 1 && fake.sets.back().array == &source,
          "reused pointer containing unknown bytes is passed through");
    check(registry.unset(&source, 1, nativeUnset) == 1 && fake.unsets.back().array == &source && fake.nodes.empty(),
          "completed PC identity cannot redirect a later unknown registration at the reused pointer");
    std::memcpy(storage.data(), pcA, sizeof(pcA));
    source.uMediaSize = sizeof(pcA);
    check(registry.set(&source, 1, nativeSet) == 1 && fake.sets.back().array == &source,
          "reused pointer containing already-PC bytes is passed through");
    check(registry.unset(&source, 1, nativeUnset) == 1 && fake.unsets.back().array == &source && fake.nodes.empty(),
          "already-PC identity is distinct from its former replacement cache");
    check(!std::memcmp(pc, pcA, sizeof(pcA)) && registry.stats().retainedSources == 1,
          "retiring live registrations preserves the independent lifetime PC allocation cache");
}

static void mixedDestinationTests() {
    MatchContext context;
    ufrpcmedia::Registry registry(match, &context);
    FakeNative fake; native = &fake;
    std::array<uint8_t, sizeof(iosA)> storage;
    std::memcpy(storage.data(), iosA, sizeof(iosA));
    storage.back() ^= 0x80;
    ufrpcmedia::SourceSettings source{101, storage.data(), uint32_t(storage.size())};
    check(registry.set(&source, 1, nativeSet) == 1 && fake.sets.back().array == &source,
          "unknown registration preceding the first match retains its native pointer");
    std::memcpy(storage.data(), iosA, sizeof(iosA));
    check(registry.set(&source, 1, nativeSet) == 1, "later approved bytes register an independent PC destination");
    const void* pc = fake.sets.back().values[0].pMediaMemory;
    context.enabled = false;
    check(registry.set(&source, 1, nativeSet) == 1 && fake.sets.back().array == &source,
          "disabled provider still records the native destination for a successful Set");
    context.enabled = true;
    ufrpcmedia::SourceSettings batch[] = {source, source, source};
    for (auto& item : batch) item.uMediaSize = 0;
    std::array<uint8_t, sizeof(batch)> saved;
    std::memcpy(saved.data(), batch, sizeof(batch));
    check(registry.unset(batch, 3, nativeUnset) == 1 && fake.unsets.size() == 1 && fake.nodes.empty(),
          "mixed destination LIFO is consumed by a single native batch");
    check(fake.unsets.back().values[0].pMediaMemory == storage.data() &&
          fake.unsets.back().values[1].pMediaMemory == pc &&
          fake.unsets.back().values[2].pMediaMemory == storage.data(),
          "duplicate input keys select distinct newest identities, including earlier passthrough");
    check(fake.unsets.back().values[0].uMediaSize == 0 && fake.unsets.back().values[1].uMediaSize == sizeof(pcA) &&
          !std::memcmp(batch, saved.data(), sizeof(batch)),
          "mixed Unset preserves passthrough size and never mutates original input");
    check(!registry.stats().activeRegistrations && !registry.stats().activeSources && registry.stats().retainedSources == 1,
          "empty active ledgers retire while cached PC allocations remain");

    check(registry.set(&source, 1, nativeSet) == 1, "known bytes reactivate cached PC destination");
    std::memcpy(storage.data(), pcA, sizeof(pcA));
    source.uMediaSize = sizeof(pcA);
    check(registry.set(&source, 1, nativeSet) == 1 && fake.sets.back().array == &source,
          "already-PC bytes can coexist with a previous replacement registration");
    check(registry.unset(&source, 1, nativeUnset) == 1 && fake.unsets.back().array == &source,
          "already-PC top identity is passed through rather than redirected");
    check(registry.unset(&source, 1, nativeUnset) == 1 && fake.unsets.back().values[0].pMediaMemory == pc && fake.nodes.empty(),
          "older PC replacement identity remains behind the already-PC identity");
}

static void observedRemainingTests() {
    MatchContext context;
    ufrpcmedia::Registry registry(match, &context);
    FakeNative fake; native = &fake;
    fake.twoPassUnset = true;
    std::array<uint8_t, sizeof(iosA)> storage;
    std::memcpy(storage.data(), iosA, sizeof(iosA));
    ufrpcmedia::SourceSettings a{101, storage.data(), uint32_t(storage.size())};
    const ufrpcmedia::SourceSettings b{202, iosB, sizeof(iosB)};
    check(registry.set(&a, 1, nativeSet) == 1 && registry.set(&a, 1, nativeSet) == 1 && registry.set(&b, 1, nativeSet) == 1,
          "observer fixture contains duplicate A nodes and independent B");
    fake.nodes.back().busy = true;
    const ufrpcmedia::SourceSettings batch[] = {a, b};
    ufrpcmedia::Remaining remaining[2]{};
    fake.observations = remaining;
    check(registry.unset(batch, 2, nativeUnset, remaining) == 99 && fake.nodes.size() == 1 && fake.unsets.size() == 1,
          "one original busy99 batch removes A twice across its two native passes");
    fake.observations = nullptr;
    check(registry.stats().activeRegistrations == 1 && registry.stats().activeSources == 1,
          "latest remaining count retires both A identities while preserving busy B");
    storage.back() ^= 0x80;
    check(registry.set(&a, 1, nativeSet) == 1 && fake.sets.back().array == &a &&
          registry.unset(&a, 1, nativeUnset) == 1 && fake.unsets.back().array == &a,
          "pointer reused after partial99 completion keeps the new unknown payload native identity");
    fake.nodes.front().busy = false;
    check(registry.unset(&b, 1, nativeUnset) == 1 && fake.nodes.empty() && !registry.stats().activeRegistrations,
          "remaining busy registration completes independently");

    std::memcpy(storage.data(), iosA, sizeof(iosA));
    registry.set(&a, 1, nativeSet);
    const void* pc = fake.sets.back().values[0].pMediaMemory;
    context.enabled = false;
    registry.set(&a, 1, nativeSet); // Original destination between two PC destinations.
    context.enabled = true;
    registry.set(&a, 1, nativeSet);
    registry.set(&b, 1, nativeSet);
    fake.nodes.back().busy = true;
    const ufrpcmedia::SourceSettings mixed[] = {a, a, b};
    ufrpcmedia::Remaining mixedRemaining[3]{};
    fake.observations = mixedRemaining;
    check(registry.unset(mixed, 3, nativeUnset, mixedRemaining) == 99 && fake.nodes.size() == 1,
          "two-pass batch retains the original call shape for mixed destinations of one key");
    fake.observations = nullptr;
    check(fake.unsets.back().values[0].pMediaMemory == pc && fake.unsets.back().values[1].pMediaMemory == storage.data() &&
          registry.stats().activeRegistrations == 1,
          "remaining counts resynchronize each destination independently within one original-pointer ledger");
    fake.nodes.front().busy = false;
    registry.unset(&b, 1, nativeUnset);

    registry.set(&a, 1, nativeSet);
    registry.set(&a, 1, nativeSet);
    registry.set(&a, 1, nativeSet);
    registry.set(&b, 1, nativeSet);
    fake.nodes.back().busy = true;
    ufrpcmedia::Remaining duplicateRemaining[3]{};
    fake.observations = duplicateRemaining;
    check(registry.unset(mixed, 3, nativeUnset, duplicateRemaining) == 99 && fake.nodes.size() == 1 &&
          duplicateRemaining[0].sequence > duplicateRemaining[1].sequence && registry.stats().activeRegistrations == 1,
          "highest observation sequence wins when an earlier input runs later in the second native pass");
    fake.observations = nullptr;
    fake.nodes.front().busy = false;
    registry.unset(&b, 1, nativeUnset);

    registry.set(&a, 1, nativeSet);
    registry.set(&a, 1, nativeSet);
    registry.set(&b, 1, nativeSet);
    fake.nodes.back().busy = true;
    fake.makeIdleOnRetry = true;
    ufrpcmedia::Remaining successfulRetry[2]{};
    fake.observations = successfulRetry;
    check(registry.unset(batch, 2, nativeUnset, successfulRetry) == 1 && fake.nodes.empty() && !registry.stats().activeRegistrations,
          "aggregate success also uses exact counts when native retry removed an extra duplicate node");
    fake.makeIdleOnRetry = false; fake.observations = nullptr;

    registry.set(&a, 1, nativeSet);
    ufrpcmedia::Remaining inexact[1]{};
    fake.inexactIndex = 0; fake.observations = inexact;
    check(registry.unset(&a, 1, nativeUnset, inexact) == 1 && fake.nodes.empty() && registry.stats().activeRegistrations == 1,
          "inexact observer never guesses retirement even when aggregate result succeeds");
    fake.inexactIndex = UINT32_MAX; fake.observations = nullptr;
    ufrpcmedia::Remaining absent[1]{};
    fake.observations = absent;
    check(registry.unset(&a, 1, nativeUnset, absent) == 1 && !registry.stats().activeRegistrations && absent[0].sequence == 0,
          "exact default zero count retires an absent ID without a helper observation");
    fake.observations = nullptr;
}

static void observedSetRollbackTests() {
    MatchContext context;
    ufrpcmedia::Registry registry(match, &context);
    FakeNative fake; native = &fake;
    std::array<uint8_t, sizeof(iosA)> storage;
    std::memcpy(storage.data(), iosA, sizeof(iosA));
    const ufrpcmedia::SourceSettings source{101, storage.data(), uint32_t(storage.size())};
    registry.set(&source, 1, nativeSet);
    fake.nextSet = 52; fake.rollbackExistingOnSetFailure = true;
    ufrpcmedia::Remaining rollback[1]{};
    fake.observations = rollback;
    check(registry.set(&source, 1, nativeSet, rollback) == 52 && fake.nodes.empty() && rollback[0].sequence,
          "failed Set can roll back an older matching native node even when the current insertion failed");
    fake.observations = nullptr;
    check(!registry.stats().activeRegistrations && !registry.stats().activeSources && registry.stats().retainedSources == 1,
          "observed failed-Set rollback retires only removed live identities and retains the cache");
    storage.back() ^= 0x80;
    check(registry.set(&source, 1, nativeSet) == 1 && fake.sets.back().array == &source &&
          registry.unset(&source, 1, nativeUnset) == 1 && fake.unsets.back().array == &source &&
          !registry.stats().activeRegistrations,
          "unknown pointer reuse after failed-Set rollback keeps no stale PC identity");

    std::memcpy(storage.data(), iosA, sizeof(iosA));
    ufrpcmedia::Remaining successful[1]{};
    check(registry.set(&source, 1, nativeSet, successful) == 1 && registry.stats().activeRegistrations == 1,
          "successful Set appends identities even when no release observer ran");
    fake.nextSet = 31; fake.rollbackExistingOnSetFailure = false;
    ufrpcmedia::Remaining notObserved[1]{};
    check(registry.set(&source, 1, nativeSet, notObserved) == 31 && registry.stats().activeRegistrations == 1,
          "failed Set with sequence0 provides no absence evidence and preserves existing identity");
    fake.nextUnset = 102;
    check(registry.unset(&source, 1, nativeUnset, notObserved) == 102 && registry.stats().activeRegistrations == 1,
          "Unset results other than1/99 never consume an identity from default observations");
    check(registry.unset(&source, 1, nativeUnset) == 1 && fake.nodes.empty() && !registry.stats().activeRegistrations,
          "original native errors leave the existing PC registration available for retry");
}

static void snapshotExternalReleaseTests() {
    MatchContext context;
    ufrpcmedia::Registry registry(match, &context, {}, nullptr, nativeSnapshot);
    FakeNative fake; native = &fake;
    std::array<uint8_t, sizeof(iosA)> storage;
    std::memcpy(storage.data(), iosA, sizeof(iosA));
    ufrpcmedia::SourceSettings source{101, storage.data(), uint32_t(storage.size())};
    check(registry.set(&source, 1, nativeSet) == 1, "snapshot fixture registers a translated target");
    const void* pc = fake.sets.back().values[0].pMediaMemory;
    fake.nodes.front().busy = true;
    check(registry.unset(&source, 1, nativeUnset) == 99 && registry.stats().activeRegistrations == 1,
          "snapshot retains a pending native registration after busy99");
    fake.nodes.clear(); // A non-Unset native user releases the pending media later.
    storage.back() ^= 0x80;
    check(registry.set(&source, 1, nativeSet) == 1 && fake.sets.back().array == &source &&
          registry.stats().activeRegistrations == 1,
          "Set pre-snapshot retires asynchronously removed PC identity before reusing the caller address");
    check(registry.unset(&source, 1, nativeUnset) == 1 && fake.unsets.back().array == &source &&
          fake.nodes.empty() && !registry.stats().activeRegistrations,
          "reused unknown payload is released through its new original identity");
    check(!std::memcmp(pc, pcA, sizeof(pcA)) && registry.stats().retainedSources == 1,
          "external deletion never frees the permanent PC allocation");

    std::memcpy(storage.data(), iosA, sizeof(iosA));
    check(registry.set(&source, 1, nativeSet) == 1, "reactivation preserves the original cached PC pointer");
    fake.nodes.clear();
    const auto calls = fake.unsets.size();
    check(registry.unset(&source, 1, nativeUnset) == 1 && fake.unsets.size() == calls + 1 &&
          fake.unsets.back().array == &source && !registry.stats().activeRegistrations && !registry.stats().activeSources,
          "Unset pre-snapshot removes a stale ledger before choosing a translation");
}

static void snapshotRollbackAndDuplicateTests() {
    MatchContext context;
    ufrpcmedia::Registry registry(match, &context, {}, nullptr, nativeSnapshot);
    FakeNative fake; native = &fake;
    std::array<uint8_t, sizeof(iosA)> storage;
    std::memcpy(storage.data(), iosA, sizeof(iosA));
    const ufrpcmedia::SourceSettings a{101, storage.data(), uint32_t(storage.size())};
    const ufrpcmedia::SourceSettings b{202, iosB, sizeof(iosB)};
    registry.set(&a, 1, nativeSet);
    fake.nextSet = 52; fake.rollbackExistingOnSetFailure = true;
    check(registry.set(&a, 1, nativeSet) == 52 && fake.nodes.empty() && !registry.stats().activeRegistrations,
          "post-snapshot observes failed Set rollback without a ReleaseOne observer");
    storage.back() ^= 0x80;
    check(registry.set(&a, 1, nativeSet) == 1 && registry.unset(&a, 1, nativeUnset) == 1 &&
          fake.unsets.back().array == &a && fake.nodes.empty(),
          "failed Set rollback cannot redirect later reused unknown bytes");

    std::memcpy(storage.data(), iosA, sizeof(iosA));
    registry.set(&a, 1, nativeSet);
    context.enabled = false; registry.set(&a, 1, nativeSet); context.enabled = true;
    registry.set(&a, 1, nativeSet);
    const void* pc = fake.sets.back().values[0].pMediaMemory;
    fake.nodes.pop_back(); // Only the newest of the two identical PC pointers is released.
    check(registry.unset(&a, 1, nativeUnset) == 1 && fake.unsets.back().array == &a &&
          fake.nodes.size() == 1 && registry.stats().activeRegistrations == 1,
          "a decreased duplicate count keeps the oldest PC identity behind the newer original destination");
    registry.unset(&a, 1, nativeUnset);
    registry.set(&a, 1, nativeSet);
    context.enabled = false; registry.set(&a, 1, nativeSet); context.enabled = true;
    registry.set(&a, 1, nativeSet);
    // Remove both PC nodes out of band, leaving the middle original destination.
    fake.nodes.erase(std::remove_if(fake.nodes.begin(), fake.nodes.end(), [&](const Node& node) {
        return node.bytes == pc;
    }), fake.nodes.end());
    const unsigned snapshots = fake.snapshotCalls;
    const ufrpcmedia::SourceSettings repeated[] = {a, a};
    check(registry.unset(repeated, 2, nativeUnset) == 1 && fake.unsets.back().array == repeated && fake.nodes.empty() &&
          !registry.stats().activeRegistrations && fake.snapshotCalls == snapshots + 4,
          "all unique destinations are pre-snapshotted once before duplicate-key LIFO selection");

    registry.set(&a, 1, nativeSet); registry.set(&a, 1, nativeSet); registry.set(&b, 1, nativeSet);
    fake.nodes.back().busy = true; fake.twoPassUnset = true;
    const ufrpcmedia::SourceSettings batch[] = {a, b};
    check(registry.unset(batch, 2, nativeUnset) == 99 && fake.nodes.size() == 1 &&
          registry.stats().activeRegistrations == 1 && registry.stats().activeSources == 1,
          "post-snapshot counts both removals of an existing duplicate across native retry passes");
    fake.nodes.front().busy = false;
    check(registry.unset(&b, 1, nativeUnset) == 1 && fake.nodes.empty(), "remaining busy duplicate fixture cleans up");
}

static void snapshotUnknownTests() {
    MatchContext context;
    ufrpcmedia::Registry registry(match, &context, {}, nullptr, nativeSnapshot);
    FakeNative fake; native = &fake;
    const ufrpcmedia::SourceSettings source{101, iosA, sizeof(iosA)};
    registry.set(&source, 1, nativeSet);
    const size_t sets = fake.sets.size(), unsets = fake.unsets.size();
    fake.snapshotExact = false;
    check(registry.set(&source, 1, nativeSet) == 2 && fake.sets.size() == sets &&
          registry.stats().activeRegistrations == 1,
          "inexact pre-snapshot rejects Set without forwarding an uncertain identity");
    check(registry.unset(&source, 1, nativeUnset) == 2 && fake.unsets.size() == unsets &&
          registry.stats().activeRegistrations == 1 && fake.nodes.size() == 1,
          "inexact pre-snapshot rejects Unset without treating unknown as zero");

    fake.snapshotExact = true;
    context.enabled = false;
    registry.set(&source, 1, nativeSet);
    context.enabled = true;
    const void* pc = fake.nodes.front().bytes;
    fake.snapshotUnknownID = 101; fake.snapshotUnknownBytes = pc;
    check(registry.unset(&source, 1, nativeUnset) == 2 && fake.unsets.size() == unsets && fake.nodes.size() == 2,
          "an unknown older destination rejects Unset even when the selected latest identity is exact");
    fake.snapshotUnknownBytes = nullptr;
    registry.unset(&source, 1, nativeUnset); registry.unset(&source, 1, nativeUnset);
    check(fake.nodes.empty() && !registry.stats().activeRegistrations, "exact retry retains both destinations for correct LIFO cleanup");

    fake.inexactAfterNative = true;
    check(registry.set(&source, 1, nativeSet) == 1 && registry.stats().activeRegistrations == 1,
          "an inexact post-snapshot keeps the recorded successful Set identity");
    fake.nodes.clear();
    check(registry.unset(&source, 1, nativeUnset) == 2 && registry.stats().activeRegistrations == 1,
          "an unknown post-call state blocks subsequent Unset until an exact snapshot is available");
    fake.inexactAfterNative = false; fake.snapshotExact = true;
    check(registry.unset(&source, 1, nativeUnset) == 1 && !registry.stats().activeRegistrations,
          "a recovered exact snapshot retires an externally deleted identity without stale translation");
}

static void snapshotInvalidSetRollbackTests() {
    MatchContext context;
    ufrpcmedia::Registry registry(match, &context, {}, nullptr, nativeSnapshot);
    FakeNative fake; native = &fake;
    context.enabled = false;
    ufrpcmedia::SourceSettings source{101, iosA, sizeof(iosA)};
    registry.set(&source, 1, nativeSet);
    source.uMediaSize = 0;
    fake.nextSet = 31; fake.rollbackExistingOnSetFailure = true;
    const unsigned providerCalls = context.calls;
    check(registry.set(&source, 1, nativeSet) == 31 && fake.sets.back().array == &source &&
          context.calls == providerCalls && fake.nodes.empty() && !registry.stats().activeRegistrations,
          "invalid-payload Set still snapshots rollback without provider reads or caller-array changes");
}

// Restrict allocation injection to the registry under test: the fake native
// table and its capture log may allocate after the real boundary was crossed.
static int nativeSetAfterAllocationBoundary(const ufrpcmedia::SourceSettings* settings, uint32_t count) {
    allocationFailureIndex = SIZE_MAX;
    return nativeSet(settings, count);
}
static int nativeUnsetAfterAllocationBoundary(const ufrpcmedia::SourceSettings* settings, uint32_t count) {
    allocationFailureIndex = SIZE_MAX;
    return nativeUnset(settings, count);
}

static void snapshotAllocationFailureTests() {
    const ufrpcmedia::SourceSettings source{101, iosA, sizeof(iosA)};
    unsigned setRejects = 0, unsetRejects = 0;
    for (size_t index = 0; index < 12; ++index) {
        MatchContext context;
        ufrpcmedia::Registry registry(match, &context, {}, nullptr, nativeSnapshot);
        FakeNative fake; native = &fake;
        registry.set(&source, 1, nativeSet);
        context.enabled = false; registry.set(&source, 1, nativeSet); context.enabled = true;
        const size_t calls = fake.sets.size();
        int result;
        { AllocationFailure failure(index); result = registry.set(&source, 1, nativeSetAfterAllocationBoundary); }
        check((result == 52 && fake.sets.size() == calls && registry.stats().activeRegistrations == 2) ||
              (result == 1 && fake.sets.size() == calls + 1 && registry.stats().activeRegistrations == 3),
              "every snapshot Set allocation failure either rejects before native or records the successful native node");
        if (result == 52) ++setRejects;
        while (registry.stats().activeRegistrations) registry.unset(&source, 1, nativeUnset);
        check(fake.nodes.empty() && !registry.stats().activeSources,
              "snapshot Set allocation rejection preserves every later destination for cleanup");
    }
    for (size_t index = 0; index < 12; ++index) {
        MatchContext context;
        ufrpcmedia::Registry registry(match, &context, {}, nullptr, nativeSnapshot);
        FakeNative fake; native = &fake;
        registry.set(&source, 1, nativeSet);
        context.enabled = false; registry.set(&source, 1, nativeSet); context.enabled = true;
        registry.set(&source, 1, nativeSet);
        const size_t calls = fake.unsets.size();
        int result;
        { AllocationFailure failure(index); result = registry.unset(&source, 1, nativeUnsetAfterAllocationBoundary); }
        check((result == 52 && fake.unsets.size() == calls && registry.stats().activeRegistrations == 3) ||
              (result == 1 && fake.unsets.size() == calls + 1 && registry.stats().activeRegistrations == 2),
              "every snapshot Unset allocation failure rejects before native or reconciles the actual removal");
        if (result == 52) ++unsetRejects;
        while (registry.stats().activeRegistrations) registry.unset(&source, 1, nativeUnset);
        check(fake.nodes.empty() && !registry.stats().activeSources,
              "snapshot Unset allocation rejection never loses the mixed LIFO destinations");
    }
    check(setRejects >= 6 && unsetRejects >= 6,
          "allocation sweep exercises ledger, snapshot grouping, selection and private-array failures");
}

static bool target101(uint32_t id, void*) { return id == 101; }
static void filteredIdentityTests() {
    MatchContext context;
    ufrpcmedia::Registry registry(match, &context, {}, target101);
    FakeNative fake; native = &fake;
    const ufrpcmedia::SourceSettings outside{202, iosB, sizeof(iosB)};
    check(registry.set(&outside, 1, nativeSet) == 1 && fake.sets.back().array == &outside && !context.calls &&
          !registry.stats().activeRegistrations && !registry.stats().retainedSources,
          "non-target IDs bypass provider, identity ledger and replacement allocation");
    const ufrpcmedia::SourceSettings target{101, iosA, sizeof(iosA)};
    context.enabled = false;
    check(registry.set(&target, 1, nativeSet) == 1 && registry.stats().activeRegistrations == 1,
          "target filtering remains active while the replacement provider is disabled");
    context.enabled = true;
    registry.set(&target, 1, nativeSet);
    check(registry.unset(&target, 1, nativeUnset) == 1 && fake.unsets.back().array != &target &&
          registry.unset(&target, 1, nativeUnset) == 1 && fake.unsets.back().array == &target &&
          !registry.stats().activeRegistrations,
          "a pre-enable native registration is restored after the later PC registration completes");
    check(registry.unset(&outside, 1, nativeUnset) == 1 && fake.nodes.empty(), "non-target Unset retains native pointer identity");

    ufrpcmedia::Registry noProvider(nullptr, nullptr, {}, target101);
    check(noProvider.set(&target, 1, nativeSet) == 1 && noProvider.stats().activeRegistrations == 1 &&
          noProvider.unset(&target, 1, nativeUnset) == 1 && !noProvider.stats().activeRegistrations,
          "null-provider operation still tracks successful target passthrough identities");
}

static void allocationFailureTests() {
    MatchContext context;
    ufrpcmedia::Registry registry(match, &context);
    FakeNative fake; native = &fake;
    const ufrpcmedia::SourceSettings source{101, iosA, sizeof(iosA)};
    registry.set(&source, 1, nativeSet);
    const void* pc = fake.sets.back().values[0].pMediaMemory;
    const size_t setCalls = fake.sets.size();
    int result;
    context.enabled = false;
    { AllocationFailure failure(0); result = registry.set(&source, 1, nativeSet); }
    check(result == 52 && fake.sets.size() == setCalls && registry.stats().activeRegistrations == 1,
          "Set planning allocation failure returns52 before publishing an unrecorded passthrough identity");
    context.enabled = true;
    { AllocationFailure failure(1); result = registry.set(&source, 1, nativeSet); }
    check(result == 52 && fake.sets.size() == setCalls && registry.stats().activeRegistrations == 1,
          "existing-key ledger reserve failure returns52 without changing native registrations");
    { AllocationFailure failure(2); result = registry.set(&source, 1, nativeSet); }
    check(result == 52 && fake.sets.size() == setCalls && registry.stats().activeRegistrations == 1,
          "private Set array allocation failure returns52 before the native call");
    const size_t unsetCalls = fake.unsets.size();
    { AllocationFailure failure(0); result = registry.unset(&source, 1, nativeUnset); }
    check(result == 52 && fake.unsets.size() == unsetCalls && registry.stats().activeRegistrations == 1,
          "Unset planning allocation failure never substitutes an incorrect original pointer");
    { AllocationFailure failure(1); result = registry.unset(&source, 1, nativeUnset); }
    check(result == 52 && fake.unsets.size() == unsetCalls && registry.stats().activeRegistrations == 1,
          "private Unset array allocation failure leaves both native and live identity unchanged");
    ufrpcmedia::Remaining remaining[1]{};
    { AllocationFailure failure(1); result = registry.unset(&source, 1, nativeUnset, remaining); }
    check(result == 52 && fake.unsets.size() == unsetCalls && registry.stats().activeRegistrations == 1,
          "observer grouping allocation failure cannot consume or misroute an identity");
    check(registry.unset(&source, 1, nativeUnset) == 1 && fake.unsets.back().values[0].pMediaMemory == pc && fake.nodes.empty(),
          "successful retry after allocation failures retains the original PC destination");

    context.enabled = false;
    const size_t afterSetCalls = fake.sets.size();
    { AllocationFailure failure(1); result = registry.set(&source, 1, nativeSet); }
    check(result == 52 && fake.sets.size() == afterSetCalls && !registry.stats().activeRegistrations && !registry.stats().activeSources,
          "new-key ledger insertion failure cannot leave an empty active ledger or an unrecorded native Set");
}

static void budgetTests() {
    FakeNative fake; native = &fake;
    std::array<uint8_t, sizeof(iosA)> other;
    std::memcpy(other.data(), iosA, sizeof(iosA));
    const ufrpcmedia::SourceSettings two[] = {{101, iosA, sizeof(iosA)}, {101, other.data(), sizeof(iosA)}};
    for (ufrpcmedia::Limits limits : {ufrpcmedia::Limits{64, 10}, ufrpcmedia::Limits{1024, 1}}) {
        MatchContext context;
        ufrpcmedia::Registry registry(match, &context, limits);
        check(registry.set(two, 2, nativeSet) == 1, "mixed budget-limited Set retains native result");
        check(fake.sets.back().values[0].pMediaMemory != iosA && fake.sets.back().values[1].pMediaMemory == other.data(),
              "over-budget source preserves its original native pointer without suppressing another conversion");
        const auto stats = registry.stats();
        check(stats.budgetRejects == 1 && stats.retainedSources == 1 && stats.retainedBytes == 64,
              "aligned-byte and unique-source budgets reject before retaining an extra payload");
        registry.set(two, 1, nativeSet);
        check(registry.stats().retainedSources == 1 && registry.stats().budgetRejects == 1,
              "stable duplicate still converts after budget is full");
    }
    MatchContext huge;
    huge.claimedSize = uint32_t(ufrpcmedia::kMaxRetainedBytes + 1);
    ufrpcmedia::Registry hugeRegistry(match, &huge, {size_t(-1), size_t(-1)});
    check(hugeRegistry.limits().bytes == 256u * 1024u * 1024u && hugeRegistry.limits().sources == 16384,
          "constructor cannot raise the hard payload/pointer limits");
    check(hugeRegistry.set(two, 1, nativeSet) == 1 && fake.sets.back().array == two && hugeRegistry.stats().budgetRejects == 1 &&
          !hugeRegistry.stats().retainedSources, "oversized PC payload passes through before reading or allocating claimed bytes");
    MatchContext many;
    ufrpcmedia::Registry manyRegistry(match, &many);
    std::vector<std::array<uint8_t, sizeof(iosA)>> originals(ufrpcmedia::kMaxSourcePointers + 1);
    std::vector<ufrpcmedia::SourceSettings> settings(originals.size());
    for (size_t i = 0; i < originals.size(); ++i) {
        std::memcpy(originals[i].data(), iosA, sizeof(iosA));
        settings[i] = {101, originals[i].data(), sizeof(iosA)};
    }
    check(manyRegistry.set(settings.data(), uint32_t(settings.size()), nativeSet) == 1, "hard source-count boundary preserves native result");
    check(manyRegistry.stats().retainedSources == 16384 && manyRegistry.stats().retainedBytes == 16384 * 64 &&
          manyRegistry.stats().budgetRejects == 1 && fake.sets.back().values.back().pMediaMemory == originals.back().data(),
          "the 16385th distinct original pointer cannot exceed the hard source budget");
    check(manyRegistry.stats().activeRegistrations == 16385 && manyRegistry.stats().activeSources == 16385,
          "live identity ledger records successful budget passthrough independently of the16384-entry payload cache cap");
}

static void concurrencyTests() {
    MatchContext context;
    ufrpcmedia::Registry registry(match, &context);
    FakeNative fake; native = &fake;
    fake.blockSet = true;
    const ufrpcmedia::SourceSettings one{101, iosA, sizeof(iosA)};
    auto setting = std::async(std::launch::async, [&] { return registry.set(&one, 1, nativeSet); });
    {
        std::unique_lock<std::mutex> lock(fake.blockMutex);
        check(fake.blockCondition.wait_for(lock, std::chrono::seconds(2), [&] { return fake.enteredSet; }),
              "fixture native Set reached its synchronous borrowed-payload interval");
    }
    std::promise<void> startingUnset;
    auto unsetStarted = startingUnset.get_future();
    auto unsetting = std::async(std::launch::async, [&] { startingUnset.set_value(); return registry.unset(&one, 1, nativeUnset); });
    unsetStarted.wait();
    check(unsetting.wait_for(std::chrono::milliseconds(50)) == std::future_status::timeout && !fake.nativeUnsets.load(),
          "Unset cannot race past an unfinished Set or observe its uncommitted translation");
    {
        std::lock_guard<std::mutex> lock(fake.blockMutex);
        fake.releaseSet = true;
    }
    fake.blockCondition.notify_all();
    check(setting.get() == 1 && unsetting.get() == 1 && fake.nodes.empty(), "serialized Set publication precedes native Unset");
    check(fake.unsets.back().values[0].pMediaMemory == fake.sets.back().values[0].pMediaMemory,
          "concurrent Unset observes the successful stable replacement pointer");
}

int main() {
    passthroughTests();
    identityAndLifetimeTests();
    failedSetTests();
    reusedPointerRegressionTests();
    mixedDestinationTests();
    observedRemainingTests();
    observedSetRollbackTests();
    snapshotExternalReleaseTests();
    snapshotRollbackAndDuplicateTests();
    snapshotUnknownTests();
    snapshotInvalidSetRollbackTests();
    snapshotAllocationFailureTests();
    filteredIdentityTests();
    allocationFailureTests();
    budgetTests();
    concurrencyTests();
    std::cout << "PASS: pure C++ PC media ABI, exact matching, live identity LIFO, pointer reuse, failed Set, native snapshots, two-pass remaining observations, allocation faults, lifetime, budgets, serialization\n";
}
