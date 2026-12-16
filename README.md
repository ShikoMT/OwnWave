<p align="center">
  <img src="docs/img/banner.png" alt="OwnWave - Custom Radio for GTA VI" width="100%">
</p>

<p align="center">
  <a href="../../releases/latest"><img src="https://img.shields.io/github/v/release/ShikoMT/OwnWave?label=descargar&color=c04bd6&style=for-the-badge" alt="Descargar"></a>
  <img src="https://img.shields.io/badge/Windows-10%20%2F%2011-ec408c?style=for-the-badge" alt="Windows 10 / 11">
</p>

<p align="center">
  <b>Tu propia emisora en la rueda de radio de GTA VI.</b><br>
  Tu música de la PC, tus playlists de Spotify o de YouTube Music, sonando dentro del juego.
</p>

---

## ✨ Qué hace

- 📻 **Una emisora más en la rueda de radio**, con tu nombre, portada y título del tema.
- 🚗 **Sonido espacial en el juego**: al bajarte del auto la música sigue sonando desde afuera (baja con la distancia y panea con la cámara), funciona en la radio portátil, se silencia en pausa/mapa y baja en charlas y cinemáticas.
- 🎵 **Tu música local y playlists de YouTube Music** (sin navegador ni programas extra): cada carpeta o playlist de YouTube es una radio con volumen parejo entre temas.
- 🟢 **Spotify y *"App de música"***: funciona directo, y si instalás [VB-Cable](https://vb-audio.com/Cable/) (gratis) también suena con efecto espacial desde el auto y la radio portátil.
- 🎛️ **Todo desde el pad numérico**: cambiar de radio y de tema, pausa, volumen, aleatorio y repetir.
- 🪟 **Menú dentro del juego** y una tarjeta con el tema que está sonando.
- 🧰 **Instalador con todo incluido**: trae ScriptHook VI (`hid.dll`, sin chocar con VISE, OptiScaler ni MFG Unlocker) y avisa cuando sale una versión nueva.

<p align="center">
  <img src="docs/img/menu_juego.png" alt="Menú dentro del juego" width="360">
  &nbsp;&nbsp;
  <img src="docs/img/tarjeta.png" alt="Tarjeta del tema que suena" width="440">
</p>

## 📥 Instalación

1. Bajá **`OwnWave-2.0.0.zip`** de la [última versión](../../releases/latest) y **descomprimilo completo** (dejando la carpeta `archivos` junto a `OwnWave Setup.exe`).
2. Abrí **`OwnWave Setup.exe`** con el juego **cerrado**, elegí la carpeta del juego (o tocá **Detectar**) y tocá **Instalar**.
3. En **Mis radios** armá tus emisoras y tocá **Guardar cambios**.
4. Abrí el juego, prendé **Bloq Num** y apretá **Num /** para abrir el menú.

Cuando sale una versión nueva, el Setup te avisa al abrirlo y te lleva directo a la página de descarga.

> **Sonido a distancia con Spotify (opcional):** la música local y las playlists de YouTube Music ya suenan desde el auto y la radio portátil sin instalar nada extra. Si querés ese mismo efecto de distancia también para **Spotify**, instalá [VB-Cable](https://vb-audio.com/Cable/) (gratis) — el Setup lo detecta automáticamente en **Opciones → Sonido en el juego** (y si no lo tenés, te muestra el botón para descargarlo).

<p align="center">
  <img src="docs/img/setup_instalar.png" alt="OwnWave Setup: instalar" width="49%">
  <img src="docs/img/setup_radios.png" alt="OwnWave Setup: mis radios" width="49%">
</p>
<p align="center">
  <img src="docs/img/setup_radio.png" alt="OwnWave Setup: editar una radio" width="49%">
  <img src="docs/img/setup_emisora.png" alt="OwnWave Setup: la emisora en la rueda" width="49%">
</p>

## 🎹 Controles

Todo está en el pad numérico, con **Bloq Num** prendido. Las teclas se pueden cambiar en el Setup (**Teclas**) o desde el menú.

<p align="center">
  <img src="docs/img/teclas.png" alt="Teclas del pad numérico" width="100%">
</p>

## 🛠️ Si no aparece

- En el Setup, en **Instalar**, debajo del estado dice cómo arrancó el juego la última vez.
- Si dice que **ScriptHook VI no está activo**, tocá **Reparar**: pasa cuando otro mod reemplazó su archivo.
- Si sigue sin andar, tocá **Copiar diagnóstico** y pegalo en un [issue](../../issues).

## 🛡️ ¿Y si el antivirus lo marca?

Algunos antivirus que trabajan "por parecido" pueden marcar el instalador. Pasa con casi todos los mod loaders: copian un `.dll` cargador a la carpeta del juego (como ScriptHook V o VI), y además el Setup se actualiza solo desde GitHub.

- Windows Defender, Kaspersky, ESET, BitDefender, Avast y Malwarebytes lo dan limpio.
- El código está completo en este repositorio, y el instalador sale de ahí.
- Bajalo siempre desde la [página de versiones](../../releases/latest), no de otros sitios.

---

<details>
<summary><b>🇬🇧 English</b></summary>

**OwnWave** adds your own station to the GTA VI radio wheel: music from your PC, or your Spotify / YouTube Music playlists.

1. Download **`OwnWave-2.0.0.zip`** from the [latest release](../../releases/latest) and **extract the whole zip** (keep the `archivos` folder next to `OwnWave Setup.exe`).
2. With the game **closed**, run **`OwnWave Setup.exe`**, choose the game folder (or click **Detect**) and click **Install**.
3. Set up your stations in **My radios** and click **Save changes**.
4. In game, turn on **Num Lock** and press **Num /** to open the menu.

The Setup can be switched to English in **Options** and notifies you when a new version is out.

<p align="center"><img src="docs/img/keys_en.png" alt="Numpad keys" width="100%"></p>
</details>

<details>
<summary><b>🔧 Compilar desde el código</b></summary>

- `radio_custom/`: el mod (C++, plugin `.asi` de [ScriptHook VI](https://github.com/modpapi/scripthook-vi)).
- `setup/`: el instalador y configurador (C#, .NET Framework 4, sin dependencias).

1. Cloná ScriptHook VI en `scripthook-vi/` al lado de esta carpeta y aplicá `docs/scripthook-vi.patch` (agrega el target `ownwave`).
2. Compilá con Visual Studio 2022 / CMake: `cmake --build scripthook-vi/build --config Release --target ownwave`.
3. Armá el instalador con `setup/build.ps1`.
</details>

## 📄 Licencia

GPL-3.0, igual que [ScriptHook VI](https://github.com/modpapi/scripthook-vi), que viene incluido en el instalador.
OwnWave es un proyecto de fans, sin relación con Rockstar Games ni Take-Two.
