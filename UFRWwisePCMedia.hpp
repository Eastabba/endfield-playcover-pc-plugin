// Embedded PC Motion and Speaker media accessors.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <new>
#include <type_traits>
#include <unordered_map>
#include <vector>

// Pure synchronous bridge for the independently verified native SetMedia /
// UnsetMedia ABI. Callers validate array/payload readability before entering.
// Only the provider recognizes exact original iOS media; it must reject unknown
// bytes and already-PC media. No game-owned data is modified by this bridge.
namespace ufrpcmedia {
struct SourceSettings {
    uint32_t sourceID = 0;
    const void* pMediaMemory = nullptr;
    uint32_t uMediaSize = 0;
};
static_assert(std::is_standard_layout<SourceSettings>::value, "native media settings must have standard layout");
static_assert(std::is_trivially_copyable<SourceSettings>::value, "native media settings must be byte-copyable");
static_assert(sizeof(SourceSettings) == 24, "verified AkSourceSettings stride is 24 bytes");
static_assert(offsetof(SourceSettings, sourceID) == 0, "verified sourceID offset");
static_assert(offsetof(SourceSettings, pMediaMemory) == 8, "verified media pointer offset");
static_assert(offsetof(SourceSettings, uMediaSize) == 16, "verified media size offset");

struct Replacement {
    const void* bytes = nullptr;
    uint32_t size = 0;
};
using Provider = Replacement (*)(uint32_t sourceID, const void* originalBytes,
                                uint32_t originalSize, void* context);
using Original = int (*)(const SourceSettings* settings, uint32_t count);
// The filter identifies every ID that can ever be replaced, independently of
// feature flags or whether a particular payload matches. A null filter tracks
// every ID. It must stay stable throughout this registry's lifetime.
using TargetFilter = bool (*)(uint32_t sourceID, void* context);

// Filled synchronously by an optional observer inside original Set/Unset.
// count is the native node count for this input's effective (id, pointer), and
// sequence orders observations across native rollback or both Unset passes.
// Unset with no helper call means the ID was absent (exact count zero).
// Failed Set with no helper call gives no information; sequence zero is ignored.
struct Remaining {
    uint32_t count = 0;
    uint32_t sequence = 0;
    bool exact = true;
};

// Reads the current native node count for one (id, effective media pointer).
// The callback may briefly acquire the native table lock, but must release it
// before returning and must not reenter this registry. sequence is unused.
// exact=false means unknown, never an absent/zero-count native registration.
using Snapshot = Remaining (*)(uint32_t sourceID, const void* effectiveBytes, void* context);

inline constexpr size_t kMaxRetainedBytes = 256u * 1024u * 1024u;
inline constexpr size_t kMaxSourcePointers = 16384;
inline constexpr size_t kMediaAlignment = 64;
struct Limits {
    size_t bytes = kMaxRetainedBytes;
    size_t sources = kMaxSourcePointers;
};
struct Stats {
    uint64_t setCalls = 0, unsetCalls = 0;
    uint64_t providerMatches = 0;
    uint64_t setEntriesTranslated = 0, unsetEntriesTranslated = 0;
    uint64_t budgetRejects = 0, allocationRejects = 0, conflictRejects = 0, snapshotRejects = 0;
    size_t retainedBytes = 0, retainedSources = 0;
    size_t activeRegistrations = 0, activeSources = 0;
};

class Registry {
    struct Key {
        uint32_t id;
        const void* original;
        bool operator==(const Key& other) const { return id == other.id && original == other.original; }
    };
    struct KeyHash {
        size_t operator()(const Key& key) const {
            const size_t pointer = std::hash<const void*>{}(key.original);
            return pointer ^ (size_t(key.id) + size_t(0x9e3779b9u) + (pointer << 6) + (pointer >> 2));
        }
    };
    struct Entry {
        const void* bytes;
        uint32_t size;
    };
    struct Identity {
        const void* bytes;
        uint32_t size;
    };
    struct Ledger {
        std::vector<Identity> identities; // Successful Set order, oldest first.
        uint64_t scratchEpoch = 0;
        size_t scratch = 0;
    };
    struct SetPlan {
        Replacement replacement;
        bool tracked = false;
        Ledger* ledger = nullptr;
        size_t group = 0;
    };
    struct Selection {
        Ledger* ledger = nullptr;
        size_t index = 0;
        size_t group = 0;
    };
    struct GroupKey {
        Ledger* ledger;
        const void* bytes;
        bool operator==(const GroupKey& other) const { return ledger == other.ledger && bytes == other.bytes; }
    };
    struct GroupHash {
        size_t operator()(const GroupKey& key) const {
            const size_t pointer = std::hash<const void*>{}(key.bytes);
            return pointer ^ (std::hash<const void*>{}(key.ledger) + (pointer << 6) + (pointer >> 2));
        }
    };
    struct Group {
        Ledger* ledger;
        const void* bytes;
        Remaining remaining;
        uint32_t id = 0;
    };

    Provider provider_;
    void* context_;
    TargetFilter targetFilter_;
    Snapshot snapshot_;
    const Limits limits_;
    mutable std::mutex operations_;
    std::unordered_map<Key, Entry, KeyHash> cache_;
    std::unordered_map<Key, Ledger, KeyHash> live_;
    uint64_t epoch_ = 0;
    Stats stats_;

    static size_t alignedSize(uint32_t size) {
        if (size > kMaxRetainedBytes) return 0;
        return (size_t(size) + kMediaAlignment - 1) & ~(kMediaAlignment - 1);
    }

    Entry* entryFor(const SourceSettings& source, const Replacement& replacement) {
        const Key key{source.sourceID, source.pMediaMemory};
        auto old = cache_.find(key);
        if (old != cache_.end()) {
            // A pointer reused for a different approved version cannot replace
            // the address native Wwise may still borrow from an earlier Set.
            if (old->second.size != replacement.size ||
                std::memcmp(old->second.bytes, replacement.bytes, replacement.size)) {
                ++stats_.conflictRejects;
                return nullptr;
            }
            return &old->second;
        }
        const size_t bytes = alignedSize(replacement.size);
        if (!bytes || cache_.size() >= limits_.sources || bytes > limits_.bytes - stats_.retainedBytes) {
            ++stats_.budgetRejects;
            return nullptr;
        }
        void* allocation = nullptr;
        if (posix_memalign(&allocation, kMediaAlignment, bytes)) {
            ++stats_.allocationRejects;
            return nullptr;
        }
        std::memcpy(allocation, replacement.bytes, replacement.size);
        try {
            auto inserted = cache_.emplace(key, Entry{allocation, replacement.size});
            stats_.retainedBytes += bytes;
            stats_.retainedSources = cache_.size();
            return &inserted.first->second;
        } catch (const std::bad_alloc&) {
            // This address has never been passed to native Wwise.
            std::free(allocation);
            ++stats_.allocationRejects;
            return nullptr;
        }
    }

    int passSet(const SourceSettings* settings, uint32_t count, Original original) {
        std::lock_guard<std::mutex> operation(operations_);
        ++stats_.setCalls;
        return original(settings, count);
    }

    int failSetAllocation() {
        std::lock_guard<std::mutex> operation(operations_);
        ++stats_.setCalls;
        ++stats_.allocationRejects;
        return 52; // AK_InsufficientMemory: native has not been called.
    }

    void collectEmptyLedgers() {
        for (auto entry = live_.begin(); entry != live_.end();) {
            if (entry->second.identities.empty()) entry = live_.erase(entry);
            else ++entry;
        }
        stats_.activeSources = live_.size();
    }

    void trimTo(Ledger& ledger, const void* bytes, uint32_t remaining) {
        // Native insertion and pointer lookup are LIFO. Keep the oldest native
        // identities when its observer reports that newer nodes were removed.
        size_t keep = remaining;
        const size_t before = ledger.identities.size();
        auto end = std::remove_if(ledger.identities.begin(), ledger.identities.end(), [&](const Identity& identity) {
            if (identity.bytes != bytes) return false;
            if (keep) { --keep; return false; }
            return true;
        });
        ledger.identities.erase(end, ledger.identities.end());
        stats_.activeRegistrations -= before - ledger.identities.size();
    }

    static size_t groupFor(std::vector<Group>& groups,
                           std::unordered_map<GroupKey, size_t, GroupHash>& indices,
                           Ledger* ledger, uint32_t id, const void* bytes) {
        auto inserted = indices.emplace(GroupKey{ledger, bytes}, groups.size());
        if (inserted.second) groups.push_back({ledger, bytes, {}, id});
        return inserted.first->second;
    }

    void groupLiveDestinations(const SourceSettings* settings, uint32_t count, std::vector<Group>& groups,
                               std::unordered_map<GroupKey, size_t, GroupHash>& indices) {
        const uint64_t epoch = ++epoch_;
        for (uint32_t i = 0; i < count; ++i) {
            auto found = live_.find(Key{settings[i].sourceID, settings[i].pMediaMemory});
            if (found == live_.end()) continue;
            auto& ledger = found->second;
            if (ledger.scratchEpoch == epoch) continue;
            ledger.scratchEpoch = epoch;
            for (const auto& identity : ledger.identities)
                groupFor(groups, indices, &ledger, settings[i].sourceID, identity.bytes);
        }
    }

    bool reconcileSnapshots(std::vector<Group>& groups, bool beforeNative) {
        for (auto& group : groups) {
            group.remaining = snapshot_(group.id, group.bytes, context_);
            if (beforeNative && !group.remaining.exact) {
                ++stats_.snapshotRejects;
                return false; // AK_Fail; original must not receive uncertain identity routing.
            }
        }
        for (auto& group : groups)
            if (group.remaining.exact) trimTo(*group.ledger, group.bytes, group.remaining.count);
        return true;
    }

public:
    explicit Registry(Provider provider, void* context = nullptr, Limits limits = {}, TargetFilter targetFilter = nullptr,
                      Snapshot snapshot = nullptr)
        : provider_(provider), context_(context), targetFilter_(targetFilter), snapshot_(snapshot),
          limits_{std::min(limits.bytes, kMaxRetainedBytes), std::min(limits.sources, kMaxSourcePointers)} {}
    Registry(const Registry&) = delete;
    Registry& operator=(const Registry&) = delete;

    // Payload allocations deliberately outlive the registry and every native
    // result. The permanent allocation cache is independent of the live Set
    // identity ledger: native rollback or Unset never frees a published payload.
    ~Registry() = default;

    Limits limits() const { return limits_; }
    Stats stats() const {
        std::lock_guard<std::mutex> operation(operations_);
        return stats_;
    }

    // Native callbacks are synchronous and must not reenter this registry.
    // The provider runs before the operation lock, so matching/hashing may use
    // its own locks or inspect registry statistics without a lock inversion.
    // Required identity/scratch allocation failures return native AKRESULT 52
    // before calling native: forwarding an unrecordable Set or an untranslated
    // Unset could corrupt an older live registration. PC-cache budget failures
    // can pass through safely because their identity record is already reserved.
    int set(const SourceSettings* settings, uint32_t count, Original original, const Remaining* observations = nullptr) {
        if (!original) return 2;
        if (!settings || !count) return passSet(settings, count, original);
        bool validPayloads = true;
        for (uint32_t i = 0; i < count; ++i)
            if (!settings[i].pMediaMemory || !settings[i].uMediaSize) validPayloads = false;
        if (!validPayloads && !observations && !snapshot_) return passSet(settings, count, original);
        if (targetFilter_) {
            bool anyTarget = false;
            for (uint32_t i = 0; i < count && !anyTarget; ++i) anyTarget = targetFilter_(settings[i].sourceID, context_);
            if (!anyTarget) return passSet(settings, count, original);
        }

        std::vector<SetPlan> plans;
        try {
            plans.resize(count);
            for (uint32_t i = 0; i < count; ++i) {
                plans[i].tracked = !targetFilter_ || targetFilter_(settings[i].sourceID, context_);
                if (validPayloads && plans[i].tracked && provider_)
                    plans[i].replacement = provider_(settings[i].sourceID, settings[i].pMediaMemory, settings[i].uMediaSize, context_);
            }
        } catch (const std::bad_alloc&) {
            return failSetAllocation();
        }

        std::lock_guard<std::mutex> operation(operations_);
        ++stats_.setCalls;
        const uint64_t epoch = ++epoch_;
        try {
            // Reserve all successful-Set records before publishing any payload
            // to native. This includes unknown, already-PC and disabled media.
            for (uint32_t i = 0; i < count; ++i) {
                if (!plans[i].tracked) continue;
                auto& ledger = live_[Key{settings[i].sourceID, settings[i].pMediaMemory}];
                if (ledger.scratchEpoch != epoch) { ledger.scratchEpoch = epoch; ledger.scratch = 0; }
                ++ledger.scratch;
                plans[i].ledger = &ledger;
            }
            for (auto& plan : plans) {
                if (!plan.ledger || !plan.ledger->scratch) continue;
                plan.ledger->identities.reserve(plan.ledger->identities.size() + plan.ledger->scratch);
                plan.ledger->scratch = 0;
            }
        } catch (const std::bad_alloc&) {
            ++stats_.allocationRejects;
            collectEmptyLedgers();
            return 52;
        }
        std::vector<SourceSettings> copy;
        size_t translated = 0;
        for (uint32_t i = 0; i < count; ++i) {
            const auto& replacement = plans[i].replacement;
            if (!replacement.bytes || !replacement.size) continue;
            ++stats_.providerMatches;
            // The provider normally rejects already-PC bytes. Retain identity
            // defensively when its result is exactly the input byte sequence.
            if (replacement.size == settings[i].uMediaSize &&
                !std::memcmp(replacement.bytes, settings[i].pMediaMemory, replacement.size)) continue;
            Entry* entry = entryFor(settings[i], replacement);
            if (!entry) continue;
            if (copy.empty()) {
                try { copy.resize(count); }
                catch (const std::bad_alloc&) {
                    ++stats_.allocationRejects;
                    collectEmptyLedgers();
                    return 52;
                }
                std::memcpy(copy.data(), settings, size_t(count) * sizeof(SourceSettings));
            }
            copy[i].pMediaMemory = entry->bytes;
            copy[i].uMediaSize = entry->size;
            ++translated;
        }
        const SourceSettings* effective = translated ? copy.data() : settings;
        std::vector<Group> groups;
        std::unordered_map<GroupKey, size_t, GroupHash> groupIndices;
        if (observations || snapshot_) {
            try {
                groups.reserve(count);
                groupIndices.reserve(count);
                // Include every older destination for each original key, not
                // just this Set's chosen pointer: pending nodes may disappear
                // asynchronously between calls, including before address reuse.
                if (snapshot_) groupLiveDestinations(settings, count, groups, groupIndices);
                for (uint32_t i = 0; i < count; ++i) {
                    if (!plans[i].ledger) continue;
                    plans[i].group = groupFor(groups, groupIndices, plans[i].ledger, settings[i].sourceID,
                                             effective[i].pMediaMemory);
                }
                if (snapshot_ && !reconcileSnapshots(groups, true)) { collectEmptyLedgers(); return 2; }
            } catch (const std::bad_alloc&) {
                ++stats_.allocationRejects;
                collectEmptyLedgers();
                return 52;
            }
        }
        stats_.setEntriesTranslated += translated;
        const int result = original(effective, count);
        if (result == 1) {
            for (uint32_t i = 0; i < count; ++i) {
                if (!plans[i].ledger) continue;
                plans[i].ledger->identities.push_back({effective[i].pMediaMemory, effective[i].uMediaSize});
                ++stats_.activeRegistrations;
            }
        }
        if (snapshot_) {
            // Set rollback can remove an older node even on native failure.
            // Inexact post-call reads retain identities; the next pre-call read
            // must be exact before another operation may use that ledger.
            reconcileSnapshots(groups, false);
        } else if (result != 1 && observations) {
            for (uint32_t i = 0; i < count; ++i) {
                if (!plans[i].ledger || !observations[i].sequence) continue;
                auto& group = groups[plans[i].group];
                if (observations[i].sequence >= group.remaining.sequence) group.remaining = observations[i];
            }
            for (auto& group : groups)
                if (group.remaining.sequence && group.remaining.exact)
                    trimTo(*group.ledger, group.bytes, group.remaining.count);
        }
        collectEmptyLedgers();
        return result;
    }

    // A Snapshot is authoritative for native retry and asynchronous removal.
    // A per-call observer also supports exact two-pass retry accounting.
    // Legacy callers consume one identity per input on result1 and retain all
    // identities on99; they cannot detect extra removals in a native retry.
    int unset(const SourceSettings* settings, uint32_t count, Original original, const Remaining* observations = nullptr) {
        if (!original) return 2;
        std::lock_guard<std::mutex> operation(operations_);
        ++stats_.unsetCalls;
        if (!settings || !count) return original(settings, count);
        bool anyLive = false;
        for (uint32_t i = 0; i < count && !anyLive; ++i)
            anyLive = live_.find(Key{settings[i].sourceID, settings[i].pMediaMemory}) != live_.end();
        if (!anyLive) return original(settings, count);
        std::vector<SourceSettings> copy;
        std::vector<Selection> selections;
        std::vector<Group> groups;
        std::unordered_map<GroupKey, size_t, GroupHash> groupIndices;
        size_t translated = 0;
        const uint64_t epoch = ++epoch_;
        try {
            if (snapshot_) {
                groups.reserve(count);
                groupIndices.reserve(count);
                groupLiveDestinations(settings, count, groups, groupIndices);
                if (!reconcileSnapshots(groups, true)) { collectEmptyLedgers(); return 2; }
            }
            selections.resize(count);
            if (observations && !snapshot_) { groups.reserve(count); groupIndices.reserve(count); }
            for (uint32_t i = 0; i < count; ++i) {
                auto found = live_.find(Key{settings[i].sourceID, settings[i].pMediaMemory});
                if (found == live_.end()) continue;
                auto& ledger = found->second;
                if (ledger.scratchEpoch != epoch) { ledger.scratchEpoch = epoch; ledger.scratch = 0; }
                if (ledger.scratch >= ledger.identities.size()) continue;
                const size_t index = ledger.identities.size() - 1 - ledger.scratch++;
                const auto identity = ledger.identities[index];
                selections[i] = {&ledger, index, 0};
                if (observations || snapshot_)
                    selections[i].group = groupFor(groups, groupIndices, &ledger, settings[i].sourceID, identity.bytes);
                if (identity.bytes == settings[i].pMediaMemory) continue;
                if (copy.empty()) {
                    copy.resize(count);
                    std::memcpy(copy.data(), settings, size_t(count) * sizeof(SourceSettings));
                }
                copy[i].pMediaMemory = identity.bytes;
                copy[i].uMediaSize = identity.size; // Native compares id/pointer, never size.
                ++translated;
            }
        } catch (const std::bad_alloc&) {
            ++stats_.allocationRejects;
            collectEmptyLedgers();
            return 52;
        }
        stats_.unsetEntriesTranslated += translated;
        const int result = original(translated ? copy.data() : settings, count);
        if (snapshot_) {
            // Aggregate errors and busy99 can still release some native nodes.
            reconcileSnapshots(groups, false);
        } else if ((result == 1 || result == 99) && observations) {
            for (uint32_t i = 0; i < count; ++i) {
                if (!selections[i].ledger) continue;
                auto& group = groups[selections[i].group];
                if (observations[i].sequence >= group.remaining.sequence) group.remaining = observations[i];
            }
            for (auto& group : groups)
                if (group.remaining.exact) trimTo(*group.ledger, group.bytes, group.remaining.count);
        } else if (result == 1) {
            // Each key's selections are in descending index order, so erasing
            // an earlier selection never shifts a later selection's index.
            for (const auto& selection : selections) {
                if (!selection.ledger) continue;
                selection.ledger->identities.erase(selection.ledger->identities.begin() + selection.index);
                --stats_.activeRegistrations;
            }
        }
        collectEmptyLedgers();
        return result;
    }
};
} // namespace ufrpcmedia
