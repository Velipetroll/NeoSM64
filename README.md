# Neo-SM64

*(Versión en español: [README_es.md](README_es.md))*

Port nativo de **Super Mario 64** para PC (OpenGL 3.3 Core + SDL2), libre de emulación de DisplayLists en tiempo de ejecución y optimizado para hardware moderno.

## Características principales
- **Renderizado OpenGL 3.3 Core nativo (`RenderQueue`):** sin intérprete de DisplayLists en tiempo de ejecución; las mallas estáticas se pre-hornean al compilar (`tools/convert_models.py` + `tools/dl2mesh_baker.c`).
- **Interpolación de alto framerate:** soporte para 60 / 75 / 90 / 120 / 144 / 240 FPS o ilimitado con reloj de pacing bloqueado en fase.
- **Texturas HD y streaming asíncrono (`EXTERNAL_DATA=1`):** carga directa de `.png` con `stb_image`, caché global deduplicada y precarga multihilo priorizada en segundo plano sin tirones al iniciar.
- **Audio nativo 48 kHz `float32`:** salida SDL2 a 48,000 Hz con resampling cúbico `3:2` Catmull-Rom conservando 100% la música dinámica `.m64` y SFX originales.
- **Código limpio para PC:** sin `lib/src/gu*.c`, sin `gDisplayListHeap`, sin direcciones crudas de N64 y E/S de guardado nativa (`src/pc/save_file_io.c`).

## Compilación (Windows / MSYS2 MinGW64)
Coloca tu ROM legal `baserom.us.z64` en la raíz del proyecto y ejecuta:

```powershell
$env:PATH = "C:\msys64\mingw64\bin;C:\msys64\usr\bin;" + $env:PATH
mingw32-make PYTHON=python -j8
```

El ejecutable y los recursos quedarán en `build/us_pc/` (`neo-sm64.us.f3dex2e.exe` y `res/base.zip`). Para usar packs de texturas HD externos, coloca la carpeta `gfx/` dentro de `build/us_pc/res/`.
