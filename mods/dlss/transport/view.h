#pragma once
#include "transport.h"
#include "../local_lights.h"
#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <set>
#include <sstream>
#include <wrl/client.h>

class DlaaView {
  public:
    DlaaView() = default;
    DlaaView(const DlaaView &) = delete;
    DlaaView &operator=(const DlaaView &) = delete;
    ~DlaaView();
    void clear();
    bool render(IDirect3DDevice9 *device, IDirect3DSurface9 *scene, IDirect3DSurface9 *depth,
                const std::filesystem::path &exe, const std::array<float, 16> &matrix, float x, float y,
                bool cut, const lego::LocalLights &lights, IDirect3DSurface9 *material);
    enum class Presentation { realOnly, generated, unavailable };
    Presentation generate(IDirect3DDevice9 *, IDirect3DSurface9 *);
    HRESULT restoreReal(IDirect3DSurface9 *);
    bool active() const { return child != nullptr; }
    bool directionalShadowsForCurrentScene() const;
    IDirect3DTexture9 *projectorShadow(IDirect3DDevice9 *, IDirect3DSurface9 *,
                                      const std::array<float,16> &, const lego::NativeSpotlight &, unsigned slot);

  private:
    bool start(const std::filesystem::path &, const std::wstring &, const std::wstring &, LUID,
               const D3D12_SUBRESOURCE_FOOTPRINT &, UINT);
    std::string exchange(const std::string &, DWORD timeout);
    void appendPoses(std::ostringstream &) const;
    HANDLE child{}, input{}, output{};
    void *colorToken{};
    void *depthToken{};
    void *materialToken{};
    struct ProjectorOutput {
        void *token{};
        Microsoft::WRL::ComPtr<IDirect3DTexture9> texture;
        std::wstring name;
        std::wstring readyFenceName;
        UINT pitch{};
    };
    std::array<ProjectorOutput,lego::maxNativeProjectors> projectorOutput;
    std::wstring depthFenceName;
    bool depthFenceAvailable{true};
    void *realToken{};
    void *generatedToken{};
    bool traceActors=false;
    bool directionalShadows=false;
    std::string poseScene;
    std::set<std::string> poseNames;
    std::set<uint64_t> skinKeys;
    std::wstring realName, generatedName;
    std::wstring materialName;
    UINT backPitch{};
    UINT materialPitch{};
};
