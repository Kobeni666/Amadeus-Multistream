# amadeus

Plugin nativo para OBS Studio 30+ (C++20, Qt6, CMake) que busca replicar la suite de
Aitum Stream Suite: **Multistream + Vertical Canvas** en un solo `.dll` / `.so`.

Estado actual: base del proyecto + **motor de Multistream** + **motor de Lienzo Vertical**
(canvas 9:16 propio, vista previa por GPU, escenas/fuentes verticales, Linked Scenes,
grabación y Replay Buffer verticales, y envío del canvas al Multistream).

## Estructura

```
CMakeLists.txt            C++20, Qt6 (Core/Widgets/Network), libobs, obs-frontend-api
CMakePresets.json         presets de obs-plugintemplate (Windows/macOS/Ubuntu)
buildspec.json            nombre, versión y dependencias (OBS 31.1.1 + obs-deps + Qt6)
cmake/                    módulos de obs-plugintemplate (ver "Cambios sobre la plantilla")
src/plugin-main.cpp       obs_module_load/unload + obs_frontend_add_event_callback
src/config/               tipos, serialización (obs_data) y ConfigManager
src/multistream/          motor: StreamOutput (1 salida RTMP), OutputManager (estado, reconexión,
                          hilo supervisor, bitrate/FPS), catálogo de encoders, presets de plataforma
src/vertical/             motor vertical: VerticalEngine (obs_view_t + escenas privadas), VerticalOutputs
                          (grabación/Replay Buffer/hotkeys), transform-math (geometría pura),
                          vertical-integration (eventos del frontend, guardado en la colección)
src/ui/                   MultistreamDock (tema oscuro), TargetRow, TargetDialog, iconos generados;
                          VerticalPreview (obs_display) + docks Canvas / Scenes / Sources + diálogos
data/locale/              en-US.ini, es-ES.ini
installer/                setup.iss (Inno Setup) + detect-obs.ps1
.github/workflows/build.yml   CI Windows x64 -> amadeus.dll + instalador
```

## Multistream

Cada destino (Twitch, YouTube, Kick, TikTok, Facebook, Custom) tiene nombre, servidor
`rtmp://`/`rtmps://` y stream key, más dos modos:

- **Copiar salida principal**: comparte los encoders del stream principal
  (`obs_output_get_video_encoder` / `obs_output_get_audio_encoder`): 0 % de encode extra.
  Espera a que el stream principal esté en marcha y se detiene antes que él.
- **Codificador personalizado**: crea su propio encoder de video y audio (resolución,
  bitrate, preset, intervalo de keyframes, pista de audio). Es el modo para el canvas
  vertical (1080x1920) o para enviar otra calidad. Sin proveedor de canvas vertical, un
  destino vertical muestra el error "The vertical canvas is not running".

**Reconexión por destino**: si un servidor cae, solo ese destino reintenta, con espera
inicial configurable que se duplica hasta 30 s y un máximo de intentos opcional (0 = sin
límite). Los errores que no se arreglan reintentando (clave inválida, formato no soportado,
fallo de encoder) detienen el destino con el motivo en pantalla. El reintento interno de
libobs está desactivado para que el estado se vea y se controle desde amadeus.

**Dock**: una fila por destino con icono de plataforma, LED de estado, bitrate/FPS medidos
cada segundo, botón Iniciar/Detener individual y menú (editar, quitar, "iniciar con la
transmisión principal"), más "Iniciar todo / Detener todo". Los destinos con "iniciar con
la transmisión principal" arrancan y se detienen junto al stream principal.

Los presets de servidor (Kick, Facebook...) son valores por defecto editables; TikTok
entrega un servidor distinto por cuenta.

## Lienzo Vertical

Tres docks (menú Docks de OBS): **Amadeus Vertical Canvas**, **Vertical Scenes**,
**Vertical Sources**.

- **Motor** (`VerticalEngine`): un `obs_view_t` independiente con su propio mix de video,
  por defecto **1080x1920 @ 60 FPS** (los FPS nunca superan los del canvas principal;
  `fps: 0` = igual que el principal). Apagado no crea nada ni usa GPU.
- **Vista previa**: `VerticalPreview` crea un `obs_display_t` (Direct3D 11 / OpenGL) sobre
  una ventana nativa; el hilo gráfico renderiza el view directamente en el swap chain (la CPU
  de Qt no toca píxeles). Se desactiva solo cuando el dock está oculto.
- **Edición en la vista previa**: clic selecciona, arrastrar mueve; esquinas = escala
  proporcional (Shift = libre), bordes = un eje; **Alt + arrastrar** un borde/esquina =
  recorte; flechas mueven 1 px (Shift = 10 px); Supr elimina. Los botones del dock cubren
  subir/bajar/frente/fondo (o arrastrar y soltar), bloquear, visibilidad, Transformar
  (numérico, con recorte) y Ajustar / Llenar / Estirar / Centrar.
- **Linked Scenes**: "Vincular escenas..." asocia una escena vertical a una o varias escenas
  principales; cuando cambia la escena de programa de OBS, el canvas vertical salta a la
  escena vertical vinculada (sin vínculo: no cambia).
- **Salidas verticales**: el Multistream usa el canvas vertical en los destinos con canvas
  "Vertical" + modo "Codificador personalizado" (TikTok, YouTube Shorts...). Además hay
  **grabación** y **Replay Buffer** verticales independientes (encoders propios, carpeta y
  formato propios) con 3 atajos en Ajustes > Atajos: *guardar replay*, *iniciar/detener
  grabación*, *iniciar/detener replay buffer*.
- No se puede detener el canvas ni cambiar su tamaño/FPS mientras haya una salida usándolo.

### Limitaciones conocidas

- El audio de las salidas verticales es el mix principal de OBS (pistas 1-6); no hay mezcla
  de audio vertical separada.
- Sin transiciones entre escenas verticales (cambio directo).
- La vista previa renderiza las fuentes una segunda vez (`obs_view_render`), con el costo
  de GPU correspondiente; no usa el canvas nativo `obs_canvas_t` de OBS 31+ para mantener
  compatibilidad con OBS 30/31/32.
- **Wayland**: la vista previa no está disponible (sí el resto); usa XWayland.
- Elementos rotados solo se pueden mover desde la vista previa (no escalar/recortar).
- Solo `mkv` es a prueba de cortes; `mp4` se finaliza al detener la grabación.

## Configuración persistente

Archivo: `obs_module_config_path("config.json")`
(Windows: `%APPDATA%\obs-studio\plugin_config\amadeus\config.json`).

```json
{
  "version": 1,
  "active_profile": "<id>",
  "profiles": [{
    "id": "...", "name": "Untitled", "obs_profile": "Untitled",
    "vertical": { "enabled": false, "width": 1080, "height": 1920, "fps": 60,
                  "output": { "directory": "", "format": "mkv", "video_bitrate": 8000,
                              "replay_seconds": 30, "...": "..." } },
    "targets": [{ "id": "...", "name": "Twitch", "platform": "twitch",
                  "server": "rtmp://live.twitch.tv/app", "key": "...",
                  "canvas": "horizontal", "enabled": true,
                  "video_bitrate": 6000, "audio_bitrate": 160, "video_encoder": "" }]
  }]
}
```

Las **escenas verticales no están en este archivo**: referencian fuentes por nombre, así que
se guardan dentro de la colección de escenas de OBS (sección `modules`, clave
`amadeus_vertical`, junto con los atajos de teclado) mediante `obs_frontend_add_save_callback`.
Cambiar de colección carga/descarga sus escenas verticales.

- Cada perfil de amadeus se enlaza con un perfil de OBS (`obs_profile`) y se activa solo
  cuando cambia el perfil de OBS.
- Escritura atómica (`obs_data_save_json_safe`, con `.bak`). Si el JSON está corrupto se
  mueve a `config.json.corrupt` y se arranca con valores por defecto.
- Si el archivo lo escribió una versión más nueva de amadeus, se carga pero **no se
  sobrescribe**.
- Las claves de stream se guardan **en texto plano**. Pendiente: moverlas al almacén
  de credenciales del sistema.

## Instalador (Windows)

`installer/setup.iss` (Inno Setup 6.3+) genera `amadeus-<versión>-windows-x64-setup.exe`; el
workflow de CI lo compila y lo sube junto al zip.

```
iscc installer\setup.iss /DAppVersion=0.1.0 /DStageDir=<release\RelWithDebInfo\amadeus>
```

- **Detección de OBS** (en el propio instalador, sin binarios auxiliares): 1) `HKLM\SOFTWARE\OBS Studio`;
  2) Steam: `SteamPath` en `HKCU\Software\Valve\Steam` + `config\libraryfolders.vdf`
  (y el `steamapps\libraryfolders.vdf` antiguo) buscando `steamapps\common\OBS Studio\bin\64bit\obs64.exe`;
  3) carpetas por defecto (`C:\Program Files\obs-studio`). Una carpeta solo cuenta si contiene
  `bin\64bit\obs64.exe`; las duplicadas se unen.
- **Página del asistente**: lista las instalaciones encontradas (p. ej. Steam y normal a la vez) para
  elegir con un clic, más "Otra carpeta / OBS Portable" con botón Examinar (se valida `obs64.exe`).
- **Copia**: `amadeus.dll` -> `<OBS>\obs-plugins\64bit\` y recursos -> `<OBS>\data\obs-plugins\amadeus\`.
  La carpeta de datos se llama `amadeus` (igual que la DLL) porque OBS busca los recursos por el
  nombre del módulo; con otro nombre no cargarían las traducciones.
- **OBS abierto**: se comprueba `obs64.exe` al pulsar Siguiente y otra vez antes de copiar
  (Reintentar/Cancelar); también al desinstalar.
- **Silencioso**: `setup.exe /VERYSILENT /OBSDIR="D:\OBS Portable"` (sin `/OBSDIR` usa la primera
  detectada; aborta con error si OBS está abierto o no hay ninguna).
- `installer/detect-obs.ps1 [-Json] [-First]` aplica la misma lógica desde PowerShell (diagnóstico/scripts).
- El desinstalador quita la DLL y los recursos; **no** borra la configuración del usuario
  (`%APPDATA%\obs-studio\plugin_config\amadeus`). El instalador no está firmado (SmartScreen avisará).

## Compilar

CI: cada push/PR ejecuta `.github/workflows/build.yml` en `windows-2022`. Descarga las
fuentes oficiales de OBS (versión fijada en `buildspec.json`), compila `libobs` y
`obs-frontend-api`, baja obs-deps y Qt6 precompilados y genera:

- `amadeus-0.1.0-windows-x64.zip` (copiar su contenido a `C:\ProgramData\obs-studio\plugins\`)
- `amadeus.dll` suelto

Un tag (`0.1.0`, `0.2.0-beta1`...) publica además un GitHub Release.

Local en Windows (Visual Studio 2022 + CMake 3.28+):

```powershell
cmake --preset windows-x64
cmake --build --preset windows-x64 --config RelWithDebInfo
```

## Cambios sobre la plantilla oficial

- `cmake/common/compiler_common.cmake`: `CMAKE_CXX_STANDARD` 17 -> 20.
- `CMakePresets.json`: `ENABLE_FRONTEND_API` y `ENABLE_QT` activados; en `windows-ci-x64`
  `CMAKE_COMPILE_WARNING_AS_ERROR` está en `false` hasta tener una primera compilación
  limpia en CI (después conviene volver a `true`).
- `buildspec.json`: nombre, versión y autor de amadeus. Edita `website` y `email`.

Licencia: GPL-2.0-or-later (como libobs).

## Docks, transiciones y chat

### Persistencia de docks (corrección)
Todos los docks se registran en `obs_module_load()` con ids fijos en minúsculas (`amadeus-multistream`,
`amadeus-vertical-canvas`, `amadeus-vertical-scenes`, `amadeus-vertical-sources`, `amadeus-transitions`,
`amadeus-chat-slot1..4`) que coinciden con el `objectName` del `QDockWidget`. OBS restaura el layout
(`restoreState`) una sola vez tras cargar los módulos y antes de `FINISHED_LOADING`; los docks creados
después nunca se restauran y se guardan ocultos al salir. El plugin ya no oculta ni elimina docks en
`OBS_FRONTEND_EVENT_EXIT` ni en `obs_module_unload`. En `FINISHED_LOADING` solo aplica valores por defecto
una vez por dock (`seeded_docks` en `config.json`) y nunca sobre un dock que OBS ya restauró.
El log de OBS muestra `dock registered`, `dock state (...)` y las decisiones de seeding.

### Transiciones Preview → Program (dock «Amadeus Transiciones»)
- Lienzo principal: envoltorio del Modo Studio de OBS (tipo, duración, botón de transición y atajos
  Corte / Fundido / Fundido→Negro; la transición del usuario se restaura al terminar).
- Lienzo vertical 9:16: Modo Studio propio (se edita una escena mientras otra está en vivo); el dock
  Canvas muestra «Edición | En vivo». Las transiciones las anima libobs en el hilo gráfico, sin bloquear Qt.
- Linked Scenes cambia la escena en vivo, no la que se edita.

### Multi-Chat (4 docks)
Twitch (izquierda), Kick (derecha), YouTube y TikTok (flotantes por defecto, ocultos hasta que los actives).
Cada dock: plataforma, canal/URL, botones Izquierda / Derecha / Flotante, Recargar y Abrir en navegador.
Usa el CEF de OBS (módulo `obs-browser`, cabecera `src/third_party/obs-browser/browser-panel.hpp`, GPL-2.0).
**No añade dependencias de CMake**: se resuelve en tiempo de ejecución; si `obs-browser` no está disponible
se muestra un aviso con «Abrir en navegador». No se usa Qt WebEngine (no viene en obs-deps).
TikTok no tiene chat emergente: introduce la URL completa del directo.

### Prueba de verificación
1. Instala el plugin, abre OBS con una colección de escenas nueva y activa los docks desde *Docks*.
2. Mueve/ancla algún dock, cierra otro. **Archivo → Salir** (no matar el proceso).
3. Reabre OBS: cada dock mantiene visibilidad y posición, y el menú *Docks* los muestra marcados.
4. En el log busca `dock state (finished-loading)`: `visible` y `menu-checked` deben coincidir con lo guardado.

### Docks que no se pueden mover / barra de espacios de trabajo
- Si los títulos de los docks no muestran los botones de flotar/cerrar y nada se arrastra, es **Paneles → Bloquear paneles**
  de OBS (quita Movable/Floatable/Closable a todos los docks). La barra superior de Amadeus tiene un botón espejo «Bloquear paneles».
- Los docks de Amadeus van dentro de un `QScrollArea` (mínimo pequeño) para poder colocarlos a izquierda, derecha, abajo o en pestañas.
- Barra de espacios de trabajo: Live, Build, User, Vertical, Main, Overlays, Extensions, «+» (nuevo), clic derecho (guardar/renombrar/eliminar).
  Cada uno guarda el layout completo de la ventana en `config.json`; al arrancar manda el layout de OBS.

### Main Canvas (dock `amadeus-main-canvas`)
Vista previa | controles de transición | Programa del lienzo principal, como en el layout objetivo. Usa el Modo Studio de OBS
(`src/ui/main-transitions.*` es la capa compartida con el dock de Transiciones). Se ve el programa con `obs_render_main_texture()` y
la escena de edición con `obs_source_video_render()`, ambos en `obs_display` (nada de píxeles en el hilo Qt). Aparece oculto la
primera vez: actívalo en *Docks → Amadeus Main Canvas* y arrástralo arriba. La barra superior tiene el botón «Modo Studio».

## Descargar e instalar en Windows

Las versiones de [Releases](../../releases) **no están firmadas con un certificado de código**, así que Windows SmartScreen puede
mostrar «Windows protegió su PC». Es normal en software sin firmar: pulsa **Más información → Ejecutar de todos modos**.

Antes de ejecutarlo comprueba el SHA-256 con el archivo `SHA256SUMS.txt` de la release:

```powershell
Get-FileHash .\amadeus-0.1.0-windows-x64-setup.exe -Algorithm SHA256
```

El instalador no registra asociaciones de archivo (solo copia la DLL y los datos en la carpeta de OBS), por lo que no debería
abrir ningún editor. Si ves un archivo `.exe` vacío o con un tamaño de 0 KB, la descarga se truncó: vuelve a descargar. En
«Actions» los artefactos se bajan dentro de un `.zip`; descomprímelo antes de ejecutar el `.exe`.

### Icono
`assets/amadeus.ico` (16, 24, 32, 48, 64, 128 y 256 px, con transparencia) se genera con `python assets/make-icon.py` a partir
de `assets/amadeus-logo.png` y se incrusta en el instalador con `SetupIconFile` en `installer/setup.iss`.
