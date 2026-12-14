#include "../tools/UFRGameFrameInterpolationStream.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>

namespace FI = UFRGameFrameInterpolationStreamV1;

static FI::CameraSnapshot ReversedZProjection(float actualX, float actualY, float depthScale,
                                               float depthProduct, float nearPlane, float farPlane) {
    FI::CameraSnapshot camera;
    camera.worldToView = matrix_identity_float4x4;
    camera.aspectRatio = 2662.f / 1664.f;
    camera.nearPlane = nearPlane;
    camera.farPlane = farPlane;
    camera.depthReversed = true;
    camera.continuityID = 1;
    camera.viewToClip = {
        simd_float4{actualX, 0, 0, 0},
        simd_float4{0, actualY, 0, 0},
        simd_float4{0, 0, depthScale, -1},
        simd_float4{0, 0, depthProduct, 0},
    };
    camera.fieldOfViewDegrees = FI::Existing::LiveGPUVerticalFOV(camera.viewToClip, camera.aspectRatio);
    return camera;
}

static FI::CameraSnapshot ObservedUltimateProjection(
    float depthScale = 2.e-6f,
    float depthProduct = static_cast<float>(0.010000019334256649),
    float nearPlane = .01f, float farPlane = 5000.f) {
    return ReversedZProjection(1.62061727f, -2.59259796f, depthScale, depthProduct,
                               nearPlane, farPlane);
}

static void AssertInvalidReversedZPlanes(float depthScale, float depthProduct) {
    auto camera = ObservedUltimateProjection(depthScale, depthProduct);
    float nearPlane = 1;
    float farPlane = 1;
    assert(!FI::Existing::LiveGPUReversedZPlanes(camera.viewToClip, 5000.f, &nearPlane, &farPlane));
    assert(!FI::Existing::ProjectionMatchesCamera(camera));
}

static FI::CameraSnapshot Perspective(float fov, float sign = -1.f) {
    FI::CameraSnapshot camera;
    camera.worldToView = matrix_identity_float4x4;
    camera.fieldOfViewDegrees = fov;
    camera.aspectRatio = 2662.f / 1664.f;
    camera.nearPlane = .1f;
    camera.farPlane = 10000.f;
    camera.depthReversed = true;
    camera.continuityID = 1;
    const float y = 1.f / std::tan(fov * float(M_PI) / 360.f);
    const float range = camera.farPlane - camera.nearPlane;
    camera.viewToClip = {
        simd_float4{y / camera.aspectRatio, 0, 0, 0},
        simd_float4{0, sign * y, 0, 0},
        simd_float4{0, 0, camera.nearPlane / range, -1},
        simd_float4{0, 0, camera.nearPlane * camera.farPlane / range, 0},
    };
    return camera;
}

int main() {
    auto camera = Perspective(56.75f);
    assert(FI::Detail::SameProjection(camera, Perspective(57.05f)));
    assert(FI::Detail::SameProjection(camera, Perspective(59.75f)));
    assert(!FI::Detail::SameProjection(camera, Perspective(59.76f)));
    assert(!FI::Detail::SameProjection(camera, Perspective(66.75f)));
    auto changed = camera;
    changed.viewToClip.columns[0].x *= 1.1f;
    assert(!FI::Detail::SameProjection(camera, changed));
    assert(!FI::Detail::SameProjection(changed, changed));
    changed = camera;
    changed.viewToClip.columns[2].x = .001f;
    assert(!FI::Detail::SameProjection(camera, changed));
    changed = camera;
    changed.farPlane = 5000;
    assert(!FI::Detail::SameProjection(camera, changed));
    changed = camera;
    ++changed.continuityID;
    assert(!FI::Detail::SameProjection(camera, changed));
    assert(!FI::Detail::SameProjection(camera, Perspective(56.75f, 1.f)));
    assert(!FI::Detail::SameProjection(Perspective(56.75f, 1.f), Perspective(57.05f, 1.f)));
    changed = camera;
    changed.viewToClip.columns[2].z = 1234;
    assert(!FI::Detail::SameProjection(changed, changed));
    changed = camera;
    changed.viewToClip.columns[3].z = .2f;
    assert(!FI::Detail::SameProjection(changed, changed));
    auto live = camera.viewToClip;
    live.columns[0].x = 1.152674f;
    live.columns[1].y = -1.844001f;
    live.columns[3].z = .100001f;
    const float fov = FI::Existing::LiveGPUVerticalFOV(live, camera.aspectRatio);
    assert(std::abs(fov - 56.9437f) < .005f);
    changed = camera;
    changed.viewToClip = live;
    assert(!FI::Detail::SameProjection(camera, changed)); // Matrix and stale metadata disagree.
    changed.fieldOfViewDegrees = fov;
    assert(FI::Detail::SameProjection(camera, changed));
    for (unsigned axis = 0; axis < 9; ++axis) {
        constexpr unsigned zeroEntries[][2] = {{0,1},{0,2},{0,3},{1,0},{1,2},{1,3},{3,0},{3,1},{3,3}};
        auto malformed = live;
        malformed.columns[zeroEntries[axis][0]][zeroEntries[axis][1]] = .001f;
        assert(!std::isfinite(FI::Existing::LiveGPUVerticalFOV(malformed, camera.aspectRatio)));
    }
    for (auto malformed : {matrix_identity_float4x4, Perspective(56.75f, 1.f).viewToClip,
                           Perspective(4.9f).viewToClip, Perspective(170.1f).viewToClip}) {
        assert(!std::isfinite(FI::Existing::LiveGPUVerticalFOV(malformed, camera.aspectRatio)));
    }
    for (float inRange : {5.01f, 169.99f})
        assert(std::isfinite(FI::Existing::LiveGPUVerticalFOV(Perspective(inRange).viewToClip, camera.aspectRatio)));
    auto malformed = live;
    malformed.columns[3].z = 0;
    assert(!std::isfinite(FI::Existing::LiveGPUVerticalFOV(malformed, camera.aspectRatio)));
    malformed = live;
    malformed.columns[2].z = NAN;
    assert(!std::isfinite(FI::Existing::LiveGPUVerticalFOV(malformed, camera.aspectRatio)));
    malformed = live;
    malformed.columns[1].y = -INFINITY;
    assert(!std::isfinite(FI::Existing::LiveGPUVerticalFOV(malformed, camera.aspectRatio)));
    assert(!std::isfinite(FI::Existing::LiveGPUVerticalFOV(live, 1.2f)));

    const auto ultimate = ObservedUltimateProjection();
    assert(FI::Existing::ProjectionMatchesCamera(ultimate));
    assert(FI::Detail::SameProjection(ultimate, ultimate));
    float liveNear = NAN;
    float liveFar = NAN;
    assert(FI::Existing::LiveGPUReversedZPlanes(ultimate.viewToClip, 5000.f, &liveNear, &liveFar));
    assert(std::abs(liveNear - .01f) < 1.e-6f);
    assert(std::abs(liveFar - 5000.0097f) < .02f);
    assert(std::abs(double(ultimate.viewToClip.columns[3].z) /
                       double(ultimate.viewToClip.columns[2].z) - 5000.0097) < .01);

    auto staleNear = ultimate;
    staleNear.nearPlane = .1f;
    assert(!FI::Existing::ProjectionMatchesCamera(staleNear));
    assert(!FI::Detail::SameProjection(ultimate, staleNear));
    auto continuousNear = ultimate;
    continuousNear.nearPlane = .01f;
    assert(FI::Detail::SameProjection(ultimate, continuousNear));

    for (float infiniteScale : {0.f, std::nextafter(1.e-7f, 0.f)}) {
        const auto infinite = ObservedUltimateProjection(infiniteScale, .01f);
        assert(FI::Existing::ProjectionMatchesCamera(infinite));
        assert(FI::Existing::LiveGPUReversedZPlanes(infinite.viewToClip, 5000.f, &liveNear, &liveFar));
        assert(std::abs(liveNear - .01f) < 1.e-6f);
        assert(std::abs(liveFar - 5000.f) < 1.e-6f);
    }

    AssertInvalidReversedZPlanes(2.e-6f, -0.01f);
    AssertInvalidReversedZPlanes(2.e-6f, 0.f);
    AssertInvalidReversedZPlanes(-2.e-6f, static_cast<float>(0.010000019334256649));
    AssertInvalidReversedZPlanes(.5f, static_cast<float>(0.010000019334256649));
    AssertInvalidReversedZPlanes(1.f, static_cast<float>(0.010000019334256649));
    AssertInvalidReversedZPlanes(NAN, static_cast<float>(0.010000019334256649));
    AssertInvalidReversedZPlanes(INFINITY, static_cast<float>(0.010000019334256649));
    AssertInvalidReversedZPlanes(2.e-6f, NAN);
    AssertInvalidReversedZPlanes(2.e-6f, INFINITY);

    std::puts("PASS projection continuity: smooth FOV, observed ultimate reverse-Z planes, infinite fallback, tampering, camera cuts, depth and sign");
}
