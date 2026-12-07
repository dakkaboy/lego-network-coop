#include "dlss.h"
#include <nvsdk_ngx_helpers_d3d.h>

namespace lego {
Dlss::~Dlss() {
    if (feature) NVSDK_NGX_D3D11_ReleaseFeature(feature);
    if (parameters) NVSDK_NGX_D3D11_DestroyParameters(parameters);
    if (device) NVSDK_NGX_D3D11_Shutdown1(device.Get());
}

NVSDK_NGX_Result Dlss::initialize(ID3D11Device* input, const wchar_t* cache) {
    if (!input || !cache || device) return NVSDK_NGX_Result_FAIL_InvalidParameter;
    auto result = NVSDK_NGX_D3D11_Init_with_ProjectID("ef34d2b6-d49d-4cce-b9f0-aebfb1366182",
        NVSDK_NGX_ENGINE_TYPE_CUSTOM, "LEGO Core", cache, input);
    if (NVSDK_NGX_FAILED(result)) return result;
    device = input;
    input->GetImmediateContext(&context);
    result = NVSDK_NGX_D3D11_GetCapabilityParameters(&parameters);
    if (NVSDK_NGX_FAILED(result)) return result;
    int available = 0;
    result = parameters->Get(NVSDK_NGX_Parameter_SuperSampling_Available, &available);
    if (NVSDK_NGX_FAILED(result)) return result;
    return available ? NVSDK_NGX_Result_Success : NVSDK_NGX_Result_FAIL_FeatureNotSupported;
}

NVSDK_NGX_Result Dlss::configure(unsigned w, unsigned h, unsigned outW, unsigned outH,
                                   NVSDK_NGX_PerfQuality_Value quality, int flags) {
    if (!parameters || !w || !h || !outW || !outH ||
        (quality == NVSDK_NGX_PerfQuality_Value_DLAA && (w != outW || h != outH)))
        return NVSDK_NGX_Result_FAIL_InvalidParameter;
    NVSDK_NGX_DLSS_Create_Params params{};
    params.Feature = {w, h, outW, outH, quality};
    params.InFeatureCreateFlags = flags;
    NVSDK_NGX_Handle* replacement = nullptr;
    auto result = NGX_D3D11_CREATE_DLSS_EXT(context.Get(), &replacement, parameters, &params);
    if (NVSDK_NGX_FAILED(result)) return result;
    if (feature) NVSDK_NGX_D3D11_ReleaseFeature(feature);
    feature = replacement;
    width = w;
    height = h;
    reset = true;
    return result;
}

NVSDK_NGX_Result Dlss::evaluate(ID3D11Resource* color, ID3D11Resource* depth,
                                 ID3D11Resource* motion, ID3D11Resource* output,
                                 float jitterX, float jitterY, bool cameraCut) {
    if (!feature || !color || !depth || !motion || !output || color == output)
        return NVSDK_NGX_Result_FAIL_InvalidParameter;
    NVSDK_NGX_D3D11_DLSS_Eval_Params params{};
    params.Feature.pInColor = color;
    params.Feature.pInOutput = output;
    params.pInDepth = depth;
    params.pInMotionVectors = motion;
    params.InJitterOffsetX = jitterX;
    params.InJitterOffsetY = jitterY;
    params.InRenderSubrectDimensions = {width, height};
    params.InReset = reset || cameraCut;
    auto result = NGX_D3D11_EVALUATE_DLSS_EXT(context.Get(), feature, parameters, &params);
    reset = NVSDK_NGX_FAILED(result);
    return result;
}
}
