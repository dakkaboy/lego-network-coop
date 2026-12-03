#include "../graphics_settings.h"
#pragma once
#include <algorithm>
#include <cstdint>

namespace rawTextures {
using Microsoft::WRL::ComPtr;
using Upload = HRESULT (WINAPI *)(IDirect3DDevice9 *, IDirect3DBaseTexture9 *, IDirect3DBaseTexture9 *);
using Convert = HRESULT (WINAPI *)(IDirect3DSurface9 *,const PALETTEENTRY *,const RECT *,
                                    IDirect3DSurface9 *,const PALETTEENTRY *,const RECT *,DWORD,D3DCOLOR);
static Upload upload;
static Convert convert;
static bool uncompressed;
static bool hudTextContrast;
static const GUID rawCopy={0x802655d6,0xc3ca,0x443a,{0xa1,0x12,0x8c,0x43,0x51,0xca,0xc2,0xa9}};
static const GUID checkedFont={0xca517686,0xe89a,0x4c0f,{0xb7,0x41,0x7d,0x18,0xc5,0xa4,0xb6,0x42}};
static const GUID hudFontCopy={0xf2cff9d0,0x805a,0x4db7,{0x8b,0x1e,0x11,0xf2,0x78,0x36,0x39,0x74}};

static bool gameplayActive() {
    // The title frontend uses phase 13 and the loaded world uses phase 14.
    __try {
        const auto root=*reinterpret_cast<const uintptr_t *>(0xfb2e60);
        return root && *reinterpret_cast<const uint32_t *>(root+0x1b78)==14;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static bool isFontAtlas(IDirect3DTexture9 *texture, UINT height) {
    D3DLOCKED_RECT locked{};
    if (FAILED(texture->LockRect(0,&locked,nullptr,D3DLOCK_READONLY))) return false;
    constexpr unsigned rowBytes = 512*4;
    uint64_t hash = 0xcbf29ce484222325ULL;
    if (locked.Pitch >= static_cast<INT>(rowBytes)) {
        const auto *pixels = static_cast<const uint8_t *>(locked.pBits);
        for (unsigned y=0;y<height/4;++y)
            for (unsigned x=0;x<rowBytes;++x)
                hash=(hash^pixels[y*locked.Pitch+x])*0x100000001b3ULL;
    }
    texture->UnlockRect(0);
    // The main, Russian/Polish and common font atlases in the PC archives.
    return hash==0x64529af17d6fa451ULL || hash==0x91a0e7b85d5146bfULL || hash==0xba5ceb9295755b60ULL;
}

static bool strengthenFontOutline(IDirect3DSurface9 *surface, UINT width, UINT height) {
    D3DLOCKED_RECT locked{};
    if (FAILED(surface->LockRect(&locked,nullptr,0))) return false;
    for (UINT y=0;y<height;++y) {
        auto *row=static_cast<uint8_t *>(locked.pBits)+y*locked.Pitch;
        for (UINT x=0;x<width;++x) {
            auto *pixel=row+4*x;
            if (!pixel[3]) continue;
            // The font stores a dark outline and light glyph in RGB with shared alpha coverage.
            const unsigned lightness=std::max({pixel[0],pixel[1],pixel[2]});
            if (lightness>=128) continue;
            for (unsigned channel=0;channel<3;++channel) {
                const int value=(static_cast<int>(pixel[channel])-128)*3/2+128;
                pixel[channel]=static_cast<uint8_t>(std::max(0,value));
            }
            const unsigned alpha=pixel[3];
            pixel[3]=static_cast<uint8_t>(alpha+alpha*(255-alpha)/(3*255));
        }
    }
    return SUCCEEDED(surface->UnlockRect());
}

static ComPtr<IDirect3DTexture9> expandedCopy(IDirect3DDevice9 *device, IDirect3DTexture9 *original,
                                               const D3DSURFACE_DESC &desc, bool font, bool contrast = false) {
    const UINT width=desc.Width*(font ? 2 : 1), height=desc.Height*(font ? 2 : 1);
    const UINT levels=original->GetLevelCount()+(font && original->GetLevelCount()>1 ? 1 : 0);
    ComPtr<IDirect3DTexture9> staging, raw;
    if (FAILED(device->CreateTexture(width,height,levels,0,D3DFMT_A8R8G8B8,D3DPOOL_SYSTEMMEM,&staging,nullptr))) return {};
    for (UINT level=0;level<levels;++level) {
        ComPtr<IDirect3DSurface9> in,out;
        // Read the finished destination so partial/dirty uploads preserve existing texels.
        const UINT sourceLevel = font && level ? level-1 : level;
        const DWORD filter = font && level==0 ? 4 : 1; // D3DX_FILTER_TRIANGLE / NONE
        if (FAILED(original->GetSurfaceLevel(sourceLevel,&in)) || FAILED(staging->GetSurfaceLevel(level,&out)) ||
            FAILED(convert(out.Get(),nullptr,nullptr,in.Get(),nullptr,nullptr,filter,0))) return {};
        if (contrast &&
            !strengthenFontOutline(out.Get(),std::max(1u,width>>level),std::max(1u,height>>level))) return {};
    }
    if (FAILED(device->CreateTexture(width,height,levels,0,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&raw,nullptr)) ||
        FAILED(upload(device,staging.Get(),raw.Get()))) return {};
    return raw;
}

static ComPtr<IDirect3DTexture9> replacement(IDirect3DDevice9 *device, IDirect3DBaseTexture9 *source) {
    ComPtr<IDirect3DTexture9> raw;
    DWORD size=sizeof(IUnknown *);
    source->GetPrivateData(rawCopy,raw.GetAddressOf(),&size);
    if (source->GetType()!=D3DRTYPE_TEXTURE || source->GetLevelCount()<10) return raw;
    auto texture=static_cast<IDirect3DTexture9 *>(source);
    DWORD knownFont{};
    size=sizeof(knownFont);
    const bool checked=SUCCEEDED(texture->GetPrivateData(checkedFont,&knownFont,&size));
    if ((checked && !knownFont) || (!checked && raw)) return raw;
    D3DSURFACE_DESC desc{};
    if (FAILED(texture->GetLevelDesc(0,&desc)) || desc.Pool!=D3DPOOL_MANAGED || desc.Format!=D3DFMT_DXT5 ||
        desc.Width!=512 || (desc.Height!=1024 && desc.Height!=512)) return raw;
    if (!checked) {
        knownFont=isFontAtlas(texture,desc.Height);
        texture->SetPrivateData(checkedFont,&knownFont,sizeof(knownFont),0);
        if (!knownFont) return raw;
    }
    const bool contrast=hudTextContrast && gameplayActive();
    if (!contrast && raw) return raw;
    const GUID &key=contrast ? hudFontCopy : rawCopy;
    ComPtr<IDirect3DTexture9> font;
    size=sizeof(IUnknown *);
    if (contrast && SUCCEEDED(texture->GetPrivateData(key,font.GetAddressOf(),&size))) return font;
    font=expandedCopy(device,texture,desc,true,contrast);
    if (!font || FAILED(texture->SetPrivateData(key,font.Get(),sizeof(IUnknown *),D3DSPD_IUNKNOWN))) return raw;
    return font;
}

static HRESULT WINAPI update(IDirect3DDevice9 *device, IDirect3DBaseTexture9 *src, IDirect3DBaseTexture9 *dst) {
    HRESULT hr=upload(device,src,dst);
    if (!uncompressed || FAILED(hr) || !dst || dst->GetType()!=D3DRTYPE_TEXTURE) return hr;
    auto original=static_cast<IDirect3DTexture9 *>(dst);
    D3DSURFACE_DESC desc{};
    if (FAILED(original->GetLevelDesc(0,&desc)) || desc.Usage ||
        (desc.Format!=D3DFMT_DXT1 && desc.Format!=D3DFMT_DXT3 && desc.Format!=D3DFMT_DXT5)) return hr;
    original->FreePrivateData(rawCopy);
    auto raw=expandedCopy(device,original,desc,false);
    if (raw) original->SetPrivateData(rawCopy,raw.Get(),sizeof(IUnknown *),D3DSPD_IUNKNOWN);
    return hr;
}
static void install(void **table) {
    uncompressed = lego::graphicsSettings::get(L"UncompressedTextures", 0) != 0;
    hudTextContrast = lego::graphicsSettings::get(L"HudTextContrast", 1) != 0;
    auto library=LoadLibraryExW(L"d3dx9_43.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!library) return;
    convert=reinterpret_cast<Convert>(GetProcAddress(library,"D3DXLoadSurfaceFromSurface"));
    if (!convert) { FreeLibrary(library); return; }
    upload=reinterpret_cast<Upload>(table[31]);
    if (uncompressed) InterlockedExchangePointer(table+31,reinterpret_cast<void *>(update));
}
}
