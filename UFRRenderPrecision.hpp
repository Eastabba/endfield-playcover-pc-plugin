// Render-precision request state and verified native resolution policy.
#pragma once
#include <cfloat>
#include "UFRNativeWindowGeometry.hpp"

// The client has a separate rendering-resolution controller in addition to
// RuntimeQuality.  On the current build the mobile quality setting is already
// Percent100, but HGCamera/TAAU can still lower the internal render scale at
// runtime to protect a frame-rate target. HGResolutionSettings also reapplies
// mobile height limits after each real surface change. Resolve these APIs by
// signature and measure actual game/GPU sizes independently of our requests.

static constexpr int UFR_PRECISION_VOID = 1;
static constexpr int UFR_PRECISION_BOOL = 2;
static constexpr int UFR_PRECISION_INT = 8;
static constexpr int UFR_PRECISION_FLOAT = 12;
static constexpr int UFR_PRECISION_CLASS = 18;
static constexpr int UFR_PRECISION_ARRAY = 29;
static constexpr int UFR_PRECISION_VALUETYPE = 17;
static constexpr int UFR_PRECISION_UINT = 9;

struct UFRPrecisionHookState {
    const char* label;
    bool installed = false;
    bool attempted = false;
};

enum UFRPrecisionResizeClass {
    UFRPrecisionResizeClassInvalid = 0,
    UFRPrecisionResizeClassMatchesReference = 1,
    UFRPrecisionResizeClassBelowReference = 2
};

static UFRPrecisionResizeClass ufr_precision_resize_classify(int32_t requestedWidth,
                                                              int32_t requestedHeight,
                                                              int32_t actualWidth,
                                                              int32_t actualHeight)
{
    if (requestedWidth <= 0 || requestedHeight <= 0 || actualWidth <= 0 || actualHeight <= 0)
        return UFRPrecisionResizeClassInvalid;
    if (actualWidth == requestedWidth && actualHeight == requestedHeight)
        return UFRPrecisionResizeClassMatchesReference;
    if (actualWidth < requestedWidth || actualHeight < requestedHeight)
        return UFRPrecisionResizeClassBelowReference;
    return UFRPrecisionResizeClassInvalid;
}

static std::atomic<bool> g_precisionReady{false};
static std::atomic<bool> g_precisionStatusQueued{false};
static std::atomic<uint64_t> g_precisionApplyCalls{0};
static std::atomic<uint64_t> g_precisionScaleSetterCalls{0};
static std::atomic<uint64_t> g_precisionMobileScaleGetterCalls{0};
static std::atomic<uint64_t> g_precisionPCScaleGetterCalls{0};
static std::atomic<uint64_t> g_precisionAllowDynamicGetterCalls{0};
static std::atomic<uint64_t> g_precisionAllowDynamicSetterCalls{0};
static std::atomic<uint64_t> g_precisionDisableUpscalerCalls{0};
static std::atomic<uint64_t> g_precisionResizeCalls{0};
static std::atomic<uint64_t> g_precisionTAAUScaleCalls{0};
static std::atomic<uint64_t> g_precisionSharpenCalls{0};
static std::atomic<uint64_t> g_precisionAACalls{0};
static std::atomic<uint64_t> g_precisionInvokeFailures{0};
static std::atomic<uint64_t> g_precisionLiveInstances{0};
static std::atomic<uint64_t> g_precisionLiveToggleCalls{0};
static std::atomic<uint64_t> g_precisionLiveCameraSetCalls{0};
static std::atomic<uint64_t> g_precisionLiveHGScaleCalls{0};
static std::atomic<uint64_t> g_precisionLiveHGTemporalToggleCalls{0};
static std::atomic<uint64_t> g_precisionLiveHGGetOrCreateCalls{0};
static std::atomic<uint64_t> g_precisionScaleRaisedCalls{0};
static std::atomic<uint64_t> g_precisionScaleClampedCalls{0};
static std::atomic<uint64_t> g_precisionNativeResolutionWrites{0};
static std::atomic<uint64_t> g_precisionUpdateAntialiasingCalls{0};
static std::atomic<uint64_t> g_precisionUpdateRenderingScaleCalls{0};
static std::atomic<uint64_t> g_precisionPipelineResizeCalls{0};
static std::atomic<uint64_t> g_precisionPipelineResizeHookCalls{0};
static std::atomic<uint64_t> g_precisionPipelineResizeAuditChanges{0};
static std::atomic<uint64_t> g_precisionDynamicRequestWrites{0};
static std::atomic<uint64_t> g_precisionDynamicRequestFailures{0};
static std::atomic<uint64_t> g_precisionDynamicRequestMethodCalls{0};
static std::atomic<uint64_t> g_precisionRenderPathReadCalls{0};
static std::atomic<uint64_t> g_precisionMetalFXTemporalGetterCalls{0};
static bool g_precisionStatusWritten = false;
static bool g_precisionMissingLogged = false;
static double g_precisionLastApply = -1000.0;
static float g_precisionLastRequestedScale = -1.0f;
static float g_precisionLastSelectedScale = -1.0f;
static int g_precisionLastAllowDynamic = -1;
static float g_precisionLastFixedDPI = -1.0f;
static int g_precisionLastHGAA = -1;
static int g_precisionLastRequestedHGAA = -1;
static int g_precisionLastHGTemporal = -1;
static int g_precisionLastHGTAAQualityLevel = -1;
static int g_precisionLastHGSMAAQualityLevel = -1;
static int g_precisionNativeTemporalSupport = -1;
static int32_t g_precisionLastHGActualWidth = -1;
static int32_t g_precisionLastHGActualHeight = -1;
static int32_t g_precisionLastScreenWidth = -1;
static int32_t g_precisionLastScreenHeight = -1;
static int32_t g_precisionLastUpdateRenderingScaleWidth = -1;
static int32_t g_precisionLastUpdateRenderingScaleHeight = -1;
static int32_t g_precisionLastPipelineResizeRequestedWidth = -1;
static int32_t g_precisionLastPipelineResizeRequestedHeight = -1;
static int32_t g_precisionLastPipelineResizeBeforeWidth = -1;
static int32_t g_precisionLastPipelineResizeBeforeHeight = -1;
static int32_t g_precisionLastPipelineResizeAfterWidth = -1;
static int32_t g_precisionLastPipelineResizeAfterHeight = -1;
static UFRPrecisionResizeClass g_precisionLastPipelineResizeClass = UFRPrecisionResizeClassInvalid;
static float g_precisionLastHGGlobalMipBias = NAN;
static int g_precisionLastHGCanDoDynamicResolution = -1;
static int g_precisionLastHGLowResScaleHalf = -1;
static float g_precisionLastHGRenderingScale = NAN;
static float g_precisionLastHGRemappedScale = NAN;
static std::string g_precisionLastHGTAAURTSize;
static std::string g_precisionLastHGSceneRTSize;
static int32_t g_precisionLastHGSceneRTWidth = -1;
static int32_t g_precisionLastHGSceneRTHeight = -1;
static std::string g_precisionLastHGFinalRTSize;
static std::string g_precisionLastHGTAAURTSizeParam;
static std::string g_precisionLastHGSceneRTSizeParam;
static std::string g_precisionLastHGFinalRTSizeParam;
static std::string g_precisionLastHGResolutionSettings;
static std::string g_precisionLastHGDynResRequest;
static std::string g_precisionLastHGRenderPathInstance;
static int32_t g_precisionLastHGRenderPath = -1;
static int g_precisionLastDynResEnabled = -1;
static int g_precisionLastDynResCameraRequested = -1;
static int g_precisionLastDynResHardwareEnabled = -1;
static int g_precisionLastDynResFilter = -1;
static bool g_precisionDynResHandlerClassFound = false;
static bool g_precisionDynResHandlerInstanceFound = false;
static float g_precisionLastDynResHandlerScale = NAN;
static std::string g_precisionLastDynResHandlerResolvedScale;

static UFRPrecisionHookState g_precisionScaleSetter{"HGCamera.SetRenderingScale"};
static UFRPrecisionHookState g_precisionMobileScaleGetter{"RenderingScaleQualityMobile.get_renderingScaleFactor"};
static UFRPrecisionHookState g_precisionPCScaleGetter{"RenderingScaleQualityPC.get_renderingScale"};
static UFRPrecisionHookState g_precisionHGAllowGetter{"HGCamera.get_allowDynamicResolution"};
static UFRPrecisionHookState g_precisionHGAllowSetter{"HGCamera.set_allowDynamicResolution"};
static UFRPrecisionHookState g_precisionHGLowResScaleHalfGetter{"HGCamera.get_isLowResScaleHalf"};
static UFRPrecisionHookState g_precisionUnityAllowGetter{"Camera.get_allowDynamicResolution"};
static UFRPrecisionHookState g_precisionUnityAllowSetter{"Camera.set_allowDynamicResolution"};
static UFRPrecisionHookState g_precisionFixedDPIGetter{"QualitySettings.get_resolutionScalingFixedDPIFactor"};
static UFRPrecisionHookState g_precisionFixedDPISetter{"QualitySettings.set_resolutionScalingFixedDPIFactor"};
static UFRPrecisionHookState g_precisionResizeBuffers{"ScalableBufferManager.ResizeBuffers"};
static UFRPrecisionHookState g_precisionWidthScaleGetter{"ScalableBufferManager.get_widthScaleFactor"};
static UFRPrecisionHookState g_precisionHeightScaleGetter{"ScalableBufferManager.get_heightScaleFactor"};
static UFRPrecisionHookState g_precisionWidthScaleSetter{"ScalableBufferManager.set_widthScaleFactor"};
static UFRPrecisionHookState g_precisionHeightScaleSetter{"ScalableBufferManager.set_heightScaleFactor"};
static UFRPrecisionHookState g_precisionTAAUSpatial{"HGCamera.ToggleTAAUWithMetalFXSpatial"};
static UFRPrecisionHookState g_precisionTAAUTemporal{"HGCamera.ToggleMetalFXTemporalWithMetalFXSpatial"};
static UFRPrecisionHookState g_precisionSpatial{"HGCamera.ToggleMetalFXSpatial"};
static UFRPrecisionHookState g_precisionTemporal{"HGCamera.ToggleMetalFXTemporal"};
static UFRPrecisionHookState g_precisionFSR3{"HGCamera.ToggleFSR3"};
static UFRPrecisionHookState g_precisionDLSS{"HGCamera.ToggleDLSS"};
static UFRPrecisionHookState g_precisionTAAUScaleSetter{"TAAUPassConstructor.set_taauScaleFactor"};
static UFRPrecisionHookState g_precisionTAAUScaleGetter{"TAAUPassConstructor.get_taauScaleFactor"};
static UFRPrecisionHookState g_precisionSharpenSetter{"TAAUPassConstructor.set_sharpenStrength"};
static UFRPrecisionHookState g_precisionSharpenGetter{"TAAUPassConstructor.get_sharpenStrength"};
static UFRPrecisionHookState g_precisionAASetter{"QualitySettings.set_antiAliasing"};
static UFRPrecisionHookState g_precisionAAGetter{"QualitySettings.get_antiAliasing"};
static UFRPrecisionHookState g_precisionMetalFXSpatialGetter{"HGCamera.get_enableMetalFXSpatialScaler"};
static UFRPrecisionHookState g_precisionMetalFXTemporalGetter{"HGCamera.get_enableMetalFXTemporalScaler"};
static UFRPrecisionHookState g_precisionFSR3Getter{"HGCamera.get_enableFSR3"};
static UFRPrecisionHookState g_precisionDLSSGetter{"HGCamera.get_enableDLSS"};

static void* g_precisionOriginalScaleSetter = nullptr;
static void* g_precisionOriginalMobileScaleGetter = nullptr;
static void* g_precisionOriginalPCScaleGetter = nullptr;
static void* g_precisionOriginalHGAllowGetter = nullptr;
static void* g_precisionOriginalHGAllowSetter = nullptr;
static void* g_precisionOriginalHGLowResScaleHalfGetter = nullptr;
static void* g_precisionOriginalUnityAllowGetter = nullptr;
static void* g_precisionOriginalUnityAllowSetter = nullptr;
static void* g_precisionOriginalFixedDPIGetter = nullptr;
static void* g_precisionOriginalFixedDPISetter = nullptr;
static void* g_precisionOriginalResizeBuffers = nullptr;
static void* g_precisionOriginalWidthScaleGetter = nullptr;
static void* g_precisionOriginalHeightScaleGetter = nullptr;
static void* g_precisionOriginalWidthScaleSetter = nullptr;
static void* g_precisionOriginalHeightScaleSetter = nullptr;
static void* g_precisionOriginalTAAUSpatial = nullptr;
static void* g_precisionOriginalTAAUTemporal = nullptr;
static void* g_precisionOriginalSpatial = nullptr;
static void* g_precisionOriginalTemporal = nullptr;
static void* g_precisionOriginalFSR3 = nullptr;
static void* g_precisionOriginalDLSS = nullptr;
static void* g_precisionOriginalTAAUScaleSetter = nullptr;
static void* g_precisionOriginalTAAUScaleGetter = nullptr;
static void* g_precisionOriginalSharpenSetter = nullptr;
static void* g_precisionOriginalSharpenGetter = nullptr;
static void* g_precisionOriginalAASetter = nullptr;
static void* g_precisionOriginalAAGetter = nullptr;
static void* g_precisionOriginalMetalFXSpatialGetter = nullptr;
static void* g_precisionOriginalMetalFXTemporalGetter = nullptr;
static void* g_precisionOriginalFSR3Getter = nullptr;
static void* g_precisionOriginalDLSSGetter = nullptr;

static const MethodInfo* g_precisionFixedDPISetterMethod = nullptr;
static const MethodInfo* g_precisionResizeBuffersMethod = nullptr;
static const MethodInfo* g_precisionAASetterMethod = nullptr;
static const MethodInfo* g_precisionCameraAllowSetterMethod = nullptr;
static const MethodInfo* g_precisionCameraAllowGetterMethod = nullptr;
static const MethodInfo* g_precisionCameraSetScaleMethod = nullptr;
static const MethodInfo* g_precisionHGAAGetterMethod = nullptr;
static const MethodInfo* g_precisionCameraMainMethod = nullptr;
static const MethodInfo* g_precisionCameraCurrentMethod = nullptr;
static const MethodInfo* g_precisionHGTryGetMethod = nullptr;
static const MethodInfo* g_precisionHGGetOrCreateMethod = nullptr;
static const MethodInfo* g_precisionHGAllowGetterMethod = nullptr;
static const MethodInfo* g_precisionHGScaleGetterMethod = nullptr;
static const MethodInfo* g_precisionHGActualWidthGetterMethod = nullptr;
static const MethodInfo* g_precisionHGActualHeightGetterMethod = nullptr;
static const MethodInfo* g_precisionHGTAAURTSizeGetterMethod = nullptr;
static const MethodInfo* g_precisionHGTAAURTSizeParamGetterMethod = nullptr;
static const MethodInfo* g_precisionHGSceneRTSizeGetterMethod = nullptr;
static const MethodInfo* g_precisionHGSceneRTSizeParamGetterMethod = nullptr;
static const MethodInfo* g_precisionHGFinalRTSizeGetterMethod = nullptr;
static const MethodInfo* g_precisionHGFinalRTSizeParamGetterMethod = nullptr;
static const MethodInfo* g_precisionHGRemappedScaleGetterMethod = nullptr;
// Display rendering height is diagnostic only. The package's actual effective
// scale getter accounts for system dimensions, orientation and its remapping.
#define UFR_CPP_FX_RESEARCH_CONTROLLER 1
static const MethodInfo* g_precisionCppDisplayMainMethod = nullptr;
static const MethodInfo* g_precisionCppDisplayHeightMethod = nullptr;
static std::atomic<double> g_precisionCppResearchUntil{0.0};
static std::atomic<bool> g_precisionCppResearchPersistent{false};
static bool g_precisionCppResearchInitialized = false;
static bool g_precisionCppResearchEnabled = false;
static uint64_t g_precisionCppResearchAccepted = 0;
static uint64_t g_precisionCppResearchRejected = 0;
static int32_t g_precisionCppDisplayHeight = -1;
// Production Spatial graft state.  This is separate from the explicit
// two-thirds research controller above: mode 1 is a normal plugin feature and
// must not depend on a request file or on the mode-0 experiment gate.
static bool g_precisionMetalFXSpatialProductionArmed = false;
static NSUInteger g_precisionMetalFXSpatialProductionInputWidth = 0;
static NSUInteger g_precisionMetalFXSpatialProductionInputHeight = 0;
static NSUInteger g_precisionMetalFXSpatialProductionOutputWidth = 0;
static NSUInteger g_precisionMetalFXSpatialProductionOutputHeight = 0;
static uint64_t g_precisionMetalFXSpatialProductionArmCount = 0;
static const MethodInfo* g_precisionHGResolutionSettingsGetterMethod = nullptr;
static const MethodInfo* g_precisionHGRenderPathGetterMethod = nullptr;
static const MethodInfo* g_precisionHGRenderPathInstanceGetterMethod = nullptr;
static const MethodInfo* g_precisionHGActualWidthSetterMethod = nullptr;
static const MethodInfo* g_precisionHGActualHeightSetterMethod = nullptr;
static const MethodInfo* g_precisionHGTAAURTSizeSetterMethod = nullptr;
static const MethodInfo* g_precisionHGSceneRTSizeSetterMethod = nullptr;
static const MethodInfo* g_precisionHGFinalRTSizeSetterMethod = nullptr;
static const MethodInfo* g_precisionHGUpdateAntialiasingMethod = nullptr;
static const MethodInfo* g_precisionHGGlobalMipBiasGetterMethod = nullptr;
static const MethodInfo* g_precisionHGGlobalMipBiasSetterMethod = nullptr;
static const MethodInfo* g_precisionHGAASetterMethod = nullptr;
static const MethodInfo* g_precisionToggleTAAUSpatialNoArgMethod = nullptr;
static const MethodInfo* g_precisionTAAQualityGetterMethod = nullptr;
static const MethodInfo* g_precisionSMAAQualityGetterMethod = nullptr;
static const MethodInfo* g_precisionHGCanDoDynamicResolutionGetterMethod = nullptr;
static const MethodInfo* g_precisionHGLowResScaleHalfGetterMethod = nullptr;
static const MethodInfo* g_precisionHGDynResRequestGetterMethod = nullptr;
static const MethodInfo* g_precisionHGDynResRequestSetterMethod = nullptr;
static const MethodInfo* g_precisionHGUpdateRenderingScaleMethod = nullptr;
static const MethodInfo* g_precisionHGRequestDynamicResolutionMethod = nullptr;
static const MethodInfo* g_precisionDynamicResolutionHandlerInstanceMethod = nullptr;
static const MethodInfo* g_precisionDynamicResolutionHandlerCurrentScaleMethod = nullptr;
static const MethodInfo* g_precisionDynamicResolutionHandlerResolvedScaleMethod = nullptr;
static const MethodInfo* g_precisionDynamicResolutionHandlerScaledSizeMethod = nullptr;
static Il2CppClass* g_precisionDynamicResolutionHandlerClass = nullptr;
static void* g_precisionDynamicResolutionHandlerObject = nullptr;
static uint32_t g_precisionDynamicResolutionHandlerHandle = 0;
static const MethodInfo* g_precisionHGCurrentPipelineMethod = nullptr;
static const MethodInfo* g_precisionHGSettingParametersMethod = nullptr;
static const MethodInfo* g_precisionHGPipelineResizeMethod = nullptr;
static void* g_precisionHGPipelineObject = nullptr;
static void* g_precisionHGSettingsObject = nullptr;
static uint32_t g_precisionHGPipelineHandle = 0;
static uint32_t g_precisionHGSettingsHandle = 0;
static const MethodInfo* g_precisionScreenWidthGetterMethod = nullptr;
static const MethodInfo* g_precisionScreenHeightGetterMethod = nullptr;
static const MethodInfo* g_precisionToggleSpatialMethod = nullptr;
static const MethodInfo* g_precisionToggleTemporalMethod = nullptr;
static const MethodInfo* g_precisionToggleFSR3Method = nullptr;
static const MethodInfo* g_precisionToggleDLSSMethod = nullptr;
static const MethodInfo* g_precisionBridgeTemporalMethod = nullptr;
static const MethodInfo* g_precisionBridgeScaleMethod = nullptr;
static const MethodInfo* g_precisionHGTemporalCreateMethod = nullptr;
static const MethodInfo* g_precisionCppRenderPathMethod = nullptr;
static const MethodInfo* g_precisionNativeTemporalSupportMethod = nullptr;
static Il2CppClass* g_precisionHGCameraClass = nullptr;
static Il2CppClass* g_precisionUnityCameraClass = nullptr;
static std::vector<void*> g_precisionScannedInstances;
static void* g_precisionLiveHGCamera = nullptr;
static uint32_t g_precisionLiveHGCameraHandle = 0;
static bool g_precisionGetOrCreateAttempted = false;
static bool g_precisionHasFixedDPISetter = false;
static bool g_precisionHasResizeBuffers = false;
static bool g_precisionLiveScanMissingLogged = false;
static UFRPrecisionHookState g_precisionBridgeTemporal{"TAAUControlBridge.ToggleMetalFXTemporal"};
static UFRPrecisionHookState g_precisionBridgeScale{"TAAUControlBridge.SetRenderingScale"};
static UFRPrecisionHookState g_precisionHGTemporalCreate{"HGGraphicsUtils.CreateMetalFXTemporalScaler"};
static UFRPrecisionHookState g_precisionCppRenderPath{"HGGraphicsUtils.get_enableCppRenderPath"};
static UFRPrecisionHookState g_precisionDynamicHandlerCurrentScale{"DynamicResolutionHandler.GetCurrentScale"};
static UFRPrecisionHookState g_precisionHGPipelineResize{"HGRenderPipeline.Resize"};
static UFRPrecisionHookState g_precisionHGGlobalCB{"HGCamera.UpdateShaderVariablesGlobalCB"};
static void* g_precisionOriginalHGTemporalCreate = nullptr;
static void* g_precisionOriginalCppRenderPath = nullptr;
static void* g_precisionOriginalDynamicHandlerCurrentScale = nullptr;
static void* g_precisionOriginalHGPipelineResize = nullptr;
static void* g_precisionOriginalHGGlobalCB = nullptr;
static void* g_precisionHGGlobalMipBiasSetter = nullptr;
static void* g_precisionHGGlobalMipBiasGetter = nullptr;
static bool g_precisionHGGlobalCBMethodFound = false;
static std::atomic<uint64_t> g_precisionHGTemporalCreateCalls{0};
static std::atomic<uint64_t> g_precisionHGTemporalCreateNonzero{0};
static std::atomic<uint64_t> g_precisionCppRenderPathCalls{0};
static std::atomic<uint64_t> g_precisionCppRenderPathForcedFalse{0};
static std::atomic<uint64_t> g_precisionCppRenderPathDeferredForScene{0};
static std::atomic<int32_t> g_precisionLastObservedCppRenderPath{-1};
static bool g_precisionCppRenderPathOverrideLogged = false;
static std::atomic<uint32_t> g_precisionLastHGTemporalHandle{0};
static std::atomic<uint64_t> g_precisionLiveBridgeTemporalToggleCalls{0};
static std::atomic<uint64_t> g_precisionLiveBridgeScaleCalls{0};
static std::atomic<uint64_t> g_precisionGlobalMipBiasWrites{0};
static std::atomic<uint64_t> g_precisionGlobalMipBiasIntercepts{0};
static std::atomic<uint64_t> g_precisionGlobalMipBiasReadbackMatches{0};
static float g_precisionTargetHGGlobalMipBias = NAN;
static float g_precisionLastHGGlobalCBReadback = NAN;

using UFRPrecisionReadScreen = int32_t(*)(const MethodInfo*);
using UFRPrecisionUpdateMaxResolution = void(*)(void*, int32_t, int32_t, int32_t, bool, const MethodInfo*);
static UFRPrecisionReadScreen g_precisionReadScreenWidth = nullptr;
static UFRPrecisionReadScreen g_precisionReadScreenHeight = nullptr;
static void* g_precisionOriginalUpdateMaxResolution = nullptr;
static UFRPrecisionHookState g_precisionUpdateMaxResolution{"HGResolutionSettings.UpdateMaxResolution(Int32,Int32,FullScreenMode,Boolean)"};
static const MethodInfo* g_precisionScreenSetResolutionMethod = nullptr;
static const MethodInfo* g_precisionScreenModeGetterMethod = nullptr;
static std::atomic<uint64_t> g_precisionResolutionPolicyCalls{0};
static std::atomic<uint64_t> g_precisionResolutionPolicyChanges{0};
static int32_t g_precisionLastPolicyTAAUHeight = -1;
static int32_t g_precisionLastPolicyBackBufferHeight = -1;
static int32_t g_precisionLastPolicySelectedHeight = -1;
static int32_t g_precisionDisplayNativeWidth = -1;
static int32_t g_precisionDisplayNativeHeight = -1;
static int32_t g_precisionNativeTargetWidth = -1;
static int32_t g_precisionNativeTargetHeight = -1;
static int g_precisionNativeTargetTier = -1;
static unsigned g_precisionNativeRequestAttempts = 0;

static bool ufr_precision_is_static(const MethodInfo* method)
{
    if (!method || !f_method_get_flags) return false;
    uint32_t implementation = 0;
    return (f_method_get_flags(method, &implementation) & 0x10) != 0;
}

static bool ufr_precision_is_byref(const Il2CppType* type)
{
    using IsByRef = bool(*)(const Il2CppType*);
    static IsByRef isByRef = (IsByRef)dlsym(RTLD_DEFAULT, "il2cpp_type_is_byref");
    return isByRef && type ? isByRef(type) : false;
}

static const MethodInfo* ufr_precision_find_method(Il2CppClass* cls, const char* name,
                                                   int returnType, bool instance,
                                                   std::initializer_list<int> parameters,
                                                   bool allowByref = false)
{
    if (!cls || !name || !f_class_get_methods || !f_method_get_name ||
        !f_method_get_flags || !f_method_get_param_count || !f_method_get_param ||
        !f_method_get_return_type || !f_type_get_type) return nullptr;
    void* iterator = nullptr;
    while (const MethodInfo* method = f_class_get_methods(cls, &iterator)) {
        const char* methodName = f_method_get_name(method);
        if (!methodName || strcmp(methodName, name)) continue;
        if (f_method_get_param_count(method) != parameters.size()) continue;
        if (ufr_precision_is_static(method) == instance) continue;
        const Il2CppType* returned = f_method_get_return_type(method);
        if (!returned || ufr_precision_is_byref(returned) || f_type_get_type(returned) != returnType) continue;
        bool matched = true;
        unsigned index = 0;
        for (int expected : parameters) {
            const Il2CppType* parameter = f_method_get_param(method, index++);
            if (!parameter || (!allowByref && ufr_precision_is_byref(parameter)) ||
                f_type_get_type(parameter) != expected) {
                matched = false;
                break;
            }
        }
        if (matched) return method;
    }
    return nullptr;
}

static const MethodInfo* ufr_precision_find_method_with_byref(
    Il2CppClass* cls, const char* name, int returnType, bool instance,
    std::initializer_list<int> parameters, std::initializer_list<bool> byref)
{
    if (parameters.size() != byref.size()) return nullptr;
    if (!cls || !name || !f_class_get_methods || !f_method_get_name ||
        !f_method_get_flags || !f_method_get_param_count || !f_method_get_param ||
        !f_method_get_return_type || !f_type_get_type) return nullptr;
    void* iterator = nullptr;
    while (const MethodInfo* method = f_class_get_methods(cls, &iterator)) {
        const char* methodName = f_method_get_name(method);
        if (!methodName || strcmp(methodName, name)) continue;
        if (f_method_get_param_count(method) != parameters.size()) continue;
        if (ufr_precision_is_static(method) == instance) continue;
        const Il2CppType* returned = f_method_get_return_type(method);
        if (!returned || ufr_precision_is_byref(returned) || f_type_get_type(returned) != returnType)
            continue;
        bool matched = true;
        unsigned index = 0;
        auto expected = parameters.begin();
        auto expectedByref = byref.begin();
        for (; expected != parameters.end(); ++expected, ++expectedByref, ++index) {
            const Il2CppType* parameter = f_method_get_param(method, index);
            if (!parameter || f_type_get_type(parameter) != *expected ||
                ufr_precision_is_byref(parameter) != *expectedByref) {
                matched = false;
                break;
            }
        }
        if (matched) return method;
    }
    return nullptr;
}

static void ufr_precision_log_shapes(Il2CppClass* cls, const char* label, const char* name)
{
    if (!cls || !f_class_get_methods || !f_method_get_name || !f_method_get_flags ||
        !f_method_get_param_count || !f_method_get_param || !f_method_get_return_type || !f_type_get_type)
        return;
    void* iterator = nullptr;
    using TypeNameFn = const char*(*)(const Il2CppType*);
    static TypeNameFn typeName = (TypeNameFn)dlsym(RTLD_DEFAULT, "il2cpp_type_get_name");
    bool found = false;
    while (const MethodInfo* method = f_class_get_methods(cls, &iterator)) {
        if (strcmp(f_method_get_name(method), name)) continue;
        found = true;
        uint32_t implementation = 0;
        const Il2CppType* returnType = f_method_get_return_type(method);
        int ret = returnType ? f_type_get_type(returnType) : -1;
        const char* returnName = typeName && returnType ? typeName(returnType) : "?";
        ULog("[PRECISION] %s.%s shape static=%d returnType=%d(%s) params=%u", label, name,
             (f_method_get_flags(method, &implementation) & 0x10) != 0, ret, returnName ?: "?",
             f_method_get_param_count(method));
        for (uint32_t i = 0; i < f_method_get_param_count(method); ++i) {
            const Il2CppType* parameter = f_method_get_param(method, i);
            int parameterType = parameter ? f_type_get_type(parameter) : -1;
            const char* parameterName = typeName && parameter ? typeName(parameter) : "?";
            ULog("[PRECISION] %s.%s param[%u] type=%d(%s) byref=%d", label, name, i,
                 parameterType, parameterName ?: "?", ufr_precision_is_byref(parameter));
        }
    }
    if (!found) ULog("[PRECISION] %s.%s unavailable", label, name);
}

static Il2CppClass* ufr_precision_find_class(const char* name, const char** assembly)
{
    for (const char* namespc : {"HG.Rendering.Runtime", "HG.Rendering.ScriptBridge", "UnityEngine.HyperGryph", "UnityEngine.Rendering", "Beyond.Scripts.Quality.Components", "Beyond.Scripts.Quality", ""}) {
        Il2CppClass* cls = ufr_find_loaded_class(namespc, name, assembly);
        if (cls) return cls;
    }
    return nullptr;
}

static bool ufr_precision_type_named(const Il2CppType* type, const char* expected)
{
    auto typeName = (char*(*)(const Il2CppType*))dlsym(RTLD_DEFAULT, "il2cpp_type_get_name");
    auto releaseName = (void(*)(void*))dlsym(RTLD_DEFAULT, "il2cpp_free");
    if (!type || !typeName || !releaseName) return false;
    char* name = typeName(type);
    bool matches = name && !strcmp(name, expected);
    if (name) releaseName(name);
    return matches;
}

static bool ufr_precision_panel_size(int32_t& width, int32_t& height)
{
    CGFloat scale = 0;
    return ufr_native_screen_backing_size(width, height, scale) &&
           ufr_pc_settings_valid_resolution(width, height);
}

// Both limits are heights. The original method derives width from the surface
// aspect ratio and handles the game's iFix dispatch.
static void ufr_precision_update_max_resolution_hook(void* self, int32_t taauHeight,
                                                     int32_t backBufferHeight, int32_t mode,
                                                     bool readGameSetting, const MethodInfo* method)
{
    auto original = (UFRPrecisionUpdateMaxResolution)
        __atomic_load_n(&g_precisionOriginalUpdateMaxResolution, __ATOMIC_ACQUIRE);
    if (!original) return;
    g_precisionResolutionPolicyCalls.fetch_add(1, std::memory_order_relaxed);
    g_precisionLastPolicyTAAUHeight = taauHeight;
    g_precisionLastPolicyBackBufferHeight = backBufferHeight;
    int32_t selectedHeight = -1;
    if (cfg_precision_target_res_active() && g_precisionReadScreenHeight) {
        int32_t height = g_precisionReadScreenHeight(g_precisionScreenHeightGetterMethod);
        if (height > 0 && height <= 8192) {
            const int tier = cfg_precision_target_resolution_tier();
            const bool explicitTarget = tier != 0;
            int32_t targetHeight = g_precisionNativeTargetHeight;
            if (tier == UFR_PC_PANEL_RESOLUTION_TIER) {
                // AppKit can report a new screen before Unity updates Screen.height.
                // Never use the last panel target to resolve this transition.
                int32_t panelWidth = 0, panelHeight = 0;
                targetHeight = ufr_precision_panel_size(panelWidth, panelHeight) ? panelHeight : height;
            } else if (tier == UFR_PC_SUPER120_RESOLUTION_TIER &&
                       g_precisionNativeTargetTier != tier &&
                       g_precisionDisplayNativeWidth > 0 && g_precisionDisplayNativeHeight > 0) {
                int32_t superW = 0, superH = 0;
                if (ufr_pc_resolve_target_resolution_tier(g_precisionDisplayNativeWidth,
                                                          g_precisionDisplayNativeHeight,
                                                          tier, superW, superH))
                    targetHeight = superH;
            }
            const bool hasNativeTarget = targetHeight > 0 && targetHeight <= 8192;
            if (explicitTarget && hasNativeTarget) {
                height = targetHeight;
            } else if (tier == 0 && hasNativeTarget) {
                // During a display transition Screen.height can still be the
                // smaller external surface while the old game request is high.
                height = std::min(height, targetHeight);
            }
            selectedHeight = height;
            // Non-positive values already mean "use current Screen size".
            if (taauHeight > 0) {
                if (explicitTarget) taauHeight = height;
                else if (tier == 0 && hasNativeTarget)
                    taauHeight = std::min(std::max(taauHeight, height), targetHeight);
                else taauHeight = std::max(taauHeight, height);
            }
            if (backBufferHeight > 0) {
                if (explicitTarget) backBufferHeight = height;
                else if (tier == 0 && hasNativeTarget)
                    backBufferHeight = std::min(std::max(backBufferHeight, height), targetHeight);
                else backBufferHeight = std::max(backBufferHeight, height);
            }
        }
    }
    g_precisionLastPolicySelectedHeight = selectedHeight;
    bool changed = taauHeight != g_precisionLastPolicyTAAUHeight ||
                   backBufferHeight != g_precisionLastPolicyBackBufferHeight;
    original(self, taauHeight, backBufferHeight, mode, readGameSetting, method);
    if (changed && g_precisionResolutionPolicyChanges.fetch_add(1, std::memory_order_relaxed) < 8)
        ULog("[PRECISION] resolution policy heights %d/%d -> %d/%d using real Screen.height=%d targetResActive=%d",
             g_precisionLastPolicyTAAUHeight, g_precisionLastPolicyBackBufferHeight,
             taauHeight, backBufferHeight, selectedHeight,
             cfg_precision_target_res_active() ? 1 : 0);
}

static float ufr_precision_floor_scale(float requested)
{
    return std::isfinite(requested) ? std::max(requested, 1.0f) : 1.0f;
}

[[maybe_unused]] static float ufr_precision_mip_bias_for_scale(float scale)
{
    if (!std::isfinite(scale) || scale >= 1.0f) return 0.0f;
    if (scale <= 0.5f) return -1.0f;
    return std::log2(scale);
}

static inline bool ufr_precision_cpp_temporal_graft_enabled(void)
{
#if defined(UFR_CPP_TEMPORAL_GRAFT_API)
    return cfg_cpp_temporal_graft();
#else
    return false;
#endif
}

static size_t g_precisionHGCameraJitterOffset = 0;
static bool g_precisionHGCameraJitterResolved = false;

static void ufr_precision_resolve_hg_camera_jitter_offset(Il2CppClass* cameraClass)
{
    if (!cameraClass || g_precisionHGCameraJitterResolved) return;
    g_precisionHGCameraJitterResolved = true;
    auto classGetFields = (void*(*)(Il2CppClass*, void**))dlsym(RTLD_DEFAULT, "il2cpp_class_get_fields");
    auto fieldGetName = (const char*(*)(void*))dlsym(RTLD_DEFAULT, "il2cpp_field_get_name");
    auto fieldGetType = (const Il2CppType*(*)(void*))dlsym(RTLD_DEFAULT, "il2cpp_field_get_type");
    auto fieldGetOffset = (size_t(*)(void*))dlsym(RTLD_DEFAULT, "il2cpp_field_get_offset");
    auto typeName = (const char*(*)(const Il2CppType*))dlsym(RTLD_DEFAULT, "il2cpp_type_get_name");
    if (!classGetFields || !fieldGetName || !fieldGetOffset) return;

    size_t namedOffset = 0;
    size_t vec2At68 = 0;
    void* iter = nullptr;
    unsigned count = 0;
    while (void* field = classGetFields(cameraClass, &iter)) {
        if (++count > 512) break;
        const char* name = fieldGetName(field);
        const size_t off = fieldGetOffset(field);
        const Il2CppType* ft = fieldGetType ? fieldGetType(field) : nullptr;
        const char* tname = (typeName && ft) ? typeName(ft) : "";
        const bool isJitterName = name && (strstr(name, "jitter") || strstr(name, "Jitter"));
        const bool isVec2Or4 = tname && (strstr(tname, "Vector2") != nullptr || strstr(tname, "Vector4") != nullptr);
        if (isJitterName || (off >= 0x58 && off <= 0x80)) {
            ULog("[CPP-TEMPORAL-GRAFT] HGCamera field=%s type=%s offset=0x%zx",
                 name ?: "?", tname ?: "?", off);
        }
        if (isJitterName && isVec2Or4 && namedOffset == 0) namedOffset = off;
        if (off == 0x68 && isVec2Or4) vec2At68 = off;
    }
    g_precisionHGCameraJitterOffset = namedOffset ? namedOffset : vec2At68;
    ULog("[CPP-TEMPORAL-GRAFT] resolved HGCamera jitter offset=0x%zx (named=0x%zx vec2At68=0x%zx)",
         g_precisionHGCameraJitterOffset, namedOffset, vec2At68);
}

static int ufr_precision_target_antialiasing(int metalfxMode)
{
    if (metalfxMode == 1) return 4;
    if (metalfxMode == 2) return ufr_precision_cpp_temporal_graft_enabled() ? 2 : 8;
    return 2;
}

static bool ufr_precision_antialiasing_is_temporal(int antialiasing)
{
    return antialiasing == 2 || antialiasing == 6 || antialiasing == 8 || antialiasing == 12;
}

static float ufr_precision_mip_bias_for_mode(float scale, int antialiasing)
{
    const float fullBias = ufr_precision_mip_bias_for_scale(scale);
    if (antialiasing == 4) return fullBias * 0.5f;
    return ufr_precision_antialiasing_is_temporal(antialiasing) ? fullBias : fullBias * 0.5f;
}

static float ufr_precision_effective_mip_bias(float scale, int antialiasing)
{
    return ufr_precision_mip_bias_for_mode(scale, antialiasing) + cfg_metalfx_mip_bias_offset();
}

static const char* ufr_precision_antialiasing_name(int antialiasing);
static bool ufr_precision_invoke_instance(const MethodInfo* method, void* self,
                                          std::initializer_list<void*> values);
static bool ufr_precision_read_int_instance(const MethodInfo* method, void* self, int32_t& value);

static bool ufr_precision_sync_hg_antialiasing(void* object, int32_t currentAA, int targetAA)
{
    if (!object || !g_precisionHGAASetterMethod || currentAA == targetAA) return false;
    g_precisionLastRequestedHGAA = targetAA;
    if (!ufr_precision_invoke_instance(g_precisionHGAASetterMethod, object,
                                       {(void*)&g_precisionLastRequestedHGAA}))
        return false;
    int32_t readback = currentAA;
    if (g_precisionHGAAGetterMethod)
        ufr_precision_read_int_instance(g_precisionHGAAGetterMethod, object, readback);
    g_precisionLastHGAA = readback;
    ULog("[PRECISION] HGCamera.antialiasing %d(%s) -> %d(%s) mode=%d",
         currentAA, ufr_precision_antialiasing_name(currentAA),
         readback, ufr_precision_antialiasing_name(readback), cfg_metalfx());
    return true;
}

static const char* ufr_precision_antialiasing_name(int antialiasing)
{
    switch (antialiasing) {
        case 0: return "None";
        case 1: return "FXAA";
        case 2: return "TemporalAntialiasing";
        case 4: return "MetalFXSpatial";
        case 6: return "TemporalAntialiasingWithMetalFXSpatial";
        case 8: return "MetalFXTemporal";
        case 12: return "MetalFXTemporalWithMetalFXSpatial";
        case 16: return "PSSR";
        case 32: return "DLSS";
        case 64: return "FSR3";
        default: return "Unknown";
    }
}

// The live package's RenderingScaleQualityMobile getter and its camera bridge
// both expose 1.2 as the highest compiled render-scale value.  The quality
// lock uses that observed package maximum for the HG/TAAU paths; Unity's
// ScalableBufferManager and fixed-DPI APIs retain their separate 1.0 floor
// because those APIs reject supersampling values on some Catalyst builds.
static constexpr float UFR_PRECISION_PACKAGE_MAX_SCALE = 1.2f;
static bool ufr_precision_cpp_research_active(void)
{
    if (ufr_runtime_stopping()) return false;
    const double until = g_precisionCppResearchUntil.load(std::memory_order_acquire);
    return until > 0.0 && since_start() < until && !ufr_cpp_spatial_failed();
}
static float ufr_precision_highest_scale(float requested)
{
    // Default OFF, activated only by a validated, expiring native CPP request.
    // Use the same policy for every existing HG/quality/TAAU setter/getter so
    // the periodic 1.2 lock cannot immediately undo the real 2/3 allocation.
    // Screen, ScalableBufferManager and fixed-DPI retain their own native-size
    // floors. This request is not a MetalFX or GPU-success claim.
    if (ufr_precision_cpp_research_active()) return 2.0f / 3.0f;
    if (!std::isfinite(requested)) {
        g_precisionScaleRaisedCalls.fetch_add(1, std::memory_order_relaxed);
        return UFR_PRECISION_PACKAGE_MAX_SCALE;
    }
    if (requested < UFR_PRECISION_PACKAGE_MAX_SCALE) {
        g_precisionScaleRaisedCalls.fetch_add(1, std::memory_order_relaxed);
        return UFR_PRECISION_PACKAGE_MAX_SCALE;
    }
    if (requested > UFR_PRECISION_PACKAGE_MAX_SCALE) {
        g_precisionScaleClampedCalls.fetch_add(1, std::memory_order_relaxed);
        return UFR_PRECISION_PACKAGE_MAX_SCALE;
    }
    return requested;
}

static float ufr_precision_selected_scale(float requested)
{
    // MetalFX Spatial owns the reconstruction from the real lower-resolution
    // scene target into the native drawable.  Do not let the normal 1.2
    // quality lock raise that input back to native or supersample it.
    const int mode = cfg_metalfx();
    if (mode == 1 || mode == 2) return cfg_metalfx_input_scale();
    if (mode == 0 && cfg_native_taau_scale_override()) {
        const float ratio = cfg_metalfx_input_scale();
        return ratio < 1.0f ? ratio : UFR_PRECISION_PACKAGE_MAX_SCALE;
    }
    return ufr_precision_highest_scale(requested);
}

__attribute__((noinline))
static void ufr_precision_scale_setter_hook(void* self, float requested, const MethodInfo* method)
{
    static std::atomic<uint64_t> hookCalls{0}; ufr_feature_hook("precision.scale_setter", hookCalls);
    auto original = (void(*)(void*, float, const MethodInfo*))
        __atomic_load_n(&g_precisionOriginalScaleSetter, __ATOMIC_ACQUIRE);
    if (!original) return;
    float selected = cfg_precision_force() ? ufr_precision_selected_scale(requested) : requested;
    g_precisionLastRequestedScale = requested;
    g_precisionLastSelectedScale = selected;
    g_precisionScaleSetterCalls.fetch_add(1, std::memory_order_relaxed);
    original(self, selected, method);
}

__attribute__((noinline))
static float ufr_precision_mobile_scale_getter_hook(void* self, const MethodInfo* method)
{
    auto original = (float(*)(void*, const MethodInfo*))
        __atomic_load_n(&g_precisionOriginalMobileScaleGetter, __ATOMIC_ACQUIRE);
    if (!original) return 1.0f;
    float requested = original(self, method);
    float selected = cfg_precision_force() ? ufr_precision_selected_scale(requested) : requested;
    g_precisionLastRequestedScale = requested;
    g_precisionLastSelectedScale = selected;
    g_precisionMobileScaleGetterCalls.fetch_add(1, std::memory_order_relaxed);
    return selected;
}

__attribute__((noinline))
static float ufr_precision_pc_scale_getter_hook(void* self, const MethodInfo* method)
{
    auto original = (float(*)(void*, const MethodInfo*))
        __atomic_load_n(&g_precisionOriginalPCScaleGetter, __ATOMIC_ACQUIRE);
    if (!original) return 1.0f;
    float requested = original(self, method);
    float selected = cfg_precision_force() ? ufr_precision_selected_scale(requested) : requested;
    g_precisionLastRequestedScale = requested;
    g_precisionLastSelectedScale = selected;
    g_precisionPCScaleGetterCalls.fetch_add(1, std::memory_order_relaxed);
    return selected;
}

__attribute__((noinline))
static float ufr_precision_dynamic_handler_current_scale_hook(void* self, const MethodInfo* method)
{
    auto original = (float(*)(void*, const MethodInfo*))
        __atomic_load_n(&g_precisionOriginalDynamicHandlerCurrentScale, __ATOMIC_ACQUIRE);
    if (!original) return UFR_PRECISION_PACKAGE_MAX_SCALE;
    float requested = original(self, method);
    float selected = cfg_precision_dynamic_request()
        ? ufr_precision_highest_scale(requested) : requested;
    if (cfg_precision_dynamic_request() && selected != requested)
        ULog("[PRECISION] DynamicResolutionHandler.GetCurrentScale requested=%.4f selected=%.4f",
             requested, selected);
    return selected;
}

__attribute__((noinline))
static bool ufr_precision_hg_allow_getter_hook(void* self, const MethodInfo* method)
{
    auto original = (bool(*)(void*, const MethodInfo*))
        __atomic_load_n(&g_precisionOriginalHGAllowGetter, __ATOMIC_ACQUIRE);
    if (!original) return false;
    bool requested = original(self, method);
    g_precisionLastAllowDynamic = requested ? 1 : 0;
    g_precisionAllowDynamicGetterCalls.fetch_add(1, std::memory_order_relaxed);
    if (cfg_precision_dynamic_request()) return true;
    return cfg_precision_force() ? false : requested;
}

__attribute__((noinline))
static void ufr_precision_hg_allow_setter_hook(void* self, bool requested, const MethodInfo* method)
{
    auto original = (void(*)(void*, bool, const MethodInfo*))
        __atomic_load_n(&g_precisionOriginalHGAllowSetter, __ATOMIC_ACQUIRE);
    if (!original) return;
    g_precisionLastAllowDynamic = requested ? 1 : 0;
    g_precisionAllowDynamicSetterCalls.fetch_add(1, std::memory_order_relaxed);
    original(self, cfg_precision_dynamic_request() ? true : (cfg_precision_force() ? false : requested), method);
}

__attribute__((noinline))
static bool ufr_precision_hg_low_res_scale_half_getter_hook(void* self, const MethodInfo* method)
{
    auto original = (bool(*)(void*, const MethodInfo*))
        __atomic_load_n(&g_precisionOriginalHGLowResScaleHalfGetter, __ATOMIC_ACQUIRE);
    if (!original) return false;
    bool requested = original(self, method);
    g_precisionLastHGLowResScaleHalf = requested ? 1 : 0;
    // This flag selects the half-resolution branch inside HGCamera; it is a
    // policy getter, not a hardware capability.  Returning false is the
    // smallest verified intervention that can make the package allocate the
    // full render target after UpdateRenderingScale.
    return cfg_precision_force() ? false : requested;
}

__attribute__((noinline))
static bool ufr_precision_unity_allow_getter_hook(void* self, const MethodInfo* method)
{
    auto original = (bool(*)(void*, const MethodInfo*))
        __atomic_load_n(&g_precisionOriginalUnityAllowGetter, __ATOMIC_ACQUIRE);
    if (!original) return false;
    bool requested = original(self, method);
    g_precisionLastAllowDynamic = requested ? 1 : 0;
    g_precisionAllowDynamicGetterCalls.fetch_add(1, std::memory_order_relaxed);
    if (cfg_precision_dynamic_request()) return true;
    return cfg_precision_force() ? false : requested;
}

__attribute__((noinline))
static void ufr_precision_unity_allow_setter_hook(void* self, bool requested, const MethodInfo* method)
{
    auto original = (void(*)(void*, bool, const MethodInfo*))
        __atomic_load_n(&g_precisionOriginalUnityAllowSetter, __ATOMIC_ACQUIRE);
    if (!original) return;
    g_precisionLastAllowDynamic = requested ? 1 : 0;
    g_precisionAllowDynamicSetterCalls.fetch_add(1, std::memory_order_relaxed);
    original(self, cfg_precision_dynamic_request() ? true : (cfg_precision_force() ? false : requested), method);
}

__attribute__((noinline))
static float ufr_precision_fixed_dpi_getter_hook(const MethodInfo* method)
{
    auto original = (float(*)(const MethodInfo*))
        __atomic_load_n(&g_precisionOriginalFixedDPIGetter, __ATOMIC_ACQUIRE);
    if (!original) return 1.0f;
    float requested = original(method);
    g_precisionLastFixedDPI = requested;
    return cfg_precision_force() ? ufr_precision_floor_scale(requested) : requested;
}

__attribute__((noinline))
static void ufr_precision_fixed_dpi_setter_hook(float requested, const MethodInfo* method)
{
    auto original = (void(*)(float, const MethodInfo*))
        __atomic_load_n(&g_precisionOriginalFixedDPISetter, __ATOMIC_ACQUIRE);
    if (!original) return;
    g_precisionLastFixedDPI = requested;
    original(cfg_precision_force() ? ufr_precision_floor_scale(requested) : requested, method);
}

__attribute__((noinline))
static void ufr_precision_taau_scale_setter_hook(void* self, float requested, const MethodInfo* method)
{
    auto original = (void(*)(void*, float, const MethodInfo*))
        __atomic_load_n(&g_precisionOriginalTAAUScaleSetter, __ATOMIC_ACQUIRE);
    if (!original) return;
    // Managed TAAUPassConstructor derives taauScaleFactor from actual
    // sceneRT / taauRT dimensions; forcing > 1.0 (e.g. 1.2 on 1:1 textures)
    // stretches shader UVs past 1.0 and streaks the image. Observe only.
    g_precisionTAAUScaleCalls.fetch_add(1, std::memory_order_relaxed);
    original(self, requested, method);
}

__attribute__((noinline))
static float ufr_precision_taau_scale_getter_hook(void* self, const MethodInfo* method)
{
    auto original = (float(*)(void*, const MethodInfo*))
        __atomic_load_n(&g_precisionOriginalTAAUScaleGetter, __ATOMIC_ACQUIRE);
    if (!original) return 1.0f;
    return original(self, method);
}

__attribute__((noinline))
static void ufr_precision_sharpen_setter_hook(void* self, float requested, const MethodInfo* method)
{
    auto original = (void(*)(void*, float, const MethodInfo*))
        __atomic_load_n(&g_precisionOriginalSharpenSetter, __ATOMIC_ACQUIRE);
    if (!original) return;
    // TAAU's sharpenStrength is a normalized [0,1] value in this pipeline.
    // Preserve a newer build's stronger value, otherwise use the maximum
    // normalized value that the component can represent.
    float selected = cfg_precision_force() ? std::max(std::min(requested, 1.0f), 1.0f) : requested;
    g_precisionSharpenCalls.fetch_add(1, std::memory_order_relaxed);
    original(self, selected, method);
}

__attribute__((noinline))
static float ufr_precision_sharpen_getter_hook(void* self, const MethodInfo* method)
{
    auto original = (float(*)(void*, const MethodInfo*))
        __atomic_load_n(&g_precisionOriginalSharpenGetter, __ATOMIC_ACQUIRE);
    if (!original) return 1.0f;
    float requested = original(self, method);
    return cfg_precision_force() ? std::max(std::min(requested, 1.0f), 1.0f) : requested;
}

__attribute__((noinline))
static void ufr_precision_aa_setter_hook(int32_t requested, const MethodInfo* method)
{
    static std::atomic<uint64_t> hookCalls{0}; ufr_feature_hook("precision.aa_setter", hookCalls);
    auto original = (void(*)(int32_t, const MethodInfo*))
        __atomic_load_n(&g_precisionOriginalAASetter, __ATOMIC_ACQUIRE);
    if (!original) return;
    int32_t selected = cfg_precision_force() ? std::max(requested, int32_t{8}) : requested;
    g_precisionAACalls.fetch_add(1, std::memory_order_relaxed);
    original(selected, method);
}

__attribute__((noinline))
static int32_t ufr_precision_aa_getter_hook(const MethodInfo* method)
{
    auto original = (int32_t(*)(const MethodInfo*))
        __atomic_load_n(&g_precisionOriginalAAGetter, __ATOMIC_ACQUIRE);
    if (!original) return 8;
    int32_t requested = original(method);
    return cfg_precision_force() ? std::max(requested, int32_t{8}) : requested;
}

#define UFR_PRECISION_BOOL_GETTER_HOOK(FN, ORIGINAL, DESIRED) \
__attribute__((noinline)) static bool FN(void* self, const MethodInfo* method) \
{ \
    auto original = (bool(*)(void*, const MethodInfo*))__atomic_load_n(&ORIGINAL, __ATOMIC_ACQUIRE); \
    if (!original) return false; \
    bool requested = original(self, method); \
    const bool force = cfg_metalfx_force(); \
    bool selected = force ? (DESIRED) : requested; \
    if (force && selected != requested) g_precisionDisableUpscalerCalls.fetch_add(1, std::memory_order_relaxed); \
    return selected; \
}

UFR_PRECISION_BOOL_GETTER_HOOK(ufr_precision_metalfx_spatial_getter_hook,
                               g_precisionOriginalMetalFXSpatialGetter, cfg_metalfx() == 1)
__attribute__((noinline))
static bool ufr_precision_metalfx_temporal_getter_hook(void* self, const MethodInfo* method)
{
    auto original = (bool(*)(void*, const MethodInfo*))
        __atomic_load_n(&g_precisionOriginalMetalFXTemporalGetter, __ATOMIC_ACQUIRE);
    if (!original) return false;
    bool requested = original(self, method);
    g_precisionMetalFXTemporalGetterCalls.fetch_add(1, std::memory_order_relaxed);
    const bool force = cfg_metalfx_force();
    bool selected = force ? (cfg_metalfx() == 2 && !ufr_precision_cpp_temporal_graft_enabled()) : requested;
    if (force && selected != requested)
        g_precisionDisableUpscalerCalls.fetch_add(1, std::memory_order_relaxed);
    return selected;
}
UFR_PRECISION_BOOL_GETTER_HOOK(ufr_precision_fsr3_getter_hook,
                               g_precisionOriginalFSR3Getter, false)
UFR_PRECISION_BOOL_GETTER_HOOK(ufr_precision_dlss_getter_hook,
                               g_precisionOriginalDLSSGetter, false)

#undef UFR_PRECISION_BOOL_GETTER_HOOK

__attribute__((noinline))
static void ufr_precision_resize_buffers_hook(float width, float height, const MethodInfo* method)
{
    auto original = (void(*)(float, float, const MethodInfo*))
        __atomic_load_n(&g_precisionOriginalResizeBuffers, __ATOMIC_ACQUIRE);
    if (!original) return;
    g_precisionResizeCalls.fetch_add(1, std::memory_order_relaxed);
    if (cfg_precision_force()) {
        width = ufr_precision_floor_scale(width);
        height = ufr_precision_floor_scale(height);
    }
    original(width, height, method);
}

__attribute__((noinline))
static float ufr_precision_width_scale_getter_hook(const MethodInfo* method)
{
    auto original = (float(*)(const MethodInfo*))
        __atomic_load_n(&g_precisionOriginalWidthScaleGetter, __ATOMIC_ACQUIRE);
    if (!original) return 1.0f;
    float requested = original(method);
    return cfg_precision_force() ? ufr_precision_floor_scale(requested) : requested;
}

__attribute__((noinline))
static float ufr_precision_height_scale_getter_hook(const MethodInfo* method)
{
    auto original = (float(*)(const MethodInfo*))
        __atomic_load_n(&g_precisionOriginalHeightScaleGetter, __ATOMIC_ACQUIRE);
    if (!original) return 1.0f;
    float requested = original(method);
    return cfg_precision_force() ? ufr_precision_floor_scale(requested) : requested;
}

__attribute__((noinline))
static void ufr_precision_width_scale_setter_hook(float requested, const MethodInfo* method)
{
    auto original = (void(*)(float, const MethodInfo*))
        __atomic_load_n(&g_precisionOriginalWidthScaleSetter, __ATOMIC_ACQUIRE);
    if (!original) return;
    original(cfg_precision_force() ? ufr_precision_floor_scale(requested) : requested, method);
}

__attribute__((noinline))
static void ufr_precision_height_scale_setter_hook(float requested, const MethodInfo* method)
{
    auto original = (void(*)(float, const MethodInfo*))
        __atomic_load_n(&g_precisionOriginalHeightScaleSetter, __ATOMIC_ACQUIRE);
    if (!original) return;
    original(cfg_precision_force() ? ufr_precision_floor_scale(requested) : requested, method);
}

#define UFR_PRECISION_BOOL_TOGGLE_HOOK(FN, ORIGINAL, STATE, DESIRED, COUNTER) \
__attribute__((noinline)) static void FN(void* self, bool requested, const MethodInfo* method) \
{ \
    auto original = (void(*)(void*, bool, const MethodInfo*))__atomic_load_n(&ORIGINAL, __ATOMIC_ACQUIRE); \
    if (!original) return; \
    bool selected = cfg_metalfx_force() ? (DESIRED) : requested; \
    if (cfg_metalfx_force() && selected != requested) COUNTER.fetch_add(1, std::memory_order_relaxed); \
    original(self, selected, method); \
}

UFR_PRECISION_BOOL_TOGGLE_HOOK(ufr_precision_taau_spatial_hook, g_precisionOriginalTAAUSpatial,
                               g_precisionTAAUSpatial, cfg_metalfx() == 1, g_precisionDisableUpscalerCalls)
UFR_PRECISION_BOOL_TOGGLE_HOOK(ufr_precision_taau_temporal_hook, g_precisionOriginalTAAUTemporal,
                               g_precisionTAAUTemporal, false, g_precisionDisableUpscalerCalls)
UFR_PRECISION_BOOL_TOGGLE_HOOK(ufr_precision_spatial_hook, g_precisionOriginalSpatial,
                               g_precisionSpatial, cfg_metalfx() == 1, g_precisionDisableUpscalerCalls)
UFR_PRECISION_BOOL_TOGGLE_HOOK(ufr_precision_temporal_hook, g_precisionOriginalTemporal,
                               g_precisionTemporal, cfg_metalfx() == 2, g_precisionDisableUpscalerCalls)
UFR_PRECISION_BOOL_TOGGLE_HOOK(ufr_precision_fsr3_hook, g_precisionOriginalFSR3,
                               g_precisionFSR3, false, g_precisionDisableUpscalerCalls)
UFR_PRECISION_BOOL_TOGGLE_HOOK(ufr_precision_dlss_hook, g_precisionOriginalDLSS,
                               g_precisionDLSS, false, g_precisionDisableUpscalerCalls)

#undef UFR_PRECISION_BOOL_TOGGLE_HOOK

static void ufr_precision_disarm_cpp_spatial_for_managed_path(void)
{
    g_precisionCppResearchUntil.store(0.0, std::memory_order_release);
    g_precisionCppResearchPersistent.store(false, std::memory_order_release);
    ufr_cpp_spatial_arm(nil, 0, 0.0, 0.0);
    ufr_cpp_spatial_evidence_arm(nil, 0.0, 0.0);
    ufr_cpp_native_pixels_arm(nil, 0.0, 0.0);
    g_precisionLastApply = -1000.0;
    g_precisionStatusQueued.store(true, std::memory_order_release);
}

__attribute__((noinline))
static bool ufr_precision_cpp_render_path_getter_hook(const MethodInfo* method)
{
    auto original = (bool(*)(const MethodInfo*))
        __atomic_load_n(&g_precisionOriginalCppRenderPath, __ATOMIC_ACQUIRE);
    bool observed = original ? original(method) : false;
    g_precisionCppRenderPathCalls.fetch_add(1, std::memory_order_relaxed);
    g_precisionLastObservedCppRenderPath.store(observed ? 1 : 0, std::memory_order_release);

    const int override = cfg_cpp_render_path_override();
    if (override < 0 || cfg_observe()) return observed;
    if (override == 0) {
        // Only route through managed RenderGraph when a loaded 3D scene is
        // live AND MetalFX Temporal (mode 2) is active WITHOUT C++ Temporal Graft.
        if (!g_ufrActive3DSceneReady.load(std::memory_order_acquire) ||
            cfg_metalfx() != 2 || ufr_precision_cpp_temporal_graft_enabled()) {
            g_precisionCppRenderPathDeferredForScene.fetch_add(1, std::memory_order_relaxed);
            return observed;
        }
        g_precisionCppRenderPathForcedFalse.fetch_add(1, std::memory_order_relaxed);
        const bool firstForce = !g_precisionCppRenderPathOverrideLogged;
        if (firstForce || g_precisionCppResearchUntil.load(std::memory_order_acquire) > 0.0)
            ufr_precision_disarm_cpp_spatial_for_managed_path();
        if (firstForce) {
            g_precisionCppRenderPathOverrideLogged = true;
            ULog("[PRECISION] experimental cppRenderPath override active -> 0 (managed RenderGraph)");
        }
        return false;
    }
    return true;
}

static void ufr_precision_install(const MethodInfo* method, void* replacement, void** original,
                                  UFRPrecisionHookState& state)
{
    if (!method || state.installed) return;
    state.attempted = true;
    void* address = ufr_method_address(method, state.label);
    if (address && ufr_trace_entry(address, replacement, original, state.label)) {
        state.installed = true;
        ULog("[PRECISION] %s hook installed", state.label);
    } else if (address) {
        ULog("[PRECISION] %s hook skipped by native prologue/signature guard", state.label);
    }
}

static bool ufr_precision_invoke_static(const MethodInfo* method, std::initializer_list<void*> values)
{
    if (!method || !f_runtime_invoke) return false;
    std::vector<void*> args(values);
    Il2CppObject* exception = nullptr;
    f_runtime_invoke(method, nullptr, args.empty() ? nullptr : args.data(), &exception);
    if (exception) {
        g_precisionInvokeFailures.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    return true;
}

// Invoke an instance method only on an object returned by Unity's own object
// registry.  The array is pinned by the caller while this runs, so the object
// pointer remains valid even if the managed GC is active.  Keeping this helper
// separate from the static setter path also makes it explicit which calls are
// real live-object applications rather than metadata-only hook installation.
static bool ufr_precision_invoke_instance(const MethodInfo* method, void* self,
                                          std::initializer_list<void*> values)
{
    if (!method || !self || !f_runtime_invoke) return false;
    std::vector<void*> args(values);
    Il2CppObject* exception = nullptr;
    f_runtime_invoke(method, self, args.empty() ? nullptr : args.data(), &exception);
    if (exception) {
        g_precisionInvokeFailures.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    return true;
}

static bool ufr_precision_mark_seen_instance(void* object)
{
    if (!object) return false;
    if (std::find(g_precisionScannedInstances.begin(), g_precisionScannedInstances.end(), object) !=
                g_precisionScannedInstances.end())
        return false;
    // The list is only an identity cache; it never owns managed objects.  A
    // bounded cache avoids unbounded native growth in a long-running client.
    if (g_precisionScannedInstances.size() >= 2048)
        g_precisionScannedInstances.erase(g_precisionScannedInstances.begin(),
                                          g_precisionScannedInstances.begin() + 512);
    g_precisionScannedInstances.push_back(object);
    return true;
}

static bool ufr_precision_read_original_bool(void* original, void* self,
                                             const MethodInfo* method, bool& value)
{
    if (!original || !self || !method) return false;
    auto getter = (bool(*)(void*, const MethodInfo*))original;
    value = getter(self, method);
    return true;
}

static bool ufr_precision_read_int_instance(const MethodInfo* method, void* self, int32_t& value)
{
    if (!method || !self || !f_runtime_invoke || !f_object_unbox) return false;
    Il2CppObject* exception = nullptr;
    Il2CppObject* boxed = f_runtime_invoke(method, self, nullptr, &exception);
    void* bytes = !exception && boxed ? f_object_unbox(boxed) : nullptr;
    if (!bytes) return false;
    memcpy(&value, bytes, sizeof(value));
    return true;
}

static bool ufr_precision_read_int_static(const MethodInfo* method, int32_t& value)
{
    if (!method || !f_runtime_invoke || !f_object_unbox) return false;
    Il2CppObject* exception = nullptr;
    Il2CppObject* boxed = f_runtime_invoke(method, nullptr, nullptr, &exception);
    void* bytes = !exception && boxed ? f_object_unbox(boxed) : nullptr;
    if (!bytes) return false;
    memcpy(&value, bytes, sizeof(value));
    return true;
}

static bool ufr_precision_view_pixel_size(CGRect bounds, CGFloat scale,
                                           int32_t& width, int32_t& height)
{
    double w = bounds.size.width * scale, h = bounds.size.height * scale;
    if (!std::isfinite(scale) || scale <= 0 || !std::isfinite(w) || !std::isfinite(h) ||
        w < 64 || h < 64 || w > 8192 || h > 8192) return false;
    width = (int32_t)std::lround(w) & ~1;
    height = (int32_t)std::lround(h) & ~1;
    return true;
}

static id ufr_precision_find_unity_view(void)
{
    Class viewClass = NSClassFromString(@"UnityView");
    if (!viewClass) return nil;
    auto getView = (id(*)())dlsym(RTLD_DEFAULT, "UnityGetGLView");
    id direct = getView ? getView() : nil;
    if ([direct isKindOfClass:viewClass]) return direct;

    Class appClass = NSClassFromString(@"UIApplication");
    SEL shared = sel_registerName("sharedApplication");
    if (![appClass respondsToSelector:shared]) return nil;
    id app = ((id(*)(id, SEL))objc_msgSend)((id)appClass, shared);
    SEL scenesSelector = sel_registerName("connectedScenes");
    SEL windowsSelector = sel_registerName("windows");
    NSMutableArray* windows = [NSMutableArray array];
    if ([app respondsToSelector:scenesSelector]) {
        id scenes = ((id(*)(id, SEL))objc_msgSend)(app, scenesSelector);
        for (id scene in scenes) {
            if (![scene respondsToSelector:windowsSelector]) continue;
            id list = ((id(*)(id, SEL))objc_msgSend)(scene, windowsSelector);
            if ([list isKindOfClass:[NSArray class]]) [windows addObjectsFromArray:list];
        }
    }
    if (!windows.count && [app respondsToSelector:windowsSelector]) {
        id list = ((id(*)(id, SEL))objc_msgSend)(app, windowsSelector);
        if ([list isKindOfClass:[NSArray class]]) [windows addObjectsFromArray:list];
    }
    // UnityView is normally directly below the window. Bound traversal also
    // handles Catalyst wrappers without caching an unretained view pointer.
    NSMutableArray* pending = [windows mutableCopy];
    SEL hiddenSelector = sel_registerName("isHidden");
    SEL subviewsSelector = sel_registerName("subviews");
    unsigned examined = 0;
    while (pending.count && examined++ < 1024) {
        id view = pending.lastObject;
        [pending removeLastObject];
        if ([view respondsToSelector:hiddenSelector] &&
            ((BOOL(*)(id, SEL))objc_msgSend)(view, hiddenSelector)) continue;
        if ([view isKindOfClass:viewClass]) return view;
        if (![view respondsToSelector:subviewsSelector]) continue;
        id list = ((id(*)(id, SEL))objc_msgSend)(view, subviewsSelector);
        if ([list isKindOfClass:[NSArray class]]) [pending addObjectsFromArray:list];
    }
    return nil;
}

static bool ufr_precision_window_backing_size(int32_t& width, int32_t& height,
                                              CGFloat& backingScale)
{
    if (![NSThread isMainThread]) return false;
    return ufr_native_window_backing_size(width, height, backingScale);
}

static CGFloat ufr_precision_resolve_native_backing_scale(CGFloat viewScale, CGFloat screenScale)
{
    const double validView = (std::isfinite(viewScale) && viewScale > 0.0 && viewScale <= 16.0)
        ? double(viewScale) : 0.0;
    const double validScreen = (std::isfinite(screenScale) && screenScale > 0.0 && screenScale <= 16.0)
        ? double(screenScale) : 0.0;
    // The AppKit backing query is authoritative when available. This fallback
    // must still describe the current display, not the largest scale observed
    // earlier, because Catalyst can move a window from Retina to a 1x display
    // without changing UIScreen.nativeScale at the same time.
    return CGFloat(validScreen > 0.0 ? validScreen : validView);
}

static bool ufr_precision_display_native_size(int32_t& width, int32_t& height)
{
    width = cfg_integer("UFR_RENDER_WIDTH", 0, 0, 8192);
    height = cfg_integer("UFR_RENDER_HEIGHT", 0, 0, 8192);
    if (width || height) {
        if (width >= 64 && height >= 64 && !(width & 1) && !(height & 1)) {
            g_precisionDisplayNativeWidth = width;
            g_precisionDisplayNativeHeight = height;
            return true;
        }
        return false;
    }
    id view = ufr_precision_find_unity_view();
    CGFloat appKitScale = 0.0;
    if (ufr_precision_window_backing_size(width, height, appKitScale)) {
        if (width != g_precisionDisplayNativeWidth || height != g_precisionDisplayNativeHeight)
            ULog("[PRECISION] native display from NSWindow contentView backing=%dx%d scale=%.3f",
                 width, height, (double)appKitScale);
        g_precisionDisplayNativeWidth = width;
        g_precisionDisplayNativeHeight = height;
        return true;
    }
    SEL boundsSelector = sel_registerName("bounds");
    SEL scaleSelector = sel_registerName("contentScaleFactor");
    if (![view respondsToSelector:boundsSelector] || ![view respondsToSelector:scaleSelector]) return false;
    CGRect bounds = ((CGRect(*)(id, SEL))objc_msgSend)(view, boundsSelector);
    CGFloat viewScale = ((CGFloat(*)(id, SEL))objc_msgSend)(view, scaleSelector);
    CGFloat screenScale = 0.0;
    SEL windowSel = sel_registerName("window");
    SEL screenSel = sel_registerName("screen");
    SEL nativeScaleSel = sel_registerName("nativeScale");
    SEL uiScaleSel = sel_registerName("scale");
    id window = [view respondsToSelector:windowSel] ? ((id(*)(id, SEL))objc_msgSend)(view, windowSel) : nil;
    id screen = (window && [window respondsToSelector:screenSel]) ? ((id(*)(id, SEL))objc_msgSend)(window, screenSel) : nil;
    if (!screen) {
        Class screenCls = NSClassFromString(@"UIScreen");
        SEL mainSel = sel_registerName("mainScreen");
        if (screenCls && [screenCls respondsToSelector:mainSel])
            screen = ((id(*)(id, SEL))objc_msgSend)((id)screenCls, mainSel);
    }
    if (screen) {
        if ([screen respondsToSelector:nativeScaleSel])
            screenScale = ((CGFloat(*)(id, SEL))objc_msgSend)(screen, nativeScaleSel);
        if ((!std::isfinite(screenScale) || screenScale <= 0.0) && [screen respondsToSelector:uiScaleSel])
            screenScale = ((CGFloat(*)(id, SEL))objc_msgSend)(screen, uiScaleSel);
    }
    const CGFloat scale = ufr_precision_resolve_native_backing_scale(viewScale, screenScale);
    if (!ufr_precision_view_pixel_size(bounds, scale, width, height)) return false;
    if (width != g_precisionDisplayNativeWidth || height != g_precisionDisplayNativeHeight)
        ULog("[PRECISION] native display from UIKit bounds=%dx%d viewScale=%.3f screenScale=%.3f",
             width, height, (double)viewScale, (double)screenScale);
    g_precisionDisplayNativeWidth = width;
    g_precisionDisplayNativeHeight = height;
    return true;
}

static bool ufr_precision_native_target(int tier, int32_t& width, int32_t& height)
{
    if (tier == UFR_PC_PANEL_RESOLUTION_TIER) return ufr_precision_panel_size(width, height);
    int32_t nativeWidth = 0, nativeHeight = 0;
    if (!ufr_precision_display_native_size(nativeWidth, nativeHeight)) return false;
    if (tier == 0) {
        width = nativeWidth;
        height = nativeHeight;
        return true;
    }
    return ufr_pc_resolve_target_resolution_tier(nativeWidth, nativeHeight, tier, width, height);
}

static void ufr_precision_request_native_surface(void)
{
    if (!cfg_precision_target_res_active() || ![NSThread isMainThread] ||
        !g_precisionUpdateMaxResolution.installed || !g_precisionScreenSetResolutionMethod ||
        !g_precisionReadScreenWidth || !g_precisionReadScreenHeight) return;
    int32_t width = 0, height = 0;
    const int tier = cfg_precision_target_resolution_tier();
    if (!ufr_precision_native_target(tier, width, height)) {
        if (tier == UFR_PC_PANEL_RESOLUTION_TIER) g_precisionNativeTargetTier = -1;
        return;
    }
    if (width != g_precisionNativeTargetWidth || height != g_precisionNativeTargetHeight ||
        tier != g_precisionNativeTargetTier) {
        g_precisionNativeTargetTier = tier;
        g_precisionNativeTargetWidth = width;
        g_precisionNativeTargetHeight = height;
        g_precisionNativeRequestAttempts = 0;
        if (g_precisionMetalFXSpatialProductionArmed &&
            (g_precisionMetalFXSpatialProductionOutputWidth != (NSUInteger)width ||
             g_precisionMetalFXSpatialProductionOutputHeight != (NSUInteger)height)) {
            ufr_cpp_spatial_arm(nil, 0, 0.0, 0.0);
            g_precisionMetalFXSpatialProductionArmed = false;
            g_precisionMetalFXSpatialProductionInputWidth = 0;
            g_precisionMetalFXSpatialProductionInputHeight = 0;
            g_precisionMetalFXSpatialProductionOutputWidth = 0;
            g_precisionMetalFXSpatialProductionOutputHeight = 0;
            g_precisionStatusQueued.store(true, std::memory_order_release);
            ULog("[MTLFX] production Spatial graft disarmed for target resolution change -> %dx%d",
                 width, height);
        }
    }
    int32_t currentWidth = g_precisionReadScreenWidth(g_precisionScreenWidthGetterMethod);
    int32_t currentHeight = g_precisionReadScreenHeight(g_precisionScreenHeightGetterMethod);
    if (currentWidth == width && currentHeight == height) return;
    // A failed request must not cause endless surface reconstruction. A new
    // window/test size starts a new bounded attempt window; restarting also
    // resets it. Hook calls and requests are not GPU acceptance evidence.
    if (g_precisionNativeRequestAttempts >= 3) return;
    ++g_precisionNativeRequestAttempts;
    int32_t mode = 3, refreshRate = 0;
    int32_t observedMode = -1;
    if (ufr_precision_read_int_static(g_precisionScreenModeGetterMethod, observedMode) &&
        observedMode >= -1 && observedMode <= 3) mode = observedMode;
    if (ufr_precision_invoke_static(g_precisionScreenSetResolutionMethod,
                                    {&width, &height, &mode, &refreshRate})) {
        if (tier != 0)
            g_ufrPrecisionSurfaceOverridden.store(true, std::memory_order_release);
        g_precisionNativeResolutionWrites.fetch_add(1, std::memory_order_relaxed);
        ULog("[PRECISION] real Screen.SetResolution request=%dx%d current=%dx%d tier=%d mode=%d attempt=%u",
             width, height, currentWidth, currentHeight, tier,
             mode, g_precisionNativeRequestAttempts);
    }
}

static bool ufr_precision_read_float_instance(const MethodInfo* method, void* self, float& value)
{
    if (!method || !self || !f_runtime_invoke || !f_object_unbox) return false;
    Il2CppObject* exception = nullptr;
    Il2CppObject* boxed = f_runtime_invoke(method, self, nullptr, &exception);
    void* bytes = !exception && boxed ? f_object_unbox(boxed) : nullptr;
    if (!bytes) return false;
    memcpy(&value, bytes, sizeof(value));
    return std::isfinite(value);
}

static float ufr_precision_global_mip_bias_scale(void)
{
    const int mode = cfg_metalfx();
    if (mode == 1 || mode == 2) return cfg_metalfx_input_scale();
    if (mode == 0) return ufr_precision_selected_scale(UFR_PRECISION_PACKAGE_MAX_SCALE);
    if (std::isfinite(g_precisionLastSelectedScale) && g_precisionLastSelectedScale > 0.0f)
        return g_precisionLastSelectedScale;
    if (std::isfinite(g_precisionLastHGRenderingScale) && g_precisionLastHGRenderingScale > 0.0f)
        return g_precisionLastHGRenderingScale;
    return 1.0f;
}

using UFRPrecisionHGGlobalCBFn = void(*)(void*, void*, void*, const void*, const MethodInfo*);
using UFRPrecisionHGGlobalMipBiasSetterFn = void(*)(void*, float, const MethodInfo*);
using UFRPrecisionHGGlobalMipBiasGetterFn = float(*)(void*, const MethodInfo*);

// The iOS 1.7.2 wrapper at HGCamera+0x0b2d7614 copies the by-value Matrix4x4
// before calling the implementation, which reads HGCamera+0x960 and writes it
// to ShaderVariablesGlobal+0x1a0. Writing the verified scalar setter before the
// original wrapper therefore updates the same CB on this frame without hooking
// the three-argument managed Update(FrameSettings, HGRenderPipeline, Boolean).
__attribute__((noinline))
static void ufr_precision_hg_global_cb_hook(void* self, void* cb, void* basicTransformConstants,
                                            const void* preTransform, const MethodInfo* method)
{
    static std::atomic<uint64_t> hookCalls{0};
    ufr_feature_hook("precision.hg_global_cb", hookCalls);
    auto original = (UFRPrecisionHGGlobalCBFn)
        __atomic_load_n(&g_precisionOriginalHGGlobalCB, __ATOMIC_ACQUIRE);
    if (!original) return;
    uint64_t intercepts = g_precisionGlobalMipBiasIntercepts.fetch_add(
        1, std::memory_order_relaxed) + 1;
    const bool forcePrecision = cfg_precision_force();
    if (forcePrecision && g_precisionHGGlobalMipBiasSetter) {
        float scale = ufr_precision_global_mip_bias_scale();
        int antialiasing = cfg_metalfx() == 0 ? 2 : g_precisionLastHGAA;
        if (antialiasing < 0)
            antialiasing = ufr_precision_target_antialiasing(cfg_metalfx());
        float target = ufr_precision_effective_mip_bias(scale, antialiasing);
        g_precisionTargetHGGlobalMipBias = target;
        auto setter = (UFRPrecisionHGGlobalMipBiasSetterFn)g_precisionHGGlobalMipBiasSetter;
        setter(self, target, g_precisionHGGlobalMipBiasSetterMethod);
        uint64_t writes = g_precisionGlobalMipBiasWrites.fetch_add(
            1, std::memory_order_relaxed) + 1;
        if ((writes & (writes - 1)) == 0)
            g_precisionStatusQueued.store(true, std::memory_order_release);
        static std::atomic<uint64_t> logged{0};
        if (logged.fetch_add(1, std::memory_order_relaxed) < 4)
            ULog("[PRECISION] GlobalCB mipBias scale=%.4f target=%.4f writes=%llu",
                 scale, target, (unsigned long long)writes);
    }
    original(self, cb, basicTransformConstants, preTransform, method);
    if (forcePrecision && g_precisionHGGlobalMipBiasGetter) {
        auto getter = (UFRPrecisionHGGlobalMipBiasGetterFn)g_precisionHGGlobalMipBiasGetter;
        float readback = getter(self, g_precisionHGGlobalMipBiasGetterMethod);
        if (std::isfinite(readback)) {
            g_precisionLastHGGlobalMipBias = readback;
            g_precisionLastHGGlobalCBReadback = readback;
            if (std::isfinite(g_precisionTargetHGGlobalMipBias) &&
                std::fabs(readback - g_precisionTargetHGGlobalMipBias) <= 1.e-4f)
                g_precisionGlobalMipBiasReadbackMatches.fetch_add(1, std::memory_order_relaxed);
        }
    }
    if ((intercepts & (intercepts - 1)) == 0)
        g_precisionStatusQueued.store(true, std::memory_order_release);
#if defined(UFR_CPP_TEMPORAL_TOPOLOGY_PROBE_API)
    if (UFRCPPTemporalTopologyProbe::Active()) {
        UFRCPPTemporalTopologyProbe::UpdateCameraSnapshot(
            g_precisionLastHGAA, cfg_metalfx(),
            g_precisionCppRenderPathForcedFalse.load(std::memory_order_relaxed) > 0 ? 0 : 1,
            ufr_precision_global_mip_bias_scale(), g_precisionLastHGGlobalMipBias,
            g_precisionLastHGSceneRTSize, g_precisionLastHGTAAURTSize, g_precisionLastHGFinalRTSize);
    }
#endif
#if defined(UFR_CPP_TEMPORAL_GRAFT_API)
    if (ufr_precision_cpp_temporal_graft_enabled()) {
        const uint32_t outW = g_precisionLastScreenWidth > 0 ? static_cast<uint32_t>(g_precisionLastScreenWidth) : 0u;
        const uint32_t outH = g_precisionLastScreenHeight > 0 ? static_cast<uint32_t>(g_precisionLastScreenHeight) : 0u;
        const int sharpenMode = std::max(0, g_ufrPCRuntimeSharpenMode.load(std::memory_order_acquire));
        UFRCPPTemporalGraft::UpdateRuntimeState(cfg_metalfx(), sharpenMode, outW, outH);
        if (UFRCPPTemporalGraft::Active()) {
            static std::once_flag temporalLayerHookOnce;
            std::call_once(temporalLayerHookOnce, [] { ufr_cpp_spatial_install_layer_hook(); });
        }
        if (self && g_precisionHGCameraJitterOffset >= 0x10) {
            const auto* jPtr = reinterpret_cast<const float*>(
                reinterpret_cast<const uint8_t*>(self) + g_precisionHGCameraJitterOffset);
            UFRCPPTemporalGraft::UpdateCameraJitter(jPtr[0], jPtr[1]);
        }
    }
#endif
}

static bool ufr_precision_read_bool_instance(const MethodInfo* method, void* self, bool& value)
{
    if (!method || !self || !f_runtime_invoke || !f_object_unbox) return false;
    Il2CppObject* exception = nullptr;
    Il2CppObject* boxed = f_runtime_invoke(method, self, nullptr, &exception);
    void* bytes = !exception && boxed ? f_object_unbox(boxed) : nullptr;
    if (!bytes) return false;
    value = *(const bool*)bytes;
    return true;
}

// Return a bounded diagnostic for HGCamera's valuetype RT-size properties.
// The live package exposes these as a managed Vector2/Vector2Int-like value;
// we only read the first two 32-bit lanes after IL2CPP unboxing and never use
// them as a write target.  This is enough to compare the camera's internal
// dimensions with the Metal render-target audit without guessing a field
// offset or a native struct ABI.
static std::string ufr_precision_read_size_summary(const MethodInfo* method, void* self,
                                                   int32_t* outWidth = nullptr,
                                                   int32_t* outHeight = nullptr)
{
    if (!method || !self || !f_runtime_invoke || !f_object_unbox) return {};
    Il2CppObject* exception = nullptr;
    Il2CppObject* boxed = f_runtime_invoke(method, self, nullptr, &exception);
    void* bytes = !exception && boxed ? f_object_unbox(boxed) : nullptr;
    if (!bytes) return {};
    const Il2CppType* type = f_method_get_return_type ? f_method_get_return_type(method) : nullptr;
    auto typeName = (const char*(*)(const Il2CppType*))dlsym(RTLD_DEFAULT, "il2cpp_type_get_name");
    const char* name = typeName && type ? typeName(type) : "valuetype";
    uint32_t lanes[2] = {0, 0};
    memcpy(lanes, bytes, sizeof(lanes));
    int32_t ints[2] = {(int32_t)lanes[0], (int32_t)lanes[1]};
    if (outWidth) *outWidth = ints[0];
    if (outHeight) *outHeight = ints[1];
    float floats[2] = {};
    memcpy(floats, lanes, sizeof(floats));
    char text[320];
    snprintf(text, sizeof(text), "%s raw=%08x,%08x int=%d,%d float=%.3f,%.3f",
             name ?: "valuetype", lanes[0], lanes[1], ints[0], ints[1], floats[0], floats[1]);
    return std::string(text);
}

// DynamicResolutionRequest is a package-defined valuetype.  Its fields are
// intentionally read through IL2CPP metadata instead of guessed offsets so a
// newer client cannot turn a diagnostic probe into a write to unrelated
// memory.  The raw bytes are useful here because the getter returns a struct,
// while the public API does not expose each member as a property.
static std::string ufr_precision_read_value_summary(const MethodInfo* method, void* self,
                                                    const char* label)
{
    if (!method || !self || !f_runtime_invoke || !f_object_unbox) return {};
    Il2CppObject* exception = nullptr;
    Il2CppObject* boxed = f_runtime_invoke(method, self, nullptr, &exception);
    void* bytes = !exception && boxed ? f_object_unbox(boxed) : nullptr;
    if (!bytes) return {};
    const Il2CppType* type = f_method_get_return_type ? f_method_get_return_type(method) : nullptr;
    auto typeName = (const char*(*)(const Il2CppType*))dlsym(RTLD_DEFAULT, "il2cpp_type_get_name");
    const char* name = typeName && type ? typeName(type) : "valuetype";
    auto classFromType = (Il2CppClass*(*)(const Il2CppType*))dlsym(RTLD_DEFAULT, "il2cpp_class_from_type");
    auto classValueSize = (size_t(*)(Il2CppClass*, uint32_t*))dlsym(RTLD_DEFAULT, "il2cpp_class_value_size");
    size_t valueSize = 16;
    if (classFromType && classValueSize && type) {
        Il2CppClass* valueClass = classFromType(type);
        uint32_t align = 0;
        size_t candidate = valueClass ? classValueSize(valueClass, &align) : 0;
        if (candidate >= 1 && candidate <= 64) valueSize = candidate;
    }
    char hex[161] = {};
    // Keep the log bounded and use IL2CPP's value-size metadata when it is
    // available, so a small struct is never read past its boxed payload.
    for (size_t i = 0; i < valueSize; ++i) {
        char part[4];
        snprintf(part, sizeof(part), "%02x", ((const uint8_t*)bytes)[i]);
        if (i) strlcat(hex, ":", sizeof(hex));
        strlcat(hex, part, sizeof(hex));
    }
    char text[320];
    snprintf(text, sizeof(text), "%s type=%s bytes=%s", label ?: "valuetype", name ?: "?", hex);
    return std::string(text);
}

static std::string ufr_precision_read_object_type_summary(const MethodInfo* method, void* self,
                                                          const char* label)
{
    if (!method || !self || !f_runtime_invoke) return {};
    Il2CppObject* exception = nullptr;
    Il2CppObject* object = f_runtime_invoke(method, self, nullptr, &exception);
    if (exception || !object) return std::string(label ?: "object") + "=<null>";
    auto objectClass = (Il2CppClass*(*)(Il2CppObject*))dlsym(RTLD_DEFAULT, "il2cpp_object_get_class");
    auto className = (const char*(*)(Il2CppClass*))dlsym(RTLD_DEFAULT, "il2cpp_class_get_name");
    auto classNamespace = (const char*(*)(Il2CppClass*))dlsym(RTLD_DEFAULT, "il2cpp_class_get_namespace");
    Il2CppClass* cls = objectClass ? objectClass(object) : nullptr;
    const char* name = cls && className ? className(cls) : "?";
    const char* namespc = cls && classNamespace ? classNamespace(cls) : "";
    char text[320];
    snprintf(text, sizeof(text), "%s=%s.%s object=%p", label ?: "object",
             namespc ?: "", name ?: "?", object);
    return std::string(text);
}

struct UFRDynamicResolutionRequestValue {
    uint8_t enabled;
    uint8_t cameraRequested;
    uint8_t hardwareEnabled;
    uint8_t filter;
};

static bool ufr_precision_force_dynamic_request(void* object)
{
    if (!object || !cfg_precision_dynamic_request() || !g_precisionHGDynResRequestSetterMethod)
        return false;
    // Preserve the package's observed filter enum (0) and only request the
    // three capabilities represented by the verified valuetype fields.  This
    // is a reversible experiment; the result is accepted only if the camera
    // sizes and Metal audit change as well.
    UFRDynamicResolutionRequestValue request{1, 1, 1, 0};
    if (!ufr_precision_invoke_instance(g_precisionHGDynResRequestSetterMethod, object, {&request})) {
        g_precisionDynamicRequestFailures.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    g_precisionLastDynResEnabled = 1;
    g_precisionLastDynResCameraRequested = 1;
    g_precisionLastDynResHardwareEnabled = 1;
    g_precisionLastDynResFilter = 0;
    g_precisionDynamicRequestWrites.fetch_add(1, std::memory_order_relaxed);
    ULog("[PRECISION] HGCamera.DynResRequest forced enabled=1 cameraRequested=1 hardwareEnabled=1 filter=0");
    if (!g_precisionDynamicResolutionHandlerObject && g_precisionDynamicResolutionHandlerInstanceMethod && f_runtime_invoke) {
        Il2CppObject* exception = nullptr;
        Il2CppObject* handler = f_runtime_invoke(
            g_precisionDynamicResolutionHandlerInstanceMethod, nullptr, nullptr, &exception);
        if (exception) handler = nullptr;
        ufr_gc_replace(g_precisionDynamicResolutionHandlerObject,
                       g_precisionDynamicResolutionHandlerHandle, handler);
    }
    g_precisionDynResHandlerInstanceFound = g_precisionDynamicResolutionHandlerObject != nullptr;
    if (g_precisionDynamicResolutionHandlerObject && g_precisionHGRequestDynamicResolutionMethod) {
        bool enabled = true;
        void* args[] = {&enabled, g_precisionDynamicResolutionHandlerObject};
        Il2CppObject* exception = nullptr;
        f_runtime_invoke(g_precisionHGRequestDynamicResolutionMethod, object, args, &exception);
        if (exception) {
            g_precisionDynamicRequestFailures.fetch_add(1, std::memory_order_relaxed);
            ULog("[PRECISION] HGCamera.RequestDynamicResolution threw after verified handler lookup");
        } else {
            g_precisionDynamicRequestMethodCalls.fetch_add(1, std::memory_order_relaxed);
            ULog("[PRECISION] HGCamera.RequestDynamicResolution(true, DynamicResolutionHandler.instance) invoked");
        }
    }
    return true;
}

static void ufr_precision_log_valuetype_fields(const MethodInfo* method, const char* label)
{
    if (!method || !f_method_get_return_type) return;
    const Il2CppType* type = f_method_get_return_type(method);
    auto classFromType = (Il2CppClass*(*)(const Il2CppType*))dlsym(RTLD_DEFAULT, "il2cpp_class_from_type");
    auto classGetFields = (void*(*)(Il2CppClass*, void**))dlsym(RTLD_DEFAULT, "il2cpp_class_get_fields");
    auto fieldGetName = (const char*(*)(void*))dlsym(RTLD_DEFAULT, "il2cpp_field_get_name");
    auto fieldGetType = (const Il2CppType*(*)(void*))dlsym(RTLD_DEFAULT, "il2cpp_field_get_type");
    auto fieldGetOffset = (size_t(*)(void*))dlsym(RTLD_DEFAULT, "il2cpp_field_get_offset");
    auto fieldGetFlags = (uint32_t(*)(void*))dlsym(RTLD_DEFAULT, "il2cpp_field_get_flags");
    auto typeName = (const char*(*)(const Il2CppType*))dlsym(RTLD_DEFAULT, "il2cpp_type_get_name");
    if (!classFromType || !classGetFields || !fieldGetName || !fieldGetType) {
        ULog("[PRECISION] %s field metadata unavailable", label ?: "valuetype");
        return;
    }
    Il2CppClass* valueClass = classFromType(type);
    if (!valueClass) {
        ULog("[PRECISION] %s field class unavailable", label ?: "valuetype");
        return;
    }
    ULog("[PRECISION] %s fields:", label ?: "valuetype");
    void* iterator = nullptr;
    unsigned count = 0;
    while (void* field = classGetFields(valueClass, &iterator)) {
        if (count++ >= 64) break;
        const char* name = fieldGetName(field);
        const Il2CppType* fieldType = fieldGetType(field);
        ULog("[PRECISION] %s field=%s type=%s offset=%zu flags=0x%x",
             label ?: "valuetype", name ?: "?",
             typeName && fieldType ? (typeName(fieldType) ?: "?") : "?",
             fieldGetOffset ? fieldGetOffset(field) : 0,
             fieldGetFlags ? fieldGetFlags(field) : 0);
    }
    if (!count) ULog("[PRECISION] %s has no enumerated fields", label ?: "valuetype");
}

static void ufr_precision_refresh_live_sizes(void* object)
{
    if (!object) return;
    // Read the actual enum even when FX selection/precision forcing is off.
    // A successful toggle alone must never become a reported readback.
    int32_t antialiasing = -1;
    if (ufr_precision_read_int_instance(g_precisionHGAAGetterMethod, object, antialiasing))
        g_precisionLastHGAA = antialiasing;
    int32_t taaQuality = -1;
    if (ufr_precision_read_int_instance(g_precisionTAAQualityGetterMethod, object, taaQuality))
        g_precisionLastHGTAAQualityLevel = taaQuality;
    int32_t smaaQuality = -1;
    if (ufr_precision_read_int_instance(g_precisionSMAAQualityGetterMethod, object, smaaQuality))
        g_precisionLastHGSMAAQualityLevel = smaaQuality;
    int32_t screenWidth = -1, screenHeight = -1;
    if (ufr_precision_read_int_static(g_precisionScreenWidthGetterMethod, screenWidth))
        g_precisionLastScreenWidth = screenWidth;
    if (ufr_precision_read_int_static(g_precisionScreenHeightGetterMethod, screenHeight))
        g_precisionLastScreenHeight = screenHeight;
    int32_t width = -1, height = -1;
    if (ufr_precision_read_int_instance(g_precisionHGActualWidthGetterMethod, object, width))
        g_precisionLastHGActualWidth = width;
    if (ufr_precision_read_int_instance(g_precisionHGActualHeightGetterMethod, object, height))
        g_precisionLastHGActualHeight = height;
    int32_t renderPath = -1;
    if (ufr_precision_read_int_instance(g_precisionHGRenderPathGetterMethod, object, renderPath)) {
        g_precisionRenderPathReadCalls.fetch_add(1, std::memory_order_relaxed);
        if (renderPath != g_precisionLastHGRenderPath) {
            g_precisionLastHGRenderPath = renderPath;
            ULog("[PRECISION] HGCamera.renderPath=%d", renderPath);
        }
    }
    std::string renderPathInstance = ufr_precision_read_object_type_summary(
        g_precisionHGRenderPathInstanceGetterMethod, object, "HGCamera.renderPathInstance");
    if (!renderPathInstance.empty() && renderPathInstance != g_precisionLastHGRenderPathInstance) {
        g_precisionLastHGRenderPathInstance = renderPathInstance;
        ULog("[PRECISION] %s", renderPathInstance.c_str());
    }
    float globalMipBias = NAN;
    if (ufr_precision_read_float_instance(g_precisionHGGlobalMipBiasGetterMethod, object, globalMipBias))
        g_precisionLastHGGlobalMipBias = globalMipBias;
    float renderingScale = NAN;
    if (ufr_precision_read_float_instance(g_precisionHGScaleGetterMethod, object, renderingScale))
        g_precisionLastHGRenderingScale = renderingScale;
    bool canDoDynamicResolution = false;
    if (ufr_precision_read_bool_instance(g_precisionHGCanDoDynamicResolutionGetterMethod, object,
                                         canDoDynamicResolution))
        g_precisionLastHGCanDoDynamicResolution = canDoDynamicResolution ? 1 : 0;
    bool lowResScaleHalf = false;
    if (ufr_precision_read_bool_instance(g_precisionHGLowResScaleHalfGetterMethod, object,
                                         lowResScaleHalf))
        g_precisionLastHGLowResScaleHalf = lowResScaleHalf ? 1 : 0;
    std::string taau = ufr_precision_read_size_summary(g_precisionHGTAAURTSizeGetterMethod, object);
    int32_t sceneW = -1, sceneH = -1;
    std::string scene = ufr_precision_read_size_summary(g_precisionHGSceneRTSizeGetterMethod, object, &sceneW, &sceneH);
    if (sceneW >= 64 && sceneH >= 64 && sceneW <= 8192 && sceneH <= 8192) {
        g_precisionLastHGSceneRTWidth = sceneW;
        g_precisionLastHGSceneRTHeight = sceneH;
    }
    std::string finalRT = ufr_precision_read_size_summary(g_precisionHGFinalRTSizeGetterMethod, object);
    if (!taau.empty() && taau != g_precisionLastHGTAAURTSize) {
        g_precisionLastHGTAAURTSize = taau;
        ULog("[PRECISION] HGCamera.taauRTSize %s", taau.c_str());
    }
    if (!scene.empty() && scene != g_precisionLastHGSceneRTSize) {
        g_precisionLastHGSceneRTSize = scene;
        ULog("[PRECISION] HGCamera.sceneRTSize %s", scene.c_str());
    }
    if (!finalRT.empty() && finalRT != g_precisionLastHGFinalRTSize) {
        g_precisionLastHGFinalRTSize = finalRT;
        ULog("[PRECISION] HGCamera.finalRTSize %s", finalRT.c_str());
    }
    std::string dyn = ufr_precision_read_value_summary(g_precisionHGDynResRequestGetterMethod,
                                                        object, "HGCamera.DynResRequest");
    if (!dyn.empty() && dyn != g_precisionLastHGDynResRequest) {
        g_precisionLastHGDynResRequest = dyn;
        ULog("[PRECISION] %s", dyn.c_str());
    }
    if (g_precisionDynamicResolutionHandlerObject) {
        float handlerScale = NAN;
        if (ufr_precision_read_float_instance(g_precisionDynamicResolutionHandlerCurrentScaleMethod,
                                              g_precisionDynamicResolutionHandlerObject, handlerScale))
            g_precisionLastDynResHandlerScale = handlerScale;
        std::string resolved = ufr_precision_read_size_summary(
            g_precisionDynamicResolutionHandlerResolvedScaleMethod,
            g_precisionDynamicResolutionHandlerObject);
        if (!resolved.empty() && resolved != g_precisionLastDynResHandlerResolvedScale) {
            g_precisionLastDynResHandlerResolvedScale = resolved;
            ULog("[PRECISION] DynamicResolutionHandler.resolvedScale %s", resolved.c_str());
        }
    }
    const char* paramLabels[] = {"HGCamera.taauRTSizeParam", "HGCamera.sceneRTSizeParam", "HGCamera.finalRTSizeParam", "HGCamera.resolutionSettings"};
    const MethodInfo* paramMethods[] = {g_precisionHGTAAURTSizeParamGetterMethod,
                                        g_precisionHGSceneRTSizeParamGetterMethod,
                                        g_precisionHGFinalRTSizeParamGetterMethod,
                                        g_precisionHGResolutionSettingsGetterMethod};
    std::string* paramLast[] = {&g_precisionLastHGTAAURTSizeParam,
                                &g_precisionLastHGSceneRTSizeParam,
                                &g_precisionLastHGFinalRTSizeParam,
                                &g_precisionLastHGResolutionSettings};
    for (unsigned i = 0; i < 4; ++i) {
        std::string summary = i < 3
            ? ufr_precision_read_value_summary(paramMethods[i], object, paramLabels[i])
            : ufr_precision_read_object_type_summary(paramMethods[i], object, paramLabels[i]);
        if (!summary.empty() && summary != *paramLast[i]) {
            *paramLast[i] = summary;
            ULog("[PRECISION] %s", summary.c_str());
        }
    }
}

using UFRHGPipelineResizeFn = void(*)(void*, void*, const MethodInfo*);

__attribute__((noinline))
static void ufr_precision_pipeline_resize_hook(void* self, void* camera, const MethodInfo* method)
{
    static std::atomic<uint64_t> hookCalls{0}; ufr_feature_hook("precision.pipeline_resize", hookCalls);
    auto original = (UFRHGPipelineResizeFn)__atomic_load_n(&g_precisionOriginalHGPipelineResize,
                                                            __ATOMIC_ACQUIRE);
    if (!original) return;
    if (ufr_runtime_stopping()) { original(self, camera, method); return; }
    if (camera) ufr_precision_refresh_live_sizes(camera);
    int32_t beforeWidth = g_precisionLastHGActualWidth;
    int32_t beforeHeight = g_precisionLastHGActualHeight;
    int32_t requestedWidth = g_precisionLastUpdateRenderingScaleWidth;
    int32_t requestedHeight = g_precisionLastUpdateRenderingScaleHeight;
    if (requestedWidth <= 0 || requestedHeight <= 0) {
        requestedWidth = g_precisionLastScreenWidth;
        requestedHeight = g_precisionLastScreenHeight;
    }
    original(self, camera, method);
    if (camera) ufr_precision_refresh_live_sizes(camera);
    int32_t afterWidth = g_precisionLastHGActualWidth;
    int32_t afterHeight = g_precisionLastHGActualHeight;
    auto comparison = ufr_precision_resize_classify(
        requestedWidth, requestedHeight, afterWidth, afterHeight);
    bool changed = requestedWidth != g_precisionLastPipelineResizeRequestedWidth ||
                   requestedHeight != g_precisionLastPipelineResizeRequestedHeight ||
                   beforeWidth != g_precisionLastPipelineResizeBeforeWidth ||
                   beforeHeight != g_precisionLastPipelineResizeBeforeHeight ||
                   afterWidth != g_precisionLastPipelineResizeAfterWidth ||
                   afterHeight != g_precisionLastPipelineResizeAfterHeight ||
                   comparison != g_precisionLastPipelineResizeClass;
    g_precisionLastPipelineResizeRequestedWidth = requestedWidth;
    g_precisionLastPipelineResizeRequestedHeight = requestedHeight;
    g_precisionLastPipelineResizeBeforeWidth = beforeWidth;
    g_precisionLastPipelineResizeBeforeHeight = beforeHeight;
    g_precisionLastPipelineResizeAfterWidth = afterWidth;
    g_precisionLastPipelineResizeAfterHeight = afterHeight;
    g_precisionLastPipelineResizeClass = comparison;
    g_precisionPipelineResizeHookCalls.fetch_add(1, std::memory_order_relaxed);
    // This package's Resize only tracks max(camera.actualWidth/Height).  The
    // reference comes from our last controller request, not Resize arguments;
    // the comparison does not identify an allocator or a clamp's cause.
    // Resize runs once per camera/frame. Keep every call and latest readback,
    // while avoiding a synchronous NSLog and file write for identical frames.
    // Multiple cameras can alternate sizes: after the first eight changes,
    // log only powers of two so a long run cannot flood storage.
    if (changed) {
        uint64_t changes = g_precisionPipelineResizeAuditChanges.fetch_add(1, std::memory_order_relaxed) + 1;
        if (changes <= 8 || (changes & (changes - 1)) == 0)
            ULog("[PRECISION] HGRenderPipeline.Resize max-size audit reference=%dx%d before=%dx%d after=%dx%d comparison=%d changes=%llu",
                 requestedWidth, requestedHeight, beforeWidth, beforeHeight,
                 afterWidth, afterHeight, (int)comparison, (unsigned long long)changes);
    }
}

static bool ufr_precision_read_static_bool(const MethodInfo* method, bool& value)
{
    if (!method || !f_runtime_invoke || !f_object_unbox) return false;
    Il2CppObject* exception = nullptr;
    Il2CppObject* boxed = f_runtime_invoke(method, nullptr, nullptr, &exception);
    void* bytes = !exception && boxed ? f_object_unbox(boxed) : nullptr;
    if (!bytes) return false;
    value = *(const bool*)bytes;
    return true;
}

// HGGraphicsUtils passes GraphicsFormat enum values as 32-bit scalars in the
// generated ABI.  This hook records a non-zero native MetalFX scaler handle;
// descriptor configuration is handled by UFRMetalFX before the native factory.
using UFRHGTemporalCreateFn = uint32_t(*)(int32_t, int32_t, int32_t, int32_t,
                                          int32_t, int32_t, int32_t, int32_t,
                                          const MethodInfo*);
__attribute__((noinline))
static uint32_t ufr_precision_hg_temporal_create_hook(int32_t a, int32_t b, int32_t c, int32_t d,
                                                       int32_t e, int32_t f, int32_t g, int32_t h,
                                                       const MethodInfo* method)
{
    static std::atomic<uint64_t> hookCalls{0}; ufr_feature_hook("precision.hg_temporal_create", hookCalls);
    auto original = (UFRHGTemporalCreateFn)__atomic_load_n(&g_precisionOriginalHGTemporalCreate,
                                                             __ATOMIC_ACQUIRE);
    if (!original) return 0;
    uint32_t handle = original(a, b, c, d, e, f, g, h, method);
    g_precisionHGTemporalCreateCalls.fetch_add(1, std::memory_order_relaxed);
    g_precisionLastHGTemporalHandle.store(handle, std::memory_order_relaxed);
    if (handle) g_precisionHGTemporalCreateNonzero.fetch_add(1, std::memory_order_relaxed);
    ULog("[PRECISION] HGGraphicsUtils.CreateMetalFXTemporalScaler handle=%u input=%dx%d output=%dx%d",
         handle, a, b, c, d);
    return handle;
}

static void ufr_precision_apply_live_hg_camera(void* object, void* camera = nullptr)
{
    if (!object) return;
    ufr_precision_refresh_live_sizes(object);
    if (!cfg_precision_force()) return;

    // The current mobile quality getter reported 1.2 in the live process.
    // Use that observed maximum when the pipeline has created an HGCamera;
    // this is still bounded by the package's own value rather than inventing
    // an unsupported supersampling enum.
    float scale = ufr_precision_selected_scale(UFR_PRECISION_PACKAGE_MAX_SCALE);
    if (g_precisionCameraSetScaleMethod &&
        ufr_precision_invoke_instance(g_precisionCameraSetScaleMethod, object, {&scale})) {
        g_precisionLiveHGScaleCalls.fetch_add(1, std::memory_order_relaxed);
    }

    // This opt-in controller experiment is not an allocation request.  The
    // observed scale and real HG/Metal texture dimensions remain independent.
    ufr_precision_force_dynamic_request(object);

    // Read the camera's actual internal RT dimensions after applying the
    // package-native scale.  A successful scale setter alone is insufficient
    // evidence when the render target remains at a lower fixed resolution.
    ufr_precision_refresh_live_sizes(object);

    // HGCamera is a plain managed object (not a UnityEngine.Object), so it is
    // not discoverable through Resources.FindObjectsOfTypeAll.  Its own
    // antialiasing enum is the authoritative selector for the OnePassDeferred
    // path.  The off mode must pass through this path too, otherwise only the
    // unrelated Unity QualitySettings MSAA property changes.
    int32_t aa = -1;
    if (cfg_metalfx() == 2 && !ufr_precision_cpp_temporal_graft_enabled() &&
        g_precisionHGAAGetterMethod &&
        ufr_precision_read_int_instance(g_precisionHGAAGetterMethod, object, aa)) {
        g_precisionLastHGAA = aa;
        if (aa != 8) {
            // TAAUControlBridge is the game's public camera path.  It does
            // exposes the game's selector for the active Unity Camera.  A
            // successful call does not prove a scaler was created.  Prefer it
            // when a real Camera object is available, then re-read the enum
            // before falling back to the lower-level no-arg HGCamera toggle.
            bool bridgeCalled = false;
            if (camera && g_precisionBridgeTemporalMethod &&
                ufr_precision_invoke_static(g_precisionBridgeTemporalMethod, {camera})) {
                g_precisionLiveBridgeTemporalToggleCalls.fetch_add(1, std::memory_order_relaxed);
                bridgeCalled = true;
                ULog("[PRECISION] TAAUControlBridge.ToggleMetalFXTemporal(Camera) invoked");
            }
            int32_t after = -1;
            bool readAfter = ufr_precision_read_int_instance(g_precisionHGAAGetterMethod, object, after);
            if (readAfter) {
                g_precisionLastHGAA = after;
                aa = after;
            }
            if ((!bridgeCalled || !readAfter || after != 8) && g_precisionToggleTemporalMethod &&
                ufr_precision_invoke_instance(g_precisionToggleTemporalMethod, object, {})) {
                g_precisionLiveHGTemporalToggleCalls.fetch_add(1, std::memory_order_relaxed);
                int32_t actual = -1;
                if (ufr_precision_read_int_instance(g_precisionHGAAGetterMethod, object, actual))
                    g_precisionLastHGAA = actual;
                ULog("[PRECISION] live HGCamera Temporal toggle previous=%d readback=%d%s",
                     aa, actual, bridgeCalled ? " (bridge fallback)" : "");
            } else if (bridgeCalled && readAfter) {
                ULog("[PRECISION] live HGCamera antialiasing=%d after TAAUControlBridge", after);
            }
        }
    }

    // Apply the game's policy before writing the verified target enum.  The
    // setter mirrors the value into HGAdditionalCameraData+0x48, which is the
    // field UpdateAntialiasing reads on the next HGCamera.Update.
    int32_t aaBeforeUpdate = g_precisionLastHGAA;
    if (g_precisionHGUpdateAntialiasingMethod &&
        ufr_precision_invoke_instance(g_precisionHGUpdateAntialiasingMethod, object, {})) {
        g_precisionUpdateAntialiasingCalls.fetch_add(1, std::memory_order_relaxed);
        int32_t aaAfterUpdate = -1;
        if (g_precisionHGAAGetterMethod &&
            ufr_precision_read_int_instance(g_precisionHGAAGetterMethod, object, aaAfterUpdate)) {
            g_precisionLastHGAA = aaAfterUpdate;
            if (aaAfterUpdate != aaBeforeUpdate)
                ULog("[PRECISION] HGCamera.UpdateAntialiasing changed AA %d -> %d",
                     aaBeforeUpdate, aaAfterUpdate);
        }
    }

    struct Scaler {
        void* original;
        const MethodInfo* getter;
        const MethodInfo* toggle;
        const char* label;
        bool desired;
    } scalers[] = {
        {__atomic_load_n(&g_precisionOriginalMetalFXSpatialGetter, __ATOMIC_ACQUIRE),
         ufr_precision_find_method(g_precisionHGCameraClass, "get_enableMetalFXSpatialScaler",
                                   UFR_PRECISION_BOOL, true, {}),
         g_precisionToggleSpatialMethod, "MetalFXSpatial", cfg_metalfx() == 1},
        {__atomic_load_n(&g_precisionOriginalMetalFXTemporalGetter, __ATOMIC_ACQUIRE),
         ufr_precision_find_method(g_precisionHGCameraClass, "get_enableMetalFXTemporalScaler",
                                   UFR_PRECISION_BOOL, true, {}),
         g_precisionToggleTemporalMethod, "MetalFXTemporal", cfg_metalfx() == 2 && !ufr_precision_cpp_temporal_graft_enabled()},
        {__atomic_load_n(&g_precisionOriginalFSR3Getter, __ATOMIC_ACQUIRE),
         ufr_precision_find_method(g_precisionHGCameraClass, "get_enableFSR3",
                                   UFR_PRECISION_BOOL, true, {}),
         g_precisionToggleFSR3Method, "FSR3", false},
        {__atomic_load_n(&g_precisionOriginalDLSSGetter, __ATOMIC_ACQUIRE),
         ufr_precision_find_method(g_precisionHGCameraClass, "get_enableDLSS",
                                   UFR_PRECISION_BOOL, true, {}),
         g_precisionToggleDLSSMethod, "DLSS", false}
    };
    for (const Scaler& scaler : scalers) {
        bool active = false;
        if (!ufr_precision_read_original_bool(scaler.original, object,
                                              scaler.getter, active) || active == scaler.desired)
            continue;
        // Toggle* is a no-argument operation in this package.  Call it once
        // only when the original getter differs from the requested mode; this
        // handles both enabling Temporal and disabling a conflicting scaler.
        if (scaler.toggle && ufr_precision_invoke_instance(scaler.toggle, object, {})) {
            g_precisionLiveToggleCalls.fetch_add(1, std::memory_order_relaxed);
            ULog("[PRECISION] live HGCamera %s actual=%d desired=%d; toggled",
                 scaler.label, active, scaler.desired);
        } else {
            ULog("[PRECISION] live HGCamera %s actual=%d desired=%d but no safe no-arg toggle was available",
                 scaler.label, active, scaler.desired);
        }
    }

    // AA=6 independently builds TAAU and MetalFX Spatial passes.  The plugin's
    // CPP Spatial graft is itself an extra scaler, so that pair is not used.
    // Direct setter writes keep +0x48 synchronized with +0x96c and therefore
    // survive the game's per-frame UpdateAntialiasing.
    const int targetAA = ufr_precision_target_antialiasing(cfg_metalfx());
    g_precisionLastRequestedHGAA = targetAA;
    int32_t currentAA = g_precisionLastHGAA;
    if (g_precisionHGAAGetterMethod)
        ufr_precision_read_int_instance(g_precisionHGAAGetterMethod, object, currentAA);
    ufr_precision_sync_hg_antialiasing(object, currentAA, targetAA);
    ufr_precision_refresh_live_sizes(object);
}

static bool ufr_precision_scan_live_class(Il2CppClass* target, const char* label, bool hgCamera)
{
    if (!target || !f_runtime_invoke) return false;
    auto classType = (const Il2CppType*(*)(Il2CppClass*))dlsym(RTLD_DEFAULT, "il2cpp_class_get_type");
    auto typeObject = (Il2CppObject*(*)(const Il2CppType*))dlsym(RTLD_DEFAULT, "il2cpp_type_get_object");
    auto length = (uintptr_t(*)(Il2CppObject*))dlsym(RTLD_DEFAULT, "il2cpp_array_length");
    auto header = (uint32_t(*)(void))dlsym(RTLD_DEFAULT, "il2cpp_array_object_header_size");
    auto pin = (uint32_t(*)(Il2CppObject*, bool))dlsym(RTLD_DEFAULT, "il2cpp_gchandle_new");
    auto release = (void(*)(uint32_t))dlsym(RTLD_DEFAULT, "il2cpp_gchandle_free");
    const char* assembly = "?";
    Il2CppClass* resources = ufr_find_loaded_class("UnityEngine", "Resources", &assembly);
    const MethodInfo* find = ufr_precision_find_method(resources, "FindObjectsOfTypeAll",
                                                        UFR_PRECISION_ARRAY, false, {18});
    if (!classType || !typeObject || !length || !header || !pin || !release || !find) {
        if (!g_precisionLiveScanMissingLogged) {
            ULog("[PRECISION] live object scan unavailable class=%s resources/findObjects=%d",
                 label ?: "?", find != nullptr);
            g_precisionLiveScanMissingLogged = true;
        }
        return false;
    }
    const Il2CppType* typeInfo = classType(target);
    Il2CppObject* typeObjectValue = typeInfo ? typeObject(typeInfo) : nullptr;
    if (!typeObjectValue) return false;
    void* args[] = {typeObjectValue};
    Il2CppObject* exception = nullptr;
    Il2CppObject* array = f_runtime_invoke(find, nullptr, args, &exception);
    if (exception || !array) return false;
    uint32_t handle = pin(array, true);
    if (!handle) return false;
    uintptr_t count = length(array);
    uintptr_t bytes = header();
    std::vector<UFRRegion> regions;
    bool valid = count <= 100000 && bytes >= 16 && bytes <= 256 &&
                 count <= (UINTPTR_MAX - bytes) / sizeof(void*) &&
                 ufr_regions(array, bytes + count * sizeof(void*), regions);
    if (!valid) {
        release(handle);
        return false;
    }
    Il2CppObject** objects = (Il2CppObject**)((uint8_t*)array + bytes);
    uintptr_t applied = 0;
    // Cameras are few; a hard cap prevents a malformed array from turning the
    // periodic tick into an unbounded managed call loop.
    uintptr_t limit = std::min<uintptr_t>(count, 1024);
    for (uintptr_t i = 0; i < limit; ++i) {
        Il2CppObject* object = objects[i];
        if (!object || !ufr_precision_mark_seen_instance(object)) continue;
        g_precisionLiveInstances.fetch_add(1, std::memory_order_relaxed);
        if (hgCamera) {
            ufr_precision_apply_live_hg_camera(object);
            ++applied;
        } else if (g_precisionCameraAllowSetterMethod) {
            bool allow = false;
            if (ufr_precision_invoke_instance(g_precisionCameraAllowSetterMethod, object, {&allow})) {
                g_precisionLiveCameraSetCalls.fetch_add(1, std::memory_order_relaxed);
                ++applied;
            }
        }
    }
    release(handle);
    if (applied) ULog("[PRECISION] live scan class=%s objects=%llu applied=%llu",
                       label ?: "?", (unsigned long long)count,
                       (unsigned long long)applied);
    return true;
}

static void ufr_precision_force_live_instances(void)
{
    if (!cfg_precision_force()) return;
    ufr_precision_scan_live_class(g_precisionHGCameraClass, "HGCamera", true);
    ufr_precision_scan_live_class(g_precisionUnityCameraClass, "UnityEngine.Camera", false);
}

static Il2CppObject* ufr_precision_invoke_object_static(const MethodInfo* method,
                                                        std::initializer_list<void*> values)
{
    if (!method || !f_runtime_invoke) return nullptr;
    std::vector<void*> args(values);
    Il2CppObject* exception = nullptr;
    Il2CppObject* result = f_runtime_invoke(method, nullptr,
                                             args.empty() ? nullptr : args.data(), &exception);
    if (exception) {
        g_precisionInvokeFailures.fetch_add(1, std::memory_order_relaxed);
        return nullptr;
    }
    return result;
}

// Resolve live settings for the opt-in render-scale controller experiment.
// HGCamera.Update writes actual dimensions from resolution settings/pixelRect;
// UpdateRenderingScale consumes dimensions and Resize only tracks maxima.
static bool ufr_precision_refresh_pipeline_settings(void)
{
    if (!g_precisionHGCurrentPipelineMethod || !g_precisionHGSettingParametersMethod ||
        !f_runtime_invoke)
        return false;
    Il2CppObject* exception = nullptr;
    Il2CppObject* pipeline = f_runtime_invoke(g_precisionHGCurrentPipelineMethod, nullptr, nullptr, &exception);
    if (exception || !pipeline) return false;
    exception = nullptr;
    Il2CppObject* settings = f_runtime_invoke(g_precisionHGSettingParametersMethod, pipeline, nullptr, &exception);
    if (exception || !settings) return false;
    ufr_gc_replace(g_precisionHGPipelineObject, g_precisionHGPipelineHandle, pipeline);
    ufr_gc_replace(g_precisionHGSettingsObject, g_precisionHGSettingsHandle, settings);
    return true;
}

static bool ufr_precision_cpp_safe_tag(NSString* tag)
{
    if (![tag isKindOfClass:[NSString class]] || tag.length < 1 || tag.length > 40) return false;
    for (NSUInteger i = 0; i < tag.length; ++i) {
        const unichar c = [tag characterAtIndex:i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
    }
    return true;
}

// Shared by the file experiment and the in-game preference. Main/Unity thread only.
// This changes the original managed scale and arms the same strict GPU path.
static bool ufr_precision_cpp_apply_request(NSDictionary* request, double now)
{
    if (ufr_runtime_stopping() || cfg_observe() || !g_precisionCppResearchEnabled) return false;
    // Any new request first cancels an old override; malformed input cannot
    // prolong a previous experiment or bypass its maximum duration.
    g_precisionCppResearchUntil.store(0.0, std::memory_order_release);
    g_precisionCppResearchPersistent.store(false, std::memory_order_release);
    ufr_cpp_spatial_arm(nil, 0, 0.0, 0.0);
    ufr_cpp_spatial_evidence_arm(nil, 0.0, 0.0);
    ufr_cpp_native_pixels_arm(nil, 0.0, 0.0);
    g_precisionLastApply = -1000.0;
    g_precisionStatusQueued.store(true, std::memory_order_release);
    id scale = request[@"scale"], tag = request[@"tag"], duration = request[@"durationSeconds"], frames = request[@"frames"];
    id fx = request[@"fx"], readback = request[@"readback"], continuous = request[@"continuous"];
    id persistent = request[@"persistent"];
    bool native = [scale isKindOfClass:[NSString class]] && [scale isEqualToString:@"native"];
    bool lower = [scale isKindOfClass:[NSString class]] && [scale isEqualToString:@"two_thirds"];
    bool noFX = !fx || ([fx isKindOfClass:[NSString class]] && [fx isEqualToString:@"none"]);
    bool spatial = [fx isKindOfClass:[NSString class]] && [fx isEqualToString:@"spatial"];
    bool pixels = [readback isKindOfClass:[NSNumber class]] && [readback doubleValue] == 1.0;
    bool streaming = [continuous isKindOfClass:[NSNumber class]] && [continuous doubleValue] == 1.0;
    bool keeping = [persistent isKindOfClass:[NSNumber class]] && [persistent doubleValue] == 1.0;
    bool nativePixels = native && noFX && pixels;
    double seconds = [duration isKindOfClass:[NSNumber class]] ? [duration doubleValue] : 12.0;
    double frameValue = [frames isKindOfClass:[NSNumber class]] ? [frames doubleValue] : 1.0;
    bool valid = (native || lower) && (noFX || (spatial && lower && cfg_mtl())) &&
                 (!readback || ([readback isKindOfClass:[NSNumber class]] &&
                    ([readback doubleValue] == 0.0 || (pixels && (spatial || (native && noFX && cfg_mtl())))))) &&
                 (!continuous || ([continuous isKindOfClass:[NSNumber class]] &&
                    ([continuous doubleValue] == 0.0 || streaming))) &&
                 (!streaming || (lower && spatial && !pixels)) &&
                 (!persistent || ([persistent isKindOfClass:[NSNumber class]] &&
                    ([persistent doubleValue] == 0.0 || keeping))) &&
                 (!keeping || (streaming && lower && spatial && !pixels)) &&
                 ufr_precision_cpp_safe_tag(tag) &&
                 (!duration || [duration isKindOfClass:[NSNumber class]]) &&
                 (!frames || [frames isKindOfClass:[NSNumber class]]) &&
                 std::isfinite(seconds) && seconds >= 3.0 && seconds <= 30.0 &&
                 std::isfinite(frameValue) && frameValue >= 1.0 && frameValue <= 3.0 &&
                 std::trunc(frameValue) == frameValue && cfg_precision_force() && cfg_metalfx() == 0 &&
                 !cfg_native_taau_scale_override();
    int32_t pathValue = -1, width = -1, height = -1, displayHeight = -1;
    if (valid && (lower || nativePixels)) {
        Il2CppObject* display = ufr_precision_invoke_object_static(g_precisionCppDisplayMainMethod, {});
        ufr_precision_read_int_instance(g_precisionCppDisplayHeightMethod, display, displayHeight);
        g_precisionCppDisplayHeight = displayHeight;
        valid = g_precisionLiveHGCamera && g_precisionCameraSetScaleMethod &&
                g_precisionBridgeScaleMethod && ufr_precision_refresh_pipeline_settings() &&
                (!lower || g_precisionHGRemappedScaleGetterMethod) &&
                ufr_precision_read_int_instance(g_precisionHGRenderPathGetterMethod,
                                                g_precisionLiveHGCamera, pathValue) &&
                (pathValue == 0 || pathValue == 3) &&
                ufr_precision_read_int_static(g_precisionScreenWidthGetterMethod, width) &&
                ufr_precision_read_int_static(g_precisionScreenHeightGetterMethod, height) &&
                width >= 1280 && width <= 8192 && height >= 720 && height <= 4320 &&
                width * 10 >= height * 12 && width * 10 <= height * 35;
    }
    if (!valid) {
        ++g_precisionCppResearchRejected;
        ULog("[CPP-FX] request rejected; normal rendering restored (path=%d Screen=%dx%d DisplayHeight=%d)",
             pathValue, width, height, displayHeight);
        return false;
    }
    if (lower) {
        g_precisionCppResearchPersistent.store(keeping, std::memory_order_release);
        g_precisionCppResearchUntil.store(keeping ? DBL_MAX : now + seconds, std::memory_order_release);
    }
    float selectedScale = lower ? 2.0f / 3.0f : UFR_PRECISION_PACKAGE_MAX_SCALE;
    bool applied = g_precisionLiveHGCamera && g_precisionCameraSetScaleMethod &&
                   ufr_precision_invoke_instance(g_precisionCameraSetScaleMethod,
                                                 g_precisionLiveHGCamera, {&selectedScale});
    if (!applied) {
        g_precisionCppResearchUntil.store(0.0, std::memory_order_release);
        g_precisionCppResearchPersistent.store(false, std::memory_order_release);
        ++g_precisionCppResearchRejected;
        ULog("[CPP-FX] request rejected: original managed scale setter unavailable/raised; normal policy restored");
        return false;
    }
    if (lower) {
        // A successful raw setter is insufficient: the engine can remap that
        // value from Display.systemWidth/systemHeight and Screen.orientation.
        // Read its own current-pipeline helper instead of copying that version-
        // specific algorithm. Spatial still requires exact real 2K/3K textures.
        float effectiveScale = NAN;
        const bool exact = ufr_precision_read_float_instance(g_precisionHGRemappedScaleGetterMethod,
                                                              g_precisionHGPipelineObject, effectiveScale) &&
                           std::fabs(effectiveScale - 2.0f / 3.0f) <= 1e-6f;
        g_precisionLastHGRemappedScale = effectiveScale;
        if (!exact) {
            g_precisionCppResearchUntil.store(0.0, std::memory_order_release);
            g_precisionCppResearchPersistent.store(false, std::memory_order_release);
            ++g_precisionCppResearchRejected;
            float restoreScale = UFR_PRECISION_PACKAGE_MAX_SCALE;
            const bool restored = ufr_precision_invoke_instance(g_precisionCameraSetScaleMethod,
                                                                 g_precisionLiveHGCamera, {&restoreScale});
            ULog("[CPP-FX] request rejected: engine effective scale=%.9f is not exact two-thirds; native setter restoration applied=%d; GPU helpers not armed",
                 effectiveScale, restored);
            return false;
        }
    }
    ++g_precisionCppResearchAccepted;
    if (spatial) {
        if (lower && width >= 1280 && height >= 720) {
            NSUInteger inW = (NSUInteger)std::lround(double(width) * double(selectedScale)) & ~NSUInteger(1);
            NSUInteger inH = (NSUInteger)std::lround(double(height) * double(selectedScale)) & ~NSUInteger(1);
            if (inW >= 64 && inH >= 64 && inW < (NSUInteger)width && inH < (NSUInteger)height)
                ufr_cpp_spatial_set_dimensions(inW, inH, (NSUInteger)width, (NSUInteger)height);
        }
        if (pixels) ufr_cpp_spatial_evidence_arm(tag, now + 2.0, now + seconds);
        if (keeping) ufr_cpp_spatial_arm_persistent(tag, now + 2.0);
        else if (streaming) ufr_cpp_spatial_arm_continuous(tag, now + 2.0, now + seconds);
        else ufr_cpp_spatial_arm(tag, (unsigned)frameValue, now + 2.0, now + seconds);
    }
    if (nativePixels) ufr_cpp_native_pixels_arm(tag, now + 2.0, now + seconds);
    // Wait two seconds for camera constants, allocation and history to settle.
    // Metadata selects at most three CBs; an explicit native pixel arm separately
    // inserts its read-only blits after every observed original encoder closes.
    const unsigned traceFrames = streaming || nativePixels ? 3 : (unsigned)frameValue;
    ufr_cpp_color_arm(tag, traceFrames, now + 2.0, now + seconds);
    ULog("[CPP-FX] request=%s tag=%s sceneScale=%.9f traceWindow=%.1fs traceBuffers=%u fx=%s continuous=%d persistent=%d pixelReadback=%d; GPU proof required",
         native ? "native" : "two_thirds", [tag UTF8String],
         lower ? 2.0f / 3.0f : UFR_PRECISION_PACKAGE_MAX_SCALE, seconds, traceFrames,
         spatial ? "spatial" : "none", streaming, keeping, pixels);
    return true;
}

static bool ufr_precision_cpp_enable_user_control(void)
{
    if (ufr_runtime_stopping() || cfg_observe() || !cfg_mtl() ||
        !cfg_precision_force() || cfg_metalfx() != 0) return false;
    const char* disabled = getenv("UFR_CPP_FX_RESEARCH");
    if (disabled && !strcmp(disabled, "0")) return false;
    NSArray<NSString*>* args = [NSProcessInfo processInfo].arguments;
    for (NSUInteger i = 0; i + 1 < args.count; ++i)
        if ([args[i] isEqualToString:@"-cppRenderPath"] && [args[i + 1] isEqualToString:@"0"]) return false;
    if (!g_precisionCppDisplayMainMethod || !g_precisionCppDisplayHeightMethod) {
        const char* assembly = "?";
        Il2CppClass* display = ufr_find_loaded_class("UnityEngine", "Display", &assembly);
        g_precisionCppDisplayMainMethod = ufr_precision_find_method(display, "get_main", UFR_PRECISION_CLASS, false, {});
        g_precisionCppDisplayHeightMethod = ufr_precision_find_method(display, "get_renderingHeight", UFR_PRECISION_INT, true, {});
    }
    if (!g_precisionCppResearchEnabled) ufr_cpp_spatial_install_layer_hook();
    g_precisionCppResearchInitialized = true;
    g_precisionCppResearchEnabled = true;
    return true;
}

// Main-thread only: this explicit research control accepts tiny JSON requests,
// uses the game's original scale setter, and restores the normal policy on
// expiry, failure or explicit cancellation. Persistent mode is a separate
// explicit request. It never flips CPP/AA/device flags or writes camera fields.
static void ufr_precision_cpp_research_tick(void)
{
    if (ufr_runtime_stopping()) return;
    if (!g_precisionCppResearchInitialized) {
        g_precisionCppResearchInitialized = true;
        g_precisionCppResearchEnabled = ufr_cpp_control_requested("research") &&
                                        cfg_precision_force() && cfg_metalfx() == 0;
        NSArray<NSString*>* args = [NSProcessInfo processInfo].arguments;
        for (NSUInteger i = 0; i + 1 < args.count; ++i) {
            if ([args[i] isEqualToString:@"-cppRenderPath"] && [args[i + 1] isEqualToString:@"0"])
                g_precisionCppResearchEnabled = false;
        }
        if (g_precisionCppResearchEnabled) {
            ufr_cpp_spatial_install_layer_hook();
            ULog("[CPP-FX] explicit native-CPP allocation/observation control enabled; default rendering unchanged");
        }
    }
    if (!g_precisionCppResearchEnabled) return;
    const double now = since_start();
    const double until = g_precisionCppResearchUntil.load(std::memory_order_acquire);
    const bool spatialFailed = until > 0.0 && ufr_cpp_spatial_failed();
    const bool nativeTAAU = cfg_native_taau_scale_override();
    if (until > 0.0 && (now >= until || spatialFailed || nativeTAAU)) {
        g_precisionCppResearchUntil.store(0.0, std::memory_order_release);
        const bool wasPersistent = g_precisionCppResearchPersistent.exchange(false, std::memory_order_acq_rel);
        ufr_cpp_spatial_arm(nil, 0, 0.0, 0.0);
        ufr_cpp_spatial_evidence_arm(nil, 0.0, 0.0);
        ufr_cpp_native_pixels_arm(nil, 0.0, 0.0);
        g_precisionLastApply = -1000.0;
        g_precisionStatusQueued.store(true, std::memory_order_release);
        if (spatialFailed) ++g_precisionCppResearchRejected;
        ULog("[CPP-FX] request ended expired=%d spatialFailure=%d persistent=%d nativeTAAU=%d; restoring configured scale",
             now >= until, spatialFailed, wasPersistent, nativeTAAU);
    }
    NSString* path = getenv("UFR_CPP_FX_REQUEST")
        ? [NSString stringWithUTF8String:getenv("UFR_CPP_FX_REQUEST")]
        : [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-cpp-fx.request"];
    FILE* file = fopen(path.fileSystemRepresentation, "rb");
    if (!file) return;
    unsigned char bytes[2049];
    const size_t count = fread(bytes, 1, sizeof(bytes), file);
    const bool readFailed = ferror(file);
    fclose(file);
    [[NSFileManager defaultManager] removeItemAtPath:path error:nullptr];
    NSData* data = !readFailed && count > 0 && count <= 2048
        ? [NSData dataWithBytes:bytes length:count] : nil;
    id parsed = data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nullptr] : nil;
    NSDictionary* request = [parsed isKindOfClass:[NSDictionary class]] ? parsed : nil;
    (void)ufr_precision_cpp_apply_request(request, now);
}

// Arm the existing genuine MetalFX Spatial graft once the game has actually
// accepted the native Screen size.  The arm is persistent and bounded by the
// graft's own three in-flight work sets; it forwards every non-matching/menu
// submission and only replaces the strict fullscreen composite whose source
// and drawable match these dimensions.  No capability bit or UI state is
// written here.
static void ufr_precision_arm_metalfx_spatial_production(void)
{
    if (ufr_runtime_stopping() || cfg_observe() || !cfg_mtl() ||
        !cfg_precision_force() || !cfg_precision_target_res_active() ||
        !cfg_metalfx_force() || cfg_metalfx() != 1) {
        if (g_precisionMetalFXSpatialProductionArmed) {
            ufr_cpp_spatial_arm(nil, 0, 0.0, 0.0);
            g_precisionMetalFXSpatialProductionArmed = false;
            g_precisionMetalFXSpatialProductionInputWidth = 0;
            g_precisionMetalFXSpatialProductionInputHeight = 0;
            g_precisionMetalFXSpatialProductionOutputWidth = 0;
            g_precisionMetalFXSpatialProductionOutputHeight = 0;
            g_precisionStatusQueued.store(true, std::memory_order_release);
            ULog("[MTLFX] production Spatial graft disarmed (mode=%d)", cfg_metalfx());
        }
        return;
    }

    const int32_t outputWidth = g_precisionNativeTargetWidth;
    const int32_t outputHeight = g_precisionNativeTargetHeight;
    // Do not arm against the requested size while Unity is still presenting
    // the old surface.  Disarm any stale arm immediately and retry once Screen
    // and the actual drawable agree.
    if (outputWidth < 64 || outputHeight < 64 ||
        g_precisionLastScreenWidth != outputWidth || g_precisionLastScreenHeight != outputHeight) {
        if (g_precisionMetalFXSpatialProductionArmed) {
            ufr_cpp_spatial_arm(nil, 0, 0.0, 0.0);
            g_precisionMetalFXSpatialProductionArmed = false;
            g_precisionMetalFXSpatialProductionInputWidth = 0;
            g_precisionMetalFXSpatialProductionInputHeight = 0;
            g_precisionMetalFXSpatialProductionOutputWidth = 0;
            g_precisionMetalFXSpatialProductionOutputHeight = 0;
            g_precisionStatusQueued.store(true, std::memory_order_release);
            ULog("[MTLFX] production Spatial graft disarmed awaiting screen=%dx%d target=%dx%d",
                 g_precisionLastScreenWidth, g_precisionLastScreenHeight, outputWidth, outputHeight);
        }
        return;
    }

    const float scale = cfg_metalfx_input_scale();
    NSUInteger inputWidth = (NSUInteger)std::lround((double)outputWidth * scale) & ~NSUInteger(1);
    NSUInteger inputHeight = (NSUInteger)std::lround((double)outputHeight * scale) & ~NSUInteger(1);
    // Prefer the engine's exact allocated HGCamera.sceneRTSize when it agrees
    // within +/-4 px of the rounded target so 90%/85% scales never miss strict
    // Spatial attachment matching due to floor-vs-round even alignment.
    if (g_precisionLastHGSceneRTWidth >= 64 && g_precisionLastHGSceneRTHeight >= 64 &&
        g_precisionLastHGSceneRTWidth < outputWidth && g_precisionLastHGSceneRTHeight < outputHeight &&
        std::abs((int)g_precisionLastHGSceneRTWidth - (int)inputWidth) <= 4 &&
        std::abs((int)g_precisionLastHGSceneRTHeight - (int)inputHeight) <= 4) {
        inputWidth = (NSUInteger)g_precisionLastHGSceneRTWidth;
        inputHeight = (NSUInteger)g_precisionLastHGSceneRTHeight;
    }
    if (inputWidth < 64 || inputHeight < 64 || inputWidth >= (NSUInteger)outputWidth ||
        inputHeight >= (NSUInteger)outputHeight) {
        if (g_precisionMetalFXSpatialProductionArmed) {
            ufr_cpp_spatial_arm(nil, 0, 0.0, 0.0);
            g_precisionMetalFXSpatialProductionArmed = false;
            g_precisionMetalFXSpatialProductionInputWidth = 0;
            g_precisionMetalFXSpatialProductionInputHeight = 0;
            g_precisionMetalFXSpatialProductionOutputWidth = 0;
            g_precisionMetalFXSpatialProductionOutputHeight = 0;
            g_precisionStatusQueued.store(true, std::memory_order_release);
            ULog("[MTLFX] production Spatial graft disarmed for native 100%% scale=%.3f", scale);
        }
        return;
    }

    if (g_precisionMetalFXSpatialProductionArmed &&
        g_precisionMetalFXSpatialProductionInputWidth == inputWidth &&
        g_precisionMetalFXSpatialProductionInputHeight == inputHeight &&
        g_precisionMetalFXSpatialProductionOutputWidth == (NSUInteger)outputWidth &&
        g_precisionMetalFXSpatialProductionOutputHeight == (NSUInteger)outputHeight) return;

    ufr_cpp_spatial_set_dimensions(inputWidth, inputHeight, (NSUInteger)outputWidth, (NSUInteger)outputHeight);
    ufr_cpp_spatial_install_layer_hook();
    NSString* tag = [NSString stringWithFormat:@"metalfx-spatial-%dp-%d",
                     outputHeight, (int)std::lround(double(scale) * 100.0)];
    ufr_cpp_spatial_arm_persistent(tag, since_start() + 1.0);
    g_precisionMetalFXSpatialProductionInputWidth = inputWidth;
    g_precisionMetalFXSpatialProductionInputHeight = inputHeight;
    g_precisionMetalFXSpatialProductionOutputWidth = (NSUInteger)outputWidth;
    g_precisionMetalFXSpatialProductionOutputHeight = (NSUInteger)outputHeight;
    g_precisionMetalFXSpatialProductionArmed = true;
    ++g_precisionMetalFXSpatialProductionArmCount;
    g_precisionStatusQueued.store(true, std::memory_order_release);
    ULog("[MTLFX] production Spatial graft armed tag=%s input=%lux%lu output=%dx%d scale=%.3f arm=%llu; genuine GPU completion required",
         tag.UTF8String, (unsigned long)inputWidth, (unsigned long)inputHeight, outputWidth, outputHeight, scale,
         (unsigned long long)g_precisionMetalFXSpatialProductionArmCount);
}

static void ufr_precision_apply_live_camera_path(void)
{
    if (!g_precisionCameraMainMethod) return;
    Il2CppObject* camera = ufr_precision_invoke_object_static(g_precisionCameraMainMethod, {});
    if (!camera && g_precisionCameraCurrentMethod)
        camera = ufr_precision_invoke_object_static(g_precisionCameraCurrentMethod, {});
    if (!camera) return;

    // Use the bridge's public path as well as HGCamera.SetRenderingScale so
    // the active pipeline receives the same selected render scale. This
    // is a real managed invocation; a void return is considered successful
    // when no IL2CPP exception is raised.
    if (cfg_precision_force()) {
        float bridgeScale = ufr_precision_selected_scale(UFR_PRECISION_PACKAGE_MAX_SCALE);
        if (g_precisionBridgeScaleMethod &&
            ufr_precision_invoke_static(g_precisionBridgeScaleMethod, {camera, &bridgeScale}))
            g_precisionLiveBridgeScaleCalls.fetch_add(1, std::memory_order_relaxed);
    }

    int32_t xrMultipassId = 0;
    Il2CppObject* hgCamera = nullptr;
    if (g_precisionHGTryGetMethod)
        hgCamera = ufr_precision_invoke_object_static(g_precisionHGTryGetMethod,
                                                       {camera, &xrMultipassId});
    if (!hgCamera && cfg_precision_force() && !g_precisionGetOrCreateAttempted &&
        g_precisionHGGetOrCreateMethod) {
        g_precisionGetOrCreateAttempted = true;
        hgCamera = ufr_precision_invoke_object_static(g_precisionHGGetOrCreateMethod,
                                                       {camera, &xrMultipassId});
        if (hgCamera) {
            g_precisionLiveHGGetOrCreateCalls.fetch_add(1, std::memory_order_relaxed);
            ULog("[PRECISION] HGCamera.GetOrCreate(Camera.main,0) returned a live object");
        } else {
            ULog("[PRECISION] HGCamera.GetOrCreate(Camera.main,0) returned null");
        }
    }
    if (!hgCamera) return;
    ufr_gc_replace(g_precisionLiveHGCamera, g_precisionLiveHGCameraHandle, hgCamera);
    if (ufr_precision_refresh_pipeline_settings()) {
        // GetRemappedRenderingScale belongs to HGRenderPipeline, not HGCamera.
        // Read the newly resolved current pipeline within this managed call;
        // do not invoke through an old cached object on render callbacks.
        float remapped = NAN;
        if (ufr_precision_read_float_instance(g_precisionHGRemappedScaleGetterMethod,
                                               g_precisionHGPipelineObject, remapped))
            g_precisionLastHGRemappedScale = remapped;
    }
    if (ufr_precision_mark_seen_instance(hgCamera))
        g_precisionLiveInstances.fetch_add(1, std::memory_order_relaxed);
    ufr_precision_apply_live_hg_camera(hgCamera, camera);
    if (g_precisionOriginalMetalFXTemporalGetter && g_precisionHGCameraClass) {
        bool temporal = false;
        const MethodInfo* getter = ufr_precision_find_method(g_precisionHGCameraClass,
                                                              "get_enableMetalFXTemporalScaler",
                                                              UFR_PRECISION_BOOL, true, {});
        if (ufr_precision_read_original_bool(g_precisionOriginalMetalFXTemporalGetter,
                                             hgCamera, getter, temporal))
            g_precisionLastHGTemporal = temporal ? 1 : 0;
    }
    ufr_precision_arm_metalfx_spatial_production();
}

static void ufr_precision_write_status(void)
{
    NSDictionary* spatialProductionStatus = ufr_cpp_spatial_continuous_status();
    const int statusTargetAA = ufr_precision_target_antialiasing(cfg_metalfx());
    const int statusBiasAA = g_precisionLastHGAA >= 0 ? g_precisionLastHGAA : statusTargetAA;
    NSMutableDictionary* hooks = [NSMutableDictionary dictionaryWithDictionary:@{
        @"scaleSetter": @(g_precisionScaleSetter.installed),
        @"mobileScaleGetter": @(g_precisionMobileScaleGetter.installed),
        @"pcScaleGetter": @(g_precisionPCScaleGetter.installed),
        @"hgAllowDynamicGetter": @(g_precisionHGAllowGetter.installed),
        @"hgAllowDynamicSetter": @(g_precisionHGAllowSetter.installed),
        @"hgLowResScaleHalfGetter": @(g_precisionHGLowResScaleHalfGetter.installed),
        @"unityAllowDynamicGetter": @(g_precisionUnityAllowGetter.installed),
        @"unityAllowDynamicSetter": @(g_precisionUnityAllowSetter.installed),
        @"fixedDPIFactorGetter": @(g_precisionFixedDPIGetter.installed),
        @"fixedDPIFactorSetter": @(g_precisionFixedDPISetter.installed),
        @"resizeBuffers": @(g_precisionResizeBuffers.installed),
        @"widthScaleGetter": @(g_precisionWidthScaleGetter.installed),
        @"heightScaleGetter": @(g_precisionHeightScaleGetter.installed),
        @"widthScaleSetter": @(g_precisionWidthScaleSetter.installed),
        @"heightScaleSetter": @(g_precisionHeightScaleSetter.installed),
        @"taauWithSpatial": @(g_precisionTAAUSpatial.installed),
        @"taauWithTemporal": @(g_precisionTAAUTemporal.installed),
        @"metalFXSpatial": @(g_precisionSpatial.installed),
        @"metalFXTemporal": @(g_precisionTemporal.installed),
        @"fsr3": @(g_precisionFSR3.installed),
        @"dlss": @(g_precisionDLSS.installed),
        @"taauScaleSetter": @(g_precisionTAAUScaleSetter.installed),
        @"taauScaleGetter": @(g_precisionTAAUScaleGetter.installed),
        @"sharpenSetter": @(g_precisionSharpenSetter.installed),
        @"sharpenGetter": @(g_precisionSharpenGetter.installed),
        @"antiAliasingSetter": @(g_precisionAASetter.installed),
        @"antiAliasingGetter": @(g_precisionAAGetter.installed),
        @"metalFXSpatialGetter": @(g_precisionMetalFXSpatialGetter.installed),
        @"metalFXTemporalGetter": @(g_precisionMetalFXTemporalGetter.installed),
        @"fsr3Getter": @(g_precisionFSR3Getter.installed),
        @"dlssGetter": @(g_precisionDLSSGetter.installed),
        @"bridgeTemporal": @(g_precisionBridgeTemporal.installed),
        @"bridgeScale": @(g_precisionBridgeScale.installed),
        @"dynamicHandlerCurrentScale": @(g_precisionDynamicHandlerCurrentScale.installed),
        @"pipelineResize": @(g_precisionHGPipelineResize.installed),
        @"resolutionPolicy": @(g_precisionUpdateMaxResolution.installed),
        @"hgGlobalCB": @(g_precisionHGGlobalCB.installed),
        @"hgTemporalCreate": @(g_precisionHGTemporalCreate.installed),
        @"hgAntialiasingSetter": @(g_precisionHGAASetterMethod != nullptr),
        @"taauWithSpatialNoArg": @(g_precisionToggleTAAUSpatialNoArgMethod != nullptr),
        @"taaQualityGetter": @(g_precisionTAAQualityGetterMethod != nullptr),
        @"smaaQualityGetter": @(g_precisionSMAAQualityGetterMethod != nullptr),
        @"cppRenderPath": @(g_precisionCppRenderPath.installed)
    }];
    NSDictionary* status = @{
        @"pid": @((int)getpid()),
        @"enabled": @(cfg_precision() != 0),
        @"forceRequested": @(cfg_precision_force()),
        @"metalfxMode": @(cfg_metalfx()),
        @"metalfxForce": @(cfg_metalfx_force()),
        @"metalfxInputScale": @(cfg_metalfx_input_scale()),
        @"cppRenderPathOverride": @(cfg_cpp_render_path_override()),
        @"cppRenderPathHookInstalled": @(g_precisionCppRenderPath.installed),
        @"cppRenderPathCalls": @(g_precisionCppRenderPathCalls.load(std::memory_order_relaxed)),
        @"cppRenderPathForcedFalse": @(g_precisionCppRenderPathForcedFalse.load(std::memory_order_relaxed)),
        @"cppRenderPathDeferredForScene": @(g_precisionCppRenderPathDeferredForScene.load(std::memory_order_relaxed)),
        @"active3DSceneReady": @(g_ufrActive3DSceneReady.load(std::memory_order_acquire)),
        @"lastObservedCppRenderPath": g_precisionLastObservedCppRenderPath.load(std::memory_order_acquire) < 0
            ? (id)[NSNull null] : @(g_precisionLastObservedCppRenderPath.load(std::memory_order_acquire)),
        @"nativeResolutionForce": @(cfg_precision_native_res()),
        @"targetResolutionForce": @(cfg_precision_target_res_active()),
        @"targetResolutionTier": @(cfg_precision_target_resolution_tier()),
        @"displayNativeWidth": @(g_precisionDisplayNativeWidth),
        @"displayNativeHeight": @(g_precisionDisplayNativeHeight),
        @"dynamicResolutionRequestForce": @(cfg_precision_dynamic_request()),
        @"minimumScale": @1.0,
        @"maximumScale": @(UFR_PRECISION_PACKAGE_MAX_SCALE),
        @"scaleLockMode": @"package-observed-max",
        @"cppResearchEnabled": @(g_precisionCppResearchEnabled),
        @"cppResearchActive": @(ufr_precision_cpp_research_active()),
        @"cppResearchPersistent": @(g_precisionCppResearchPersistent.load(std::memory_order_acquire) &&
                                    ufr_precision_cpp_research_active()),
        @"cppResearchUntilPluginSeconds": @(g_precisionCppResearchUntil.load(std::memory_order_acquire)),
        @"cppResearchAccepted": @(g_precisionCppResearchAccepted),
        @"cppResearchRejected": @(g_precisionCppResearchRejected),
        @"cppDisplayRenderingHeight": @(g_precisionCppDisplayHeight),
        @"ready": @(g_precisionReady.load(std::memory_order_acquire)),
        @"hooks": hooks,
        @"applyCalls": @(g_precisionApplyCalls.load(std::memory_order_relaxed)),
        @"scaleSetterCalls": @(g_precisionScaleSetterCalls.load(std::memory_order_relaxed)),
        @"scaleRaisedCalls": @(g_precisionScaleRaisedCalls.load(std::memory_order_relaxed)),
        @"scaleClampedCalls": @(g_precisionScaleClampedCalls.load(std::memory_order_relaxed)),
        @"mobileScaleGetterCalls": @(g_precisionMobileScaleGetterCalls.load(std::memory_order_relaxed)),
        @"pcScaleGetterCalls": @(g_precisionPCScaleGetterCalls.load(std::memory_order_relaxed)),
        @"allowDynamicGetterCalls": @(g_precisionAllowDynamicGetterCalls.load(std::memory_order_relaxed)),
        @"allowDynamicSetterCalls": @(g_precisionAllowDynamicSetterCalls.load(std::memory_order_relaxed)),
        @"disabledUpscalerCalls": @(g_precisionDisableUpscalerCalls.load(std::memory_order_relaxed)),
        @"resizeCalls": @(g_precisionResizeCalls.load(std::memory_order_relaxed)),
        @"taauScaleCalls": @(g_precisionTAAUScaleCalls.load(std::memory_order_relaxed)),
        @"sharpenCalls": @(g_precisionSharpenCalls.load(std::memory_order_relaxed)),
        @"hgGlobalCBMethodFound": @(g_precisionHGGlobalCBMethodFound),
        @"hgGlobalCBInstalled": @(g_precisionHGGlobalCB.installed),
        @"hgGlobalCBInstallAttempted": @(g_precisionHGGlobalCB.attempted),
        @"hgGlobalMipBiasGetterFound": @(g_precisionHGGlobalMipBiasGetter != nullptr),
        @"hgGlobalMipBiasSetterFound": @(g_precisionHGGlobalMipBiasSetter != nullptr),
        @"globalMipBiasIntercepts": @(g_precisionGlobalMipBiasIntercepts.load(std::memory_order_relaxed)),
        @"globalMipBiasWrites": @(g_precisionGlobalMipBiasWrites.load(std::memory_order_relaxed)),
        @"globalMipBiasReadbackMatches": @(g_precisionGlobalMipBiasReadbackMatches.load(std::memory_order_relaxed)),
        @"antiAliasingCalls": @(g_precisionAACalls.load(std::memory_order_relaxed)),
        @"liveInstances": @(g_precisionLiveInstances.load(std::memory_order_relaxed)),
        @"liveToggleCalls": @(g_precisionLiveToggleCalls.load(std::memory_order_relaxed)),
        @"liveCameraSetCalls": @(g_precisionLiveCameraSetCalls.load(std::memory_order_relaxed)),
        @"liveHGScaleCalls": @(g_precisionLiveHGScaleCalls.load(std::memory_order_relaxed)),
        @"liveHGTemporalToggleCalls": @(g_precisionLiveHGTemporalToggleCalls.load(std::memory_order_relaxed)),
        @"liveBridgeTemporalToggleCalls": @(g_precisionLiveBridgeTemporalToggleCalls.load(std::memory_order_relaxed)),
        @"liveBridgeScaleCalls": @(g_precisionLiveBridgeScaleCalls.load(std::memory_order_relaxed)),
        @"liveHGGetOrCreateCalls": @(g_precisionLiveHGGetOrCreateCalls.load(std::memory_order_relaxed)),
        @"nativeResolutionWrites": @(g_precisionNativeResolutionWrites.load(std::memory_order_relaxed)),
        @"nativeResolutionMeasurement": @"real Screen.SetResolution request and policy arguments; verify actual Metal textures separately",
        @"nativeTargetWidth": @(g_precisionNativeTargetWidth),
        @"nativeTargetHeight": @(g_precisionNativeTargetHeight),
        @"nativeRequestAttempts": @(g_precisionNativeRequestAttempts),
        @"resolutionPolicyCalls": @(g_precisionResolutionPolicyCalls.load(std::memory_order_relaxed)),
        @"resolutionPolicyChanges": @(g_precisionResolutionPolicyChanges.load(std::memory_order_relaxed)),
        @"lastPolicyTAAUHeight": @(g_precisionLastPolicyTAAUHeight),
        @"lastPolicyBackBufferHeight": @(g_precisionLastPolicyBackBufferHeight),
        @"lastPolicySelectedHeight": @(g_precisionLastPolicySelectedHeight),
        @"updateRenderingScaleCalls": @(g_precisionUpdateRenderingScaleCalls.load(std::memory_order_relaxed)),
        @"dynamicRequestWrites": @(g_precisionDynamicRequestWrites.load(std::memory_order_relaxed)),
        @"dynamicRequestFailures": @(g_precisionDynamicRequestFailures.load(std::memory_order_relaxed)),
        @"dynamicRequestMethodCalls": @(g_precisionDynamicRequestMethodCalls.load(std::memory_order_relaxed)),
        @"renderPathReadCalls": @(g_precisionRenderPathReadCalls.load(std::memory_order_relaxed)),
        @"metalfxTemporalGetterCalls": @(g_precisionMetalFXTemporalGetterCalls.load(std::memory_order_relaxed)),
        @"renderPathMethodFound": @(g_precisionHGRenderPathGetterMethod != nullptr),
        @"renderPathInstanceMethodFound": @(g_precisionHGRenderPathInstanceGetterMethod != nullptr),
        @"lastHGRenderPath": g_precisionLastHGRenderPath < 0 ? (id)[NSNull null] : @(g_precisionLastHGRenderPath),
        @"lastHGRenderPathInstance": g_precisionLastHGRenderPathInstance.empty() ? (id)[NSNull null] : [NSString stringWithUTF8String:g_precisionLastHGRenderPathInstance.c_str()],
        @"dynamicResolutionHandlerClassFound": @(g_precisionDynResHandlerClassFound),
        @"dynamicResolutionHandlerInstanceFound": @(g_precisionDynResHandlerInstanceFound),
        @"dynamicResolutionHandlerCurrentScale": std::isfinite(g_precisionLastDynResHandlerScale) ? @(g_precisionLastDynResHandlerScale) : (id)[NSNull null],
        @"dynamicResolutionHandlerResolvedScale": g_precisionLastDynResHandlerResolvedScale.empty() ? (id)[NSNull null] : [NSString stringWithUTF8String:g_precisionLastDynResHandlerResolvedScale.c_str()],
        @"lastDynResEnabled": g_precisionLastDynResEnabled < 0 ? (id)[NSNull null] : @(g_precisionLastDynResEnabled),
        @"lastDynResCameraRequested": g_precisionLastDynResCameraRequested < 0 ? (id)[NSNull null] : @(g_precisionLastDynResCameraRequested),
        @"lastDynResHardwareEnabled": g_precisionLastDynResHardwareEnabled < 0 ? (id)[NSNull null] : @(g_precisionLastDynResHardwareEnabled),
        @"lastDynResFilter": g_precisionLastDynResFilter < 0 ? (id)[NSNull null] : @(g_precisionLastDynResFilter),
        @"updateRenderingScaleMethodFound": @(g_precisionHGUpdateRenderingScaleMethod != nullptr),
        @"updateRenderingScalePipelineFound": @(g_precisionHGCurrentPipelineMethod != nullptr && g_precisionHGSettingParametersMethod != nullptr),
        @"lastUpdateRenderingScaleWidth": g_precisionLastUpdateRenderingScaleWidth < 0 ? (id)[NSNull null] : @(g_precisionLastUpdateRenderingScaleWidth),
        @"lastUpdateRenderingScaleHeight": g_precisionLastUpdateRenderingScaleHeight < 0 ? (id)[NSNull null] : @(g_precisionLastUpdateRenderingScaleHeight),
        @"pipelineResizeMethodFound": @(g_precisionHGPipelineResizeMethod != nullptr),
        @"pipelineResizeCalls": @(g_precisionPipelineResizeCalls.load(std::memory_order_relaxed)),
        @"pipelineResizeHookCalls": @(g_precisionPipelineResizeHookCalls.load(std::memory_order_relaxed)),
        @"lastPipelineResizeRequestedWidth": g_precisionLastPipelineResizeRequestedWidth < 0 ? (id)[NSNull null] : @(g_precisionLastPipelineResizeRequestedWidth),
        @"lastPipelineResizeRequestedHeight": g_precisionLastPipelineResizeRequestedHeight < 0 ? (id)[NSNull null] : @(g_precisionLastPipelineResizeRequestedHeight),
        @"lastPipelineResizeBeforeWidth": g_precisionLastPipelineResizeBeforeWidth < 0 ? (id)[NSNull null] : @(g_precisionLastPipelineResizeBeforeWidth),
        @"lastPipelineResizeBeforeHeight": g_precisionLastPipelineResizeBeforeHeight < 0 ? (id)[NSNull null] : @(g_precisionLastPipelineResizeBeforeHeight),
        @"lastPipelineResizeAfterWidth": g_precisionLastPipelineResizeAfterWidth < 0 ? (id)[NSNull null] : @(g_precisionLastPipelineResizeAfterWidth),
        @"lastPipelineResizeAfterHeight": g_precisionLastPipelineResizeAfterHeight < 0 ? (id)[NSNull null] : @(g_precisionLastPipelineResizeAfterHeight),
        @"lastPipelineResizeClass": @((int)g_precisionLastPipelineResizeClass),
        @"pipelineResizeMeasurement": @"max-size tracker; comparison with last controller request, not allocation proof",
        @"pipelineResizeComparisonClasses": @{@"0": @"invalid-or-incomparable", @"1": @"matches-reference", @"2": @"below-reference"},
        @"updateAntialiasingCalls": @(g_precisionUpdateAntialiasingCalls.load(std::memory_order_relaxed)),
        @"lastRequestedHGAntialiasing": g_precisionLastRequestedHGAA < 0 ? (id)[NSNull null] : @(g_precisionLastRequestedHGAA),
        @"lastHGAntialiasingName": g_precisionLastHGAA < 0
            ? (id)[NSNull null] : [NSString stringWithUTF8String:ufr_precision_antialiasing_name(g_precisionLastHGAA)],
        @"targetHGAntialiasing": @(statusTargetAA),
        @"targetHGAntialiasingName": [NSString stringWithUTF8String:ufr_precision_antialiasing_name(statusTargetAA)],
        @"lastHGAntialiasingIsTemporal": g_precisionLastHGAA < 0
            ? (id)[NSNull null] : @(ufr_precision_antialiasing_is_temporal(g_precisionLastHGAA)),
        @"targetHGAntialiasingIsTemporal": @(ufr_precision_antialiasing_is_temporal(statusTargetAA)),
        @"taaQualityLevelAvailable": @(g_precisionTAAQualityGetterMethod != nullptr),
        @"taaQualityLevel": g_precisionLastHGTAAQualityLevel < 0 ? (id)[NSNull null] : @(g_precisionLastHGTAAQualityLevel),
        @"smaaQualityLevel": g_precisionLastHGSMAAQualityLevel < 0 ? (id)[NSNull null] : @(g_precisionLastHGSMAAQualityLevel),
        @"aaSelectionEvidence": @"set_antialiasing writes HGCamera+0x96c and HGAdditionalCameraData+0x48; UpdateAntialiasing reloads +0x48; AA6 runs TAAU plus MetalFX Spatial",
        @"hgTemporalCreateMethodFound": @(g_precisionHGTemporalCreateMethod != nullptr),
        @"hgTemporalScalerCreateCalls": @(g_precisionHGTemporalCreateCalls.load(std::memory_order_relaxed)),
        @"hgTemporalScalerCreateNonzero": @(g_precisionHGTemporalCreateNonzero.load(std::memory_order_relaxed)),
        @"metalfxTemporalFactoryCalls": @(g_metalfxTemporalFactoryCalls.load(std::memory_order_relaxed)),
        @"metalfxTemporalCreated": @(g_metalfxTemporalCreated.load(std::memory_order_relaxed)),
        @"lastHGTemporalScalerHandle": @(g_precisionLastHGTemporalHandle.load(std::memory_order_relaxed)),
        @"metalfxTemporalCompilerFactoryCalls": @(g_metalfxTemporalCompilerFactoryCalls.load(std::memory_order_relaxed)),
        @"metalfxSpatialCompilerFactoryCalls": @(g_metalfxSpatialCompilerFactoryCalls.load(std::memory_order_relaxed)),
        @"metalfxDescriptorOverrideCalls": @(g_metalfxDescriptorOverrideCalls.load(std::memory_order_relaxed)),
        @"metalfxDescriptorOverrideVerified": @(g_metalfxDescriptorOverrideVerified.load(std::memory_order_relaxed)),
        @"metalfxTemporalEncodeCalls": @(g_metalfxTemporalEncodeCalls.load(std::memory_order_relaxed)),
        @"metalfxSpatialEncodeCalls": @(g_metalfxSpatialEncodeCalls.load(std::memory_order_relaxed)),
        @"metalfxTemporalSharpenCalls": @(g_metalfxTemporalSharpenCalls.load(std::memory_order_relaxed)),
        @"metalfxTemporalSharpenZeroCopyCalls": @(g_metalfxTemporalSharpenZeroCopyCalls.load(std::memory_order_relaxed)),
        @"metalfxTemporalSharpenSkipped": @(g_metalfxTemporalSharpenSkipped.load(std::memory_order_relaxed)),
        @"metalfxTemporalSharpenStrength": @(g_metalfxTemporalSharpenLastStrength.load(std::memory_order_relaxed)),
        @"metalfxTemporalSaturation": @(g_metalfxTemporalSharpenLastSaturation.load(std::memory_order_relaxed)),
        @"metalfxTemporalSharpenFormat": @(g_metalfxTemporalSharpenLastFormat.load(std::memory_order_relaxed)),
        @"metalfxTemporalAutoExposureEnabled": @(g_metalfxTemporalAutoExposureEnabled.load(std::memory_order_relaxed)),
        @"metalfxTemporalConstantExposureValue": @(g_metalfxTemporalConstantExposureValue.load(std::memory_order_relaxed)),
        @"metalfxTemporalExposureTool": @(cfg_metalfx_exposure_tool()),
        @"metalfxTemporalMotionScaleX": @(g_metalfxTemporalLastMotionScaleX.load(std::memory_order_relaxed)),
        @"metalfxTemporalMotionScaleY": @(g_metalfxTemporalLastMotionScaleY.load(std::memory_order_relaxed)),
        @"metalfxTemporalJitterX": @(g_metalfxTemporalLastJitterX.load(std::memory_order_relaxed)),
        @"metalfxTemporalJitterY": @(g_metalfxTemporalLastJitterY.load(std::memory_order_relaxed)),
        @"metalfxTemporalPreExposure": @(g_metalfxTemporalLastPreExposure.load(std::memory_order_relaxed)),
        @"metalfxTemporalHasExposureTexture": @(g_metalfxTemporalHasExposureTexture.load(std::memory_order_relaxed)),
        @"metalfxTemporalHasReactiveMask": @(g_metalfxTemporalHasReactiveMask.load(std::memory_order_relaxed)),
        @"metalfxTemporalJitteredMotionVectorsSupported": @(g_metalfxTemporalJitteredMotionVectorsSupported.load(std::memory_order_relaxed)),
        @"metalfxTemporalJitteredMotionVectorsEnabled": @(g_metalfxTemporalJitteredMotionVectorsEnabled.load(std::memory_order_relaxed)),
        @"metalfxTemporalResetCount": @(g_metalfxTemporalResetCount.load(std::memory_order_relaxed)),
        @"metalfxTemporalZeroJitterWarnings": @(g_metalfxTemporalZeroJitterWarnings.load(std::memory_order_relaxed)),
        @"metalfxSpatialProductionArmed": @(g_precisionMetalFXSpatialProductionArmed),
        @"metalfxSpatialProductionArmCount": @(g_precisionMetalFXSpatialProductionArmCount),
        @"metalfxSpatialProductionInputWidth": @(g_precisionMetalFXSpatialProductionInputWidth),
        @"metalfxSpatialProductionInputHeight": @(g_precisionMetalFXSpatialProductionInputHeight),
        @"metalfxSpatialProductionOutputWidth": @(g_precisionMetalFXSpatialProductionOutputWidth),
        @"metalfxSpatialProductionOutputHeight": @(g_precisionMetalFXSpatialProductionOutputHeight),
        @"metalfxSpatialProductionStatus": spatialProductionStatus ?: (id)[NSNull null],
        @"metalfxOutputEnabled": @(cfg_metalfx_output_audit()),
        @"metalfxOutputAttempts": @(g_metalfxOutputAttempts.load(std::memory_order_relaxed)),
        @"metalfxOutputMeasurement": @"read-only attachment/drawable geometry; no encode",
        @"metalfxOutputEncoded": @0,
        @"metalfxOutputFailures": @(g_metalfxOutputFailures.load(std::memory_order_relaxed)),
        @"metalfxOutputLastSourceWidth": g_metalfxOutputLastSourceWidth.load(std::memory_order_relaxed) < 0
            ? (id)[NSNull null] : @(g_metalfxOutputLastSourceWidth.load(std::memory_order_relaxed)),
        @"metalfxOutputLastSourceHeight": g_metalfxOutputLastSourceHeight.load(std::memory_order_relaxed) < 0
            ? (id)[NSNull null] : @(g_metalfxOutputLastSourceHeight.load(std::memory_order_relaxed)),
        @"metalfxOutputLastDrawableWidth": g_metalfxOutputLastDrawableWidth.load(std::memory_order_relaxed) < 0
            ? (id)[NSNull null] : @(g_metalfxOutputLastDrawableWidth.load(std::memory_order_relaxed)),
        @"metalfxOutputLastDrawableHeight": g_metalfxOutputLastDrawableHeight.load(std::memory_order_relaxed) < 0
            ? (id)[NSNull null] : @(g_metalfxOutputLastDrawableHeight.load(std::memory_order_relaxed)),
        @"metalfxOutputLastGeometry": @(g_metalfxOutputLastGeometry.load(std::memory_order_relaxed)),
        @"nativeMetalFXTemporalSupport": g_precisionNativeTemporalSupport < 0
            ? (id)[NSNull null] : @(g_precisionNativeTemporalSupport),
        @"lastHGAntialiasing": g_precisionLastHGAA < 0 ? (id)[NSNull null] : @(g_precisionLastHGAA),
        @"lastHGTemporalScaler": g_precisionLastHGTemporal < 0 ? (id)[NSNull null] : @(g_precisionLastHGTemporal),
        @"liveHGActualWidth": g_precisionLastHGActualWidth < 0 ? (id)[NSNull null] : @(g_precisionLastHGActualWidth),
        @"liveHGActualHeight": g_precisionLastHGActualHeight < 0 ? (id)[NSNull null] : @(g_precisionLastHGActualHeight),
        @"screenWidth": g_precisionLastScreenWidth < 0 ? (id)[NSNull null] : @(g_precisionLastScreenWidth),
        @"screenHeight": g_precisionLastScreenHeight < 0 ? (id)[NSNull null] : @(g_precisionLastScreenHeight),
        @"liveHGTAAURTSize": g_precisionLastHGTAAURTSize.empty() ? (id)[NSNull null] : [NSString stringWithUTF8String:g_precisionLastHGTAAURTSize.c_str()],
        @"liveHGSceneRTSize": g_precisionLastHGSceneRTSize.empty() ? (id)[NSNull null] : [NSString stringWithUTF8String:g_precisionLastHGSceneRTSize.c_str()],
        @"liveHGFinalRTSize": g_precisionLastHGFinalRTSize.empty() ? (id)[NSNull null] : [NSString stringWithUTF8String:g_precisionLastHGFinalRTSize.c_str()],
        @"liveHGGlobalMipBias": std::isfinite(g_precisionLastHGGlobalMipBias) ? @(g_precisionLastHGGlobalMipBias) : (id)[NSNull null],
        @"liveHGGlobalCBReadback": std::isfinite(g_precisionLastHGGlobalCBReadback) ? @(g_precisionLastHGGlobalCBReadback) : (id)[NSNull null],
        @"targetHGGlobalMipBias": std::isfinite(g_precisionTargetHGGlobalMipBias) ? @(g_precisionTargetHGGlobalMipBias) : (id)[NSNull null],
        @"mipBiasSourceMode": @(cfg_metalfx()),
        @"mipBiasSourceScale": @(ufr_precision_global_mip_bias_scale()),
        @"mipBiasOffset": @(cfg_metalfx_mip_bias_offset()),
        @"mipBiasEffective": std::isfinite(g_precisionTargetHGGlobalMipBias)
            ? @(g_precisionTargetHGGlobalMipBias) : (id)[NSNull null],
        @"mipBiasSourceAntialiasing": g_precisionLastHGAA < 0 ? @(statusBiasAA) : @(g_precisionLastHGAA),
        @"mipBiasRule": statusBiasAA == 4 ? @"0.5*log2(scale) + UFR_METALFX_MIP_BIAS_OFFSET for pure MetalFX Spatial" : @"log2(scale) + UFR_METALFX_MIP_BIAS_OFFSET for temporal AA paths",
        @"liveHGRenderingScale": std::isfinite(g_precisionLastHGRenderingScale) ? @(g_precisionLastHGRenderingScale) : (id)[NSNull null],
        @"liveHGRemappedRenderingScale": std::isfinite(g_precisionLastHGRemappedScale) ? @(g_precisionLastHGRemappedScale) : (id)[NSNull null],
        @"liveHGDynResRequest": g_precisionLastHGDynResRequest.empty() ? (id)[NSNull null] : [NSString stringWithUTF8String:g_precisionLastHGDynResRequest.c_str()],
        @"liveHGCanDoDynamicResolution": g_precisionLastHGCanDoDynamicResolution < 0 ? (id)[NSNull null] : @(g_precisionLastHGCanDoDynamicResolution),
        @"liveHGLowResScaleHalf": g_precisionLastHGLowResScaleHalf < 0 ? (id)[NSNull null] : @(g_precisionLastHGLowResScaleHalf),
        @"requestDynamicResolutionMethodFound": @(g_precisionHGRequestDynamicResolutionMethod != nullptr),
        @"invokeFailures": @(g_precisionInvokeFailures.load(std::memory_order_relaxed)),
        @"lastRequestedScale": g_precisionLastRequestedScale < 0 ? (id)[NSNull null] : @(g_precisionLastRequestedScale),
        @"lastSelectedScale": g_precisionLastSelectedScale < 0 ? (id)[NSNull null] : @(g_precisionLastSelectedScale),
        @"lastAllowDynamicResolution": g_precisionLastAllowDynamic < 0 ? (id)[NSNull null] : @(g_precisionLastAllowDynamic),
        @"lastFixedDPIFactor": g_precisionLastFixedDPI < 0 ? (id)[NSNull null] : @(g_precisionLastFixedDPI),
        @"timeUTC": [[NSISO8601DateFormatter new] stringFromDate:[NSDate date]]
    };
    NSData* data = [NSJSONSerialization dataWithJSONObject:status options:NSJSONWritingPrettyPrinted error:nullptr];
    if (!data) return;
    NSString* path = [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-render-precision.status.json"];
    if (![data writeToFile:path atomically:YES]) ULog("[PRECISION] status write failed");
}

static bool ufr_precision_initialize(void)
{
    if (!cfg_precision() || g_precisionReady.load(std::memory_order_acquire))
        return g_precisionReady.load(std::memory_order_acquire);

    const char* assembly = "?";
    Il2CppClass* mobile = ufr_find_loaded_class("Beyond.Scripts.Quality.Components", "RenderingScaleQualityMobile", &assembly);
    Il2CppClass* pc = ufr_find_loaded_class("Beyond.Scripts.Quality.Components", "RenderingScaleQualityPC", &assembly);
    Il2CppClass* camera = ufr_precision_find_class("HGCamera", &assembly);
    Il2CppClass* graphicsUtils = ufr_precision_find_class("HGGraphicsUtils", &assembly);
    Il2CppClass* bridge = ufr_precision_find_class("TAAUControlBridge", &assembly);
    Il2CppClass* systemInfo = ufr_find_loaded_class("UnityEngine", "SystemInfo", &assembly);
    Il2CppClass* taau = ufr_precision_find_class("TAAUPassConstructor", &assembly);
    Il2CppClass* pipeline = ufr_precision_find_class("HGRenderPipeline", &assembly);
    Il2CppClass* unityCamera = ufr_find_loaded_class("UnityEngine", "Camera", &assembly);
    Il2CppClass* screen = ufr_find_loaded_class("UnityEngine", "Screen", &assembly);
    Il2CppClass* quality = ufr_find_loaded_class("UnityEngine", "QualitySettings", &assembly);
    Il2CppClass* scalable = ufr_find_loaded_class("UnityEngine.Rendering", "ScalableBufferManager", &assembly);
    Il2CppClass* dynamicResolutionHandler = ufr_precision_find_class("DynamicResolutionHandler", &assembly);
    g_precisionDynamicResolutionHandlerClass = dynamicResolutionHandler;
    g_precisionDynResHandlerClassFound = dynamicResolutionHandler != nullptr;
    g_precisionHGCameraClass = camera;
    g_precisionUnityCameraClass = unityCamera;
    if (camera && ufr_precision_cpp_temporal_graft_enabled()) {
        ufr_precision_resolve_hg_camera_jitter_offset(camera);
    }

    if (!mobile && !pc && !camera && !graphicsUtils && !bridge && !taau && !pipeline && !unityCamera && !screen && !quality && !scalable) {
        if (!g_precisionMissingLogged) {
            ULog("[PRECISION] render-resolution classes are not loaded yet");
            g_precisionMissingLogged = true;
        }
        return false;
    }

    if (mobile) {
        ufr_precision_log_shapes(mobile, "RenderingScaleQualityMobile", "get_renderingScaleFactor");
        const MethodInfo* method = ufr_precision_find_method(mobile, "get_renderingScaleFactor",
                                                              UFR_PRECISION_FLOAT, true, {});
        ufr_precision_install(method, (void*)ufr_precision_mobile_scale_getter_hook,
                               &g_precisionOriginalMobileScaleGetter, g_precisionMobileScaleGetter);
    }
    if (pc) {
        ufr_precision_log_shapes(pc, "RenderingScaleQualityPC", "get_renderingScale");
        const MethodInfo* method = ufr_precision_find_method(pc, "get_renderingScale",
                                                              UFR_PRECISION_FLOAT, true, {});
        ufr_precision_install(method, (void*)ufr_precision_pc_scale_getter_hook,
                               &g_precisionOriginalPCScaleGetter, g_precisionPCScaleGetter);
    }
    if (camera) {
        for (const char* name : {"SetRenderingScale", "UpdateRenderingScale", "RequestDynamicResolution", "UpdateAntialiasing", "get_taauRTSize", "get_taauRTSizeParam", "get_sceneRTSize", "get_sceneRTSizeParam", "get_finalRTSize", "get_finalRTSizeParam", "get_actualWidth", "get_actualHeight", "get_antialiasing", "get_globalMipBias", "set_globalMipBias", "get_canDoDynamicResolution", "get_isLowResScaleHalf", "get_DynResRequest", "set_DynResRequest", "GetRemappedRenderingScale", "get_resolutionSettings", "get_renderPath", "get_renderPathInstance", "TryGet", "GetOrCreate", "get_allowDynamicResolution", "set_allowDynamicResolution",
                                 "get_enableMetalFXSpatialScaler", "get_enableMetalFXTemporalScaler", "get_enableFSR3", "get_enableDLSS",
                                 "set_antialiasing", "get_TAAQualityLevel", "get_taaQualityLevel", "get_SMAAQualityLevel", "get_smaaQualityLevel",
                                 "ToggleTAAUWithMetalFXSpatial", "ToggleMetalFXTemporalWithMetalFXSpatial",
                                 "ToggleMetalFXSpatial", "ToggleMetalFXTemporal", "ToggleFSR3", "ToggleDLSS"})
            ufr_precision_log_shapes(camera, "HGCamera", name);
        g_precisionCameraSetScaleMethod = ufr_precision_find_method(camera, "SetRenderingScale", UFR_PRECISION_VOID, true, {UFR_PRECISION_FLOAT});
        g_precisionHGAllowGetterMethod = ufr_precision_find_method(camera, "get_allowDynamicResolution", UFR_PRECISION_BOOL, true, {});
        g_precisionHGScaleGetterMethod = ufr_precision_find_method(camera, "get_renderingScale", UFR_PRECISION_FLOAT, true, {});
        g_precisionHGActualWidthGetterMethod = ufr_precision_find_method(camera, "get_actualWidth", UFR_PRECISION_INT, true, {});
        g_precisionHGActualHeightGetterMethod = ufr_precision_find_method(camera, "get_actualHeight", UFR_PRECISION_INT, true, {});
        g_precisionHGTAAURTSizeGetterMethod = ufr_precision_find_method(camera, "get_taauRTSize", UFR_PRECISION_VALUETYPE, true, {});
        g_precisionHGTAAURTSizeParamGetterMethod = ufr_precision_find_method(camera, "get_taauRTSizeParam", UFR_PRECISION_VALUETYPE, true, {});
        g_precisionHGSceneRTSizeGetterMethod = ufr_precision_find_method(camera, "get_sceneRTSize", UFR_PRECISION_VALUETYPE, true, {});
        g_precisionHGSceneRTSizeParamGetterMethod = ufr_precision_find_method(camera, "get_sceneRTSizeParam", UFR_PRECISION_VALUETYPE, true, {});
        g_precisionHGFinalRTSizeGetterMethod = ufr_precision_find_method(camera, "get_finalRTSize", UFR_PRECISION_VALUETYPE, true, {});
        g_precisionHGFinalRTSizeParamGetterMethod = ufr_precision_find_method(camera, "get_finalRTSizeParam", UFR_PRECISION_VALUETYPE, true, {});
        g_precisionHGResolutionSettingsGetterMethod = ufr_precision_find_method(camera, "get_resolutionSettings", UFR_PRECISION_CLASS, true, {});
        g_precisionHGRenderPathGetterMethod = ufr_precision_find_method(camera, "get_renderPath", UFR_PRECISION_VALUETYPE, true, {});
        if (!g_precisionHGRenderPathGetterMethod)
            g_precisionHGRenderPathGetterMethod = ufr_precision_find_method(camera, "get_renderPath", UFR_PRECISION_INT, true, {});
        g_precisionHGRenderPathInstanceGetterMethod = ufr_precision_find_method(camera, "get_renderPathInstance", UFR_PRECISION_CLASS, true, {});
        g_precisionHGActualWidthSetterMethod = ufr_precision_find_method(camera, "set_actualWidth", UFR_PRECISION_VOID, true, {UFR_PRECISION_INT});
        g_precisionHGActualHeightSetterMethod = ufr_precision_find_method(camera, "set_actualHeight", UFR_PRECISION_VOID, true, {UFR_PRECISION_INT});
        g_precisionHGTAAURTSizeSetterMethod = ufr_precision_find_method(camera, "set_taauRTSize", UFR_PRECISION_VOID, true, {UFR_PRECISION_VALUETYPE});
        g_precisionHGSceneRTSizeSetterMethod = ufr_precision_find_method(camera, "set_sceneRTSize", UFR_PRECISION_VOID, true, {UFR_PRECISION_VALUETYPE});
        g_precisionHGFinalRTSizeSetterMethod = ufr_precision_find_method(camera, "set_finalRTSize", UFR_PRECISION_VOID, true, {UFR_PRECISION_VALUETYPE});
        g_precisionHGUpdateAntialiasingMethod = ufr_precision_find_method(camera, "UpdateAntialiasing", UFR_PRECISION_VOID, true, {});
        g_precisionHGGlobalMipBiasGetterMethod = ufr_precision_find_method(camera, "get_globalMipBias", UFR_PRECISION_FLOAT, true, {});
        g_precisionHGGlobalMipBiasSetterMethod = ufr_precision_find_method(camera, "set_globalMipBias", UFR_PRECISION_VOID, true, {UFR_PRECISION_FLOAT});
        g_precisionHGGlobalMipBiasGetter = g_precisionHGGlobalMipBiasGetterMethod
            ? ufr_method_address(g_precisionHGGlobalMipBiasGetterMethod, "HGCamera.get_globalMipBias")
            : nullptr;
        g_precisionHGGlobalMipBiasSetter = g_precisionHGGlobalMipBiasSetterMethod
            ? ufr_method_address(g_precisionHGGlobalMipBiasSetterMethod, "HGCamera.set_globalMipBias")
            : nullptr;
        g_precisionHGAASetterMethod = ufr_precision_find_method(camera, "set_antialiasing", UFR_PRECISION_VOID, true, {UFR_PRECISION_INT});
        if (!g_precisionHGAASetterMethod)
            g_precisionHGAASetterMethod = ufr_precision_find_method(camera, "set_antialiasing", UFR_PRECISION_VOID, true, {UFR_PRECISION_VALUETYPE});
        g_precisionTAAQualityGetterMethod = ufr_precision_find_method(camera, "get_TAAQualityLevel", UFR_PRECISION_INT, true, {});
        if (!g_precisionTAAQualityGetterMethod)
            g_precisionTAAQualityGetterMethod = ufr_precision_find_method(camera, "get_taaQualityLevel", UFR_PRECISION_INT, true, {});
        g_precisionSMAAQualityGetterMethod = ufr_precision_find_method(camera, "get_SMAAQualityLevel", UFR_PRECISION_INT, true, {});
        if (!g_precisionSMAAQualityGetterMethod)
            g_precisionSMAAQualityGetterMethod = ufr_precision_find_method(camera, "get_smaaQualityLevel", UFR_PRECISION_INT, true, {});
        g_precisionHGCanDoDynamicResolutionGetterMethod = ufr_precision_find_method(camera, "get_canDoDynamicResolution", UFR_PRECISION_BOOL, true, {});
        g_precisionHGLowResScaleHalfGetterMethod = ufr_precision_find_method(camera, "get_isLowResScaleHalf", UFR_PRECISION_BOOL, true, {});
        g_precisionHGDynResRequestGetterMethod = ufr_precision_find_method(camera, "get_DynResRequest", UFR_PRECISION_VALUETYPE, true, {});
        g_precisionHGDynResRequestSetterMethod = ufr_precision_find_method(camera, "set_DynResRequest", UFR_PRECISION_VOID, true, {UFR_PRECISION_VALUETYPE});
        ufr_precision_log_valuetype_fields(g_precisionHGDynResRequestGetterMethod, "HGCamera.DynamicResolutionRequest");
        g_precisionHGUpdateRenderingScaleMethod = ufr_precision_find_method(camera, "UpdateRenderingScale", UFR_PRECISION_VOID, true,
                                                                             {UFR_PRECISION_CLASS, UFR_PRECISION_VALUETYPE});
        g_precisionHGRequestDynamicResolutionMethod = ufr_precision_find_method(camera, "RequestDynamicResolution", UFR_PRECISION_VOID, true,
                                                                                  {UFR_PRECISION_BOOL, UFR_PRECISION_CLASS});
        // AntialiasingMode is an enum (valuetype) in this build; retain the
        // int fallback for older metadata where IL2CPP exposes the underlying
        // scalar directly.
        g_precisionHGAAGetterMethod = ufr_precision_find_method(camera, "get_antialiasing", UFR_PRECISION_VALUETYPE, true, {});
        if (!g_precisionHGAAGetterMethod)
            g_precisionHGAAGetterMethod = ufr_precision_find_method(camera, "get_antialiasing", UFR_PRECISION_INT, true, {});
        g_precisionHGTryGetMethod = ufr_precision_find_method(camera, "TryGet", UFR_PRECISION_CLASS, false,
                                                              {UFR_PRECISION_CLASS, UFR_PRECISION_INT});
        g_precisionHGGetOrCreateMethod = ufr_precision_find_method(camera, "GetOrCreate", UFR_PRECISION_CLASS, false,
                                                                   {UFR_PRECISION_CLASS, UFR_PRECISION_INT});
        g_precisionToggleSpatialMethod = ufr_precision_find_method(camera, "ToggleMetalFXSpatial", UFR_PRECISION_VOID, true, {});
        g_precisionToggleTemporalMethod = ufr_precision_find_method(camera, "ToggleMetalFXTemporal", UFR_PRECISION_VOID, true, {});
        g_precisionToggleTAAUSpatialNoArgMethod = ufr_precision_find_method(
            camera, "ToggleTAAUWithMetalFXSpatial", UFR_PRECISION_VOID, true, {});
        g_precisionToggleFSR3Method = ufr_precision_find_method(camera, "ToggleFSR3", UFR_PRECISION_VOID, true, {});
        g_precisionToggleDLSSMethod = ufr_precision_find_method(camera, "ToggleDLSS", UFR_PRECISION_VOID, true, {});
        ufr_precision_install(g_precisionCameraSetScaleMethod,
                              (void*)ufr_precision_scale_setter_hook, &g_precisionOriginalScaleSetter, g_precisionScaleSetter);
        const MethodInfo* globalCB = ufr_precision_find_method_with_byref(
            camera, "UpdateShaderVariablesGlobalCB", UFR_PRECISION_VOID, true,
            {UFR_PRECISION_VALUETYPE, UFR_PRECISION_VALUETYPE, UFR_PRECISION_VALUETYPE},
            {true, true, false});
        g_precisionHGGlobalCBMethodFound = globalCB != nullptr;
        if (g_precisionHGGlobalMipBiasSetter && globalCB)
            ufr_precision_install(globalCB, (void*)ufr_precision_hg_global_cb_hook,
                                  &g_precisionOriginalHGGlobalCB, g_precisionHGGlobalCB);
        ufr_precision_install(g_precisionHGAllowGetterMethod,
                              (void*)ufr_precision_hg_allow_getter_hook, &g_precisionOriginalHGAllowGetter, g_precisionHGAllowGetter);
        const MethodInfo* lowResHalfGetter = g_precisionHGLowResScaleHalfGetterMethod;
        ufr_precision_install(lowResHalfGetter,
                              (void*)ufr_precision_hg_low_res_scale_half_getter_hook,
                              &g_precisionOriginalHGLowResScaleHalfGetter,
                              g_precisionHGLowResScaleHalfGetter);
        ufr_precision_install(ufr_precision_find_method(camera, "set_allowDynamicResolution", UFR_PRECISION_VOID, true, {UFR_PRECISION_BOOL}),
                              (void*)ufr_precision_hg_allow_setter_hook, &g_precisionOriginalHGAllowSetter, g_precisionHGAllowSetter);
        ufr_precision_install(ufr_precision_find_method(camera, "ToggleTAAUWithMetalFXSpatial", UFR_PRECISION_VOID, true, {UFR_PRECISION_BOOL}),
                              (void*)ufr_precision_taau_spatial_hook, &g_precisionOriginalTAAUSpatial, g_precisionTAAUSpatial);
        ufr_precision_install(ufr_precision_find_method(camera, "ToggleMetalFXTemporalWithMetalFXSpatial", UFR_PRECISION_VOID, true, {UFR_PRECISION_BOOL}),
                              (void*)ufr_precision_taau_temporal_hook, &g_precisionOriginalTAAUTemporal, g_precisionTAAUTemporal);
        ufr_precision_install(ufr_precision_find_method(camera, "ToggleMetalFXSpatial", UFR_PRECISION_VOID, true, {UFR_PRECISION_BOOL}),
                              (void*)ufr_precision_spatial_hook, &g_precisionOriginalSpatial, g_precisionSpatial);
        ufr_precision_install(ufr_precision_find_method(camera, "ToggleMetalFXTemporal", UFR_PRECISION_VOID, true, {UFR_PRECISION_BOOL}),
                              (void*)ufr_precision_temporal_hook, &g_precisionOriginalTemporal, g_precisionTemporal);
        ufr_precision_install(ufr_precision_find_method(camera, "ToggleFSR3", UFR_PRECISION_VOID, true, {UFR_PRECISION_BOOL}),
                              (void*)ufr_precision_fsr3_hook, &g_precisionOriginalFSR3, g_precisionFSR3);
        ufr_precision_install(ufr_precision_find_method(camera, "ToggleDLSS", UFR_PRECISION_VOID, true, {UFR_PRECISION_BOOL}),
                              (void*)ufr_precision_dlss_hook, &g_precisionOriginalDLSS, g_precisionDLSS);
        ufr_precision_install(ufr_precision_find_method(camera, "get_enableMetalFXSpatialScaler", UFR_PRECISION_BOOL, true, {}),
                              (void*)ufr_precision_metalfx_spatial_getter_hook, &g_precisionOriginalMetalFXSpatialGetter, g_precisionMetalFXSpatialGetter);
        ufr_precision_install(ufr_precision_find_method(camera, "get_enableMetalFXTemporalScaler", UFR_PRECISION_BOOL, true, {}),
                              (void*)ufr_precision_metalfx_temporal_getter_hook, &g_precisionOriginalMetalFXTemporalGetter, g_precisionMetalFXTemporalGetter);
        ufr_precision_install(ufr_precision_find_method(camera, "get_enableFSR3", UFR_PRECISION_BOOL, true, {}),
                              (void*)ufr_precision_fsr3_getter_hook, &g_precisionOriginalFSR3Getter, g_precisionFSR3Getter);
        ufr_precision_install(ufr_precision_find_method(camera, "get_enableDLSS", UFR_PRECISION_BOOL, true, {}),
                              (void*)ufr_precision_dlss_getter_hook, &g_precisionOriginalDLSSGetter, g_precisionDLSSGetter);
    }
    if (dynamicResolutionHandler) {
        for (const char* name : {"get_instance", "get_Instance", "get_active", "get_current", "Update", "SetDynamicResolutionEnabled", "SetDynamicResScalerCallback", "ProcessSettings", "GetCurrentScale", "GetScaledSize", "GetResolvedScale"})
            ufr_precision_log_shapes(dynamicResolutionHandler, "DynamicResolutionHandler", name);
        g_precisionDynamicResolutionHandlerInstanceMethod = ufr_precision_find_method(
            dynamicResolutionHandler, "get_instance", UFR_PRECISION_CLASS, false, {});
        if (!g_precisionDynamicResolutionHandlerInstanceMethod)
            g_precisionDynamicResolutionHandlerInstanceMethod = ufr_precision_find_method(
                dynamicResolutionHandler, "get_Instance", UFR_PRECISION_CLASS, false, {});
        g_precisionDynamicResolutionHandlerCurrentScaleMethod = ufr_precision_find_method(
            dynamicResolutionHandler, "GetCurrentScale", UFR_PRECISION_FLOAT, true, {});
        g_precisionDynamicResolutionHandlerResolvedScaleMethod = ufr_precision_find_method(
            dynamicResolutionHandler, "GetResolvedScale", UFR_PRECISION_VALUETYPE, true, {});
        g_precisionDynamicResolutionHandlerScaledSizeMethod = ufr_precision_find_method(
            dynamicResolutionHandler, "GetScaledSize", UFR_PRECISION_VALUETYPE, true,
            {UFR_PRECISION_VALUETYPE});
        ufr_precision_install(g_precisionDynamicResolutionHandlerCurrentScaleMethod,
                              (void*)ufr_precision_dynamic_handler_current_scale_hook,
                              &g_precisionOriginalDynamicHandlerCurrentScale,
                              g_precisionDynamicHandlerCurrentScale);
    }
    if (pipeline) {
        ufr_precision_log_shapes(pipeline, "HGRenderPipeline", "get_currentPipeline");
        ufr_precision_log_shapes(pipeline, "HGRenderPipeline", "get_settingParameters");
        ufr_precision_log_shapes(pipeline, "HGRenderPipeline", "Resize");
        g_precisionHGCurrentPipelineMethod = ufr_precision_find_method(
            pipeline, "get_currentPipeline", UFR_PRECISION_CLASS, false, {});
        g_precisionHGSettingParametersMethod = ufr_precision_find_method(
            pipeline, "get_settingParameters", UFR_PRECISION_CLASS, true, {});
        g_precisionHGRemappedScaleGetterMethod = ufr_precision_find_method(
            pipeline, "GetRemappedRenderingScale", UFR_PRECISION_FLOAT, true, {});
        g_precisionHGPipelineResizeMethod = ufr_precision_find_method(
            pipeline, "Resize", UFR_PRECISION_VOID, true, {UFR_PRECISION_CLASS});
        ufr_precision_install(g_precisionHGPipelineResizeMethod,
                              (void*)ufr_precision_pipeline_resize_hook,
                              &g_precisionOriginalHGPipelineResize,
                              g_precisionHGPipelineResize);
        auto nestedTypes = (Il2CppClass*(*)(Il2CppClass*, void**))
            dlsym(RTLD_DEFAULT, "il2cpp_class_get_nested_types");
        auto className = (const char*(*)(Il2CppClass*))dlsym(RTLD_DEFAULT, "il2cpp_class_get_name");
        void* iterator = nullptr;
        Il2CppClass* nested = nullptr;
        while (nestedTypes && className && (nested = nestedTypes(pipeline, &iterator))) {
            const char* name = className(nested);
            if (!name || strcmp(name, "HGResolutionSettings")) continue;
            ufr_precision_log_shapes(nested, "HGResolutionSettings", "UpdateMaxResolution");
            const MethodInfo* update = ufr_precision_find_method(nested, "UpdateMaxResolution",
                UFR_PRECISION_VOID, true,
                {UFR_PRECISION_INT, UFR_PRECISION_INT, UFR_PRECISION_VALUETYPE, UFR_PRECISION_BOOL});
            if (update && ufr_precision_type_named(f_method_get_param(update, 2), "UnityEngine.FullScreenMode"))
                ufr_precision_install(update, (void*)ufr_precision_update_max_resolution_hook,
                    &g_precisionOriginalUpdateMaxResolution, g_precisionUpdateMaxResolution);
        }
    }
    if (bridge) {
        ufr_precision_log_shapes(bridge, "TAAUControlBridge", "ToggleMetalFXTemporal");
        ufr_precision_log_shapes(bridge, "TAAUControlBridge", "SetRenderingScale");
        g_precisionBridgeTemporalMethod = ufr_precision_find_method(
            bridge, "ToggleMetalFXTemporal", UFR_PRECISION_VOID, false, {UFR_PRECISION_CLASS});
        g_precisionBridgeScaleMethod = ufr_precision_find_method(
            bridge, "SetRenderingScale", UFR_PRECISION_VOID, false,
            {UFR_PRECISION_CLASS, UFR_PRECISION_FLOAT});
        g_precisionBridgeTemporal.installed = g_precisionBridgeTemporalMethod != nullptr;
        g_precisionBridgeScale.installed = g_precisionBridgeScaleMethod != nullptr;
        if (g_precisionBridgeTemporal.installed || g_precisionBridgeScale.installed)
            ULog("[PRECISION] TAAUControlBridge ready temporal=%d scale=%d",
                 g_precisionBridgeTemporal.installed, g_precisionBridgeScale.installed);
    }
    if (taau) {
        for (const char* name : {"get_taauScaleFactor", "set_taauScaleFactor", "get_sharpenStrength", "set_sharpenStrength"})
            ufr_precision_log_shapes(taau, "TAAUPassConstructor", name);
        ufr_precision_install(ufr_precision_find_method(taau, "get_taauScaleFactor", UFR_PRECISION_FLOAT, true, {}),
                              (void*)ufr_precision_taau_scale_getter_hook, &g_precisionOriginalTAAUScaleGetter, g_precisionTAAUScaleGetter);
        ufr_precision_install(ufr_precision_find_method(taau, "set_taauScaleFactor", UFR_PRECISION_VOID, true, {UFR_PRECISION_FLOAT}),
                              (void*)ufr_precision_taau_scale_setter_hook, &g_precisionOriginalTAAUScaleSetter, g_precisionTAAUScaleSetter);
        ufr_precision_install(ufr_precision_find_method(taau, "get_sharpenStrength", UFR_PRECISION_FLOAT, true, {}),
                              (void*)ufr_precision_sharpen_getter_hook, &g_precisionOriginalSharpenGetter, g_precisionSharpenGetter);
        ufr_precision_install(ufr_precision_find_method(taau, "set_sharpenStrength", UFR_PRECISION_VOID, true, {UFR_PRECISION_FLOAT}),
                              (void*)ufr_precision_sharpen_setter_hook, &g_precisionOriginalSharpenSetter, g_precisionSharpenSetter);
    }
    if (graphicsUtils) {
        ufr_precision_log_shapes(graphicsUtils, "HGGraphicsUtils", "get_enableCppRenderPath");
        g_precisionCppRenderPathMethod = ufr_precision_find_method(
            graphicsUtils, "get_enableCppRenderPath", UFR_PRECISION_BOOL, false, {});
        ufr_precision_install(g_precisionCppRenderPathMethod,
                              (void*)ufr_precision_cpp_render_path_getter_hook,
                              &g_precisionOriginalCppRenderPath,
                              g_precisionCppRenderPath);
        ufr_precision_log_shapes(graphicsUtils, "HGGraphicsUtils", "CreateMetalFXTemporalScaler");
        g_precisionHGTemporalCreateMethod = ufr_precision_find_method(
            graphicsUtils, "CreateMetalFXTemporalScaler", UFR_PRECISION_UINT, false,
            {UFR_PRECISION_INT, UFR_PRECISION_INT, UFR_PRECISION_INT, UFR_PRECISION_INT,
             UFR_PRECISION_VALUETYPE, UFR_PRECISION_VALUETYPE,
             UFR_PRECISION_VALUETYPE, UFR_PRECISION_VALUETYPE});
        ufr_precision_install(g_precisionHGTemporalCreateMethod,
                              (void*)ufr_precision_hg_temporal_create_hook,
                              &g_precisionOriginalHGTemporalCreate,
                              g_precisionHGTemporalCreate);
    }
    if (systemInfo) {
        g_precisionNativeTemporalSupportMethod = ufr_precision_find_method(
            systemInfo, "get_supportsMetalFXTemporalScaler", UFR_PRECISION_BOOL, false, {});
        bool supported = false;
        if (ufr_precision_read_static_bool(g_precisionNativeTemporalSupportMethod, supported)) {
            g_precisionNativeTemporalSupport = supported ? 1 : 0;
            ULog("[PRECISION] SystemInfo.supportsMetalFXTemporalScaler=%d (native)", supported);
        } else {
            ULog("[PRECISION] SystemInfo.supportsMetalFXTemporalScaler unavailable");
        }
    }
    if (unityCamera) {
        g_precisionCameraMainMethod = ufr_precision_find_method(unityCamera, "get_main", UFR_PRECISION_CLASS, false, {});
        g_precisionCameraCurrentMethod = ufr_precision_find_method(unityCamera, "get_current", UFR_PRECISION_CLASS, false, {});
        ufr_precision_log_shapes(unityCamera, "Camera", "get_allowDynamicResolution");
        ufr_precision_log_shapes(unityCamera, "Camera", "set_allowDynamicResolution");
        g_precisionCameraAllowGetterMethod = ufr_precision_find_method(unityCamera, "get_allowDynamicResolution", UFR_PRECISION_BOOL, true, {});
        g_precisionCameraAllowSetterMethod = ufr_precision_find_method(unityCamera, "set_allowDynamicResolution", UFR_PRECISION_VOID, true, {UFR_PRECISION_BOOL});
        ufr_precision_install(g_precisionCameraAllowGetterMethod,
                              (void*)ufr_precision_unity_allow_getter_hook, &g_precisionOriginalUnityAllowGetter, g_precisionUnityAllowGetter);
        ufr_precision_install(g_precisionCameraAllowSetterMethod,
                              (void*)ufr_precision_unity_allow_setter_hook, &g_precisionOriginalUnityAllowSetter, g_precisionUnityAllowSetter);
    }
    if (screen) {
        ufr_precision_log_shapes(screen, "Screen", "get_width");
        ufr_precision_log_shapes(screen, "Screen", "get_height");
        g_precisionScreenWidthGetterMethod = ufr_precision_find_method(screen, "get_width", UFR_PRECISION_INT, false, {});
        g_precisionScreenHeightGetterMethod = ufr_precision_find_method(screen, "get_height", UFR_PRECISION_INT, false, {});
        g_precisionReadScreenWidth = (UFRPrecisionReadScreen)
            ufr_method_address(g_precisionScreenWidthGetterMethod, "Screen.get_width");
        g_precisionReadScreenHeight = (UFRPrecisionReadScreen)
            ufr_method_address(g_precisionScreenHeightGetterMethod, "Screen.get_height");
        g_precisionScreenModeGetterMethod = ufr_precision_find_method(screen, "get_fullScreenMode",
            UFR_PRECISION_VALUETYPE, false, {});
        const MethodInfo* setResolution = ufr_precision_find_method(screen, "SetResolution",
            UFR_PRECISION_VOID, false,
            {UFR_PRECISION_INT, UFR_PRECISION_INT, UFR_PRECISION_VALUETYPE, UFR_PRECISION_INT});
        if (setResolution && ufr_precision_type_named(f_method_get_param(setResolution, 2), "UnityEngine.FullScreenMode"))
            g_precisionScreenSetResolutionMethod = setResolution;
    }
    if (quality) {
        ufr_precision_log_shapes(quality, "QualitySettings", "get_resolutionScalingFixedDPIFactor");
        ufr_precision_log_shapes(quality, "QualitySettings", "set_resolutionScalingFixedDPIFactor");
        const MethodInfo* getter = ufr_precision_find_method(quality, "get_resolutionScalingFixedDPIFactor",
                                                               UFR_PRECISION_FLOAT, false, {});
        g_precisionFixedDPISetterMethod = ufr_precision_find_method(quality, "set_resolutionScalingFixedDPIFactor",
                                                                      UFR_PRECISION_VOID, false, {UFR_PRECISION_FLOAT});
        ufr_precision_install(getter, (void*)ufr_precision_fixed_dpi_getter_hook,
                              &g_precisionOriginalFixedDPIGetter, g_precisionFixedDPIGetter);
        ufr_precision_install(g_precisionFixedDPISetterMethod, (void*)ufr_precision_fixed_dpi_setter_hook,
                              &g_precisionOriginalFixedDPISetter, g_precisionFixedDPISetter);
        g_precisionHasFixedDPISetter = g_precisionFixedDPISetterMethod != nullptr;
        ufr_precision_install(ufr_precision_find_method(quality, "get_antiAliasing", UFR_PRECISION_INT, false, {}),
                              (void*)ufr_precision_aa_getter_hook, &g_precisionOriginalAAGetter, g_precisionAAGetter);
        g_precisionAASetterMethod = ufr_precision_find_method(quality, "set_antiAliasing", UFR_PRECISION_VOID, false, {UFR_PRECISION_INT});
        ufr_precision_install(g_precisionAASetterMethod,
                              (void*)ufr_precision_aa_setter_hook, &g_precisionOriginalAASetter, g_precisionAASetter);
    }
    if (scalable) {
        for (const char* name : {"ResizeBuffers", "get_widthScaleFactor", "get_heightScaleFactor",
                                 "set_widthScaleFactor", "set_heightScaleFactor"})
            ufr_precision_log_shapes(scalable, "ScalableBufferManager", name);
        g_precisionResizeBuffersMethod = ufr_precision_find_method(scalable, "ResizeBuffers",
                                                                     UFR_PRECISION_VOID, false,
                                                                     {UFR_PRECISION_FLOAT, UFR_PRECISION_FLOAT});
        ufr_precision_install(g_precisionResizeBuffersMethod, (void*)ufr_precision_resize_buffers_hook,
                              &g_precisionOriginalResizeBuffers, g_precisionResizeBuffers);
        ufr_precision_install(ufr_precision_find_method(scalable, "get_widthScaleFactor", UFR_PRECISION_FLOAT, false, {}),
                              (void*)ufr_precision_width_scale_getter_hook, &g_precisionOriginalWidthScaleGetter, g_precisionWidthScaleGetter);
        ufr_precision_install(ufr_precision_find_method(scalable, "get_heightScaleFactor", UFR_PRECISION_FLOAT, false, {}),
                              (void*)ufr_precision_height_scale_getter_hook, &g_precisionOriginalHeightScaleGetter, g_precisionHeightScaleGetter);
        ufr_precision_install(ufr_precision_find_method(scalable, "set_widthScaleFactor", UFR_PRECISION_VOID, false, {UFR_PRECISION_FLOAT}),
                              (void*)ufr_precision_width_scale_setter_hook, &g_precisionOriginalWidthScaleSetter, g_precisionWidthScaleSetter);
        ufr_precision_install(ufr_precision_find_method(scalable, "set_heightScaleFactor", UFR_PRECISION_VOID, false, {UFR_PRECISION_FLOAT}),
                              (void*)ufr_precision_height_scale_setter_hook, &g_precisionOriginalHeightScaleSetter, g_precisionHeightScaleSetter);
        g_precisionHasResizeBuffers = g_precisionResizeBuffersMethod != nullptr;
    }

    if (ufr_cpp_control_requested("research")) {
        Il2CppClass* display = ufr_find_loaded_class("UnityEngine", "Display", &assembly);
        g_precisionCppDisplayMainMethod = ufr_precision_find_method(
            display, "get_main", UFR_PRECISION_CLASS, false, {});
        g_precisionCppDisplayHeightMethod = ufr_precision_find_method(
            display, "get_renderingHeight", UFR_PRECISION_INT, true, {});
    }
    g_precisionReady.store(true, std::memory_order_release);
    ULog("[PRECISION] ready mobile=%d pc=%d HGCamera=%d Bridge=%d TAAUPass=%d UnityCamera=%d QualitySettings=%d ScalableBufferManager=%d force=%d",
         mobile != nullptr, pc != nullptr, camera != nullptr, bridge != nullptr, taau != nullptr, unityCamera != nullptr,
         quality != nullptr, scalable != nullptr, cfg_precision_force());
    ufr_precision_write_status();
    return true;
}

static void ufr_precision_apply(bool deferNativeSurface)
{
    if (!g_precisionReady.load(std::memory_order_acquire)) return;
    double now = since_start();
    const bool surfacePending = cfg_precision_target_res_active() &&
        g_precisionNativeTargetWidth > 0 && g_precisionNativeTargetHeight > 0 &&
        g_precisionNativeRequestAttempts < 3 &&
        (g_precisionLastScreenWidth != g_precisionNativeTargetWidth ||
         g_precisionLastScreenHeight != g_precisionNativeTargetHeight);
    const bool spatialPending = cfg_precision_target_res_active() &&
        cfg_metalfx_force() && cfg_metalfx() == 1 &&
        cfg_metalfx_input_scale() < 0.999f && !g_precisionMetalFXSpatialProductionArmed &&
        g_precisionNativeTargetWidth > 0 && g_precisionNativeTargetHeight > 0 &&
        g_precisionLastScreenWidth == g_precisionNativeTargetWidth &&
        g_precisionLastScreenHeight == g_precisionNativeTargetHeight;
    const double minInterval = (surfacePending || spatialPending) ? 0.5 : 4.0;
    if (now - g_precisionLastApply < minInterval) return;
    g_precisionLastApply = now;
    if (!deferNativeSurface) {
        UFRFeatureScope scope("precision.native_surface");
        ufr_precision_request_native_surface();
    }
    float one = 1.0f;
    bool any = false;
    if (cfg_precision_force() && g_precisionHasFixedDPISetter && g_precisionFixedDPISetterMethod)
        any = ufr_precision_invoke_static(g_precisionFixedDPISetterMethod, {&one}) || any;
    int32_t antiAliasing = 8;
    if (cfg_precision_force() && g_precisionAASetterMethod)
        any = ufr_precision_invoke_static(g_precisionAASetterMethod, {&antiAliasing}) || any;
    float width = 1.0f, height = 1.0f;
    if (cfg_precision_force() && g_precisionHasResizeBuffers && g_precisionResizeBuffersMethod)
        any = ufr_precision_invoke_static(g_precisionResizeBuffersMethod, {&width, &height}) || any;
    { UFRFeatureScope scope("precision.live_camera_path"); ufr_precision_apply_live_camera_path(); }
    { UFRFeatureScope scope("precision.live_instances"); ufr_precision_force_live_instances(); }
    if (any) g_precisionApplyCalls.fetch_add(1, std::memory_order_relaxed);
}

static void ufr_precision_tick(bool deferNativeSurface = false)
{
    if (ufr_runtime_stopping()) return;
    if (!cfg_precision()) return;
    if (!g_precisionReady.load(std::memory_order_acquire)) ufr_precision_initialize();
    if (g_precisionReady.load(std::memory_order_acquire)) {
        UFRFeatureScope scope("precision.cpp_research");
        ufr_precision_cpp_research_tick();
    }
    { UFRFeatureScope scope("precision.apply"); ufr_precision_apply(deferNativeSurface); }
    if (g_precisionReady.load(std::memory_order_acquire) &&
        (!g_precisionStatusWritten || g_precisionStatusQueued.exchange(false, std::memory_order_acq_rel))) {
        ufr_precision_write_status();
        g_precisionStatusWritten = true;
    }
}
