#include "../../../../lego-core/include/lego_mod_descriptor.h"
#include "../../graphics_settings.h"
#include "view.h"
#include "../graphics_features.h"
#include <commctrl.h>
#include <d3d9on12.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>
#include <tuple>
#include <unordered_map>
#include <vector>
#include "native_shadow.h"

using Microsoft::WRL::ComPtr;
namespace {
UINT fitBorderlessMessage{};
thread_local bool fittingBorderless{};
void log(const char *message);

void fitBorderlessWindow(HWND window) {
    MONITORINFO monitor{sizeof(monitor)};
    RECT current{};
    if (IsIconic(window) || !GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&monitor) ||
        !GetWindowRect(window,&current)) return;
    const LONG style = GetWindowLongW(window,GWL_STYLE);
    const LONG popupStyle = (style & ~static_cast<LONG>(WS_OVERLAPPEDWINDOW)) | static_cast<LONG>(WS_POPUP);
    if (style == popupStyle && EqualRect(&current,&monitor.rcMonitor)) return;

    fittingBorderless = true;
    if (style != popupStyle) SetWindowLongW(window,GWL_STYLE,popupStyle);
    const auto &screen = monitor.rcMonitor;
    const bool fitted = SetWindowPos(window,nullptr,screen.left,screen.top,screen.right-screen.left,screen.bottom-screen.top,
                                    SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE) != FALSE;
    fittingBorderless = false;
    if (fitted) log("Borderless window covers the monitor");
}

bool enableWindowsKey() {
    constexpr BYTE keyboardCooperativeCall[] = {0x6a, 0x16, 0xc7, 0x05, 0x74, 0x32, 0xf9, 0x00};
    constexpr BYTE noWindowsKey = 0x10; // DISCL_NOWINKEY
    if (reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) != 0x400000) return false;
    auto *instruction = reinterpret_cast<BYTE *>(0x63ce06);
    if (std::memcmp(instruction,keyboardCooperativeCall,sizeof(keyboardCooperativeCall)) != 0) return false;
    DWORD protection{};
    if (!VirtualProtect(instruction+1,1,PAGE_EXECUTE_READWRITE,&protection)) return false;
    instruction[1] &= ~noWindowsKey;
    const bool flushed = FlushInstructionCache(GetCurrentProcess(),instruction,2) != FALSE;
    DWORD unused{};
    return VirtualProtect(instruction+1,1,protection,&unused) && flushed;
}

LRESULT CALLBACK gameWindow(HWND window, UINT message, WPARAM key, LPARAM flags, UINT_PTR id, DWORD_PTR fitMonitor) {
    if (message == WM_NCDESTROY)
        RemoveWindowSubclass(window,gameWindow,id);
    if (fitMonitor && message == fitBorderlessMessage) {
        fitBorderlessWindow(window);
        return 0;
    }
    if (fitMonitor && fittingBorderless) {
        // Only this style adjustment should bypass the game's resolution handling.
        switch (message) {
        case WM_WINDOWPOSCHANGING: case WM_WINDOWPOSCHANGED: case WM_STYLECHANGING: case WM_STYLECHANGED:
        case WM_NCCALCSIZE: case WM_NCPAINT: case WM_MOVE: case WM_SIZE:
            return DefWindowProcW(window,message,key,flags);
        }
    } else if (fitMonitor && (message == WM_WINDOWPOSCHANGED || message == WM_DISPLAYCHANGE ||
                              message == WM_STYLECHANGED || (message == WM_ACTIVATE && LOWORD(key) != WA_INACTIVE))) {
        PostMessageW(window,fitBorderlessMessage,0,0);
    }
    if (message == WM_SYSKEYDOWN && key == VK_F4 && (flags & (1L<<29))) {
        if (!(flags & (1L<<30))) PostMessageW(window,WM_CLOSE,0,0);
        return 0;
    }
    return DefSubclassProc(window,message,key,flags);
}

using Create = HRESULT(WINAPI *)(IDirect3D9 *, UINT, D3DDEVTYPE, HWND, DWORD, D3DPRESENT_PARAMETERS *,
                                 IDirect3DDevice9 **);
using Present = HRESULT(WINAPI *)(IDirect3DDevice9 *, const RECT *, const RECT *, HWND, const RGNDATA *);
using Reset = HRESULT(WINAPI *)(IDirect3DDevice9 *, D3DPRESENT_PARAMETERS *);
using Target = HRESULT(WINAPI *)(IDirect3DDevice9 *, DWORD, IDirect3DSurface9 *);
using Draw = HRESULT(WINAPI *)(IDirect3DDevice9 *, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);
using DrawPrimitive = HRESULT(WINAPI *)(IDirect3DDevice9 *, D3DPRIMITIVETYPE, UINT, UINT);
Create originalCreate{};
Present originalPresent{};
Reset originalReset{};
Target originalTarget{};
Draw originalDraw{};
DrawPrimitive originalPrimitive{};
std::filesystem::path worker, gameDirectory;
IDirect3DDevice9 *game{};
bool candidate{}, failed{}, enableFG{}, enableAA{}, enableDXR{}, fgFailed{};
bool borderless{}, deviceLost{}, backgroundWindow{}, compositionActive{};
bool windowSystemKeys{};
UINT backgroundWidth{}, backgroundHeight{}, originalWidth{}, originalHeight{};
HWND focusWindow{};
UINT selectedView{};
unsigned long long generatedCount{};
UINT width{}, height{}, pass{}, worldDraws{};
unsigned long long frame{}, rendered{};
std::array<float, 16> camera{};
struct View {
    DlaaView transport;
    unsigned long long last{};
    std::array<float, 16> matrix{};
    unsigned phase{};
};
std::array<View, 4> views;
std::unordered_map<IDirect3DVertexShader9 *, bool> shaders;
std::unordered_map<IDirect3DPixelShader9 *, int> directionalConstants;
bool shadowReplacementLogged{};
bool traceNativeShadows{};
bool enhanceShadows{};
bool softenNativeShadows{};
bool enableColor{};
bool enableSpotlights{};
unsigned projectorLimit{}, projectorAttempts{}, projectorsBound{};
struct ProjectorAttempt { lego::NativeSpotlight spot; unsigned view; };
std::array<ProjectorAttempt,lego::maxNativeProjectors> attemptedProjectors;
std::array<bool,lego::maxNativeProjectors> projectorLogged{};
bool materialReflections{};
ComPtr<IDirect3DSurface9> materialSurface;
std::unordered_map<IDirect3DPixelShader9 *, int> normalSamplers;
lego::LocalLights lights;
struct SpotlightRegisters { int light, projection; };
std::unordered_map<IDirect3DPixelShader9 *, SpotlightRegisters> spotlightRegisters;
std::unordered_map<IDirect3DPixelShader9 *, ComPtr<IDirect3DPixelShader9>> filteredShadowShaders;
std::unordered_map<IDirect3DPixelShader9 *, ComPtr<IDirect3DPixelShader9>> projectorShaders;
bool cameraCut(const View &view);
std::array<float, 2> jitter();
void log(const char *message) {
    auto path = gameDirectory / (L"lego-graphics-" + std::to_wstring(GetCurrentProcessId()) + L".log");
    FILE *f = nullptr;
    if (!_wfopen_s(&f, path.c_str(), L"a") && f) {
        fprintf(f, "frame=%llu view=%u processed=%llu %s\n", frame, pass, rendered, message);
        fclose(f);
    }
}
template <class F> bool hook(void *object, unsigned index, F replacement, F &previous) {
    auto slot = reinterpret_cast<void ***>(object)[0] + index;
    if (*slot == reinterpret_cast<void *>(replacement))
        return true;
    if (previous)
        return false;
    DWORD protection = 0;
    if (!VirtualProtect(slot, sizeof(void *), PAGE_READWRITE, &protection))
        return false;
    previous = reinterpret_cast<F>(*slot);
    InterlockedExchangePointer(slot, reinterpret_cast<void *>(replacement));
    VirtualProtect(slot, sizeof(void *), protection, &protection);
    return true;
}
template<class Shader>
int shaderRegister(Shader *shader, const char *label, unsigned registerSet, unsigned registers,
                   bool minimum = false) {
    UINT size = 0;
    if (FAILED(shader->GetFunction(nullptr, &size)) || size < 8 || size > 1024 * 1024)
        return -1;
    std::vector<DWORD> code((size + 3) / 4);
    if (FAILED(shader->GetFunction(code.data(), &size)))
        return -1;
    const auto nameSize = std::strlen(label) + 1;
    for (size_t i = 1; i + 2 < code.size(); ++i) {
        if ((code[i] & 0xffff) != D3DSIO_COMMENT || code[i + 1] != MAKEFOURCC('C', 'T', 'A', 'B'))
            continue;
        size_t words = (code[i] >> 16) & 0x7fff;
        if (words < 8 || words > code.size() - i - 1)
            break;
        const auto *base = reinterpret_cast<const unsigned char *>(&code[i + 2]);
        size_t bytes = (words - 1) * 4;
        auto u32 = [base](size_t o) {
            unsigned v;
            memcpy(&v, base + o, 4);
            return v;
        };
        auto u16 = [base](size_t o) {
            unsigned short v;
            memcpy(&v, base + o, 2);
            return v;
        };
        unsigned count = u32(12), offset = u32(16);
        if (offset > bytes || count > (bytes - offset) / 20)
            break;
        for (unsigned j = 0; j < count; j++) {
            size_t at = offset + 20 * j;
            unsigned name = u32(at);
            const auto registerCount = u16(at + 8);
            if (name < bytes && nameSize <= bytes - name && !memcmp(base + name, label, nameSize) &&
                u16(at + 4) == registerSet && (!registers || (minimum ? registerCount >= registers : registerCount == registers)))
                return u16(at + 6);
        }
        break;
    }
    return -1;
}

void inspectShadowMap(IDirect3DDevice9 *device) {
    // Sample one frame per second or so until the original shadow texture is observed.
    static std::set<std::tuple<int, int, int, bool, bool>> recorded;
    if (!traceNativeShadows || frame % 30)
        return;
    ComPtr<IDirect3DPixelShader9> shader;
    if (FAILED(device->GetPixelShader(&shader)) || !shader) return;
    int slot = shaderRegister(shader.Get(), "g_ShadowMapTex", 3, 1);
    if (slot < 0) slot = shaderRegister(shader.Get(), "g_ShadowMapTexPCF", 3, 1);
    if (slot < 0 || slot >= 16) return;
    ComPtr<IDirect3DBaseTexture9> base;
    ComPtr<IDirect3DTexture9> texture;
    D3DSURFACE_DESC desc{};
    if (FAILED(device->GetTexture(slot, &base)) || !base || FAILED(base.As(&texture)) ||
        FAILED(texture->GetLevelDesc(0, &desc))) return;
    const int parallel = shaderRegister(shader.Get(), "g_Parallel", 2, 0);
    const int cascade = shaderRegister(shader.Get(), "g_Cascade", 2, 0);
    const int point = shaderRegister(shader.Get(), "g_SpotPoint", 2, 0);
    const auto &view = views[std::min<size_t>(pass, views.size() - 1)];
    const bool sun = view.transport.directionalShadowsForCurrentScene();
    if (!recorded.emplace(parallel, cascade, point, candidate, sun).second) return;
    char message[240];
    std::snprintf(message, sizeof(message), "native shadow map sampler=%d width=%u height=%u format=0x%08x parallel=%d cascade=%d point=%d candidate=%d previous=%llu sun=%d",
                  slot, desc.Width, desc.Height, static_cast<unsigned>(desc.Format), parallel, cascade,
                  point, candidate, view.last, sun);
    log(message);
}

int directionalConstant(IDirect3DPixelShader9 *shader) {
    auto it = directionalConstants.find(shader);
    if (it != directionalConstants.end()) return it->second;
    const bool directional = shaderRegister(shader, "g_Parallel", 2, 0) >= 0 ||
                             shaderRegister(shader, "g_Cascade", 2, 0) >= 0;
    const int slot = directional && shaderRegister(shader, "g_ShadowMapTex", 3, 1) >= 0
                         ? shaderRegister(shader, "g_ShadowCommon", 2, 1)
                         : -1;
    shader->AddRef();
    directionalConstants.emplace(shader, slot);
    return slot;
}

int replaceDirectionalShadow(IDirect3DDevice9 *d, IDirect3DPixelShader9 *shader, std::array<float, 4> &saved) {
    if (failed || pass >= views.size())
        return -1;
    const auto &view = views[pass];
    if (!frame || view.last != frame - 1 || !view.transport.directionalShadowsForCurrentScene())
        return -1;
    const int slot = directionalConstant(shader);
    if (slot < 0 || FAILED(d->GetPixelShaderConstantF(slot, saved.data(), 1))) return -1;
    // Both cascade shaders multiply coverage by 1 - saturate((eyeDepth - y) * z).
    // Fade their shadows before the near plane and preserve the direct light.
    auto fade = saved;
    fade[1] = -1000000.f;
    fade[2] = 1.f;
    if (FAILED(d->SetPixelShaderConstantF(slot, fade.data(), 1))) return -1;
    if (!shadowReplacementLogged) {
        log("RTX directional shadows replaced native cascade attenuation");
        shadowReplacementLogged = true;
    }
    return slot;
}

bool filterNativeShadow(IDirect3DDevice9 *d, IDirect3DPixelShader9 *shader) {
    auto it = filteredShadowShaders.find(shader);
    if (it == filteredShadowShaders.end()) {
        ComPtr<IDirect3DPixelShader9> filtered;
        const bool directional = directionalConstant(shader) >= 0;
        const int slot = directional || shaderRegister(shader, "g_SpotPoint", 2, 0) >= 0
                             ? shaderRegister(shader, "g_ShadowMapTex", 3, 1)
                             : -1;
        if (slot >= 0 && slot < 16) {
            ComPtr<IDirect3DBaseTexture9> base;
            ComPtr<IDirect3DTexture9> texture;
            D3DSURFACE_DESC desc{};
            if (FAILED(d->GetTexture(slot,&base)) || !base || FAILED(base.As(&texture)) ||
                FAILED(texture->GetLevelDesc(0,&desc)) || desc.Width != 1024 || desc.Height != 4096 ||
                desc.Format != static_cast<D3DFORMAT>(MAKEFOURCC('I','N','T','Z')))
                return false;
            if (native_shadow::soften(d, shader, slot, &filtered, false, directional))
                log(directional ? "native directional shadow uses four extra weighted depth comparisons" :
                                  "native spotlight uses four extra weighted depth comparisons");
            else if (traceNativeShadows)
                log(directional ? "native directional shadow kept its original depth filter" :
                                  "native spotlight kept its original depth filter");
        }
        shader->AddRef();
        it = filteredShadowShaders.emplace(shader, std::move(filtered)).first;
    }
    return it->second && SUCCEEDED(d->SetPixelShader(it->second.Get()));
}

bool readSpotlight(IDirect3DDevice9 *d, IDirect3DPixelShader9 *shader, lego::NativeSpotlight &spot) {
    auto it = spotlightRegisters.find(shader);
    if (it == spotlightRegisters.end()) {
        SpotlightRegisters found{-1,-1};
        found.projection = shaderRegister(shader, "g_SpotViewProj", 2, 4);
        if (found.projection >= 0)
            found.light = shaderRegister(shader, "g_Light", 2, 2, true);
        shader->AddRef();
        it = spotlightRegisters.emplace(shader,found).first;
    }
    const auto &registers = it->second;
    if (registers.light < 0 || registers.projection < 0) return false;
    if (FAILED(d->GetPixelShaderConstantF(registers.light,spot.positionAndFalloff.data(),1)) ||
        FAILED(d->GetPixelShaderConstantF(registers.light+1,spot.colorAndFalloff.data(),1)) ||
        FAILED(d->GetPixelShaderConstantF(registers.projection,spot.projection.data(),4)))
        return false;
    const auto finite = [](float v) { return std::isfinite(v) && std::abs(v) < 1e6f; };
    if (!std::all_of(spot.positionAndFalloff.begin(),spot.positionAndFalloff.end(),finite) ||
        !std::all_of(spot.colorAndFalloff.begin(),spot.colorAndFalloff.end(),finite) ||
        !std::all_of(spot.projection.begin(),spot.projection.end(),finite) ||
        spot.positionAndFalloff[3] >= 0.f || spot.colorAndFalloff[3] <= 0.f)
        return false;
    return true;
}

void collectMaterial(IDirect3DDevice9 *d, IDirect3DPixelShader9 *shader) {
    if (materialSurface) return;
    auto it = normalSamplers.find(shader);
    if (it == normalSamplers.end()) {
        const int slot = shaderRegister(shader, "g_Light", 2, 2, true) >= 0
                             ? shaderRegister(shader, "g_NormalsTex", 3, 1)
                             : -1;
        shader->AddRef();
        it = normalSamplers.emplace(shader,slot).first;
    }
    if (it->second < 0 || it->second >= 16) return;
    ComPtr<IDirect3DBaseTexture9> base;
    ComPtr<IDirect3DTexture9> texture;
    ComPtr<IDirect3DSurface9> surface;
    D3DSURFACE_DESC desc{};
    if (SUCCEEDED(d->GetTexture(it->second,&base)) && base && SUCCEEDED(base.As(&texture)) &&
        SUCCEEDED(texture->GetSurfaceLevel(0,&surface)) && SUCCEEDED(surface->GetDesc(&desc)) &&
        desc.Width == width && desc.Height == height && desc.Format == D3DFMT_A8R8G8B8)
        materialSurface = std::move(surface);
}

struct NativeShadowDraw {
    IDirect3DDevice9 *device;
    ComPtr<IDirect3DPixelShader9> pixel;
    std::array<float, 4> saved{};
    int constant = -1;
    bool filtered = false;
    static constexpr D3DSAMPLERSTATETYPE samplerStates[] = {
        D3DSAMP_ADDRESSU,D3DSAMP_ADDRESSV,D3DSAMP_MAGFILTER,D3DSAMP_MINFILTER,D3DSAMP_SRGBTEXTURE
    };
    std::array<DWORD,std::size(samplerStates)> samplerSaved{};
    ComPtr<IDirect3DBaseTexture9> savedTexture;
    bool maskBound = false;

    bool replaceProjector(const lego::NativeSpotlight &spot) {
        if (projectorAttempts >= projectorLimit || !worldDraws || pass >= views.size()) return false;
        const auto end = attemptedProjectors.begin()+projectorAttempts;
        if (std::any_of(attemptedProjectors.begin(),end,[&](const ProjectorAttempt &attempt) {
            return attempt.view == pass && attempt.spot.positionAndFalloff == spot.positionAndFalloff &&
                   attempt.spot.projection == spot.projection &&
                   attempt.spot.colorAndFalloff[3] == spot.colorAndFalloff[3];
        })) return false;
        auto &view = views[pass];
        if (cameraCut(view)) return false;
        auto it = projectorShaders.find(pixel.Get());
        if (it == projectorShaders.end()) {
            ComPtr<IDirect3DPixelShader9> variant;
            const int atlas = shaderRegister(pixel.Get(),"g_ShadowMapTex",3,1);
            if (atlas >= 0)
                native_shadow::soften(device,pixel.Get(),atlas,&variant,true);
            it = projectorShaders.emplace(pixel.Get(),std::move(variant)).first;
        }
        if (!it->second) return false;
        const int depthSampler = shaderRegister(pixel.Get(),"g_SceneDepthTex",3,1);
        ComPtr<IDirect3DBaseTexture9> source;
        ComPtr<IDirect3DTexture9> depthTexture;
        ComPtr<IDirect3DSurface9> depth;
        D3DSURFACE_DESC info{};
        if (depthSampler < 0 || FAILED(device->GetTexture(depthSampler,&source)) || !source ||
            FAILED(source.As(&depthTexture)) || FAILED(depthTexture->GetSurfaceLevel(0,&depth)) ||
            FAILED(depth->GetDesc(&info)) || info.Width != width || info.Height != height ||
            info.Format != static_cast<D3DFORMAT>(MAKEFOURCC('I','N','T','Z')) ||
            FAILED(device->GetTexture(1,&savedTexture)))
            return false;
        for (size_t i = 0; i < samplerSaved.size(); ++i)
            if (FAILED(device->GetSamplerState(1,samplerStates[i],&samplerSaved[i]))) return false;
        const unsigned slot = projectorAttempts++;
        attemptedProjectors[slot] = {spot,pass};
        auto current = camera;
        const auto j = jitter();
        for (unsigned row = 0; row < 4; ++row) {
            current[4*row] += camera[4*row+3]*(2*j[0]/width);
            current[4*row+1] -= camera[4*row+3]*(2*j[1]/height);
        }
        auto *mask = view.transport.projectorShadow(device,depth.Get(),current,spot,slot);
        if (!mask || FAILED(device->SetTexture(1,mask))) return false;
        maskBound = true;
        constexpr DWORD values[] = {D3DTADDRESS_CLAMP,D3DTADDRESS_CLAMP,D3DTEXF_POINT,D3DTEXF_POINT,FALSE};
        for (size_t i = 0; i < samplerSaved.size(); ++i) {
            if (FAILED(device->SetSamplerState(1,samplerStates[i],values[i]))) {
                restoreMask();
                return false;
            }
        }
        if (FAILED(device->SetPixelShader(it->second.Get()))) {
            restoreMask();
            return false;
        }
        ++projectorsBound;
        if (!projectorLogged[projectorsBound-1]) {
            char message[128];
            std::snprintf(message,sizeof(message),"RTX mask applied inside native spotlight draw slot=%u masksThisFrame=%u",
                          slot+1,projectorsBound);
            log(message);
            projectorLogged[projectorsBound-1] = true;
        }
        return true;
    }

    void restoreMask() {
        if (!maskBound) return;
        device->SetTexture(1,savedTexture.Get());
        for (size_t i = 0; i < samplerSaved.size(); ++i)
            device->SetSamplerState(1,samplerStates[i],samplerSaved[i]);
        maskBound = false;
    }

    explicit NativeShadowDraw(IDirect3DDevice9 *d) : device(d) {
        if (d != game || (!softenNativeShadows && !enhanceShadows && !enableSpotlights && !materialReflections) ||
            deviceLost || !candidate ||
            FAILED(d->GetPixelShader(&pixel)) || !pixel)
            return;
        if (materialReflections) collectMaterial(d,pixel.Get());
        lego::NativeSpotlight spot;
        if (enableSpotlights && readSpotlight(d,pixel.Get(),spot)) {
            if (replaceProjector(spot)) return;
            if (lights.count < lights.spots.size()) {
                const auto end = lights.spots.begin()+lights.count;
                if (std::find(lights.spots.begin(),end,spot) == end) lights.spots[lights.count++] = spot;
            }
        }
        if (enhanceShadows) constant = replaceDirectionalShadow(d, pixel.Get(), saved);
        if (constant < 0 && softenNativeShadows) filtered = filterNativeShadow(d, pixel.Get());
    }
    ~NativeShadowDraw() {
        if (constant >= 0) device->SetPixelShaderConstantF(constant, saved.data(), 1);
        if (filtered || maskBound) device->SetPixelShader(pixel.Get());
        restoreMask();
    }
};

bool projectionShader(IDirect3DVertexShader9 *shader) {
    auto it = shaders.find(shader);
    if (it != shaders.end()) return it->second;
    bool found = shaderRegister(shader, "vs_viewProj", 2, 4) == 0;
    shader->AddRef();
    shaders.emplace(shader, found);
    return found;
}
void clear() {
    for (auto &view : views) {
        view.transport.clear();
        view.phase = 0;
        view.last = 0;
    }
    for (auto &item : shaders)
        item.first->Release();
    shaders.clear();
    for (auto &item : directionalConstants)
        item.first->Release();
    directionalConstants.clear();
    for (auto &item : filteredShadowShaders)
        item.first->Release();
    filteredShadowShaders.clear();
    projectorShaders.clear();
    for (auto &item : spotlightRegisters)
        item.first->Release();
    spotlightRegisters.clear();
    for (auto &item : normalSamplers)
        item.first->Release();
    normalSamplers.clear();
    materialSurface.Reset();
    lights.count = 0;
    shadowReplacementLogged = false;
    projectorLogged = {};
    projectorAttempts = projectorsBound = 0;
    candidate = false;
    pass = worldDraws = 0;
}
std::array<float, 2> jitter() {
    constexpr float positions[8][2] = {{0, -1.f / 6},       {-.25f, 1.f / 6},   {.25f, -7.f / 18},
                                       {-.375f, -1.f / 18}, {.125f, 5.f / 18},  {-.125f, -5.f / 18},
                                       {.375f, 1.f / 18},   {-.4375f, 7.f / 18}};
    if (!enableAA || pass >= views.size() || !views[pass].transport.active())
        return {};
    const auto &j = positions[views[pass].phase % 8];
    return {j[0], j[1]};
}
bool updateProjection(IDirect3DDevice9 *device, std::array<float, 16> &original) {
    if (device != game || failed || deviceLost || !candidate || pass >= views.size())
        return false;
    ComPtr<IDirect3DVertexShader9> shader;
    if (FAILED(device->GetVertexShader(&shader)) || !shader || !projectionShader(shader.Get()) ||
        FAILED(device->GetVertexShaderConstantF(0, original.data(), 4)))
        return false;
    if (!worldDraws)
        camera = original;
    // Reflections and secondary projection matrices do not belong to this camera's history.
    if (original != camera)
        return false;
    ++worldDraws;
    const auto j = jitter();
    if (j[0] == 0 && j[1] == 0)
        return false;
    auto adjusted = original;
    for (unsigned row = 0; row < 4; row++) {
        adjusted[4 * row] += original[4 * row + 3] * (2 * j[0] / width);
        adjusted[4 * row + 1] -= original[4 * row + 3] * (2 * j[1] / height);
    }
    return SUCCEEDED(device->SetVertexShaderConstantF(0, adjusted.data(), 4));
}
HRESULT WINAPI draw(IDirect3DDevice9 *d, D3DPRIMITIVETYPE type, INT base, UINT first, UINT count, UINT start,
                    UINT tris) {
    if (d == game) inspectShadowMap(d);
    std::array<float, 16> saved{};
    bool changed = updateProjection(d, saved);
    NativeShadowDraw shadow(d);
    auto hr = originalDraw(d, type, base, first, count, start, tris);
    if (changed)
        d->SetVertexShaderConstantF(0, saved.data(), 4);
    return hr;
}
HRESULT WINAPI primitive(IDirect3DDevice9 *d, D3DPRIMITIVETYPE type, UINT start, UINT count) {
    if (d == game) inspectShadowMap(d);
    std::array<float, 16> saved{};
    bool changed = updateProjection(d, saved);
    NativeShadowDraw shadow(d);
    auto hr = originalPrimitive(d, type, start, count);
    if (changed)
        d->SetVertexShaderConstantF(0, saved.data(), 4);
    return hr;
}
bool cameraCut(const View &view) {
    if (view.last + 1 != frame)
        return true;
    float diff = 0, scale = 0;
    for (unsigned i = 0; i < 16; i++) {
        diff += std::abs(view.matrix[i] - camera[i]);
        scale += std::abs(view.matrix[i]);
    }
    return diff > std::max(1.f, scale * .18f);
}
HRESULT WINAPI target(IDirect3DDevice9 *d, DWORD slot, IDirect3DSurface9 *next) {
    if (d == game && materialSurface && next == materialSurface.Get())
        materialSurface.Reset();
    if (d != game || slot != 0 || failed || deviceLost)
        return originalTarget(d, slot, next);
    ComPtr<IDirect3DSurface9> back, previous;
    D3DSURFACE_DESC bd{}, nd{};
    const bool ready = next && SUCCEEDED(d->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back)) &&
                       SUCCEEDED(back->GetDesc(&bd)) && SUCCEEDED(next->GetDesc(&nd));
    // Keep scene geometry across the shadow-map pass. Evaluate only when composition returns to the
    // backbuffer.
    if (ready && next == back.Get() && candidate && worldDraws && pass < views.size() &&
        SUCCEEDED(d->GetRenderTarget(0, &previous))) {
        ComPtr<IDirect3DSurface9> depth;
        D3DSURFACE_DESC dd{};
        if (SUCCEEDED(d->GetDepthStencilSurface(&depth)) && SUCCEEDED(depth->GetDesc(&dd)) &&
            dd.Format == static_cast<D3DFORMAT>(MAKEFOURCC('I', 'N', 'T', 'Z')) && dd.Width == width &&
            dd.Height == height) {
            auto &view = views[pass];
            auto j = jitter();
            if (view.transport.render(d, previous.Get(), depth.Get(), worker, camera, j[0], j[1],
                                      cameraCut(view), lights, materialSurface.Get())) {
                selectedView = pass;
                view.matrix = camera;
                view.last = frame;
                view.phase++;
                rendered++;
                if (rendered <= 4 || rendered % 240 == 0)
                    log(enableAA ? "DLAA scene returned" : "native scene returned");
            } else {
                failed = true;
                log("GPU transport failed");
                view.transport.clear();
            }
            ++pass;
            lights.count = 0;
            materialSurface.Reset();
        }
        worldDraws = 0;
    }
    HRESULT hr = originalTarget(d, slot, next);
    if (SUCCEEDED(hr)) {
        const bool backBufferSize = nd.Width == bd.Width && nd.Height == bd.Height;
        const bool gameSize = backgroundWindow && nd.Width == originalWidth && nd.Height == originalHeight;
        candidate = ready && next != back.Get() && (backBufferSize || gameSize) &&
                    nd.Format == D3DFMT_A8R8G8B8;
        if (candidate) {
            width = nd.Width;
            height = nd.Height;
        }
    }
    return hr;
}
void logPresentationError(const char *step, HRESULT hr) {
    char message[128];
    std::snprintf(message, sizeof(message), "frame generation: %s failed (0x%08lx)", step, static_cast<unsigned long>(hr));
    log(message);
}
HRESULT WINAPI present(IDirect3DDevice9 *d, const RECT *a, const RECT *b, HWND w, const RGNDATA *dirty) {
    if (d != game)
        return originalPresent(d, a, b, w, dirty);
    if (deviceLost && FAILED(d->TestCooperativeLevel()))
        return originalPresent(d, a, b, w, dirty);
    deviceLost = false;
    if ((backgroundWindow || borderless) && IsWindow(focusWindow)) w = focusWindow;
    auto submit = [&]() {
        HRESULT projected = S_FALSE;
        if (borderless && IsWindow(focusWindow)) {
            projected = lego_present_window(d,focusWindow);
            if (SUCCEEDED(projected) && !compositionActive) log("DirectComposition presentation active");
            if (FAILED(projected) && (frame <= 10 || frame % 240 == 0))
                logPresentationError("DirectComposition Present",projected);
            compositionActive = SUCCEEDED(projected);
        }
        const HRESULT nativeResult = originalPresent(d,a,b,w,dirty);
        return compositionActive ? projected : nativeResult;
    };
    auto &view = views[selectedView];
    bool generated = false;
    if (enableFG && !fgFailed && !failed && !dirty && view.transport.active() && view.last == frame) {
        ComPtr<IDirect3DSurface9> back;
        if (SUCCEEDED(d->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back))) {
            const auto state = view.transport.generate(d, back.Get());
            generated = state == DlaaView::Presentation::generated;
            if (state == DlaaView::Presentation::unavailable) {
                fgFailed = true;
                log("frame generation unavailable");
            }
        }
    }
    ++frame;
    projectorAttempts = projectorsBound = 0;
    lights.count = 0;
    materialSurface.Reset();
    pass = worldDraws = 0;
    if (!generated) {
        const auto hr = submit();
        deviceLost = hr == D3DERR_DEVICELOST || hr == D3DERR_DEVICENOTRESET;
        if (FAILED(hr) && (frame <= 10 || frame % 240 == 0))
            logPresentationError("window Present",hr);
        return hr;
    }

    // Submit both images before the game starts drawing its next frame.
    HRESULT hr = submit();
    if (FAILED(hr)) {
        deviceLost = hr == D3DERR_DEVICELOST || hr == D3DERR_DEVICENOTRESET;
        logPresentationError("interpolated Present", hr);
        return hr;
    }
    ComPtr<IDirect3DSurface9> next;
    hr = d->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &next);
    if (FAILED(hr)) {
        logPresentationError("GetBackBuffer after Present", hr);
        return hr;
    }
    hr = view.transport.restoreReal(next.Get());
    next.Reset();
    if (FAILED(hr)) {
        fgFailed = true;
        logPresentationError("restore real image", hr);
        return hr;
    }
    hr = submit();
    deviceLost = hr == D3DERR_DEVICELOST || hr == D3DERR_DEVICENOTRESET;
    if (FAILED(hr))
        logPresentationError("real Present", hr);
    else if (hr == S_OK && (++generatedCount <= 4 || generatedCount % 240 == 0))
        log("interpolated and real Present S_OK");
    return hr;
}
bool windowParameters(HWND focus, const D3DPRESENT_PARAMETERS *original,
                      D3DPRESENT_PARAMETERS &adjusted) {
    if ((!borderless && !backgroundWindow) || !original || !IsWindow(focus)) return false;
    adjusted = *original;
    adjusted.hDeviceWindow = focus;
    adjusted.Windowed = TRUE;
    adjusted.FullScreen_RefreshRateInHz = 0;
    adjusted.BackBufferWidth = backgroundWidth;
    adjusted.BackBufferHeight = backgroundHeight;
    // The game renders HUD portraits into the backbuffer before copying them
    // to the atlas. A desktop-selected X8 format loses their transparency.
    adjusted.BackBufferFormat = D3DFMT_A8R8G8B8;
    return true;
}
HRESULT WINAPI reset(IDirect3DDevice9 *d, D3DPRESENT_PARAMETERS *p) {
    if (d == game) {
        clear();
        lego_clear_window_output();
        compositionActive = false;
        failed = fgFailed = false;
    }
    D3DPRESENT_PARAMETERS adjusted{};
    if (d == game && windowParameters(focusWindow, p, adjusted)) {
        auto hr = originalReset(d,&adjusted);
        if (FAILED(hr)) {
            windowParameters(focusWindow,p,adjusted);
            adjusted.BackBufferFormat = D3DFMT_UNKNOWN;
            hr = originalReset(d,&adjusted);
        }
        if (SUCCEEDED(hr)) {
            deviceLost = false;
            *p = adjusted;
            return hr;
        }
        logPresentationError(backgroundWindow ? "windowed reset" : "borderless reset", hr);
        if (backgroundWindow || borderless) {
            deviceLost = true;
            return hr;
        }
    }
    const auto hr = originalReset(d, p);
    if (d == game) deviceLost = FAILED(hr);
    return hr;
}
HRESULT WINAPI create(IDirect3D9 *api, UINT adapter, D3DDEVTYPE type, HWND window, DWORD flags,
                      D3DPRESENT_PARAMETERS *p, IDirect3DDevice9 **out) {
    D3DPRESENT_PARAMETERS adjusted{};
    const bool apply = windowParameters(window, p, adjusted);
    if (!game && p) {
        originalWidth = p->BackBufferWidth;
        originalHeight = p->BackBufferHeight;
    }

    auto hr = originalCreate(api,adapter,type,window,flags,apply ? &adjusted : p,out);
    if (apply && FAILED(hr)) {
        windowParameters(window,p,adjusted);
        adjusted.BackBufferFormat = D3DFMT_UNKNOWN;
        hr = originalCreate(api,adapter,type,window,flags,&adjusted,out);
    }
    if (apply && FAILED(hr)) {
        logPresentationError(backgroundWindow ? "windowed CreateDevice" : "borderless CreateDevice", hr);
        if (backgroundWindow || borderless) return hr;
        hr = originalCreate(api, adapter, type, window, flags, p, out);
    } else if (apply) {
        *p = adjusted;
        log(borderless ? "windowed device created for borderless display" :
                         "forced windowed CreateDevice succeeded");
    }
    if (SUCCEEDED(hr) && out && *out && !game) {
        ComPtr<IDirect3DDevice9On12> interop;
        if (FAILED((*out)->QueryInterface(IID_PPV_ARGS(&interop))))
            return hr;
        game = *out;
        focusWindow = window;
        if (windowSystemKeys && IsWindow(window) && GetWindowThreadProcessId(window,nullptr) == GetCurrentThreadId()) {
            const bool fitMonitor = borderless && fitBorderlessMessage;
            if (SetWindowSubclass(window,gameWindow,1,fitMonitor) && fitMonitor)
                PostMessageW(window,fitBorderlessMessage,0,0);
        }
        if (!enableAA && !enableDXR && !enableColor && !softenNativeShadows) {
            hook(game, 16, reset, originalReset);
            return hr;
        }
        failed = !(hook(game, 16, reset, originalReset) && hook(game, 17, present, originalPresent) &&
                   hook(game, 37, target, originalTarget) &&
                   hook(game, 81, primitive, originalPrimitive) && hook(game, 82, draw, originalDraw));
        log(failed ? "Device hook failed" : "D3D9On12 scene hooks installed");
    }
    return hr;
}
} // namespace
extern "C" __declspec(dllexport) BOOL __cdecl lego_graphics_attach(IDirect3D9 *api, LPCWSTR path) {
    if (!api || !path || !*path)
        return FALSE;
    wchar_t exe[MAX_PATH];
    DWORD length = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    if (!length || length >= MAX_PATH) return FALSE;
    gameDirectory = std::filesystem::path(exe).parent_path();
    worker = path;
    traceNativeShadows = GetEnvironmentVariableW(L"LEGO_TRACE_NATIVE_SHADOWS",nullptr,0) != 0;

    borderless = lego::graphicsSettings::get(L"Borderless", 0) != 0;
    wchar_t background[4]{};
    const bool capture = GetEnvironmentVariableW(L"CLONEWARS_BACKGROUND_CAPTURE",background,4) == 1 &&
                         background[0] == L'1';
    windowSystemKeys = !capture;
    if (windowSystemKeys && borderless)
        fitBorderlessMessage = RegisterWindowMessageW(L"LEGO Enhanced Fit Borderless Window");
    if (windowSystemKeys && enableWindowsKey()) log("Windows key enabled for the native keyboard device");
    backgroundWindow = capture ||
                       (!borderless && lego::graphicsSettings::display(L"Windowed", 0) == 1);
    if (backgroundWindow || borderless) {
        backgroundWidth = std::clamp(lego::graphicsSettings::display(L"Width", 960),320u,7680u);
        backgroundHeight = std::clamp(lego::graphicsSettings::display(L"Height", 540),200u,4320u);
    }
    if constexpr (lego::rayTracingAvailable) {
        enhanceShadows = lego::graphicsSettings::get(L"RayTracedContactShadows", 0) != 0;
        enableSpotlights = lego::graphicsSettings::get(L"RayTracedSpotlights", 0) != 0;
        if (enableSpotlights) {
            projectorLimit = (std::min)(lego::graphicsSettings::get(L"RayTracedNativeProjectors", 0),
                                        lego::maxNativeProjectors);
            if (!projectorLimit && GetEnvironmentVariableW(L"LEGO_DXR_NATIVE_PROJECTOR",nullptr,0))
                projectorLimit = 1;
        }
        materialReflections = lego::graphicsSettings::get(L"RayTracedReflections", 0) != 0;
        enableDXR = enhanceShadows || enableSpotlights ||
                    lego::graphicsSettings::get(L"RayTracedBounce", 0) != 0 ||
                    materialReflections;
    }
    enableColor = static_cast<int>(lego::graphicsSettings::get(L"ColorGrade", 0)) > 0;
    softenNativeShadows = lego::graphicsSettings::get(L"SoftNativeShadows", 1) != 0;
    enableAA = lego::graphicsSettings::get(L"Mode", 0)==lego::graphicsSettings::dlaa;
    enableFG = enableAA && lego::graphicsSettings::get(L"FrameGeneration", 0) == 2;
    return hook(api, 16, create, originalCreate);
}

LEGO_MOD_DEFINE_WITH_MENU_V1({{LEGO_MOD_DESCRIPTOR_V1_MAGIC, sizeof(LegoModDescriptorWithMenuV1), 1, 1, LEGO_MOD_GRAPHICS, LEGO_MOD_GRAPHICS_EVENTS, 0, "visual-enhancements", "0.1.0", "", "", ""}, "lego-graphics-menu.dll"});
