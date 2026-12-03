#include "../graphics_settings.h"
#include "dlss.h"
#include "shared_frame.h"
#include <dxgi1_2.h>
#include <array>
#include <filesystem>
#include <io.h>
#include <fcntl.h>
#include <cstdio>

using Microsoft::WRL::ComPtr;
namespace {
class Worker {
public:
    explicit Worker(NVSDK_NGX_PerfQuality_Value mode) : quality(mode) {}
    int process(const lego::SharedFrame& frame) {
        if (frame.version != 1 || frame.size != sizeof(frame) || frame.resetHistory > 1)
            return 1;
        if (!device) {
            ComPtr<IDXGIFactory1> factory;
            if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return 2;
            ComPtr<IDXGIAdapter1> adapter;
            for (UINT i = 0;; ++i) {
                if (FAILED(factory->EnumAdapters1(i, &adapter))) return 3;
                DXGI_ADAPTER_DESC1 desc{};
                if (FAILED(adapter->GetDesc1(&desc))) return 3;
                if (desc.AdapterLuid.LowPart == frame.adapterLow && desc.AdapterLuid.HighPart == frame.adapterHigh) break;
                adapter.Reset();
            }
            if (FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0,
                                         D3D11_SDK_VERSION, &device, nullptr, &ctx))) return 4;
            adapterLuid = {frame.adapterLow, frame.adapterHigh};
            auto cache = std::filesystem::temp_directory_path() / L"LEGO-Core-NGX";
            std::filesystem::create_directories(cache);
            if (NVSDK_NGX_FAILED(dlss.initialize(device.Get(), cache.c_str()))) return 5;
            D3D11_QUERY_DESC queryDesc{D3D11_QUERY_EVENT, 0};
            if (FAILED(device->CreateQuery(&queryDesc, &done))) return 6;
        }
        if (adapterLuid.LowPart != frame.adapterLow || adapterLuid.HighPart != frame.adapterHigh) return 7;
        const std::array<UINT, 4> dims{frame.inputWidth, frame.inputHeight, frame.outputWidth, frame.outputHeight};
        const bool resized = dimensions != dims || !output;
        if (resized) {
            if (NVSDK_NGX_FAILED(dlss.configure(dims[0], dims[1], dims[2], dims[3], quality,
                    NVSDK_NGX_DLSS_Feature_Flags_MVLowRes))) return 8;
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = dims[2]; desc.Height = dims[3];
            desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
            desc.ArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
            desc.BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE;
            output.Reset();
            if (FAILED(device->CreateTexture2D(&desc, nullptr, &output))) return 9;
            dimensions = dims;
        }
        const std::array<UINT, 4> keys{frame.color, frame.depth, frame.motion, frame.output};
        if (resized || keys != handles || !shared[0]) {
            std::array<ComPtr<ID3D11Texture2D>, 4> next{};
            for (size_t i = 0; i < keys.size(); ++i) {
                if (!keys[i] || FAILED(device->OpenSharedResource(reinterpret_cast<HANDLE>(
                        static_cast<uintptr_t>(keys[i])), IID_PPV_ARGS(&next[i])))) return 10;
                D3D11_TEXTURE2D_DESC desc{};
                next[i]->GetDesc(&desc);
                if (desc.Width != dims[i == 3 ? 2 : 0] || desc.Height != dims[i == 3 ? 3 : 1] ||
                    desc.SampleDesc.Count != 1 || (i == 3 && desc.Format != DXGI_FORMAT_R16G16B16A16_FLOAT)) return 11;
            }
            shared = std::move(next);
            handles = keys;
        }
        if (NVSDK_NGX_FAILED(dlss.evaluate(shared[0].Get(), shared[1].Get(), shared[2].Get(),
                output.Get(), frame.jitterX, frame.jitterY, frame.resetHistory != 0))) return 12;
        ctx->CopyResource(shared[3].Get(), output.Get());
        ctx->End(done.Get());
        ctx->Flush();
        HRESULT hr;
        const auto start = GetTickCount64();
        while ((hr = ctx->GetData(done.Get(), nullptr, 0, 0)) == S_FALSE) {
            if (GetTickCount64() - start > 5000) return 13;
            SwitchToThread();
        }
        return FAILED(hr) ? 13 : 0;
    }
private:
    NVSDK_NGX_PerfQuality_Value quality;
    LUID adapterLuid{};
    std::array<UINT, 4> dimensions{}, handles{};
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11Query> done;
    ComPtr<ID3D11Texture2D> output;
    std::array<ComPtr<ID3D11Texture2D>, 4> shared;
    lego::Dlss dlss;
};
}
int wmain() {
    const DWORD mode = lego::graphicsSettings::get(L"Mode", 0);
    NVSDK_NGX_PerfQuality_Value quality;
    if (mode == lego::graphicsSettings::dlaa) quality = NVSDK_NGX_PerfQuality_Value_DLAA;
    else if (mode == lego::graphicsSettings::quality) quality = NVSDK_NGX_PerfQuality_Value_MaxQuality;
    else if (mode == lego::graphicsSettings::balanced) quality = NVSDK_NGX_PerfQuality_Value_Balanced;
    else if (mode == lego::graphicsSettings::performance) quality = NVSDK_NGX_PerfQuality_Value_MaxPerf;
    else return 2;
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
    Worker worker(quality);
    lego::SharedFrame frame{};
    for (;;) {
        const auto bytes = fread(&frame, 1, sizeof(frame), stdin);
        if (!bytes && feof(stdin)) return 0;
        if (bytes != sizeof(frame)) return 3;
        std::int32_t status;
        try {
            status = worker.process(frame);
        } catch (const std::filesystem::filesystem_error&) {
            status = 14;
        }
        if (fwrite(&status, sizeof(status), 1, stdout) != 1 || fflush(stdout)) return 4;
        if (status) return status;
    }
}
