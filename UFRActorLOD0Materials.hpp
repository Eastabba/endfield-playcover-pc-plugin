// Material classification and restoration policy for LOD0 upgrades.
#pragma once

#include "UFRActorLOD0.hpp"
#include "UFRActorLOD0Index.hpp"

#include <algorithm>
#include <iterator>
#include <vector>

namespace UFRActorLOD0 {

// Lifecycle states preserve the native material until an upgrade is verified.
enum class MaterialState { Idle, Loading, Applied, Restoring, Restored, Retained, Skipped };
enum class MaterialAction { Hold, Start, Poll, Restore };
enum class MaterialDisposition {
    Upgrade,
    NativeEquivalent,
    NativeUnverified,
    Vfx,
    VfxInstance,
    Instance,
    Unknown
};
enum class MaterialSlotRole { Primary, VerifiedExtraPass };
enum class MaterialRestoreResult { Unchanged, Changed, Conflict };

// Compute the next main-thread action without mutating the state machine.
inline MaterialAction NextMaterialAction(MaterialState state, bool enabled, bool retrySkipped = false)
{
    if (state == MaterialState::Restoring ||
        (!enabled && (state == MaterialState::Loading || state == MaterialState::Applied)))
        return MaterialAction::Restore;
    if (!enabled) return MaterialAction::Hold;
    if (state == MaterialState::Idle || state == MaterialState::Restored ||
        (state == MaterialState::Skipped && retrySkipped))
        return MaterialAction::Start;
    if (state == MaterialState::Loading) return MaterialAction::Poll;
    return MaterialAction::Hold;
}

inline const MaterialIndexEntry* FindLOD0Material(std::string_view original)
{
    const auto key = LowerASCII(original);
    const auto it = std::lower_bound(std::begin(LOD0MaterialIndex), std::end(LOD0MaterialIndex), key,
        [](const MaterialIndexEntry& row, std::string_view name) { return row.lodMaterialName < name; });
    return it != std::end(LOD0MaterialIndex) && it->lodMaterialName == key ? it : nullptr;
}

inline bool StartsWith(std::string_view value, std::string_view prefix)
{
    return value.size() >= prefix.size() && value.compare(0, prefix.size(), prefix) == 0;
}

inline bool EndsWith(std::string_view value, std::string_view suffix)
{
    return value.size() >= suffix.size() &&
        value.compare(value.size() - suffix.size(), suffix.size(), suffix) == 0;
}

inline bool IsVFXMaterial(std::string_view original)
{
    const auto key = LowerASCII(original);
    return StartsWith(key, "m_fx_") || StartsWith(key, "m_fxgp_");
}

inline bool IsVFXInstanceMaterial(std::string_view original)
{
    return EndsWith(LowerASCII(original), "_vfxinstance");
}

inline bool IsNativeMaterialCandidate(std::string_view original)
{
    const auto key = LowerASCII(original);
    return (StartsWith(key, "m_actor_") && !StartsWith(key, "m_actor_lod_")) ||
           StartsWith(key, "m_hairshadow_common_") || StartsWith(key, "m_eyeshadow_common_") ||
           StartsWith(key, "m_eyewhiteshadow_common_");
}

inline std::string_view MaterialDispositionName(MaterialDisposition disposition)
{
    switch (disposition) {
        case MaterialDisposition::Upgrade: return "upgrade";
        case MaterialDisposition::NativeEquivalent: return "native-equivalent";
        case MaterialDisposition::NativeUnverified: return "native-unverified";
        case MaterialDisposition::Vfx: return "vfx";
        case MaterialDisposition::VfxInstance: return "vfx-instance";
        case MaterialDisposition::Instance: return "instance";
        case MaterialDisposition::Unknown: return "unknown";
    }
    return "unknown";
}

inline bool IsTransientMaterialSlotConflict(int subMeshCount, size_t slotCount, std::string_view primaryMaterial)
{
    return subMeshCount == 1 && slotCount > 1 && FindLOD0Material(primaryMaterial) != nullptr;
}

inline bool IsMaterialInstance(std::string_view original)
{
    constexpr std::string_view suffix = " (instance)";
    const auto key = LowerASCII(original);
    return key.size() >= suffix.size() && key.compare(key.size() - suffix.size(), suffix.size(), suffix) == 0;
}

inline MaterialDisposition ClassifyMaterial(std::string_view original)
{
    if (FindLOD0Material(original)) return MaterialDisposition::Upgrade;
    if (IsMaterialInstance(original)) return MaterialDisposition::Instance;
    if (IsVFXInstanceMaterial(original)) return MaterialDisposition::VfxInstance;
    if (IsVFXMaterial(original)) return MaterialDisposition::Vfx;
    // A matching ordinary-material name is not proof of property equivalence.
    if (IsNativeMaterialCandidate(original)) return MaterialDisposition::NativeUnverified;
    return MaterialDisposition::Unknown;
}

inline bool UseHairPass(const MaterialIndexEntry& entry, std::string_view mesh, int subMeshCount)
{
    return subMeshCount == 1 && !entry.extraMaterialPath.empty() && entry.extraMesh == mesh;
}

inline bool CanAppendVerifiedExtraPass(const MaterialIndexEntry& entry, std::string_view mesh,
                                       int subMeshCount, size_t slotCount)
{
    return slotCount == 1 && UseHairPass(entry, mesh, subMeshCount);
}

inline bool IsAmbiguousIndexedMaterialLayout(int subMeshCount, size_t slotCount,
                                             bool hasIndexedMaterial)
{
    return hasIndexedMaterial && slotCount > 1 &&
        slotCount != static_cast<size_t>(subMeshCount);
}

inline bool AcceptMaterialShader(MaterialSlotRole role, bool originalShaderLive,
                                 bool targetShaderLive, bool sameShader)
{
    return targetShaderLive &&
        (role == MaterialSlotRole::VerifiedExtraPass || (originalShaderLive && sameShader));
}

template <typename Material>
struct WrittenMaterialSlot {
    Material asset{};
    size_t sourceIndex = 0;
    MaterialSlotRole role = MaterialSlotRole::Primary;
};

template <typename Material>
MaterialRestoreResult RestoreOwnedMaterialSlots(
    const Material* current, size_t count, const Material* original,
    const std::vector<WrittenMaterialSlot<Material>>& written, std::vector<Material>& restored)
{
    restored.clear();
    restored.reserve(count);
    bool changed = false;
    for (size_t i = 0; i < count; ++i) {
        const auto value = current[i];
        if (value && i < written.size() && value == written[i].asset) {
            changed = true;
            if (written[i].role == MaterialSlotRole::Primary)
                restored.push_back(original[written[i].sourceIndex]);
            continue;
        }
        // A material in a different slot may be an explicit assignment by
        // Unity. Keep its lease until the renderer stops referencing it.
        if (value && std::any_of(written.begin(), written.end(), [value](const auto& slot) {
                return slot.asset == value;
            }))
            return MaterialRestoreResult::Conflict;
        restored.push_back(value);
    }
    return changed ? MaterialRestoreResult::Changed : MaterialRestoreResult::Unchanged;
}

} // namespace UFRActorLOD0
