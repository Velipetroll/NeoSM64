# Neo-SM64

*(Versión en español: [README_es.md](README_es.md))*

Native PC port of **Super Mario 64** (**Direct3D 11** & **OpenGL 3.3 Core** + **SDL2**), free of runtime N64 DisplayList emulation and engineered for modern hardware performance while preserving 100% original gameplay fidelity.

## Key Features
- **Native Direct3D 11 (Windows default) & OpenGL 3.3 Core backends (`RenderQueue`):** zero runtime DisplayList interpreter; static meshes are pre-baked at build time (`tools/convert_models.py` + `tools/dl2mesh_baker.c`).
- **Direct3D 11 High-FPS Pipeline (`src/pc/gfx/gfx_d3d11.c`):** DXGI 1.5 triple/quad-buffered `FLIP_DISCARD + ALLOW_TEARING`, `D3D11_CREATE_DEVICE_SINGLETHREADED`, Shader Model 5.0 `[earlydepthstencil]`, hardware Fast Z-Clear, dynamic/2D draw batching, and precompiled state objects.
- **High-Framerate Interpolation & Live Display Options:** 60 / 75 / 90 / 120 / 144 / 240 FPS or Unlimited with phase-locked pacing, live in-game **MSAA (`OFF` / `2X` / `4X` / `8X`)**, texture filtering (`Nearest`, `Linear`, `N64 3-Point`), and full object/camera/particle/Goddard reflection interpolation.
- **Direct HD PNG Textures & Async Streaming (`EXTERNAL_DATA=1`):** loads `.png` directly via `stb_image` with deduplicated global GPU caching and prioritized multi-threaded background precaching.
- **Native 48 kHz `float32` Audio:** SDL2 48,000 Hz output with cubic `3:2` Catmull-Rom resampling keeping original `.m64` dynamic music and SFX intact.
- **Clean PC Codebase:** removed `lib/src/gu*.c`, `gDisplayListHeap`, raw N64 memory addresses (`0x80000000`), and legacy MIPS/ROM build tools; native save I/O (`src/pc/save_file_io.c`).
- **Optional Microsecond Profiler (`--profile`):** pass `--profile` on the command line to record per-frame CPU/GPU stage timings and draw counters into `perf_summary.txt` and `perf_profile.csv` (zero overhead when disabled).

## Benchmark (1920×1080, MSAA Off, Uncapped, NVIDIA GTX 1650)
Measured in Castle Inside (Mirror Room):

| Engine / Backend | Average FPS | Median (p50) | Engine CPU Time |
|---|---:|---:|---:|
| OpenGL 3.3 Core (initial, MSAA 4x) | 1,220–1,450 FPS | 1,264 FPS | 254.0 µs |
| OpenGL 3.3 Core (optimized, MSAA Off) | 2,020 FPS | 2,058 FPS | 117.0 µs |
| **Direct3D 11 Native (default)** | **3,532 FPS** | **3,774 FPS** *(p10: 5,051 FPS)* | **26.4 µs** |

> **Test GPU:** NVIDIA GeForce GTX 1650 (Turing TU117, 896 CUDA cores, 4 GB GDDR5 VRAM, 128-bit memory bus).

## Building (Windows / MSYS2 MinGW64)
Place your legal `baserom.us.z64` in the repository root and run:

```powershell
$env:PATH = "C:\msys64\mingw64\bin;C:\msys64\usr\bin;" + $env:PATH
# Default on Windows: Direct3D 11
mingw32-make PYTHON=python -j8

# Optional: build with OpenGL 3.3 Core instead
mingw32-make RENDER_API=GL33 PYTHON=python -j8
```

The executable and resources are written to `build/us_pc/` (`neo-sm64.us.f3dex2e.exe` and `res/base.zip`). To use external HD texture packs, place the `gfx/` folder inside `build/us_pc/res/`.
