# LEGO Core

The x86 D3D9 entry point is in `src/d3d9.zig`. The current game adapter supports LEGO Star Wars III: The Clone Wars. Use Zig 0.17.1 and Visual Studio 2022 with the Windows SDK and the x86/x64 C++ tools. A local checkout of the NVIDIA DLSS SDK supplies the x64 NGX library, headers and runtime DLLs.

```powershell
.\lego-core\build.ps1 -NgxSdk D:\Dev\tools\DLSS
```

The build produces a local installation zip. It includes the game adapter, multiplayer DLL, x86 scene transport, x64 graphics worker. To reuse an already validated multiplayer DLL, pass its absolute path with `-MultiplayerDll`. Installation instructions are in `install.txt`.

## Settings

Open Graphics in the game menu. Changes are saved to lego-core.ini beside the game. Settings take effect at the next launch. At startup the core scans mods/*/mod.ini. Each mod folder contains its x86 entry DLL and its dependencies. The [Mod] section names the DLL with Library=filename.dll. Type defaults to Native for mods that initialize when loaded. The bundled Multiplayer and Graphics types use the game adapter and graphics settings respectively.

| Section | Key | Values |
| --- | --- | --- |
| Mods | Multiplayer | 1 (default), 0 |
| Graphics | Mode | Off (game default), DLAA (native resolution) |
| Graphics | FrameGeneration | 0 (default), 2 (one interpolated frame per eligible rendered frame with DLAA) |

The standalone D3D11 test worker also accepts Quality, Balanced and Performance. The game adapter currently uses native-resolution DLAA.

## Render path

DLAA selects D3D9On12. The adapter tracks full-resolution world targets and vertex shaders that declare the game's view-projection matrix. It jitters eligible geometry and processes the scene before HUD composition. Each world view keeps its own temporal history. The x86 transport copies the BGRA color and INTZ depth plane to shared D3D12 buffers on the game's adapter. Only input parameters and completion messages cross the pipe. The x64 worker computes camera motion from depth and consecutive view-projection matrices, evaluates NGX, preserves the original alpha and writes the result back on the GPU. Per-object and skinned motion vectors are not implemented.

With frame generation enabled the worker evaluates NGX on the completed frame and the corresponding HUD-less scene. The native Present submits the interpolation. The game-side transport saves the pending real frame and submits it between scenes on the following tick. It preserves any partially drawn backbuffer around the extra Present. On cuts or when no eligible scene has been rendered the native path can submit only the real frame. Device reset releases the shared surfaces and history. Graphics logs count successful submissions. Hidden-window tests measure submission intervals, not display scanout.

## Native mod API v1

A native x86 DLL exports the two C functions in `lego_mod.h` with undecorated names. Declare the mod under [Mod] in mod.ini with Id, Version, Api=1, and Library. Enabled=0 skips loading. Older manifests default to API 1. Native libraries without either callback use their existing DLL initialization.

Return an event mask from lego_mod_init_v1. Ready fires once after discovery. Simulation tick fires after the native update in solo mode or through the bundled multiplayer adapter. Older multiplayer builds do not forward this event. Present samples the current level and simulation clock before presentation. Leave/enter report observed level ID changes; a reload of the same ID between samples can be missed. Reset fires after a successful reset of the primary device.

For communication between mods, use a namespaced topic and agree on a payload version and byte layout. A subscriber to LEGO_MESSAGE may read or edit the supplied bytes synchronously and return 1 to consume the message. Higher Priority values run first, then folder names in UTF-16 lexical order. Callbacks run on the calling thread. Copy any data you need after return. Native modules share the game process. The loader status in lego-core-status.ini describes the last completed discovery pass and reports DLL loading separately from graphics runtime diagnostics.

### Dependencies and exclusive hooks

In [Mod], Requires accepts comma-separated IDs. Use id@version for an exact version string. Conflicts lists incompatible mod IDs. ExclusiveHooks lists agreed names of exclusive hook sites. Matching is case-sensitive. Both enabled participants in a declared conflict are blocked. A dependent DLL loads only after its prerequisites successfully load. The startup report lists failed prerequisites in lego-core-status.ini. Undeclared native hooks cannot be diagnosed from a manifest.

### Authoritative input filter

LEGO_BEFORE_PLAYER_INPUT fires on the co-op host for each player when the first world update takes input for a synchronized frame. Interpret message->bytes as LegoPlayerInput after checking its size. Clear a button in both held and pressed to suppress it; the four analog axes use 128 as neutral. The host applies the filtered input locally and sends it through the existing frame protocol. The guest consumes the host result. This event requires the updated multiplayer adapter.

### Binary compatibility check

Run lego-core/tests/test-compat.ps1 to exercise registration, message mutation and tick delivery using a frozen Win32 v1 fixture. The script reuses the saved fixture DLL on later runs. Use -BaselineDll to select an archived copy of that fixture.

### In-game menu pages

Set MenuLibrary in [Mod] to a Win32 DLL in the same mod folder. Export lego_menu_init_v1 from lego_menu.h and register your page callbacks during initialization. The manifest Id identifies the mod. A callback supplies the localized page title and up to five controls. Return a null label to hide a control. On activation, update the value or run the action and return its current label. The game handles navigation and Back. Several registered pages share a Mods directory in the title menu. A single page appears under its own name. The graphics settings page stays available when DLAA is off; changes take effect after restarting the game.
