# Enhanced for LEGO Star Wars III

Build the game-side DLLs with Visual Studio for Win32. Set `LEGO_CORE_INCLUDE_DIR` to the `include` directory of a LEGO Core checkout with `lego_menu_init_v2`.

```powershell
cmake -S mods/dlss/transport -B build/enhanced-win32 -A Win32 -DLEGO_CORE_INCLUDE_DIR=C:/path/to/lego-core/include
cmake --build build/enhanced-win32 --config Release
```

Build the worker in a separate x64 build. It requires the NVIDIA DLSS SDK and `dxc` from the Windows SDK.

```powershell
cmake -S mods/dlss -B build/enhanced-x64 -A x64 -DNGX_SDK=C:/path/to/dlss-sdk
cmake --build build/enhanced-x64 --config Release --target lego-dlaa-gpu
```

With LEGO Core installed, place `lego-scene-transport.dll`, `lego-graphics-menu.dll`, `lego-dlaa-gpu.exe`, `nvngx_dlss.dll`, and `nvngx_dlssg.dll` together in `mods/visual-enhancements` beside the game. Change graphics options in the game menu. The core records the load result in `lego-core-status.log` beside the executable.
