# Neo-SM64 (Español)

**Neo-SM64** es un port nativo de **Super Mario 64** para PC (**Direct3D 11** y **OpenGL 3.3 Core** + **SDL2**) cuyo objetivo es **eliminar las capas de emulación heredadas de Nintendo 64** —empezando por la ausencia total de DisplayLists en tiempo de ejecución— para ejecutar el juego de forma moderna, ultrarrápida y mantenible en hardware actual, conservando al 100 % la fidelidad del gameplay original.

*(English version: [README.md](README.md))*

---

## Objetivo del proyecto
- **Cero emulación de DisplayLists en runtime:** reemplazar el intérprete F3DEX2 de N64 por mallas estáticas pre-horneadas al compilar y un `RenderQueue` nativo en **Direct3D 11** y **OpenGL 3.3 Core**.
- **Rendimiento extremo (60–240+ FPS / Ilimitado):** interpolación de geometría, cámara, animaciones, partículas y reflejos sin alterar la física original a 30 Hz, con un costo total de CPU de apenas **`~26 µs/frame`**.
- **Texturas HD y carga sin tirones:** carga directa de `.png` desde memoria/disco (`stb_image`) sin pasar por herramientas de conversión de N64, con precarga asíncrona en segundo plano.
- **Código limpio para PC:** retirar stubs muertos de `libultra`/OS, direcciones crudas de memoria N64, librerías `gu*` de punto fijo y herramientas obsoletas de ROM/MIPS.

---

## Qué se hizo en Neo-SM64

### 1. Motor gráfico nativo Direct3D 11 + OpenGL 3.3 Core sin DisplayLists
- **Pre-horneado en compilación (`tools/convert_models.py` + `tools/dl2mesh_baker.c`):** todas las geometrías estáticas de niveles y actores se convierten en `prebaked_meshes.c` al compilar.
- **Backend nativo Direct3D 11 (`src/pc/gfx/gfx_d3d11.c`, por defecto en Windows):**
  - Presentador **DXGI 1.5 `FLIP_DISCARD + ALLOW_TEARING`** (4 buffers) sin cuello de botella WGL/DWM y totalmente compatible con overlays como MSI Afterburner / RTSS.
  - Dispositivo `D3D11_CREATE_DEVICE_SINGLETHREADED`, Shader Model 5.0 con `[earlydepthstencil]`, Hardware Fast Z-Clear (`D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL`), state objects precompilados y batching automático 2D/dinámico sobre VBO `WRITE_NO_OVERWRITE`.
- **Backend OpenGL 3.3 Core (`src/pc/gfx/gfx_gl33.c`, seleccionable con `RENDER_API=GL33`):** ring buffers persistentes (`GL_ARB_buffer_storage`) con fences cada 8 frames, batching 2D/dinámico, contexto `NO_ERROR`, resolve MSAA previo al pase 2D e invalidación de FBO (`glInvalidateFramebuffer`).
- **Opciones gráficas en vivo (`Options → Display`):** selector en tiempo real de **MSAA (`OFF` / `2X` / `4X` / `8X`)**, límite de FPS (`VSync`, `60`–`240`, `Unlimited`) y filtrado (`Nearest`, `Linear`, `Three-point N64`).
- **Fidelidad visual:** alineación exacta de texels N64 (`+0.5f`), reflejos especulares Blinn-Phong de Goddard (`G_TEXTURE_GEN`) e interpolación de transiciones como la pintura Peach→Bowser.

### 2. Texturas HD y streaming asíncrono (`EXTERNAL_DATA=1` por defecto)
- **Carga directa de `.png` (`stb_image`):** `r_upload_texture_n64` carga los `.png` directamente desde `res/base.zip` o `res/gfx/` sin pasar por `n64graphics`, escalando automáticamente las UV a resoluciones HD.
- **Caché global deduplicada:** cada textura se decodifica y sube a la GPU una sola vez por referencia compartida.
- **Precarga asíncrona priorizada:** 4 hilos en segundo plano decodifican las texturas por prioridad (título/menús → Mario/castillo → resto de niveles) con un presupuesto de subida de `1.5 ms`/frame para evitar tirones al iniciar.
- **Verificación de `base.zip` (`tools/mkzip.py`):** validación automática contra `assets.json` para asegurar que `base.zip` contenga únicamente los assets originales.

### 3. Audio nativo de PC y limpieza de arquitectura N64
- **Salida SDL2 a 48,000 Hz `float32` (`src/pc/audio/audio_sdl2.c`):** resampling cúbico exacto `3:2` Catmull-Rom (32 kHz → 48 kHz) manteniendo intactos el secuenciador `.m64`, el pitch, el tempo y el reverb originales.
- **Limpieza N64:** retirados stubs muertos de `libultra`/OS, `lib/src/gu*.c`, `gDisplayListHeap`, `alloc_display_list`, direcciones `0x80000000`, `include/segments.h` y herramientas muertas de MIPS/ROM; E/S de guardado nativa en `src/pc/save_file_io.{c,h}`.
- **Profiler de microsegundos opcional (`--profile`):** al ejecutar con `--profile`, genera `perf_summary.txt` y `perf_profile.csv` con tiempos detallados por etapa y contadores GPU (cero overhead cuando no se pasa el flag).

---

## Benchmark real (1920×1080, MSAA Off, Unlimited, NVIDIA GTX 1650)
Medido en el interior del castillo (Sala de Espejos):

| Motor / Backend | FPS promedio | Mediana (p50) | CPU total del motor |
|---|---:|---:|---:|
| OpenGL 3.3 Core (inicial, MSAA 4x) | 1,220–1,450 FPS | 1,264 FPS | 254.0 µs |
| OpenGL 3.3 Core (optimizado, MSAA Off) | 2,020 FPS | 2,058 FPS | 117.0 µs |
| **Direct3D 11 nativo (por defecto)** | **3,532 FPS** | **3,774 FPS** *(p10: 5,051 FPS)* | **26.4 µs** |

> **GPU de pruebas:** NVIDIA GeForce GTX 1650 (arquitectura Turing TU117, 896 núcleos CUDA, 4 GB VRAM GDDR5, bus de 128 bits).

---

## Compilación (Windows / MSYS2 MinGW64)
1. Coloca tu ROM legal `baserom.us.z64` en la raíz del proyecto.
2. Ejecuta en PowerShell:

```powershell
$env:PATH = "C:\msys64\mingw64\bin;C:\msys64\usr\bin;" + $env:PATH
# Por defecto en Windows: Direct3D 11
mingw32-make PYTHON=python -j8

# Opcional: compilar con OpenGL 3.3 Core
mingw32-make RENDER_API=GL33 PYTHON=python -j8
```

El ejecutable y los recursos se generan en `build/us_pc/` (`neo-sm64.us.f3dex2e.exe` y `res/base.zip`). Para usar un pack de texturas HD externo, coloca su carpeta `gfx/` dentro de `build/us_pc/res/`.
