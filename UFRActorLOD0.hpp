// Actor and monster LOD0 selection, naming, and index lookup primitives.
#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace UFRActorLOD0 {

// Select which verified actor families may use the LOD0 material path.
enum class Mode { Off, Actors, ActorsAndMonsters };
enum class Kind { Actor, Monster };

inline bool Enables(Mode mode, Kind kind)
{
    return mode == Mode::ActorsAndMonsters || (mode == Mode::Actors && kind == Kind::Actor);
}

// Normalized mesh identity used to map a source mesh to its LOD0 sibling.
struct MeshName {
    Kind kind;
    std::string stem;
    int level;

    std::string AtLevel(int lod) const { return stem + "_lod" + char('0' + lod); }
};

inline std::string LowerASCII(std::string_view name)
{
    std::string key(name);
    for (char& c : key) {
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    }
    return key;
}

inline std::optional<MeshName> ParseMeshName(std::string_view name)
{
    std::string key = LowerASCII(name);
    std::string_view body(key);
    if (body.substr(0, 3) == "sk_") body.remove_prefix(3);
    else if (body.substr(0, 2) == "s_") body.remove_prefix(2);
    const auto prefix = body.substr(0, body.find('_'));
    if (prefix != "actor" && prefix != "monster") return std::nullopt;
    if (body.size() <= prefix.size() + 6 || key.substr(key.size() - 5, 4) != "_lod" ||
        key.back() < '0' || key.back() > '3') return std::nullopt;
    const auto part = body.substr(prefix.size() + 1, body.size() - prefix.size() - 6);
    if (part.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") != std::string_view::npos)
        return std::nullopt;
    return MeshName{prefix == "actor" ? Kind::Actor : Kind::Monster,
                    key.substr(0, key.size() - 5), key.back() - '0'};
}

using Matrix = std::array<float, 16>;
using MatrixKey = std::array<uint32_t, 16>;
using Bone = uintptr_t;
using BoneHash = uint32_t;

inline constexpr uint32_t BonePathCRC32(std::string_view path) noexcept
{
    uint32_t crc = 0xffffffffu;
    for (unsigned char byte : path) {
        crc ^= byte;
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return crc ^ 0xffffffffu;
}

enum class BoneScope : size_t { Local = 0, Sibling = 1, Hierarchy = 2 };

class BoneHashBindings {
    struct Entry {
        Bone bone;
        bool conflict;
    };
    std::unordered_map<BoneHash, Entry> entries;

public:
    bool Add(BoneHash hash, Bone bone)
    {
        if (!bone) return false;
        auto [entry, inserted] = entries.try_emplace(hash, Entry{bone, false});
        if (inserted) return true;
        if (entry->second.conflict) return false;
        if (entry->second.bone != bone) {
            entry->second.conflict = true;
            return false;
        }
        return true;
    }

    bool Empty() const noexcept { return entries.empty(); }

    std::optional<Bone> Find(uint32_t hash) const
    {
        const auto found = entries.find(hash);
        if (found == entries.end()) return std::nullopt;
        if (found->second.conflict) return Bone(0);
        return found->second.bone;
    }
};

inline const char* BoneHashLookupError(BoneScope scope, std::optional<Bone> match) noexcept
{
    if (match && *match) return nullptr;
    const bool missing = !match.has_value();
    switch (scope) {
        case BoneScope::Local:
            return missing ? "missing-local-hash" : "ambiguous-local-hash";
        case BoneScope::Sibling:
            return missing ? "missing-sibling-hash" : "ambiguous-sibling-hash";
        case BoneScope::Hierarchy:
            return missing ? "missing-hierarchy-hash" : "ambiguous-hierarchy-hash";
    }
    return nullptr;
}

inline std::optional<MatrixKey> ExactKey(const Matrix& matrix)
{
    MatrixKey key{};
    for (size_t i = 0; i < matrix.size(); ++i) {
        const float cell = matrix[i];
        if (!std::isfinite(cell)) return std::nullopt;
        std::memcpy(&key[i], &cell, sizeof(cell));
    }
    return key;
}

struct MatrixHash {
    size_t operator()(const MatrixKey& key) const noexcept
    {
        size_t hash = 2166136261u;
        for (uint32_t word : key) hash = (hash ^ word) * 16777619u;
        return hash;
    }
};

class Bindposes {
    struct Match {
        Matrix matrix;
        Bone bone;
        bool conflict = false;
    };
    static constexpr float Tolerance = 1e-4f;
    std::unordered_map<MatrixKey, Match, MatrixHash> entries;

    static bool WithinTolerance(const Matrix& lhs, const Matrix& rhs)
    {
        for (size_t i = 0; i < lhs.size(); ++i) {
            if (std::abs(lhs[i] - rhs[i]) > Tolerance) return false;
        }
        return true;
    }

public:
    bool Add(const std::vector<Matrix>& matrices, const std::vector<Bone>& bones)
    {
        if (matrices.empty() || matrices.size() != bones.size()) return false;
        std::vector<MatrixKey> keys;
        keys.reserve(matrices.size());
        for (const auto& matrix : matrices) {
            const auto key = ExactKey(matrix);
            if (!key) return false;
            keys.push_back(*key);
        }
        for (size_t i = 0; i < keys.size(); ++i) {
            if (!bones[i]) continue;
            auto [entry, inserted] = entries.try_emplace(keys[i], Match{matrices[i], bones[i]});
            if (!inserted && entry->second.bone != bones[i]) entry->second.conflict = true;
        }
        return true;
    }

    std::optional<Bone> Find(const MatrixKey& key) const
    {
        const auto found = entries.find(key);
        if (found == entries.end()) return std::nullopt;
        return found->second.conflict ? Bone(0) : found->second.bone;
    }

    std::optional<Bone> FindWithinTolerance(const Matrix& matrix) const
    {
        std::optional<Bone> match;
        for (const auto& item : entries) {
            const Match& entry = item.second;
            if (!WithinTolerance(matrix, entry.matrix)) continue;
            if (entry.conflict) return Bone(0);
            if (!match) match = entry.bone;
            else if (*match != entry.bone) return Bone(0);
        }
        return match;
    }
};

struct Remap {
    std::vector<Bone> bones;
    const char* error = nullptr;
    size_t failedIndex = 0;
    size_t localMatches = 0;
    size_t siblingMatches = 0;
    size_t hierarchyMatches = 0;
};

inline Remap MatchBoneHashes(const std::vector<BoneHash>& target,
                             const BoneHashBindings& local,
                             const BoneHashBindings& sibling,
                             const BoneHashBindings& hierarchy)
{
    if (target.empty()) return {{}, "empty-lod0-hashes"};
    Remap result;
    result.bones.reserve(target.size());
    for (size_t i = 0; i < target.size(); ++i) {
        auto match = local.Find(target[i]);
        BoneScope scope = BoneScope::Local;
        if (!match) {
            match = sibling.Find(target[i]);
            scope = BoneScope::Sibling;
        }
        if (!match) {
            match = hierarchy.Find(target[i]);
            scope = BoneScope::Hierarchy;
        }
        if (!match) return {{}, BoneHashLookupError(scope, std::nullopt), i};
        if (!*match) return {{}, BoneHashLookupError(scope, match), i};
        result.bones.push_back(*match);
        if (scope == BoneScope::Local) ++result.localMatches;
        else if (scope == BoneScope::Sibling) ++result.siblingMatches;
        else ++result.hierarchyMatches;
    }
    return result;
}

enum class PartRetry { None, Rediscover, Reload };

inline PartRetry NextPartRetry(bool meshChanged, std::optional<size_t> missingAtRevision,
                               size_t siblingRevision, bool alreadyRetried, bool retryDue)
{
    if (meshChanged) return PartRetry::Rediscover;
    if (missingAtRevision && (*missingAtRevision != siblingRevision || (!alreadyRetried && retryDue)))
        return PartRetry::Reload;
    return PartRetry::None;
}

inline Remap MatchBones(const std::vector<Matrix>& target, const Bindposes& local,
                        const Bindposes& siblings, bool exactOnly = false)
{
    if (target.empty()) return {{}, "empty-lod0-bindposes"};
    Remap result;
    result.bones.reserve(target.size());
    for (size_t i = 0; i < target.size(); ++i) {
        const auto key = ExactKey(target[i]);
        if (!key) return {{}, "nonfinite-lod0-bindpose", i};

        auto match = local.Find(*key);
        bool fromLocal = match.has_value();
        if (!match) match = siblings.Find(*key);
        if (!match && !exactOnly) {
            match = local.FindWithinTolerance(target[i]);
            fromLocal = match.has_value();
            if (!match) match = siblings.FindWithinTolerance(target[i]);
        }
        if (!match) return {{}, "missing-bindpose", i};
        if (!*match) return {{}, fromLocal ? "ambiguous-local-bindpose" : "ambiguous-sibling-bindpose", i};
        result.bones.push_back(*match);
        if (fromLocal) ++result.localMatches;
        else ++result.siblingMatches;
    }
    return result;
}

using Thresholds = std::array<float, 3>;
inline constexpr Thresholds MobileThresholds{0.50f, 0.20f, 0.02f};
inline constexpr Thresholds AdditionalLOD0Thresholds{0.40f, 0.10f, 0.01f};
inline constexpr Thresholds RestoredLOD0Thresholds{0.10f, 0.02f, 0.01f};

inline bool MatchesThresholdLayout(const Thresholds& baseline, const Thresholds& expected)
{
    for (size_t i = 0; i < MobileThresholds.size(); ++i) {
        if (!std::isfinite(baseline[i]) || std::abs(baseline[i] - expected[i]) > 0.00001f)
            return false;
    }
    return true;
}

inline bool IsMobileLayout(const Thresholds& baseline)
{
    return MatchesThresholdLayout(baseline, MobileThresholds);
}

// The nearest renderer is replaced in place. Preserve the other two tier
// memberships and each tier's fade width.
inline std::optional<Thresholds> UpgradedThresholds(const Thresholds& baseline)
{
    if (!IsMobileLayout(baseline) && !MatchesThresholdLayout(baseline, AdditionalLOD0Thresholds))
        return std::nullopt;
    return RestoredLOD0Thresholds;
}

inline std::string LOD0SubAsset(std::string_view lod1)
{
    return std::string(lod1.substr(0, lod1.size() - 1)) + '0';
}

inline std::vector<std::string> TemplateFBXPaths(const MeshName& mesh)
{
    std::string_view entity(mesh.stem);
    if (entity.substr(0, 3) == "sk_") entity.remove_prefix(3);
    else if (entity.substr(0, 2) == "s_") entity.remove_prefix(2);
    const std::string_view prefix = mesh.kind == Kind::Actor ? "actor_" : "monster_";
    entity.remove_prefix(prefix.size());
    std::vector<std::string> paths;
    constexpr std::string_view root = "assets/beyond/arts/entity/";
    if (mesh.kind == Kind::Actor) {
        const size_t partNumber = entity.rfind('_');
        if (partNumber == std::string_view::npos || partNumber + 3 != entity.size() ||
            entity.substr(partNumber + 1).find_first_not_of("0123456789") != std::string_view::npos)
            return {};
        const size_t part = entity.substr(0, partNumber).rfind('_');
        if (part == std::string_view::npos || part == 0) return {};
        entity = entity.substr(0, part);
        for (const char* directory : {"girl", "lady", "gentleman", "boy", "loli", "panda",
                                      "kids", "strong", "littleboy", "tallmale", "grand", "fatty"}) {
            paths.push_back(std::string(root) + "actor/" + directory + "/" + std::string(entity) +
                            "/models/sk_actor_" + std::string(entity) + "_01.fbx");
        }
    } else {
        const size_t categoryEnd = entity.find('_');
        const auto category = entity.substr(0, categoryEnd);
        const bool categorized = categoryEnd != std::string_view::npos &&
            (category == "enemy" || category == "elite" || category == "boss");
        auto name = categorized ? entity.substr(categoryEnd + 1) : entity;
        for (size_t separator = name.find('_'); separator != std::string_view::npos;
             separator = name.find('_', separator + 1)) {
            const auto tokenEnd = name.find('_', separator + 1);
            const auto token = name.substr(separator + 1, tokenEnd - separator - 1);
            constexpr std::string_view digits = "0123456789";
            if (token == "cloth" || token == "body" || token == "weapon" || token == "hair" ||
                (token.size() >= 2 && token.substr(0, 2).find_first_not_of(digits) == std::string_view::npos &&
                 (token.size() == 2 || (token.size() == 3 && token.back() >= 'a' && token.back() <= 'z')))) {
                name = name.substr(0, separator);
                break;
            }
        }
        for (const std::string_view directory : {"enemy", "elite", "boss"}) {
            if (categorized && directory != category) continue;
            for (const char* variant : {"01", "02", "03", "04"}) {
                paths.push_back(std::string(root) + "monster/" + std::string(directory) + "/" +
                                std::string(name) + "/models/sk_monster_" + std::string(directory) +
                                "_" + std::string(name) + "_" + variant + ".fbx");
            }
        }
    }
    return paths;
}

inline std::string PrefabObjectName(std::string_view objectName)
{
    std::string name = LowerASCII(objectName);
    constexpr std::string_view clone = "(clone)";
    if (name.size() >= clone.size() && name.compare(name.size() - clone.size(), clone.size(), clone) == 0)
        name.resize(name.size() - clone.size());
    while (!name.empty() && name.back() == ' ') name.pop_back();
    return name;
}

inline bool MatchesModelName(std::string_view objectName, std::string_view path)
{
    const auto leaf = path.substr(path.rfind('/') + 1);
    return objectName == leaf || objectName == leaf.substr(0, leaf.size() - 4);
}

struct VariantEvidence {
    bool lowerMesh;
    bool prefabVariant;
};

inline std::optional<size_t> SelectFBXVariant(const std::vector<VariantEvidence>& evidence)
{
    size_t lowerCount = 0, prefabCount = 0;
    size_t lower = 0, prefab = 0;
    for (size_t i = 0; i < evidence.size(); ++i) {
        if (!evidence[i].lowerMesh) continue;
        lower = i;
        ++lowerCount;
        if (evidence[i].prefabVariant) {
            prefab = i;
            ++prefabCount;
        }
    }
    if (prefabCount == 1) return prefab;
    if (prefabCount == 0 && lowerCount == 1) return lower;
    return std::nullopt;
}

enum class GroupAction { Hold, Upgrade, Restore, Forget };
enum class LoadAction { Wait, Ready, Failed, TimedOut };

inline LoadAction NextLoadAction(std::optional<bool> valid, std::optional<bool> error,
                                 std::optional<bool> done, bool expired)
{
    if (valid != true || error != false || !done.has_value()) return LoadAction::Failed;
    if (*done) return LoadAction::Ready;
    return expired ? LoadAction::TimedOut : LoadAction::Wait;
}

inline GroupAction NextAction(Mode mode, Kind kind, bool patched, bool live)
{
    if (!live) return GroupAction::Forget;
    if (patched) return Enables(mode, kind) ? GroupAction::Hold : GroupAction::Restore;
    return Enables(mode, kind) ? GroupAction::Upgrade : GroupAction::Hold;
}

} // namespace UFRActorLOD0

