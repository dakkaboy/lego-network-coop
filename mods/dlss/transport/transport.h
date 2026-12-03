#pragma once
#include <windows.h>
#include <d3d9.h>
#include <d3d12.h>

extern "C" HRESULT __cdecl lego_share_surface(IDirect3DDevice9 *, IDirect3DSurface9 *, LPCWSTR, void **,
                                              LUID *, D3D12_SUBRESOURCE_FOOTPRINT *);
extern "C" HRESULT __cdecl lego_refresh_surface(void *, IDirect3DSurface9 *);
extern "C" HRESULT __cdecl lego_queue_surface(void *, IDirect3DSurface9 *, LPCWSTR, UINT64 *);
extern "C" HRESULT __cdecl lego_queue_restore(void *, IDirect3DSurface9 *, UINT64);
HRESULT lego_share_restore_fence(void *, LPCWSTR);
HRESULT lego_finish_surface(void *);
extern "C" HRESULT __cdecl lego_restore_surface(void *, IDirect3DSurface9 *);
extern "C" void __cdecl lego_close_surface(void *);

HRESULT lego_present_window(IDirect3DDevice9 *, HWND);
void lego_clear_window_output();
