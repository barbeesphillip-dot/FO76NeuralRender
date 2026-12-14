# FO76 Neural Render (v0.1.0, Stage 1)

A DLSS addon for Fallout 76, built toward DLSS 5 neural rendering, that never conflicts with xScal, ZFE or SFE.

## What this version does

Stage 1 is the foundation. It doesn't change the picture yet:

- Loads as `d3d11.dll`, so xScal's `dxgi.dll` is never replaced or touched. Every hook chains to whatever was installed before it.
- Doesn't patch the game's code or memory. It only watches Direct3D calls.
- Starts NVIDIA Streamline and writes to the log whether this PC supports **DLSS Super Resolution/DLAA** and **DLSS 5 neural rendering**.
- Press **F9** in game to record one frame's render passes. The report shows the depth buffer, the motion vectors and where the HUD starts drawing, which are the inputs DLSS needs.

Stage 2 uses those frame captures to feed DLSS/DLAA. Stage 3 switches on DLSS 5 once NVIDIA ships its plugin in the public Streamline SDK.

## Install with Fallout 76 Quick Configuration

1. Get `FO76NeuralRender-0.1.0.zip` (see *Building* below).
2. In Quick Configuration, open the mod manager and add the zip as a new mod.
3. In that mod's details, set the install method to **Loose files** and the root directory to **`.`** (a single dot). The dot puts the files next to `Fallout76.exe` instead of in `Data`.
4. Deploy.

The zip contains:

```
d3d11.dll                       -> next to Fallout76.exe (xScal's dxgi.dll stays as is)
FO76NeuralRender\FO76NeuralRender.ini
FO76NeuralRender\sl.*.dll, nvngx_dlss.dll   (NVIDIA Streamline runtime)
FO76NeuralRender\logs\
```

To remove it, disable or uninstall it in Quick Configuration, or set `Enabled=0` in the ini.

**ReShade users:** ReShade is often installed as `d3d11.dll` too. See `ChainLoad` in the ini. That path is experimental.

## After your first run, send these back

- `FO76NeuralRender\logs\FO76NeuralRender.log`: shows the GPU, DLSS support and which dxgi.dll is in use.
- `FO76NeuralRender\logs\frame_capture_01.txt`: press F9 once while standing outdoors with the HUD visible.

## Building (no Visual Studio needed)

1. Create a GitHub repository and upload this folder, including `.github`.
2. The **Build FO76 Neural Render** action runs on its own. It downloads the latest NVIDIA Streamline SDK and compiles with MSVC.
3. Open the finished run and download the **FO76NeuralRender** artifact. GitHub wraps it in an extra zip; the zip inside is the one Quick Configuration installs.

To build locally instead (Visual Studio 2022 with C++):

```
cmake -S . -B build -A x64 -DSL_SDK_DIR=C:\path\to\streamline-sdk
cmake --build build --config Release
./package.ps1 -BuildDir build\Release -SlSdkDir C:\path\to\streamline-sdk
```

If you leave out `SL_SDK_DIR`, you get a diagnostics-only build with no DLSS check.

## Notes

- Bethesda can see any DLL loaded into the game, ReShade and xScal included. This addon only reads render state and adds no gameplay advantage. Still, test on a character you don't mind risking.
- `tools/gen_exports.py` regenerates `src/exports.def`, `src/forwarders.asm` and `src/forward_table.inc`.
