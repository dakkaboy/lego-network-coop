#pragma once
#include <d3d12.h>
#include <wrl/client.h>
#include <nvsdk_ngx_helpers_dlssg_d3d.h>

namespace lego {
// The caller owns the command queue and waits for submitted GPU work before destruction.
class FrameGeneration2x {
  public:
    FrameGeneration2x() = default;
    FrameGeneration2x(const FrameGeneration2x &) = delete;
    FrameGeneration2x &operator=(const FrameGeneration2x &) = delete;
    ~FrameGeneration2x();
    NVSDK_NGX_Result initialize(ID3D12Device *device, ID3D12GraphicsCommandList *commands,
                                const wchar_t *cache, NVSDK_NGX_DLSSG_Create_Params dimensions);
    NVSDK_NGX_Result initializeOnSession(ID3D12Device *device, ID3D12GraphicsCommandList *commands,
                                         NVSDK_NGX_DLSSG_Create_Params dimensions);
    NVSDK_NGX_Result evaluate(ID3D12GraphicsCommandList *commands,
                              NVSDK_NGX_D3D12_DLSSG_Eval_Params resources,
                              NVSDK_NGX_DLSSG_Opt_Eval_Params camera);

  private:
    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    NVSDK_NGX_Parameter *parameters_ = nullptr;
    NVSDK_NGX_Handle *feature_ = nullptr;
    bool ownsRuntime_ = false;
    bool reset_ = true;
};
} // namespace lego
