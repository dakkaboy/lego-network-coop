#pragma once

#include <windows.h>
#include <cstdint>
#pragma comment(lib, "Advapi32.lib")

namespace lego::graphicsSettings {
inline constexpr wchar_t key[] = L"Software\\LEGO Core\\Star Wars III\\Graphics";
enum Mode : DWORD { off, dlaa, quality, balanced, performance };

inline DWORD read(const wchar_t *subkey, const wchar_t *name, DWORD fallback) {
    DWORD value{};
    DWORD size = sizeof(value);
    return RegGetValueW(HKEY_CURRENT_USER, subkey, name, RRF_RT_REG_DWORD, nullptr, &value, &size) == ERROR_SUCCESS
        ? value : fallback;
}

inline std::uint32_t get(const wchar_t *name, DWORD fallback) {
    return read(key, name, fallback);
}

inline std::uint32_t display(const wchar_t *name, DWORD fallback) {
    return read(L"Software\\LEGO Core\\Star Wars III\\Display", name, fallback);
}

inline bool set(const wchar_t *name, DWORD value) {
    return RegSetKeyValueW(HKEY_CURRENT_USER, key, name, REG_DWORD, &value, sizeof(value)) == ERROR_SUCCESS;
}
}
