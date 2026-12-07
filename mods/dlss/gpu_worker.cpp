#include "../graphics_settings.h"
#include "frame_generation.h"
#include "graphics_features.h"
#include "local_lights.h"
#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <nvsdk_ngx.h>
#include <nvsdk_ngx_helpers_d3d.h>
#include <wrl/client.h>
#include <array>
#include <algorithm>
#include <charconv>
#include <chrono>
#include <DirectXMath.h>
#include <cmath>
#include <iostream>
#include <sstream>
#include <memory>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <vector>
#include <stdexcept>
#include <string>

using Microsoft::WRL::ComPtr;
namespace {
void require(HRESULT hr, const char *operation) {
    if (FAILED(hr))
        throw std::runtime_error(std::string(operation) + " HRESULT=" + std::to_string(hr));
}
void requireNgx(NVSDK_NGX_Result result, const char *operation) {
    if (NVSDK_NGX_FAILED(result))
        throw std::runtime_error(std::string(operation) + " NGX=" + std::to_string(result));
}
#include "contact_shadows.h"
constexpr char conversion[] = R"(
cbuffer Shape : register(b0) {
    uint width, height, pitch, depthPitch;
    row_major float4x4 clipToPrevious;
    uint useCamera;
    float colorGrade;
};
ByteAddressBuffer bgra : register(t0);
ByteAddressBuffer packedDepth : register(t1);
ByteAddressBuffer velocities : register(t2);
RWTexture2D<float4> color : register(u0);
RWTexture2D<float> depth : register(u1);
RWTexture2D<float2> motion : register(u2);
RWTexture2D<float4> filtered : register(u3);
RWByteAddressBuffer result : register(u4);
RWTexture2D<float4> finalColor : register(u5);
RWTexture2D<float4> interpolated : register(u6);
RWTexture2D<float4> noHud : register(u7);
float3 vivid(float3 rgb) {
    if (colorGrade <= 0) return rgb;
    rgb = saturate(rgb);
    float luma = dot(rgb, float3(0.2126, 0.7152, 0.0722));
    float rolloff = 4.0 * luma * (1.0 - luma);
    float tone = luma + colorGrade * rolloff * rolloff * (0.20 * (luma - 0.5) + 0.012);
    float3 chroma = rgb - luma;
    float lo = min(chroma.r, min(chroma.g, chroma.b));
    float hi = max(chroma.r, max(chroma.g, chroma.b));
    float boost = 1.0 + colorGrade * 0.27 * (1.0 - 0.7 * (hi - lo));
    // Scale all channels together at the gamut boundary to preserve the hue.
    float room = min(tone / max(-lo, 1e-5), (1.0 - tone) / max(hi, 1e-5));
    return tone + chroma * min(boost, room);
}
[numthreads(8,8,1)] void prepareFG(uint3 tid:SV_DispatchThreadID) {
    if(tid.x>=width || tid.y>=height) return;
    uint c=bgra.Load(tid.y*pitch+4*tid.x);
    finalColor[tid.xy]=float4((c>>16)&255,(c>>8)&255,c&255,c>>24)/255.0;
    float4 clean=filtered[tid.xy];
    noHud[tid.xy]=float4(vivid(clean.rgb),clean.a);
}
[numthreads(8,8,1)] void packFG(uint3 tid:SV_DispatchThreadID) {
    if(tid.x>=width || tid.y>=height) return;
    uint3 c=(uint3)round(saturate(interpolated[tid.xy].rgb)*255);
    result.Store(tid.y*pitch+4*tid.x,0xff000000|(c.r<<16)|(c.g<<8)|c.b);
}
[numthreads(8,8,1)] void unpack(uint3 tid:SV_DispatchThreadID) {
    if(tid.x>=width || tid.y>=height) return;
    uint address=tid.y*pitch+4*tid.x;
    uint c=bgra.Load(address);
    color[tid.xy]=float4((c>>16)&255,(c>>8)&255,c&255,c>>24)/255.0;
    float z=(packedDepth.Load(tid.y*depthPitch+4*tid.x)&0xffffff)/16777215.0;
    depth[tid.xy]=z;
    if (useCamera) {
        float2 dimensions=float2(width,height);
        float2 uv=(tid.xy+0.5)/dimensions;
        float4 clip=float4(2*uv.x-1,1-2*uv.y,z,1);
        float4 prev=mul(clip,clipToPrevious);
        float2 delta=prev.w>1e-6 ? prev.xy/prev.w-clip.xy : float2(0,0);
        motion[tid.xy]=delta*float2(0.5,-0.5)*dimensions;
    } else {
        uint v=velocities.Load(address);
        motion[tid.xy]=float2(f16tof32(v&65535),f16tof32(v>>16));
    }
}
[numthreads(8,8,1)] void pack(uint3 tid:SV_DispatchThreadID) {
    if(tid.x>=width || tid.y>=height) return;
    uint address=tid.y*pitch+4*tid.x;
    uint3 c=(uint3)round(saturate(vivid(filtered[tid.xy].rgb))*255);
    result.Store(address,(bgra.Load(address)&0xff000000)|(c.r<<16)|(c.g<<8)|c.b);
}
[numthreads(8,8,1)] void packNative(uint3 tid:SV_DispatchThreadID) {
    if(tid.x>=width || tid.y>=height) return;
    uint address=tid.y*pitch+4*tid.x;
    uint3 c=(uint3)round(saturate(vivid(color[tid.xy].rgb))*255);
    result.Store(address,(bgra.Load(address)&0xff000000)|(c.r<<16)|(c.g<<8)|c.b);
}
)";
class GpuFrame {
  public:
    ~GpuFrame() {
        if (submissionPending)
            fence->SetEventOnCompletion(serial,nullptr);
        fg.reset();
        if (feature)
            NVSDK_NGX_D3D12_ReleaseFeature(feature);
        if (params)
            NVSDK_NGX_D3D12_DestroyParameters(params);
        if (initialized)
            NVSDK_NGX_D3D12_Shutdown1(device.Get());
    }
    void open(LUID luid, UINT w, UINT h, UINT rowPitch, UINT zPitch, LPCWSTR colorName, LPCWSTR depthName,
              LPCWSTR motionName, bool requestShadows, bool nativeOutput) {
        width = w;
        height = h;
        pitch = rowPitch;
        depthPitch = zPitch;
        if (!w || !h || w > 16384 || h > 16384 || pitch < w * 4 || depthPitch < w * 4 || pitch % 4 ||
            depthPitch % 4)
            throw std::runtime_error("Invalid surface layout");
        ComPtr<IDXGIFactory4> factory;
        require(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "DXGI");
        ComPtr<IDXGIAdapter1> adapter;
        require(factory->EnumAdapterByLuid(luid, IID_PPV_ARGS(&adapter)), "game adapter");
        require(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)), "D3D12");
        D3D12_COMMAND_QUEUE_DESC q{};
        require(device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue)), "queue");
        require(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "fence");
        require(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)),
                "allocator");
        require(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr,
                                          IID_PPV_ARGS(&list)),
                "list");
        sharedColor = openBuffer(colorName, pitch);
        sharedDepth = openBuffer(depthName, depthPitch);
        hasMotion = wcscmp(motionName, L"-") != 0;
        if (hasMotion)
            velocity = openBuffer(motionName, pitch);
        else
            velocity = makeBuffer(static_cast<UINT64>(pitch) * h, false);
        packed = makeBuffer(sharedColor->GetDesc().Width, true);
        const auto ini = std::filesystem::absolute(std::filesystem::path("..")/".."/"lego-core.ini");
        colorGrade = std::clamp(static_cast<int>(lego::graphicsSettings::get(L"ColorGrade", 0)),
                                0,100) / 100.f;
        nativeColorOutput = nativeOutput;
        buildPipeline();
        if (lego::rayTracingAvailable && requestShadows) {
            dxrLog = std::filesystem::path("..")/".."/("lego-dxr-"+std::to_string(GetCurrentProcessId())+".log");
            try {
                auto candidate = std::make_unique<ContactShadows>();
                if (candidate->open(device.Get(),list.Get(),width,height)) shadows = std::move(candidate);
                else std::ofstream(dxrLog,std::ios::app) << "DXR unavailable on selected device\n";
            } catch (const std::exception &error) {
                std::ofstream(dxrLog,std::ios::app) << error.what() << "\n";
            }
        }
        if (nativeOutput) {
            if (!shadows && colorGrade <= 0) throw std::runtime_error("No native color or DXR effect available");
            submit();
            return;
        }
        auto cache = std::filesystem::temp_directory_path() / L"LEGO-Core-NGX";
        std::filesystem::create_directories(cache);
        requireNgx(NVSDK_NGX_D3D12_Init_with_ProjectID("ef34d2b6-d49d-4cce-b9f0-aebfb1366182",
                                                       NVSDK_NGX_ENGINE_TYPE_CUSTOM, "LEGO Core",
                                                       cache.c_str(), device.Get()),
                   "NGX init");
        initialized = true;
        requireNgx(NVSDK_NGX_D3D12_GetCapabilityParameters(&params), "NGX capabilities");
        NVSDK_NGX_DLSS_Create_Params cp{};
        cp.Feature = {w, h, w, h, NVSDK_NGX_PerfQuality_Value_DLAA};
        cp.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_MVLowRes;
        requireNgx(NGX_D3D12_CREATE_DLSS_EXT(list.Get(), 1, 1, &feature, params, &cp), "DLAA creation");
        submit();
    }
    std::string projectShadow(const std::string &sceneName, unsigned slot, const DirectX::XMFLOAT4X4 &camera,
                       const lego::NativeSpotlight &spot, const std::string &name, UINT stride,
                       const std::string &fenceName, UINT64 depthTicket, const std::string &readyName,
                       const std::map<std::string,std::array<float,16>> &poses) {
        if (!shadows || slot >= projectorOutputs.size() || stride < width*4 || stride%256) return "SKIP";
        finishSubmission();
        if (depthTicket && fenceName != projectorDepthFenceName) {
            const std::wstring channel(fenceName.begin(),fenceName.end());
            try {
                openShared(channel.c_str(),IID_PPV_ARGS(&projectorDepthFence));
                projectorDepthFenceName = fenceName;
            } catch (const std::exception &error) {
                std::ofstream(dxrLog,std::ios::app) << "Projector depth fence unavailable: " << error.what() << "\n";
                projectorDepthFenceName.clear();
                return "NOFENCE";
            }
        }
        auto &output = projectorOutputs[slot];
        if (readyName != output.readyName) {
            output.readyFence.Reset();
            output.readyName = readyName;
            output.loggedDeferred = false;
            if (readyName != "-") {
                try {
                    const std::wstring channel(readyName.begin(),readyName.end());
                    openShared(channel.c_str(),IID_PPV_ARGS(&output.readyFence));
                } catch (const std::exception &error) {
                    std::ofstream(dxrLog,std::ios::app) << "Projector output fence unavailable: "
                                                       << error.what() << "\n";
                }
            }
        }
        if (name != output.name) {
            const std::wstring channel(name.begin(),name.end());
            try {
                output.buffer = openBuffer(channel.c_str(),stride);
            } catch (const std::exception &error) {
                std::ofstream(dxrLog,std::ios::app) << "Projector mask buffer unavailable: " << error.what() << "\n";
                return "SKIP";
            }
            output.name = name;
        }
        if (stride != maskStride) {
            maskBytes = UINT64(stride)*(height-1)+width*4;
            projectorMask = makeBuffer(maskBytes,true);
            maskStride = stride;
        }
        if (output.buffer->GetDesc().Width < maskBytes) return "SKIP";
        const bool first = output.loggedScene != sceneName;
        const bool measure = first && shadows->hasHitDiagnostics();
        using Clock = std::chrono::steady_clock;
        const auto started = measure ? Clock::now() : Clock::time_point{};
        const bool samePoses = projectorGeometryScene == sceneName && projectorGeometryPoses == poses;
        const unsigned preparedGeometry = samePoses ? projectorCasterMask : 0;
        if (!shadows->renderSpotMask(sceneName,camera,spot,poses,preparedGeometry,width,height,depthPitch,stride,
                                     sharedDepth.Get(),projectorMask.Get(),measure)) {
            if (!samePoses) projectorGeometryScene.clear();
            return "SKIP";
        }
        transition(projectorMask.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE);
        transition(output.buffer.Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_DEST);
        list->CopyBufferRegion(output.buffer.Get(),0,projectorMask.Get(),0,maskBytes);
        transition(output.buffer.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_COMMON);
        transition(projectorMask.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        if (depthTicket) require(queue->Wait(projectorDepthFence.Get(),depthTicket),"wait projector depth");
        const auto queued = measure ? Clock::now() : Clock::time_point{};
        const bool deferred = output.readyFence && !measure;
        if (deferred) enqueue(output.readyFence.Get());
        else submit();
        const auto completed = measure ? Clock::now() : Clock::time_point{};
        projectorGeometryScene = sceneName;
        projectorCasterMask = preparedGeometry | shadows->projectorCasterMask();
        if (!samePoses) projectorGeometryPoses = poses;
        if (first) {
            std::ofstream out(dxrLog,std::ios::app);
            out << "DXR native projector mask scene=" << sceneName
                << " size=" << width << "x" << height << " pitch=" << stride
                << " slot=" << slot+1 << " sharedFence=" << (depthTicket != 0)
                << " preparedGeometry=" << preparedGeometry;
            if (measure) {
                shadows->writeSpotMaskCounts(out);
                using Milliseconds = std::chrono::duration<double,std::milli>;
                out << " prepareMs=" << Milliseconds(queued-started).count()
                    << " executeMs=" << Milliseconds(completed-queued).count();
            }
            out << "\n";
            output.loggedScene = sceneName;
        }
        if (deferred) {
            if (!output.loggedDeferred) {
                std::ofstream(dxrLog,std::ios::app) << "DXR deferred projector output scene=" << sceneName
                    << " slot=" << slot+1 << " ticket=" << serial << "\n";
                output.loggedDeferred = true;
            }
            return "OK " + std::to_string(serial);
        }
        return "OK";
    }

    void evaluate(float jitterX, float jitterY, bool reset, const DirectX::XMFLOAT4X4 *camera,
                  const std::string &sceneName, const std::map<std::string,std::array<float,16>> &poses,
                  const lego::LocalLights &lights, const std::string &materialName, UINT materialPitch) {
        using namespace DirectX;
        finishSubmission();
        if (!hasMotion && !camera && !reset)
            throw std::runtime_error("Temporal history requires motion vectors or a camera matrix");
        useCamera = !hasMotion && camera != nullptr;
        XMFLOAT4X4 inverseView{};
        if (useCamera) {
            XMMATRIX current = XMLoadFloat4x4(camera);
            XMVECTOR determinant;
            XMMATRIX inverse = XMMatrixInverse(&determinant, current);
            if (!std::isfinite(XMVectorGetX(determinant)) || XMVectorGetX(determinant) == 0)
                throw std::runtime_error("Invalid view-projection matrix");
            XMStoreFloat4x4(&inverseView,inverse);
            reset = reset || !havePrevious;
            auto transform = reset ? XMMatrixIdentity() : inverse * XMLoadFloat4x4(&previous);
            if (XMMatrixIsNaN(transform) || XMMatrixIsInfinite(transform))
                throw std::runtime_error("Invalid reprojection");
            XMStoreFloat4x4(&clipToPrevious, transform);
        }
        if (shadows) {
            const bool samePoses = !projectorGeometryScene.empty() && projectorGeometryScene == sceneName &&
                                   projectorGeometryPoses == poses;
            shadows->selectScene(sceneName);
            if (!samePoses || !(projectorCasterMask & 1)) shadows->updateObjects(poses);
            if (useCamera && (!samePoses || !(projectorCasterMask & 4))) shadows->updateActors(poses);
            projectorGeometryScene.clear();
            projectorGeometryPoses.clear();
        }
        dispatch(unpack.Get());
        if (shadows && useCamera) {
            D3D12_RESOURCE_BARRIER unpacked{};
            unpacked.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;
            unpacked.UAV.pResource=images[0].Get();
            list->ResourceBarrier(1,&unpacked);
        }
        if (shadows) shadows->sampleNextFrame(!loggedDXR || loggedScene != sceneName || serial % 30 == 0);
        ID3D12Resource *material = nullptr;
        if (shadows && useCamera && !materialName.empty() && materialPitch >= width*4 && materialPitch%4 == 0) {
            if (materialName != openedMaterialName) {
                sharedMaterial.Reset();
                openedMaterialName = materialName;
                try {
                    const std::wstring name(materialName.begin(),materialName.end());
                    sharedMaterial = openBuffer(name.c_str(),materialPitch);
                } catch (const std::exception &error) {
                    std::ofstream(dxrLog,std::ios::app) << "Material buffer unavailable: " << error.what() << "\n";
                }
            }
            material = sharedMaterial.Get();
        }
        if (shadows && useCamera)
            shadows->render(inverseView,*camera,lights,width,height,depthPitch,sharedDepth.Get(),sharedColor.Get(),
                            pitch,heap.Get(),material,materialPitch);
        if (feature) {
            for (unsigned i = 0; i < 3; i++)
                transition(images[i].Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                           D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            NVSDK_NGX_D3D12_DLSS_Eval_Params e{};
            e.Feature.pInColor = images[0].Get();
            e.Feature.pInOutput = images[3].Get();
            e.pInDepth = images[1].Get();
            e.pInMotionVectors = images[2].Get();
            e.InJitterOffsetX = jitterX;
            e.InJitterOffsetY = jitterY;
            e.InReset = reset || serial == 1;
            e.InRenderSubrectDimensions = {width, height};
            requireNgx(NGX_D3D12_EVALUATE_DLSS_EXT(list.Get(), feature, params, &e), "DLAA evaluation");
            D3D12_RESOURCE_BARRIER order{};
            order.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
            order.UAV.pResource = images[3].Get();
            list->ResourceBarrier(1, &order);
            for (unsigned i = 0; i < 3; i++)
                transition(images[i].Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                           D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        } else {
            D3D12_RESOURCE_BARRIER order{};
            order.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
            order.UAV.pResource = images[0].Get();
            list->ResourceBarrier(1,&order);
        }
        dispatch(pack.Get());
        transition(packed.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
        transition(sharedColor.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                   D3D12_RESOURCE_STATE_COPY_DEST);
        list->CopyResource(sharedColor.Get(), packed.Get());
        transition(sharedColor.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON);
        transition(packed.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        submit();
        if (colorGrade > 0 && !loggedColor) {
            const auto log = std::filesystem::path("..")/".."/
                             ("lego-color-"+std::to_string(GetCurrentProcessId())+".log");
            std::ofstream(log,std::ios::app) << "Color grade applied amount=" << colorGrade
                << " size=" << width << "x" << height << " DLAA=" << (feature != nullptr)
                << " DXR=" << bool(shadows) << "\n";
            loggedColor = true;
        }
        if (shadows && useCamera && (!loggedDXR || loggedScene != sceneName || shadows->samplingHits() ||
                                    (shadows->hasActorPoses() && !loggedActorPoses) ||
                                    (shadows->hasActorParts() && !loggedActorParts))) {
            std::ofstream out(dxrLog,std::ios::app);
            out << "DXR frame completed scene=" << sceneName << " size=" << width << "x" << height;
            shadows->describe(out);
            shadows->writeHitCounts(out);
            out << "\n";
            if (loggedScene != sceneName) {
                loggedActorPoses = false;
                loggedActorParts = false;
            }
            loggedActorPoses |= shadows->hasActorPoses();
            loggedActorParts |= shadows->hasActorParts();
            loggedDXR = true;
            loggedScene = sceneName;
        }
        sceneReset = reset;
        sceneJitterX = jitterX;
        sceneJitterY = jitterY;
        havePrevious = useCamera;
        if (useCamera)
            previous = *camera;
    }
    bool directionalShadowsActive() const {
        return useCamera && shadows && shadows->hasDirectionalShadows();
    }
    bool interpolate(const std::wstring &inputName, const std::wstring &outputName, UINT backPitch,
                     bool cut) {
        finishSubmission();
        if (!havePrevious || backPitch != pitch)
            throw std::runtime_error("Incompatible presentation surface");
        auto camera = frameCamera();
        if (!fg) {
            prepareFG = shader("prepareFG");
            packFG = shader("packFG");
            createFgTextures();
            fg = std::make_unique<lego::FrameGeneration2x>();
            NVSDK_NGX_DLSSG_Create_Params cp{};
            cp.Width = cp.RenderWidth = width;
            cp.Height = cp.RenderHeight = height;
            cp.NativeBackbufferFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
            requireNgx(fg->initializeOnSession(device.Get(), list.Get(), cp), "frame generation creation");
            submit();
        }
        if (inputName != backName || outputName != generatedName) {
            back = openBuffer(inputName.c_str(), pitch);
            generated = openBuffer(outputName.c_str(), pitch);
            if (generated->GetDesc().Width != packed->GetDesc().Width)
                throw std::runtime_error("Unexpected output footprint");
            backName = inputName;
            generatedName = outputName;
            cut = true;
        }
        dispatch(prepareFG.Get(), back.Get());
        constexpr auto srv = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        constexpr auto uav = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        for (auto *r : {finalColor.Get(), noHud.Get(), images[1].Get(), images[2].Get()})
            transition(r, uav, srv);
        NVSDK_NGX_D3D12_DLSSG_Eval_Params e{};
        e.pBackbuffer = finalColor.Get();
        e.pHudless = noHud.Get();
        e.pDepth = images[1].Get();
        e.pMVecs = images[2].Get();
        e.pOutputInterpFrame = interpolated.Get();
        camera.reset = cut || sceneReset;
        requireNgx(fg->evaluate(list.Get(), e, camera), "frame generation evaluation");
        D3D12_RESOURCE_BARRIER order{};
        order.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        order.UAV.pResource = interpolated.Get();
        list->ResourceBarrier(1, &order);
        for (auto *r : {finalColor.Get(), noHud.Get(), images[1].Get(), images[2].Get()})
            transition(r, srv, uav);
        dispatch(packFG.Get(), back.Get());
        transition(packed.Get(), uav, D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->CopyResource(generated.Get(), packed.Get());
        transition(packed.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, uav);
        submit();
        return !camera.reset;
    }

    void discardInterpolation() {
        // An unsupported feature can leave commands recorded but not submitted.
        // Our submitted work has already completed at the fence in submit().
        require(list->Close(), "discard frame generation commands");
        require(allocator->Reset(), "reset frame generation allocator");
        require(list->Reset(allocator.Get(), nullptr), "resume DLAA commands");
        fg.reset();
    }

  private:
    NVSDK_NGX_DLSSG_Opt_Eval_Params frameCamera() const {
        using namespace DirectX;
        NVSDK_NGX_DLSSG_Opt_Eval_Params v{};
        const auto vp = XMLoadFloat4x4(&previous);
        const auto cols = XMMatrixTranspose(vp);
        const auto norm = [](XMVECTOR column) { return XMVectorGetX(XMVector3Length(column)); };
        const float w = norm(cols.r[3]), sx = norm(cols.r[0]) / w, sy = norm(cols.r[1]) / w;
        const float a = XMVectorGetX(XMVector3Dot(cols.r[3], cols.r[2])) / (w * w);
        const float b = (previous._43 - a * previous._44) / w;
        float nearZ = -b / a, farZ = b / (1 - a);
        if (!std::isfinite(farZ))
            farZ = 1e6f;
        v.depthInverted = nearZ > farZ;
        if (v.depthInverted)
            std::swap(nearZ, farZ);
        if (!(sx > 0 && sy > 0 && nearZ > 0 && farZ > nearZ))
            throw std::runtime_error("Unsupported camera projection");
        v.cameraNear = nearZ;
        v.cameraFar = farZ;
        v.cameraFOV = 2 * std::atan(1 / sy);
        v.cameraAspectRatio = sy / sx;
        const XMMATRIX projection(sx, 0, 0, 0, 0, sy, 0, 0, 0, 0, a, 1, 0, 0, b, 0);
        auto store = [](float(&to)[4][4], FXMMATRIX m) {
            XMFLOAT4X4 value;
            XMStoreFloat4x4(&value, m);
            memcpy(to, &value, sizeof(value));
        };
        store(v.cameraViewToClip, projection);
        store(v.clipToCameraView, XMMatrixInverse(nullptr, projection));
        store(v.clipToLensClip, XMMatrixIdentity());
        auto temporal = XMLoadFloat4x4(&clipToPrevious);
        store(v.clipToPrevClip, temporal);
        store(v.prevClipToClip, XMMatrixInverse(nullptr, temporal));
        auto cameraWorld = XMMatrixInverse(nullptr, vp * XMMatrixInverse(nullptr, projection));
        auto vec = [](float(&out)[3], FXMVECTOR value) {
            XMFLOAT3 xyz;
            XMStoreFloat3(&xyz, value);
            memcpy(out, &xyz, sizeof(xyz));
        };
        vec(v.cameraRight, XMVector3Normalize(cameraWorld.r[0]));
        vec(v.cameraUp, XMVector3Normalize(cameraWorld.r[1]));
        vec(v.cameraFwd, XMVector3Normalize(cameraWorld.r[2]));
        vec(v.cameraPos, cameraWorld.r[3] / XMVectorSplatW(cameraWorld.r[3]));
        v.cameraMotionIncluded = true;
        v.jitterOffset[0] = sceneJitterX;
        v.jitterOffset[1] = sceneJitterY;
        v.mvecScale[0] = 1.f / width;
        v.mvecScale[1] = 1.f / height;
        return v;
    }
    void createFgTextures() {
        auto handle = heap->GetCPUDescriptorHandleForHeapStart();
        auto step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        handle.ptr += step * 5;
        auto d = images[0]->GetDesc();
        d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        for (auto *tex : {std::addressof(finalColor), std::addressof(interpolated), std::addressof(noHud)}) {
            *tex = allocate(d, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            device->CreateUnorderedAccessView(tex->Get(), nullptr, nullptr, handle);
            handle.ptr += step;
        }
    }
    void openShared(LPCWSTR name, REFIID type, void **output) {
        HANDLE handle = nullptr;
        require(device->OpenSharedHandleByName(name,GENERIC_ALL,&handle),"open shared name");
        const auto hr = device->OpenSharedHandle(handle,type,output);
        CloseHandle(handle);
        require(hr,"open shared resource");
    }
    ComPtr<ID3D12Resource> openBuffer(LPCWSTR name, UINT stride) {
        ComPtr<ID3D12Resource> resource;
        openShared(name,IID_PPV_ARGS(&resource));
        auto desc = resource->GetDesc();
        if (desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER ||
            desc.Width < UINT64(stride) * (height - 1) + width * 4)
            throw std::runtime_error("Shared buffer is too small");
        return resource;
    }
    ComPtr<ID3D12Resource> makeBuffer(UINT64 bytes, bool uav) {
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width = bytes;
        d.Height = 1;
        d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        d.DepthOrArraySize = d.MipLevels = d.SampleDesc.Count = 1;
        if (uav)
            d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        return allocate(d, uav ? D3D12_RESOURCE_STATE_UNORDERED_ACCESS : D3D12_RESOURCE_STATE_COMMON);
    }
    ComPtr<ID3D12Resource> allocate(const D3D12_RESOURCE_DESC &d, D3D12_RESOURCE_STATES state) {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        heap.CreationNodeMask = heap.VisibleNodeMask = 1;
        ComPtr<ID3D12Resource> r;
        require(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, state, nullptr,
                                                IID_PPV_ARGS(&r)),
                "allocate");
        return r;
    }
    void buildPipeline() {
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 8, 0, 0, 0};
        D3D12_ROOT_PARAMETER roots[5]{};
        roots[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        roots[0].Constants = {0, 0, 22};
        for (UINT i = 1; i <= 3; i++) {
            roots[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
            roots[i].Descriptor.ShaderRegister = i - 1;
        }
        roots[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        roots[4].DescriptorTable = {1, &range};
        D3D12_ROOT_SIGNATURE_DESC desc{5, roots, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        ComPtr<ID3DBlob> blob;
        require(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr),
                "root layout");
        require(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
                                            IID_PPV_ARGS(&root)),
                "root signature");
        unpack = shader("unpack");
        pack = shader(nativeColorOutput ? "packNative" : "pack");
        D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 8,
                                      D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
        require(device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&heap)), "UAV heap");
        auto handle = heap->GetCPUDescriptorHandleForHeapStart();
        auto step = device->GetDescriptorHandleIncrementSize(hd.Type);
        const DXGI_FORMAT formats[] = {DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R32_FLOAT,
                                       DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT};
        for (UINT i = 0; i < 4; i++) {
            D3D12_RESOURCE_DESC d{};
            d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            d.Width = width;
            d.Height = height;
            d.DepthOrArraySize = d.MipLevels = d.SampleDesc.Count = 1;
            d.Format = formats[i];
            d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
            images[i] = allocate(d, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            device->CreateUnorderedAccessView(images[i].Get(), nullptr, nullptr, handle);
            handle.ptr += step;
        }
        D3D12_UNORDERED_ACCESS_VIEW_DESC view{};
        view.Format = DXGI_FORMAT_R32_TYPELESS;
        view.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
        view.Buffer.NumElements = static_cast<UINT>(packed->GetDesc().Width / 4);
        view.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_RAW;
        device->CreateUnorderedAccessView(packed.Get(), nullptr, &view, handle);
    }
    ComPtr<ID3D12PipelineState> shader(const char *entry) {
        ComPtr<ID3DBlob> code, errors;
        auto hr = D3DCompile(conversion, sizeof(conversion) - 1, nullptr, nullptr, nullptr, entry, "cs_5_0",
                             0, 0, &code, &errors);
        if (FAILED(hr) && errors)
            throw std::runtime_error(static_cast<const char *>(errors->GetBufferPointer()));
        require(hr, entry);
        D3D12_COMPUTE_PIPELINE_STATE_DESC d{};
        d.pRootSignature = root.Get();
        d.CS = {code->GetBufferPointer(), code->GetBufferSize()};
        ComPtr<ID3D12PipelineState> p;
        require(device->CreateComputePipelineState(&d, IID_PPV_ARGS(&p)), entry);
        return p;
    }
    void dispatch(ID3D12PipelineState *state, ID3D12Resource *input = nullptr) {
        ID3D12DescriptorHeap *heaps[] = {heap.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetComputeRootSignature(root.Get());
        list->SetPipelineState(state);
        UINT shape[] = {width, height, pitch, depthPitch};
        list->SetComputeRoot32BitConstants(0, 4, shape, 0);
        list->SetComputeRoot32BitConstants(0, 16, &clipToPrevious, 4);
        list->SetComputeRoot32BitConstant(0, useCamera ? 1 : 0, 20);
        list->SetComputeRoot32BitConstants(0, 1, &colorGrade, 21);
        list->SetComputeRootShaderResourceView(1,
                                               (input ? input : sharedColor.Get())->GetGPUVirtualAddress());
        list->SetComputeRootShaderResourceView(2, sharedDepth->GetGPUVirtualAddress());
        list->SetComputeRootShaderResourceView(3, velocity->GetGPUVirtualAddress());
        list->SetComputeRootDescriptorTable(4, heap->GetGPUDescriptorHandleForHeapStart());
        list->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    }
    void transition(ID3D12Resource *r, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition = {r, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before, after};
        list->ResourceBarrier(1, &b);
    }
    void enqueue(ID3D12Fence *published = nullptr) {
        require(list->Close(), "close commands");
        ID3D12CommandList *cmds[] = {list.Get()};
        queue->ExecuteCommandLists(1, cmds);
        const auto ticket = serial+1;
        if (published) require(queue->Signal(published,ticket),"signal projector output");
        require(queue->Signal(fence.Get(),ticket),"signal");
        serial = ticket;
        submissionPending = true;
    }
    void finishSubmission() {
        if (!submissionPending) return;
        if (fence->GetCompletedValue() < serial)
            require(fence->SetEventOnCompletion(serial,nullptr),"wait");
        require(device->GetDeviceRemovedReason(), "device status");
        submissionPending = false;
        require(allocator->Reset(), "reset allocator");
        require(list->Reset(allocator.Get(), nullptr), "reset commands");
    }
    void submit() {
        enqueue();
        finishSubmission();
    }
    std::unique_ptr<ContactShadows> shadows;
    struct ProjectorOutput {
        ComPtr<ID3D12Resource> buffer;
        ComPtr<ID3D12Fence> readyFence;
        std::string name, readyName, loggedScene;
        bool loggedDeferred{};
    };
    std::array<ProjectorOutput,lego::maxNativeProjectors> projectorOutputs;
    ComPtr<ID3D12Resource> projectorMask;
    ComPtr<ID3D12Fence> projectorDepthFence;
    std::string projectorDepthFenceName;
    std::string projectorGeometryScene;
    std::map<std::string,std::array<float,16>> projectorGeometryPoses;
    unsigned projectorCasterMask{};
    UINT maskStride{};
    UINT64 maskBytes{};
    ComPtr<ID3D12Resource> sharedMaterial;
    std::string openedMaterialName;
    std::unique_ptr<lego::FrameGeneration2x> fg;
    ComPtr<ID3D12Resource> finalColor, interpolated, noHud, back, generated;
    ComPtr<ID3D12PipelineState> prepareFG, packFG;
    std::wstring backName, generatedName;
    bool sceneReset = true;
    float sceneJitterX{}, sceneJitterY{};
    DirectX::XMFLOAT4X4 previous{}, clipToPrevious{};
    bool havePrevious = false, useCamera = false;
    UINT width{}, height{}, pitch{}, depthPitch{};
    UINT64 serial{};
    bool submissionPending{};
    std::filesystem::path dxrLog;
    std::string loggedScene;
    bool loggedDXR{}, loggedActorPoses{}, loggedActorParts{};
    bool nativeColorOutput{}, loggedColor{};
    float colorGrade{};
    bool initialized{}, hasMotion{};
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12Resource> sharedColor, sharedDepth, velocity, packed;
    std::array<ComPtr<ID3D12Resource>, 4> images;
    ComPtr<ID3D12DescriptorHeap> heap;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> unpack, pack;
    NVSDK_NGX_Parameter *params = nullptr;
    NVSDK_NGX_Handle *feature = nullptr;
};
} // namespace
int wmain(int argc, wchar_t **argv) {
    if (argc != 10 && argc != 11)
        return 2;
    try {
        GpuFrame frame;
        const bool colorOnly = argc == 11 && wcscmp(argv[10],L"--color-only")==0;
        const bool nativeOutput = colorOnly || (argc == 11 && wcscmp(argv[10],L"--shadows-only")==0);
        frame.open({std::stoul(argv[1]), std::stol(argv[2])}, std::stoul(argv[3]), std::stoul(argv[4]),
                   std::stoul(argv[5]), std::stoul(argv[6]), argv[7], argv[8], argv[9],
                   argc == 11 && !colorOnly, nativeOutput);
        std::string line;
        while (std::getline(std::cin, line)) {
            std::istringstream input(line);
            auto readValues = [&](auto &array) {
                for (float &v : array)
                    if (!(input >> v) || !std::isfinite(v)) return false;
                return true;
            };
            const auto readSpot = [&](lego::NativeSpotlight &spot) {
                return readValues(spot.positionAndFalloff) && readValues(spot.colorAndFalloff) &&
                       readValues(spot.projection);
            };
            if (line.rfind("PROJECTOR ", 0) == 0) {
                input.seekg(10);
                std::string scene, name, fenceName, readyName;
                UINT slot, stride;
                UINT64 depthTicket;
                DirectX::XMFLOAT4X4 camera;
                lego::NativeSpotlight spot;
                std::map<std::string,std::array<float,16>> poses;
                bool valid = bool(input >> scene >> slot >> name >> stride >> fenceName >> depthTicket >> readyName) &&
                             scene.size() <= 32 && name.size() <= 96 && fenceName.size() <= 96 &&
                             readyName.size() <= 96;
                for (auto &row : camera.m) valid = valid && readValues(row);
                valid = valid && readSpot(spot);
                input >> std::ws;
                while (valid && !input.eof()) {
                    std::string pose;
                    valid = bool(input >> pose) && poses.size() < 65536 && readValues(poses[pose]);
                    input >> std::ws;
                }
                const auto reply = valid ? frame.projectShadow(scene,slot,camera,spot,name,stride,fenceName,
                                                               depthTicket,readyName,poses) : "SKIP";
                puts(reply.c_str());
                fflush(stdout);
                continue;
            }
            if (line.rfind("FG ", 0) == 0) {
                std::string op, src, dst;
                unsigned stride;
                int cut;
                if (!(input >> op >> src >> dst >> stride >> cut) || (cut != 0 && cut != 1))
                    return 2;
                try {
                    const bool ready = frame.interpolate({src.begin(), src.end()}, {dst.begin(), dst.end()},
                                                         stride, cut != 0);
                    puts(ready ? "OK" : "SKIP");
                } catch (const std::exception &e) {
                    fprintf(stderr, "%s\n", e.what());
                    frame.discardInterpolation();
                    puts("FGFAIL");
                }
                fflush(stdout);
                continue;
            }
            float x, y;
            int reset;
            const bool reportDirectional = line.rfind("SCENE ", 0) == 0;
            if (reportDirectional) input.seekg(6);
            if (!(input >> x >> y >> reset) || (reset != 0 && reset != 1) || !std::isfinite(x) ||
                !std::isfinite(y))
                return 2;
            DirectX::XMFLOAT4X4 matrix{};
            input >> std::ws;
            const bool hasCamera = !input.eof();
            std::string sceneName;
            std::map<std::string,std::array<float,16>> poses;
            lego::LocalLights lights;
            std::string materialName;
            UINT materialPitch=0;
            if (hasCamera) {
                for (auto &row : matrix.m)
                    for (float &value : row)
                        if (!(input >> value) || !std::isfinite(value))
                            return 2;
                input >> std::ws;
                if (!input.eof()) input >> sceneName >> std::ws;
                while (!input.eof()) {
                    std::string name;
                    if (!(input>>name) || poses.size()>=65536) return 2;
                    if (name == "!material") {
                        if (!(input>>materialName>>materialPitch) || materialName.size()>96)
                            return 2;
                        input >> std::ws;
                        continue;
                    }
                    if (name == "!spot") {
                        if (lights.count >= lights.spots.size()) return 2;
                        auto &spot = lights.spots[lights.count++];
                        if (!readSpot(spot)) return 2;
                        input >> std::ws;
                        continue;
                    }
                    auto &pose=poses[name];
                    for (float &v:pose) if (!(input>>v) || !std::isfinite(v)) return 2;
                    input>>std::ws;
                }
            }
            frame.evaluate(x, y, reset != 0, hasCamera ? &matrix : nullptr, sceneName, poses,
                           lights, materialName, materialPitch);
            puts(reportDirectional && frame.directionalShadowsActive() ? "OK-SUN" : "OK");
            fflush(stdout);
        }
        return std::cin.eof() ? 0 : 2;
    } catch (const std::exception &e) {
        fprintf(stderr, "%s\n", e.what());
        const auto log = std::filesystem::path("..")/".."/
                         ("lego-dxr-"+std::to_string(GetCurrentProcessId())+".log");
        std::ofstream(log,std::ios::app) << "GPU worker stopped: " << e.what() << "\n";
        return 1;
    }
}
