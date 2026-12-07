#include <windows.h>
#include <array>
#include <d3d9.h>
#include <wrl/client.h>
#include "video_options.h"
#include "raw_textures.h"
#include "../../lego-core/lego_mod.h"

namespace {
using Microsoft::WRL::ComPtr;
using Bind = HRESULT (WINAPI *)(IDirect3DDevice9 *, DWORD, IDirect3DBaseTexture9 *);
Bind bindTexture;
using Sampler = HRESULT (WINAPI *)(IDirect3DDevice9 *, DWORD, D3DSAMPLERSTATETYPE, DWORD);
Sampler setSampler;
using Viewport = HRESULT (WINAPI *)(IDirect3DDevice9 *, const D3DVIEWPORT9 *);
using Stretch = HRESULT (WINAPI *)(IDirect3DDevice9 *, IDirect3DSurface9 *, const RECT *,
                                   IDirect3DSurface9 *, const RECT *, D3DTEXTUREFILTERTYPE);
Viewport setViewport;
Stretch stretch;
IDirect3DDevice9 *qualityDevice;
DWORD anisotropy = 1;

constexpr LONG portraitTile = 128;
const GUID highResolutionAtlas = {0x8dbcd9ed,0xe564,0x4bd4,{0x8e,0xaa,0x81,0xd3,0x0d,0x62,0x38,0xbd}};
IDirect3DSurface9 *portraitSource;
IDirect3DBaseTexture9 *portraitAtlas;
unsigned enlargedTiles;

bool isPortraitTile(LONG x, LONG y, LONG width, LONG height) {
    return (x==0 || x==portraitTile) && y==0 && width==portraitTile && height==portraitTile;
}

HRESULT WINAPI viewport(IDirect3DDevice9 *device,const D3DVIEWPORT9 *bounds) {
    if (!portraitSource || !bounds ||
        !isPortraitTile(bounds->X,bounds->Y,bounds->Width,bounds->Height))
        return setViewport(device,bounds);
    ComPtr<IDirect3DSurface9> target;
    if (FAILED(device->GetRenderTarget(0,&target)) || target.Get()!=portraitSource)
        return setViewport(device,bounds);
    auto larger = *bounds;
    larger.X*=2;
    larger.Width*=2;
    larger.Height*=2;
    const auto result = setViewport(device,&larger);
    if (FAILED(result)) return setViewport(device,bounds);
    enlargedTiles |= 1u << (bounds->X/portraitTile);
    return result;
}

bool copyLargePortrait(IDirect3DDevice9 *device,IDirect3DSurface9 *source,IDirect3DSurface9 *atlas,
                       const RECT &largeTile) {
    ComPtr<IDirect3DTexture9> native, spare;
    if (FAILED(atlas->GetContainer(IID_PPV_ARGS(&native)))) return false;
    ComPtr<IDirect3DSurface9> surface;
    DWORD size=sizeof(void *);
    if (FAILED(native->GetPrivateData(highResolutionAtlas,spare.GetAddressOf(),&size))) {
        if (FAILED(device->CreateTexture(2048,1024,1,D3DUSAGE_RENDERTARGET,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&spare,nullptr)) ||
            FAILED(spare->GetSurfaceLevel(0,&surface)) ||
            FAILED(stretch(device,atlas,nullptr,surface.Get(),nullptr,D3DTEXF_LINEAR)) ||
            FAILED(native->SetPrivateData(highResolutionAtlas,spare.Get(),sizeof(IUnknown *),D3DSPD_IUNKNOWN)))
            return false;
    } else if (FAILED(spare->GetSurfaceLevel(0,&surface))) return false;
    if (FAILED(stretch(device,source,&largeTile,surface.Get(),&largeTile,D3DTEXF_NONE))) return false;
    portraitAtlas=native.Get();
    return true;
}

HRESULT WINAPI copy(IDirect3DDevice9 *device,IDirect3DSurface9 *source,const RECT *from,
                    IDirect3DSurface9 *atlas,const RECT *to,D3DTEXTUREFILTERTYPE filter) {
    if (!source || !atlas || !from || !to || !EqualRect(from,to) ||
        !isPortraitTile(from->left,from->top,from->right-from->left,from->bottom-from->top))
        return stretch(device,source,from,atlas,to,filter);
    D3DSURFACE_DESC src{}, dst{};
    if (FAILED(source->GetDesc(&src)) || FAILED(atlas->GetDesc(&dst)) || dst.Width!=1024 || dst.Height!=512 ||
        src.Width<4*portraitTile || src.Height<2*portraitTile ||
        src.Format!=D3DFMT_A8R8G8B8 || dst.Format!=D3DFMT_A8R8G8B8)
        return stretch(device,source,from,atlas,to,filter);
    if (source!=portraitSource) {
        portraitSource=source;
        portraitAtlas=nullptr;
        enlargedTiles=0;
    }
    const unsigned bit=1u << (from->left/portraitTile);
    if (!(enlargedTiles & bit)) {
        portraitAtlas=nullptr;
        return stretch(device,source,from,atlas,to,filter);
    }
    enlargedTiles &= ~bit;
    const RECT large{from->left*2,0,from->right*2,2*portraitTile};
    const auto result=stretch(device,source,&large,atlas,to,D3DTEXF_LINEAR);
    if (FAILED(result)) {
        portraitAtlas=nullptr;
        return stretch(device,source,from,atlas,to,filter);
    }
    if (!copyLargePortrait(device,source,atlas,large)) portraitAtlas=nullptr;
    return result;
}

struct TextureStage {
    DWORD minFilter = D3DTEXF_NONE;
    bool tracksFilter = false;
    bool anisotropicTexture = false;
};
std::array<TextureStage, 16> textureStages;

HRESULT applyMinFilter(IDirect3DDevice9 *device, DWORD stage, DWORD requested) {
    if (textureStages[stage].anisotropicTexture && requested == D3DTEXF_LINEAR) {
        setSampler(device, stage, D3DSAMP_MAXANISOTROPY, anisotropy);
        const auto result = setSampler(device, stage, D3DSAMP_MINFILTER, D3DTEXF_ANISOTROPIC);
        if (SUCCEEDED(result)) return result;
    }
    return setSampler(device, stage, D3DSAMP_MINFILTER, requested);
}

bool supportsTextureFiltering(IDirect3DBaseTexture9 *texture) {
    if (!texture || texture->GetType() != D3DRTYPE_TEXTURE || texture->GetLevelCount() < 2)
        return false;
    D3DSURFACE_DESC desc{};
    return SUCCEEDED(static_cast<IDirect3DTexture9 *>(texture)->GetLevelDesc(0, &desc)) &&
           !(desc.Usage & (D3DUSAGE_RENDERTARGET | D3DUSAGE_DEPTHSTENCIL));
}

HRESULT WINAPI sampler(IDirect3DDevice9 *d, DWORD stage, D3DSAMPLERSTATETYPE state, DWORD value) {
    if (d == qualityDevice && stage < 16 && anisotropy > 1) {
        if (state == D3DSAMP_MAXANISOTROPY && value >= 1 && value <= anisotropy)
            return setSampler(d,stage,state,anisotropy);
        if (state == D3DSAMP_MINFILTER) {
            const auto result = applyMinFilter(d, stage, value);
            if (SUCCEEDED(result)) {
                textureStages[stage].minFilter = value;
                textureStages[stage].tracksFilter = true;
            }
            return result;
        }
        if (state == D3DSAMP_MAGFILTER && value == D3DTEXF_ANISOTROPIC)
            setSampler(d,stage,D3DSAMP_MAXANISOTROPY,anisotropy);
    }
    return setSampler(d,stage,state,value);
}

HRESULT WINAPI bind(IDirect3DDevice9 *d, DWORD stage, IDirect3DBaseTexture9 *tex) {
    ComPtr<IDirect3DTexture9> replacement;
    DWORD bytes = sizeof(void *);
    if (tex && tex==portraitAtlas) {
        tex->GetPrivateData(highResolutionAtlas,replacement.GetAddressOf(),&bytes);
    } else if (rawTextures::upload && tex) {
        replacement=rawTextures::replacement(d,tex);
    }
    const auto result = bindTexture(d, stage, replacement ? replacement.Get() : tex);
    if (FAILED(result) || d != qualityDevice || stage >= textureStages.size() || anisotropy <= 1)
        return result;

    auto &state = textureStages[stage];
    const bool eligible = supportsTextureFiltering(tex);
    if (eligible != state.anisotropicTexture) {
        if (!state.tracksFilter) {
            if (FAILED(d->GetSamplerState(stage, D3DSAMP_MINFILTER, &state.minFilter)))
                return result;
            state.tracksFilter = true;
        }
        state.anisotropicTexture = eligible;
        applyMinFilter(d, stage, state.minFilter);
    }
    return result;
}
void install(IDirect3DDevice9 *device) {
    auto table = *reinterpret_cast<void ***>(device);
    if (bindTexture && table[65] != reinterpret_cast<void *>(bind)) return;
    qualityDevice = device;
    anisotropy = 1;
    D3DCAPS9 caps{};
    if (SUCCEEDED(device->GetDeviceCaps(&caps)) &&
        (caps.TextureFilterCaps & D3DPTFILTERCAPS_MINFANISOTROPIC)) {
        anisotropy = caps.MaxAnisotropy < 16 ? caps.MaxAnisotropy : 16;
    }
    if (bindTexture) return;
    videoOptions::install();
    DWORD protection;
    const SIZE_T bytes = 39 * sizeof(void *);
    if (!VirtualProtect(table+31,bytes,PAGE_READWRITE,&protection)) return;
    rawTextures::install(table);
    stretch = reinterpret_cast<Stretch>(table[34]);
    setViewport = reinterpret_cast<Viewport>(table[47]);
    setSampler = reinterpret_cast<Sampler>(table[69]);
    bindTexture = reinterpret_cast<Bind>(table[65]);
    InterlockedExchangePointer(table+69,reinterpret_cast<void *>(sampler));
    InterlockedExchangePointer(table+65,reinterpret_cast<void *>(bind));
    InterlockedExchangePointer(table+34,reinterpret_cast<void *>(copy));
    InterlockedExchangePointer(table+47,reinterpret_cast<void *>(viewport));
    VirtualProtect(table+31,bytes,protection,&protection);
}
}
uint32_t __cdecl lego_mod_init_v1(const LegoApiV1 *) { return LEGO_DEVICE_CREATED | LEGO_DEVICE_RESET; }
int __cdecl lego_mod_event_v1(uint32_t event, uintptr_t value, const LegoMessage *) {
    textureStages = {};
    portraitSource = nullptr;
    portraitAtlas = nullptr;
    enlargedTiles = 0;
    if (event == LEGO_DEVICE_CREATED && value) install(reinterpret_cast<IDirect3DDevice9 *>(value));
    return 0;
}
