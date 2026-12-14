#include "../UFRActorLOD0.hpp"
#include "../UFRActorLOD0Index.hpp"
#include "../UFRActorLOD0Materials.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <limits>
#include <string_view>

using namespace UFRActorLOD0;

static void TestMaterials()
{
    const auto* hair = FindLOD0Material("M_actor_lod_endminf_hair_01");
    assert(hair && hair->fullMaterialPath ==
           "assets/beyond/arts/entity/actor/girl/endminf/materials/m_actor_endminf_hair_01.mat");
    assert(hair->extraMaterialPath ==
           "assets/beyond/arts/entity/actor/girl/endminf/materials/m_actor_endminf_hairt_01.mat");
    assert(UseHairPass(*hair, "s_actor_endminf_hair_01_lod0", 1));
    assert(!UseHairPass(*hair, "s_actor_endminf_hair_01_lod0", 2));
    assert(!UseHairPass(*hair, "s_actor_endminf_hair_02_lod0", 1));
    assert(CanAppendVerifiedExtraPass(*hair, "s_actor_endminf_hair_01_lod0", 1, 1));
    assert(!CanAppendVerifiedExtraPass(*hair, "s_actor_endminf_hair_01_lod0", 1, 2));
    assert(!CanAppendVerifiedExtraPass(*hair, "s_actor_endminf_hair_01_lod0", 2, 1));
    assert(IsAmbiguousIndexedMaterialLayout(1, 3, true));
    assert(IsAmbiguousIndexedMaterialLayout(2, 3, true));
    assert(!IsAmbiguousIndexedMaterialLayout(2, 2, true));
    assert(!IsAmbiguousIndexedMaterialLayout(2, 3, false));
    assert(!FindLOD0Material("M_actor_lod_endminf_hair_01 (Instance)"));
    assert(IsMaterialInstance("M_actor_lod_endminf_hair_01 (Instance)"));
    assert(!FindLOD0Material("M_actor_endminf_hair_01"));
    assert(std::is_sorted(std::begin(LOD0MaterialIndex), std::end(LOD0MaterialIndex),
        [](const auto& left, const auto& right) { return left.lodMaterialName < right.lodMaterialName; }));

    assert(IsTransientMaterialSlotConflict(1, 2, "M_actor_lod_pograni_cloth_02"));
    assert(!IsTransientMaterialSlotConflict(2, 2, "M_actor_lod_pograni_cloth_02"));
    assert(!IsTransientMaterialSlotConflict(1, 1, "M_actor_lod_pograni_cloth_02"));
    assert(!IsTransientMaterialSlotConflict(1, 2, "M_eyewhiteshadow_common_01"));
    assert(!IsTransientMaterialSlotConflict(1, 2, "M_actor_pograni_cloth_02"));

    assert(ClassifyMaterial("M_actor_lod_liino_face_01") == MaterialDisposition::Upgrade);
    assert(ClassifyMaterial("M_actor_lod_typhoea_face_01") == MaterialDisposition::Upgrade);
    assert(ClassifyMaterial("M_actor_liino_iris_01") ==
           MaterialDisposition::NativeUnverified);
    assert(ClassifyMaterial("M_eyewhiteshadow_common_01") ==
           MaterialDisposition::NativeUnverified);
    assert(ClassifyMaterial("M_fx_liino_toppotential_01_1") == MaterialDisposition::Vfx);
    assert(ClassifyMaterial("M_fxgp_common_teleport_01_end_asset_2_1_low") ==
           MaterialDisposition::Vfx);
    assert(ClassifyMaterial("M_actor_lod_liino_face_01_VFXInstance") ==
           MaterialDisposition::VfxInstance);
    assert(ClassifyMaterial("M_actor_lod_liino_face_01 (Instance)") ==
           MaterialDisposition::Instance);
    assert(ClassifyMaterial("M_unverified_example") == MaterialDisposition::Unknown);

    assert(AcceptMaterialShader(MaterialSlotRole::Primary, true, true, true));
    assert(!AcceptMaterialShader(MaterialSlotRole::Primary, true, true, false));
    assert(!AcceptMaterialShader(MaterialSlotRole::Primary, false, true, true));
    assert(AcceptMaterialShader(MaterialSlotRole::VerifiedExtraPass, false, true, false));
    assert(!AcceptMaterialShader(MaterialSlotRole::VerifiedExtraPass, true, false, false));
    const std::vector<WrittenMaterialSlot<int>> hairWrite = {
        {2, 0, MaterialSlotRole::Primary}, {3, 0, MaterialSlotRole::VerifiedExtraPass},
    };
    const int originalHair[] = {1};
    std::vector<int> restored;
    auto restoreHair = [&](std::initializer_list<int> current) {
        return RestoreOwnedMaterialSlots(current.begin(), current.size(), originalHair, hairWrite, restored);
    };
    assert(restoreHair({2, 3}) == MaterialRestoreResult::Changed &&
           restored == std::vector<int>({1}));
    assert(restoreHair({2, 4}) == MaterialRestoreResult::Changed &&
           restored == std::vector<int>({1, 4}));
    assert(restoreHair({4, 3}) == MaterialRestoreResult::Changed &&
           restored == std::vector<int>({4}));
    assert(restoreHair({2, 3, 4}) == MaterialRestoreResult::Changed &&
           restored == std::vector<int>({1, 4}));
    assert(restoreHair({4, 5}) == MaterialRestoreResult::Unchanged &&
           restored == std::vector<int>({4, 5}));
    assert(restoreHair({2, 4, 3}) == MaterialRestoreResult::Conflict);

    const std::vector<WrittenMaterialSlot<int>> browWrite = {{}, {2, 1, MaterialSlotRole::Primary}};
    const int originalBrow[] = {5, 1};
    const int currentBrow[] = {4, 2};
    assert(RestoreOwnedMaterialSlots(currentBrow, 2, originalBrow, browWrite, restored) ==
           MaterialRestoreResult::Changed && restored == std::vector<int>({4, 1}));

    const std::array<std::string_view, 63> evidenceSlots = {
        "M_hairshadow_common_06",
        "M_actor_liino_brow_01", "M_actor_lod_liino_face_01",
        "M_fx_liino_toppotential_01_2_01", "M_fx_liino_toppotential_01_2_02",
        "M_fx_liino_toppotential_01_2_03",
        "M_actor_liino_iris_01",
        "M_fx_liino_toppotential_01_3_01", "M_fx_liino_toppotential_01_3_02",
        "M_eyeshadow_common_05", "M_eyewhiteshadow_common_01",
        "M_fx_liino_toppotential_01_5_01",
        "M_fx_liino_toppotential_01_1",
        "M_fx_liino_toppotential_01_3_01", "M_fx_liino_toppotential_01_4_02",
        "M_fx_lizhiyan_toppotential_01_1",
        "M_actor_lizhiyan_iris_01",
        "M_actor_lizhiyan_cloth_07_01", "M_actor_lizhiyan_cloth_07_03",
        "M_fx_lizhiyan_toppotential_01_3",
        "M_actor_lizhiyan_brow_01",
        "M_hairshadow_common_06",
        "M_eyewhiteshadow_common_01", "M_eyeshadow_common_03",
        "M_fx_lizhiyan_toppotential_01_2",
        "M_actor_lod_lizhiyan_face_01_VFXInstance",
        "M_actor_lizhiyan_cloth_08_01", "M_actor_lizhiyan_cloth_08_02",
        "M_fx_minghe_toppotential_01_2",
        "M_hairshadow_common_05",
        "M_actor_minghe_eyebrow_01",
        "M_eyewhiteshadow_common_01", "M_eyeshadow_common_03",
        "M_fx_minghe_toppotential_01_1",
        "M_actor_minghe_iris_01",
        "M_fx_sweetpie_toppotential_xiuzi_01", "M_fx_sweetpie_toppotential_xiuzi_03",
        "M_fx_sweetpie_toppotential_tiepian_01", "M_fx_sweetpie_toppotential_tiepian_02",
        "M_eyewhiteshadow_common_02", "M_eyeshadow_common_04",
        "M_actor_sweetpie_eyebrow_01",
        "M_hairshadow_common_06",
        "M_fx_sweetpie_toppotential_weiba_01", "M_fx_sweetpie_toppotential_weiba_02",
        "M_fxgp_common_teleport_01_end_asset_2_1_low",
        "M_fx_sweetpie_toppotential_weiba_03",
        "M_fxgp_common_teleport_01_end_asset_2_1_low",
        "M_actor_sweetpie_iris_01",
        "M_fx_sweetpie_toppotential_bijia_01",
        "M_actor_lod_sweetpie_face_01_VFXInstance",
        "M_actor_typhoea_iris_01",
        "M_actor_lod_typhoea_face_01", "M_actor_typhoea_brow_01",
        "M_eyewhiteshadow_common_01", "M_eyeshadow_common_05",
        "M_actor_lod_typhoea_face_01_VFXInstance",
        "M_fx_typhoea_toppotential_01_2", "M_fx_typhoea_toppotential_01_3",
        "M_fx_typhoea_toppotential_01_1",
        "M_hairshadow_common_04",
        "M_fx_typhoea_toppotential_01_4", "M_fx_typhoea_toppotential_01_5",
    };
    assert(std::count(evidenceSlots.begin(), evidenceSlots.end(), "M_actor_lod_liino_face_01") == 1);
    assert(std::count(evidenceSlots.begin(), evidenceSlots.end(), "M_actor_lod_typhoea_face_01") == 1);
    size_t upgrades = 0, nativeEquivalent = 0, nativeUnverified = 0, vfx = 0,
        vfxInstances = 0, instances = 0, unknown = 0;
    for (const auto material : evidenceSlots) {
        switch (ClassifyMaterial(material)) {
            case MaterialDisposition::Upgrade: ++upgrades; break;
            case MaterialDisposition::NativeEquivalent: ++nativeEquivalent; break;
            case MaterialDisposition::NativeUnverified: ++nativeUnverified; break;
            case MaterialDisposition::Vfx: ++vfx; break;
            case MaterialDisposition::VfxInstance: ++vfxInstances; break;
            case MaterialDisposition::Instance: ++instances; break;
            case MaterialDisposition::Unknown: ++unknown; break;
        }
    }
    assert(upgrades == 2 && nativeEquivalent == 0 && nativeUnverified == 29);
    assert(vfx == 29 && vfxInstances == 3 && instances == 0 && unknown == 0);

    assert(NextMaterialAction(MaterialState::Idle, false) == MaterialAction::Hold);
    assert(NextMaterialAction(MaterialState::Idle, true) == MaterialAction::Start);
    assert(NextMaterialAction(MaterialState::Loading, true) == MaterialAction::Poll);
    assert(NextMaterialAction(MaterialState::Loading, false) == MaterialAction::Restore);
    assert(NextMaterialAction(MaterialState::Applied, true) == MaterialAction::Hold);
    assert(NextMaterialAction(MaterialState::Applied, false) == MaterialAction::Restore);
    assert(NextMaterialAction(MaterialState::Restoring, true) == MaterialAction::Restore);
    assert(NextMaterialAction(MaterialState::Restored, true) == MaterialAction::Start);
    assert(NextMaterialAction(MaterialState::Retained, true) == MaterialAction::Hold);
    assert(NextMaterialAction(MaterialState::Skipped, true) == MaterialAction::Hold);
    assert(NextMaterialAction(MaterialState::Skipped, true, true) == MaterialAction::Start);
    assert(NextMaterialAction(MaterialState::Skipped, false, true) == MaterialAction::Hold);
}

static_assert(BonePathCRC32("") == 0x00000000u);
static_assert(BonePathCRC32("123456789") == 0xcbf43926u);
static_assert(BonePathCRC32("The quick brown fox jumps over the lazy dog") == 0x414fa339u);

static Matrix Pose(float translation)
{
    return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, translation, 0, 0, 1};
}

int main()
{
    TestMaterials();
    const std::array<unsigned char, 5> binaryCrc{0x00, 0xff, 0x10, 0x80, '9'};
    assert(BonePathCRC32(std::string_view(reinterpret_cast<const char*>(binaryCrc.data()),
                                         binaryCrc.size())) == 0x608742dfu);

    BoneHashBindings localHash;
    assert(localHash.Empty());
    assert(!localHash.Find(0));
    assert(localHash.Add(0, 101));
    assert(localHash.Add(7, 102));
    assert(localHash.Add(7, 102));
    assert(*localHash.Find(0) == 101);
    assert(!localHash.Add(7, 103));
    assert(*localHash.Find(7) == 0);
    assert(!localHash.Add(7, 102));
    assert(!localHash.Add(8, 0));
    assert(!localHash.Find(8));

    BoneHashBindings layerLocal, layerSibling, layerHierarchy;
    assert(layerLocal.Add(21, 301));
    assert(layerSibling.Add(22, 302));
    assert(layerHierarchy.Add(23, 303));
    assert(!layerLocal.Find(99));
    auto remapHashes = MatchBoneHashes({21, 22, 23}, layerLocal, layerSibling, layerHierarchy);
    assert(!remapHashes.error && (remapHashes.bones == std::vector<Bone>{301, 302, 303}));
    assert(remapHashes.localMatches == 1 && remapHashes.siblingMatches == 1 &&
           remapHashes.hierarchyMatches == 1);
    assert(std::string_view(BoneHashLookupError(BoneScope::Local, std::nullopt)) ==
           "missing-local-hash");
    assert(std::string_view(BoneHashLookupError(BoneScope::Sibling, Bone(0))) ==
           "ambiguous-sibling-hash");
    assert(BoneHashLookupError(BoneScope::Hierarchy, Bone(303)) == nullptr);
    remapHashes = MatchBoneHashes({24}, layerLocal, layerSibling, layerHierarchy);
    assert(std::string_view(remapHashes.error) == "missing-hierarchy-hash");
    assert(remapHashes.failedIndex == 0 && remapHashes.bones.empty());

    BoneHashBindings conflictingLocal;
    assert(conflictingLocal.Add(21, 304));
    assert(!conflictingLocal.Add(21, 305));
    assert(*conflictingLocal.Find(21) == 0);
    remapHashes = MatchBoneHashes({21}, conflictingLocal, layerSibling, layerHierarchy);
    assert(std::string_view(remapHashes.error) == "ambiguous-local-hash");
    assert(remapHashes.failedIndex == 0 && remapHashes.bones.empty());

    BoneHashBindings conflictingSibling;
    assert(conflictingSibling.Add(22, 306));
    assert(!conflictingSibling.Add(22, 307));
    remapHashes = MatchBoneHashes({22}, layerLocal, conflictingSibling, layerHierarchy);
    assert(std::string_view(remapHashes.error) == "ambiguous-sibling-hash");

    BoneHashBindings conflictingHierarchy;
    assert(conflictingHierarchy.Add(23, 308));
    assert(!conflictingHierarchy.Add(23, 309));
    remapHashes = MatchBoneHashes({23}, layerLocal, layerSibling, conflictingHierarchy);
    assert(std::string_view(remapHashes.error) == "ambiguous-hierarchy-hash");

    const auto actor = ParseMeshName("S_actor_chen_cloth_01_lod1");
    assert(actor && actor->kind == Kind::Actor && actor->level == 1);
    assert(actor->AtLevel(0) == "s_actor_chen_cloth_01_lod0");
    assert(LOD0SubAsset("S_actor_chen_cloth_01_lod1") == "S_actor_chen_cloth_01_lod0");
    const auto monster = ParseMeshName("s_monster_0101_body_LOD2");
    assert(monster && monster->kind == Kind::Monster && monster->level == 2);
    assert(!ParseMeshName("prop_s_actor_chen_cloth_01_lod1"));
    assert(!ParseMeshName("s_actor_chen_cloth_01_lod10"));
    assert(!ParseMeshName("s_actor__lod1"));

    const auto first = Pose(1), second = Pose(2), third = Pose(3), missing = Pose(4);
    auto signedZero = first;
    signedZero[1] = -0.0f;
    Bindposes local, siblings;
    assert(local.Add({first, second, second}, {101, 102, 102}));
    assert(siblings.Add({first, first, second, third}, {200, 201, 202, 203}));
    auto remap = MatchBones({third, signedZero, second}, local, siblings);
    assert(!remap.error && (remap.bones == std::vector<Bone>{203, 101, 102}));
    assert(remap.localMatches == 2 && remap.siblingMatches == 1);

    Bindposes signedZeroBindings;
    assert(signedZeroBindings.Add({first, signedZero}, {101, 103}));
    remap = MatchBones({signedZero}, signedZeroBindings, {});
    assert(!remap.error && (remap.bones == std::vector<Bone>{103}));

    assert(siblings.Add({third}, {204}));
    remap = MatchBones({first, third}, local, siblings);
    assert(std::string_view(remap.error) == "ambiguous-sibling-bindpose");
    assert(remap.bones.empty() && remap.failedIndex == 1);
    remap = MatchBones({first, missing}, local, siblings);
    assert(std::string_view(remap.error) == "missing-bindpose" && remap.bones.empty());
    assert(local.Add({second}, {110}));
    remap = MatchBones({second}, local, siblings);
    assert(std::string_view(remap.error) == "ambiguous-local-bindpose");
    auto invalid = missing;
    invalid[0] = std::numeric_limits<float>::quiet_NaN();
    assert(!siblings.Add({missing, invalid}, {300, 301}));
    assert(!siblings.Find(*ExactKey(missing)));
    assert(!local.Add({third}, {102, 103}));

    Bindposes nearLocal;
    assert(nearLocal.Add({Pose(10.0f)}, {401}));
    remap = MatchBones({Pose(10.000002f)}, nearLocal, {});
    assert(!remap.error && (remap.bones == std::vector<Bone>{401}));
    assert(remap.localMatches == 1 && remap.siblingMatches == 0);

    Bindposes outsideTolerance;
    assert(outsideTolerance.Add({Pose(20.0f)}, {402}));
    remap = MatchBones({Pose(20.0002f)}, outsideTolerance, {});
    assert(std::string_view(remap.error) == "missing-bindpose");
    assert(remap.bones.empty() && remap.failedIndex == 0);

    Bindposes priorityLocal, prioritySiblings;
    assert(priorityLocal.Add({Pose(30.000002f)}, {403}));
    assert(prioritySiblings.Add({Pose(30.0f)}, {404}));
    remap = MatchBones({Pose(30.0f)}, priorityLocal, prioritySiblings);
    assert(!remap.error && (remap.bones == std::vector<Bone>{404}));
    assert(remap.localMatches == 0 && remap.siblingMatches == 1);
    remap = MatchBones({Pose(30.00004f)}, priorityLocal, prioritySiblings);
    assert(!remap.error && (remap.bones == std::vector<Bone>{403}));
    assert(remap.localMatches == 1 && remap.siblingMatches == 0);

    Bindposes ambiguousLocal;
    assert(ambiguousLocal.Add({Pose(40.00002f), Pose(40.00004f)}, {405, 406}));
    remap = MatchBones({Pose(40.0f)}, ambiguousLocal, {});
    assert(std::string_view(remap.error) == "ambiguous-local-bindpose");
    assert(remap.failedIndex == 0 && remap.bones.empty());

    Bindposes ambiguousSiblings;
    assert(ambiguousSiblings.Add({Pose(50.00002f), Pose(50.00004f)}, {407, 408}));
    remap = MatchBones({Pose(50.0f)}, {}, ambiguousSiblings);
    assert(std::string_view(remap.error) == "ambiguous-sibling-bindpose");
    assert(remap.failedIndex == 0 && remap.bones.empty());

    Bindposes repeatedBone;
    assert(repeatedBone.Add({Pose(60.00002f), Pose(60.00004f)}, {409, 409}));
    remap = MatchBones({Pose(60.0f)}, repeatedBone, {});
    assert(!remap.error && (remap.bones == std::vector<Bone>{409}));

    Bindposes exactPreferred;
    assert(exactPreferred.Add({Pose(70.00002f), Pose(70.0f)}, {410, 411}));
    remap = MatchBones({Pose(70.0f)}, exactPreferred, {});
    assert(!remap.error && (remap.bones == std::vector<Bone>{411}));

    assert(NextPartRetry(true, std::nullopt, 2, false, false) == PartRetry::Rediscover);
    assert(NextPartRetry(false, std::nullopt, 2, false, true) == PartRetry::None);
    assert(NextPartRetry(false, 2, 2, false, false) == PartRetry::None);
    assert(NextPartRetry(false, 2, 2, false, true) == PartRetry::Reload);
    assert(NextPartRetry(false, 2, 2, true, true) == PartRetry::None);
    assert(NextPartRetry(false, 2, 3, true, false) == PartRetry::Reload);

    const auto actorPaths = TemplateFBXPaths(*actor);
    assert(actorPaths.size() == 12);
    assert(actorPaths.front() == "assets/beyond/arts/entity/actor/girl/chen/models/sk_actor_chen_01.fbx");
    const auto enemy = ParseMeshName("s_monster_enemy_lbmob_cloth_01_lod1");
    assert(enemy);
    const auto enemyPaths = TemplateFBXPaths(*enemy);
    assert(enemyPaths.size() == 4);
    assert(PrefabObjectName("ENY_0032_Lbmob3_PostModel (Clone)") == "eny_0032_lbmob3_postmodel");
    assert(MatchesModelName("sk_monster_enemy_lbmob_02", enemyPaths[1]));
    assert(!MatchesModelName("eny_0032_lbmob3_postmodel", enemyPaths[1]));
    const auto withoutCategory = ParseMeshName("s_monster_agfly_02_lod1");
    assert(withoutCategory && TemplateFBXPaths(*withoutCategory).size() == 12);
    assert(TemplateFBXPaths(*withoutCategory).front() ==
           "assets/beyond/arts/entity/monster/enemy/agfly/models/sk_monster_enemy_agfly_01.fbx");
    assert(SelectFBXVariant({{true, false}, {true, true}, {true, false}}) == 1);
    assert(SelectFBXVariant({{false, true}, {true, false}, {false, false}}) == 1);
    assert(!SelectFBXVariant({{true, false}, {true, false}}));
    assert(!SelectFBXVariant({{true, true}, {true, true}}));
    assert(std::is_sorted(std::begin(LOD0Index), std::end(LOD0Index), [](const auto& a, const auto& b) {
        return a.mesh == b.mesh ? a.fbx < b.fbx : a.mesh < b.mesh;
    }));
    assert(std::count_if(std::begin(LOD0Index), std::end(LOD0Index), [&](const auto& item) {
        return item.mesh == "s_actor_chen_cloth_01_lod0" && item.fbx == actorPaths.front();
    }) == 1);
    assert(std::count_if(std::begin(LOD0Index), std::end(LOD0Index), [&](const auto& item) {
        return item.mesh == "s_monster_enemy_lbmob_cloth_01_lod0";
    }) == 3);
    assert(std::is_sorted(std::begin(LOD0PrefabDependencies), std::end(LOD0PrefabDependencies),
        [](const auto& a, const auto& b) { return a.objectName < b.objectName; }));
    const auto proofCount = [&](std::string_view fbx) {
        return std::count_if(std::begin(LOD0PrefabDependencies), std::end(LOD0PrefabDependencies),
            [&](const auto& row) {
                return row.objectName == "eny_0032_lbmob3_postmodel" && row.fbx == fbx &&
                       row.prefabVersion && row.fbxVersion;
            });
    };
    assert(proofCount(enemyPaths[1]) == 1);
    assert(proofCount(enemyPaths[2]) == 0);

    const Thresholds upgraded{0.10f, 0.02f, 0.01f};
    assert(UpgradedThresholds(MobileThresholds) == upgraded);
    assert(UpgradedThresholds(AdditionalLOD0Thresholds) == upgraded);
    assert(!UpgradedThresholds({0.50f, 0.15f, 0.02f}));
    assert(NextAction(Mode::Actors, Kind::Actor, false, true) == GroupAction::Upgrade);
    assert(NextAction(Mode::Actors, Kind::Actor, true, true) == GroupAction::Hold);
    assert(NextAction(Mode::Actors, Kind::Monster, false, true) == GroupAction::Hold);
    assert(NextAction(Mode::ActorsAndMonsters, Kind::Monster, false, true) == GroupAction::Upgrade);
    assert(NextAction(Mode::Actors, Kind::Monster, true, true) == GroupAction::Restore);
    assert(NextAction(Mode::Off, Kind::Actor, true, true) == GroupAction::Restore);
    assert(NextAction(Mode::Off, Kind::Actor, true, false) == GroupAction::Forget);
    assert(NextAction(Mode::Actors, Kind::Actor, false, true) == GroupAction::Upgrade);
    assert(NextLoadAction(true, false, false, false) == LoadAction::Wait);
    assert(NextLoadAction(true, false, false, true) == LoadAction::TimedOut);
    assert(NextLoadAction(true, false, true, false) == LoadAction::Ready);
    assert(NextLoadAction(true, true, false, false) == LoadAction::Failed);
    assert(NextLoadAction(true, false, std::nullopt, false) == LoadAction::Failed);
    std::puts("actor LOD0 policy tests passed");
}
