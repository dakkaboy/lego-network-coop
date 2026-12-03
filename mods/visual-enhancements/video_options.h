#include "../graphics_settings.h"
#pragma once
#include <filesystem>
#include <cstdio>
#include <cstring>

namespace videoOptions {
using Caption = uintptr_t (__thiscall *)(void *, const char *);
using Row = void (__cdecl *)(void *, const char *, unsigned);
static Caption caption;
static Row row;
static bool enabled, keyDown;

static void label(char (&buffer)[256], const char *resolution) {
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    const bool down = pid == GetCurrentProcessId() && (GetAsyncKeyState(VK_F11) & 0x8000);
    if (down && !keyDown && lego::graphicsSettings::set(L"Borderless", enabled ? 0 : 1))
        enabled = !enabled;
    keyDown = down;
    std::snprintf(buffer, sizeof(buffer), "%s   F11: %s (restart)", resolution, enabled ? "Borderless" : "Game default");
}
static uintptr_t __fastcall captionWithMode(void *widget, void *, const char *text) {
    char buffer[256];
    label(buffer, text);
    return caption(widget, buffer);
}
static void __cdecl rowWithMode(void *widget, const char *text, unsigned alpha) {
    char buffer[256];
    label(buffer, text);
    row(widget, buffer, alpha);
}
template <typename F, typename G>
static void redirect(uintptr_t call, uintptr_t target, F &original, G replacement) {
    auto site = reinterpret_cast<unsigned char *>(call);
    int32_t displacement;
    std::memcpy(&displacement, site+1, 4);
    if (*site != 0xe8 || call+5+displacement != target) return;
    DWORD protection;
    if (!VirtualProtect(site,5,PAGE_EXECUTE_READWRITE,&protection)) return;
    original = reinterpret_cast<F>(target);
    displacement = static_cast<int32_t>(reinterpret_cast<uintptr_t>(replacement)-call-5);
    std::memcpy(site+1,&displacement,4);
    FlushInstructionCache(GetCurrentProcess(),site,5);
    VirtualProtect(site,5,protection,&protection);
}
static void install() {
    wchar_t exe[MAX_PATH];
    const auto len=GetModuleFileNameW(nullptr,exe,MAX_PATH);
    if (!len || len>=MAX_PATH || reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr))!=0x400000) return;
    enabled=lego::graphicsSettings::get(L"Borderless", 0)!=0;
    redirect(0x75644b,0x7679a0,caption,captionWithMode);
    redirect(0x6b5146,0x6b2720,row,rowWithMode);
}
}
