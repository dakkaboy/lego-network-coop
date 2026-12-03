#pragma once
#include <d3d11.h>
#include <wrl/client.h>
#include <nvsdk_ngx.h>

namespace lego {
class Dlss {
public:
    Dlss() = default;
    Dlss(const Dlss&) = delete;
    Dlss& operator=(const Dlss&) = delete;
    ~Dlss();
    NVSDK_NGX_Result initialize(ID3D11Device* device, const wchar_t* cache);
    NVSDK_NGX_Result configure(unsigned width, unsigned height, unsigned outputWidth,
                               unsigned outputHeight, NVSDK_NGX_PerfQuality_Value quality, int flags);
    NVSDK_NGX_Result evaluate(ID3D11Resource* color, ID3D11Resource* depth,
                              ID3D11Resource* motion, ID3D11Resource* output,
                              float jitterX, float jitterY, bool cameraCut);

private:
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
    Microsoft::WRL::ComPtr<ID3D11Device> device;
    NVSDK_NGX_Parameter* parameters = nullptr;
    NVSDK_NGX_Handle* feature = nullptr;
    unsigned width = 0, height = 0;
    bool reset = true;
};
}
