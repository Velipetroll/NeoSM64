# Neo-SM64 (Español)

**Neo-SM64** es un port nativo de **Super Mario 64** para PC (OpenGL 3.3 Core + SDL2) cuyo objetivo es **eliminar las capas de emulación heredadas de Nintendo 64** —empezando por la ausencia total de DisplayLists en tiempo de ejecución— para ejecutar el juego de forma moderna, fluida y mantenible en hardware actual, conservando al 100 % la fidelidad del gameplay original.

*(English version: [README.md](README.md))*

---

## Objetivo del proyecto
- **Cero emulación de DisplayLists en runtime:** reemplazar el intérprete F3DEX2 de N64 por mallas estáticas pre-horneadas al compilar y un `RenderQueue` nativo en OpenGL 3.3 Core.
- **Fluidez moderna (60–240+ FPS):** interpolación de geometría, cámara, animaciones, partículas y reflejos sin alterar la física original a 30 Hz.
- **Texturas HD y carga sin tirones:** carga directa de `.png` desde memoria/disco (`stb_image`) sin pasar por herramientas de conversión de N64, con precarga asíncrona en segundo plano.
- **Código limpio para PC:** retirar stubs muertos de `libultra`/OS, direcciones crudas de memoria N64, librerías `gu*` de punto fijo y herramientas obsoletas de ROM/MIPS.

---

## Qué se hizo en Neo-SM64

### 1. Motor gráfico OpenGL 3.3 Core sin DisplayLists
- **Pre-horneado en compilación (`tools/convert_models.py` + `tools/dl2mesh_baker.c`):** todas las geometrías estáticas de niveles y actores se convierten en `prebaked_meshes.c` al compilar.
- **Pipeline `RenderQueue` (`src/pc/gfx/gfx.c`, `src/pc/gfx/gfx_gl33.c`):** renderizado nativo con UBO/VBO rings, cacheo de estado OpenGL, MSAA (2x/4x/8x), mipmapping/filtrado (Nearest, Linear, Three-point N64) y frustum culling en CPU.
- **Interpolación de alto framerate:** soporte para 60 / 75 / 90 / 120 / 144 / 240 FPS o ilimitado con reloj de pacing bloqueado en fase, interpolación por objeto/nodo (monedas, partículas, cuadros, cara de Goddard y reflejos especulares Blinn-Phong `G_TEXTURE_GEN`).
- **Alineación exacta de texels N64 (`+0.5f`):** corrección de centros de texel en mallas 3D, skybox, HUD, sombras, transiciones y superficies móviles para eliminar cortes entre tiles.

### 2. Texturas HD y streaming asíncrono (`EXTERNAL_DATA=1` por defecto)
- **Carga directa de `.png` (`stb_image`):** `r_upload_texture_n64` carga los `.png` directamente desde `res/base.zip` o `res/gfx/` sin pasar por `n64graphics`, escalando automáticamente las UV a resoluciones HD.
- **Caché global deduplicada:** cada textura se decodifica y sube a la GPU una sola vez por referencia compartida.
- **Precarga asíncrona priorizada:** 4 hilos en segundo plano decodifican las texturas por prioridad (título/menús → Mario/castillo → resto de niveles) con un presupuesto de subida de `1.5 ms`/frame para evitar tirones al iniciar.
- **Verificación de `base.zip` (`tools/mkzip.py`):** validación automática contra `assets.json` para asegurar que `base.zip` contenga únicamente los assets originales.

### 3. Audio nativo de PC
- **Salida SDL2 a 48,000 Hz `float32` (`src/pc/audio/audio_sdl2.c`):** resampling cúbico exacto `3:2` Catmull-Rom (32 kHz → 48 kHz) con continuidad entre buffers, manteniendo intactos el secuenciador `.m64`, el pitch, el tempo y el reverb originales.

### 4. Limpieza de arquitectura N64
- **Eliminación de stubs `libultra`/OS (`src/pc/ultra_reimplementation.c`):** retiradas llamadas muertas (`osVi*`, `osWritebackDCache*`, `osInvalDCache`, `osVirtualToPhysical`, etc.), E/S de guardado nativa en `src/pc/save_file_io.{c,h}` y `osGetCount()` nativo con `SDL_GetPerformanceCounter()`.
- **Matemáticas nativas en `float` (`src/engine/math_util.c`):** implementadas `mtxf_ortho` y `mtxf_perspective` en `Mat4`, eliminando los 8 archivos `lib/src/gu*.c`.
- **Eliminación de `gDisplayListHeap` y `alloc_display_list`:** retirado el pool temporal de DisplayLists en `rendering_graph_node.c` y `memory.c`.
- **Limpieza de direcciones crudas y herramientas:** eliminadas direcciones `0x80000000`, `VIRTUAL_TO_PHYSICAL*`, `include/segments.h`, `src/game/main.c`, herramientas muertas de MIPS/ROM (`ido5.3_compiler`, `asm_processor`, `n64cksum`, etc.) y archivos legacy de la raíz.

---

## Compilación (Windows / MSYS2 MinGW64)
1. Coloca tu ROM legal `baserom.us.z64` en la raíz del proyecto.
2. Ejecuta en PowerShell:

```powershell
$env:PATH = "C:\msys64\mingw64\bin;C:\msys64\usr\bin;" + $env:PATH
mingw32-make PYTHON=python -j8
```

El ejecutable y los recursos se generan en `build/us_pc/` (`neo-sm64.us.f3dex2e.exe` y `res/base.zip`). Para usar un pack de texturas HD externo, coloca su carpeta `gfx/` dentro de `build/us_pc/res/`.
