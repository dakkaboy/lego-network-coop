#include <windows.h>
#include <d3d9.h>
#include <d3d12.h>
#include <d3d9on12.h>
#include <dcomp.h>
#include <dxgi1_3.h>
#include <wrl/client.h>
#include <memory>
#include <new>
#include <utility>

using Microsoft::WRL::ComPtr;
#define CHECK_HR(expr)                                                                                       \
    do {                                                                                                     \
        const HRESULT result = (expr);                                                                       \
        if (FAILED(result))                                                                                  \
            return result;                                                                                   \
    } while (false)

namespace {
struct Transfer {
    ComPtr<IDirect3DDevice9On12> interop;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Resource> buffer;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12Fence> sourceReady;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
    HANDLE shared = nullptr;
    HANDLE sharedFence = nullptr;
    HANDLE sharedSourceReady = nullptr;
    UINT64 serial = 0;
    bool used = false;
    bool pending = false;
    bool fenceShareable = false;
    ~Transfer() {
        finish();
        if (sharedSourceReady)
            CloseHandle(sharedSourceReady);
        if (sharedFence)
            CloseHandle(sharedFence);
        if (shared)
            CloseHandle(shared);
    }

    HRESULT open(IDirect3DDevice9 *game) {
        CHECK_HR(game->QueryInterface(IID_PPV_ARGS(&interop)));
        CHECK_HR(interop->GetD3D12Device(IID_PPV_ARGS(&device)));
        D3D12_COMMAND_QUEUE_DESC desc{};
        CHECK_HR(device->CreateCommandQueue(&desc, IID_PPV_ARGS(&queue)));
        fenceShareable = SUCCEEDED(device->CreateFence(0,D3D12_FENCE_FLAG_SHARED,IID_PPV_ARGS(&fence)));
        if (!fenceShareable)
            CHECK_HR(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
        CHECK_HR(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)));
        return device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr,
                                         IID_PPV_ARGS(&list));
    }

    HRESULT allocate(const D3D12_RESOURCE_DESC &source, LPCWSTR name) {
        UINT64 bytes = 0;
        device->GetCopyableFootprints(&source, 0, 1, 0, &layout, nullptr, nullptr, &bytes);
        if (!bytes || bytes == UINT64_MAX)
            return E_INVALIDARG;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        heap.VisibleNodeMask = heap.CreationNodeMask = 1;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = bytes;
        desc.Height = desc.DepthOrArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        CHECK_HR(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_SHARED, &desc,
                                                 D3D12_RESOURCE_STATE_COMMON, nullptr,
                                                 IID_PPV_ARGS(&buffer)));
        return device->CreateSharedHandle(buffer.Get(), nullptr, GENERIC_ALL, name, &shared);
    }

    HRESULT finish() {
        if (!pending) return S_OK;
        if (fence->GetCompletedValue() < serial)
            CHECK_HR(fence->SetEventOnCompletion(serial,nullptr));
        pending = false;
        return device->GetDeviceRemovedReason();
    }

    HRESULT copy(IDirect3DSurface9 *surface, LPCWSTR name, bool intoGame, UINT64 *ticket = nullptr,
                 UINT64 waitForSource = 0) {
        CHECK_HR(finish());
        ComPtr<IDirect3DTexture9> texture;
        ComPtr<IDirect3DResource9> origin;
        if (SUCCEEDED(surface->GetContainer(IID_PPV_ARGS(&texture))))
            origin = texture;
        else
            origin = surface;
        ComPtr<ID3D12Resource> resource;
        CHECK_HR(interop->UnwrapUnderlyingResource(origin.Get(), queue.Get(), IID_PPV_ARGS(&resource)));
        struct Loan {
            IDirect3DDevice9On12 *api;
            IDirect3DResource9 *origin;
            ~Loan() { if (origin) api->ReturnUnderlyingResource(origin, 0, nullptr, nullptr); }
        } loan{interop.Get(), origin.Get()};

        const auto desc = resource->GetDesc();
        if (desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || desc.SampleDesc.Count != 1 ||
            desc.DepthOrArraySize != 1 || desc.MipLevels != 1)
            return E_INVALIDARG;
        if (!buffer)
            CHECK_HR(allocate(desc, name));
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT actual{};
        device->GetCopyableFootprints(&desc, 0, 1, 0, &actual, nullptr, nullptr, nullptr);
        if (actual.Footprint.Width != layout.Footprint.Width ||
            actual.Footprint.Height != layout.Footprint.Height ||
            actual.Footprint.Format != layout.Footprint.Format)
            return E_INVALIDARG;
        if (used) {
            CHECK_HR(allocator->Reset());
            CHECK_HR(list->Reset(allocator.Get(), nullptr));
        }
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition = {resource.Get(), 0, D3D12_RESOURCE_STATE_COMMON,
                              intoGame ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_COPY_SOURCE};
        list->ResourceBarrier(1, &barrier);
        D3D12_TEXTURE_COPY_LOCATION image{}, linear{};
        image.pResource = resource.Get();
        linear.pResource = buffer.Get();
        linear.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        linear.PlacedFootprint = layout;
        list->CopyTextureRegion(intoGame ? &image : &linear, 0, 0, 0, intoGame ? &linear : &image, nullptr);
        std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        list->ResourceBarrier(1, &barrier);
        CHECK_HR(list->Close());
        used = true;
        if (waitForSource)
            CHECK_HR(queue->Wait(sourceReady.Get(),waitForSource));
        ID3D12CommandList *lists[]{list.Get()};
        queue->ExecuteCommandLists(1, lists);
        CHECK_HR(queue->Signal(fence.Get(), ++serial));
        if (ticket) {
            pending = true;
            auto *completion = fence.Get();
            const auto returned = interop->ReturnUnderlyingResource(origin.Get(),1,&serial,&completion);
            if (FAILED(returned)) {
                CHECK_HR(finish());
                return returned;
            }
            loan.origin = nullptr;
            *ticket = serial;
            return device->GetDeviceRemovedReason();
        }
        CHECK_HR(fence->SetEventOnCompletion(serial, nullptr));
        return device->GetDeviceRemovedReason();
    }

    HRESULT publish(IDirect3DSurface9 *surface, LPCWSTR fenceName, UINT64 *ticket) {
        if (!fenceShareable) return E_NOTIMPL;
        if (!sharedFence)
            CHECK_HR(device->CreateSharedHandle(fence.Get(),nullptr,GENERIC_ALL,fenceName,&sharedFence));
        return copy(surface,nullptr,false,ticket);
    }

    HRESULT shareSourceReady(LPCWSTR name) {
        CHECK_HR(device->CreateFence(0,D3D12_FENCE_FLAG_SHARED,IID_PPV_ARGS(&sourceReady)));
        return device->CreateSharedHandle(sourceReady.Get(),nullptr,GENERIC_ALL,name,&sharedSourceReady);
    }

    HRESULT restore(IDirect3DSurface9 *surface, UINT64 sourceTicket) {
        if (sourceTicket && !sharedSourceReady) return E_INVALIDARG;
        UINT64 ticket{};
        const auto hr = copy(surface,nullptr,true,&ticket,sourceTicket);
        if (SUCCEEDED(hr)) return hr;
        if (sourceTicket)
            CHECK_HR(sourceReady->SetEventOnCompletion(sourceTicket,nullptr));
        return copy(surface,nullptr,true);
    }
};
// A composition visual presents the translated device's back buffer directly to DWM.
struct WindowOutput {
    Transfer transfer;
    ComPtr<IDXGISwapChain3> swap;
    ComPtr<IDCompositionDevice> composition;
    ComPtr<IDCompositionTarget> target;
    ComPtr<IDCompositionVisual> visual;
    UINT width{}, height{};

    HRESULT open(IDirect3DDevice9 *game, HWND window, UINT w, UINT h) {
        CHECK_HR(transfer.open(game));
        ComPtr<IDXGIFactory2> factory;
        CHECK_HR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width=w; desc.Height=h;
        desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count=1;
        desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount=2;
        desc.SwapEffect=DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        desc.Scaling=DXGI_SCALING_STRETCH;
        desc.AlphaMode=DXGI_ALPHA_MODE_IGNORE;
        ComPtr<IDXGISwapChain1> created;
        CHECK_HR(factory->CreateSwapChainForComposition(transfer.queue.Get(),&desc,nullptr,&created));
        CHECK_HR(created.As(&swap));
        CHECK_HR(DCompositionCreateDevice(nullptr,IID_PPV_ARGS(&composition)));
        CHECK_HR(composition->CreateTargetForHwnd(window,TRUE,&target));
        CHECK_HR(composition->CreateVisual(&visual));
        CHECK_HR(visual->SetContent(swap.Get()));
        CHECK_HR(target->SetRoot(visual.Get()));
        CHECK_HR(composition->Commit());
        width=w;
        height=h;
        return S_OK;
    }

    HRESULT show(IDirect3DSurface9 *source) {
        CHECK_HR(transfer.copy(source,nullptr,false));
        CHECK_HR(transfer.allocator->Reset());
        CHECK_HR(transfer.list->Reset(transfer.allocator.Get(),nullptr));
        ComPtr<ID3D12Resource> output;
        CHECK_HR(swap->GetBuffer(swap->GetCurrentBackBufferIndex(),IID_PPV_ARGS(&output)));
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition={output.Get(),0,D3D12_RESOURCE_STATE_PRESENT,D3D12_RESOURCE_STATE_COPY_DEST};
        transfer.list->ResourceBarrier(1,&barrier);
        D3D12_TEXTURE_COPY_LOCATION image{},linear{};
        image.pResource=output.Get();
        linear.pResource=transfer.buffer.Get();
        linear.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        linear.PlacedFootprint=transfer.layout;
        linear.PlacedFootprint.Footprint.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
        transfer.list->CopyTextureRegion(&image,0,0,0,&linear,nullptr);
        std::swap(barrier.Transition.StateBefore,barrier.Transition.StateAfter);
        transfer.list->ResourceBarrier(1,&barrier);
        CHECK_HR(transfer.list->Close());
        ID3D12CommandList *commands[]{transfer.list.Get()};
        transfer.queue->ExecuteCommandLists(1,commands);
        CHECK_HR(transfer.queue->Signal(transfer.fence.Get(),++transfer.serial));
        CHECK_HR(transfer.fence->SetEventOnCompletion(transfer.serial,nullptr));
        return swap->Present(0,0);
    }
};
std::unique_ptr<WindowOutput> windowOutput;
} // namespace

extern "C" __declspec(dllexport) HRESULT __cdecl lego_share_surface(IDirect3DDevice9 *device,
                                                                    IDirect3DSurface9 *surface, LPCWSTR name,
                                                                    void **token, LUID *adapter,
                                                                    D3D12_SUBRESOURCE_FOOTPRINT *footprint) {
    if (!device || !surface || !name || !*name || !token || !adapter || !footprint)
        return E_INVALIDARG;
    *token = nullptr;
    std::unique_ptr<Transfer> transfer(new (std::nothrow) Transfer);
    if (!transfer)
        return E_OUTOFMEMORY;
    CHECK_HR(transfer->open(device));
    CHECK_HR(transfer->copy(surface, name, false));
    *adapter = transfer->device->GetAdapterLuid();
    *footprint = transfer->layout.Footprint;
    *token = transfer.release();
    return S_OK;
}

extern "C"
    __declspec(dllexport) HRESULT __cdecl lego_refresh_surface(void *token, IDirect3DSurface9 *surface) {
    if (!token || !surface)
        return E_INVALIDARG;
    return static_cast<Transfer *>(token)->copy(surface, nullptr, false);
}

extern "C" __declspec(dllexport) HRESULT __cdecl lego_queue_surface(void *token,IDirect3DSurface9 *surface,
                                                                    LPCWSTR fenceName,UINT64 *ticket) {
    if (!token || !surface || !fenceName || !*fenceName || !ticket) return E_INVALIDARG;
    return static_cast<Transfer *>(token)->publish(surface,fenceName,ticket);
}

extern "C" __declspec(dllexport) HRESULT __cdecl lego_queue_restore(void *token,IDirect3DSurface9 *surface,
                                                                    UINT64 sourceTicket) {
    if (!token || !surface) return E_INVALIDARG;
    return static_cast<Transfer *>(token)->restore(surface,sourceTicket);
}

HRESULT lego_share_restore_fence(void *token,LPCWSTR name) {
    if (!token || !name || !*name) return E_INVALIDARG;
    return static_cast<Transfer *>(token)->shareSourceReady(name);
}

HRESULT lego_finish_surface(void *token) {
    return token ? static_cast<Transfer *>(token)->finish() : E_INVALIDARG;
}

extern "C"
    __declspec(dllexport) HRESULT __cdecl lego_restore_surface(void *token, IDirect3DSurface9 *surface) {
    if (!token || !surface)
        return E_INVALIDARG;
    return static_cast<Transfer *>(token)->copy(surface, nullptr, true);
}

extern "C" __declspec(dllexport) void __cdecl lego_close_surface(void *token) {
    delete static_cast<Transfer *>(token);
}


HRESULT lego_present_window(IDirect3DDevice9 *game, HWND window) {
    ComPtr<IDirect3DSurface9> back;
    CHECK_HR(game->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back));
    D3DSURFACE_DESC desc{};
    CHECK_HR(back->GetDesc(&desc));
    if (desc.Format != D3DFMT_X8R8G8B8 && desc.Format != D3DFMT_A8R8G8B8) return E_NOTIMPL;
    if (!windowOutput || windowOutput->width != desc.Width || windowOutput->height != desc.Height) {
        windowOutput.reset();
        auto created = std::make_unique<WindowOutput>();
        CHECK_HR(created->open(game,window,desc.Width,desc.Height));
        windowOutput = std::move(created);
    }
    return windowOutput->show(back.Get());
}

void lego_clear_window_output() {
    windowOutput.reset();
}
