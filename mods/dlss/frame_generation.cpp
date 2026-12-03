#include "frame_generation.h"

namespace lego {
FrameGeneration2x::~FrameGeneration2x() {
    if (feature_)
        NVSDK_NGX_D3D12_ReleaseFeature(feature_);
    if (parameters_)
        NVSDK_NGX_D3D12_DestroyParameters(parameters_);
    if (ownsRuntime_)
        NVSDK_NGX_D3D12_Shutdown1(device_.Get());
}

NVSDK_NGX_Result FrameGeneration2x::initialize(ID3D12Device *device, ID3D12GraphicsCommandList *commands,
                                               const wchar_t *cache,
                                               NVSDK_NGX_DLSSG_Create_Params dimensions) {
    if (device_ || !device || !commands || !cache || !dimensions.Width || !dimensions.Height ||
        !dimensions.RenderWidth || !dimensions.RenderHeight)
        return NVSDK_NGX_Result_FAIL_InvalidParameter;
    auto result = NVSDK_NGX_D3D12_Init_with_ProjectID(
        "ef34d2b6-d49d-4cce-b9f0-aebfb1366182", NVSDK_NGX_ENGINE_TYPE_CUSTOM, "LEGO Core", cache, device);
    if (NVSDK_NGX_FAILED(result))
        return result;
    ownsRuntime_ = true;
    return initializeOnSession(device, commands, dimensions);
}

NVSDK_NGX_Result FrameGeneration2x::initializeOnSession(ID3D12Device *device,
                                                        ID3D12GraphicsCommandList *commands,
                                                        NVSDK_NGX_DLSSG_Create_Params dimensions) {
    if (device_ || !device || !commands || !dimensions.Width || !dimensions.Height ||
        !dimensions.RenderWidth || !dimensions.RenderHeight)
        return NVSDK_NGX_Result_FAIL_InvalidParameter;
    device_ = device;
    auto result = NVSDK_NGX_D3D12_GetCapabilityParameters(&parameters_);
    if (NVSDK_NGX_FAILED(result))
        return result;
    int available = 0;
    result = parameters_->Get(NVSDK_NGX_Parameter_FrameGeneration_Available, &available);
    if (NVSDK_NGX_FAILED(result))
        return result;
    if (!available)
        return NVSDK_NGX_Result_FAIL_FeatureNotSupported;
    return NGX_D3D12_CREATE_DLSSG(commands, 1, 1, &feature_, parameters_, &dimensions);
}

NVSDK_NGX_Result FrameGeneration2x::evaluate(ID3D12GraphicsCommandList *commands,
                                             NVSDK_NGX_D3D12_DLSSG_Eval_Params resources,
                                             NVSDK_NGX_DLSSG_Opt_Eval_Params camera) {
    if (!commands || !feature_ || !resources.pBackbuffer || !resources.pDepth || !resources.pMVecs ||
        !resources.pOutputInterpFrame || resources.pOutputInterpFrame == resources.pBackbuffer)
        return NVSDK_NGX_Result_FAIL_InvalidParameter;
    camera.multiFrameCount = 1;
    camera.multiFrameIndex = 1;
    camera.reset |= reset_;
    const auto result = NGX_D3D12_EVALUATE_DLSSG(commands, feature_, parameters_, &resources, &camera);
    reset_ = NVSDK_NGX_FAILED(result);
    return result;
}
} // namespace lego
