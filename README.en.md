<div align="center">

<img src="docs/img/portada.svg" alt="OwnWave - Custom Radio for GTA VI" width="100%" />

# OwnWave — Your own station on the GTA VI radio

**Music from your PC and your YouTube and Spotify playlists, playing in the game like any other radio.**

[![Download](https://img.shields.io/github/v/release/ShikoMT/OwnWave?label=Download&color=EC2F86&style=for-the-badge)](../../releases/latest)
[![VISE mod](https://img.shields.io/badge/GTA%20VI%20mod-VISE-A78BFA?style=for-the-badge)](https://github.com/letilav0/VISE)
[![Windows](https://img.shields.io/badge/Windows-10%20%2F%2011-7D44E0?style=for-the-badge)](#installation)
[![Español](https://img.shields.io/badge/Leer%20en-Español-4F4FE0?style=for-the-badge)](README.md)
[![Ko-fi](https://img.shields.io/badge/Ko--fi-Support%20the%20project-FF5E5B?style=for-the-badge&logo=ko-fi&logoColor=white)](https://ko-fi.com/O4E22CKP3T)

[🚀 Download](../../releases/latest) · [📻 Installation](#installation) · [🎛️ Controls](#controls) · [🛟 Help](#if-it-doesnt-show-up) · [🌎 Español](README.md)

</div>

---

## Quick overview

| Feature | Details |
| :--- | :--- |
| 📻 **Your station on the wheel** | It sits next to the game's own radios, with your name and your cover. |
| 🎵 **Your radios** | Music from your PC, **YouTube / YouTube Music** playlists (no browser needed) and **Spotify** playlists (through its app). |
| 🔊 **Even volume** | The mod measures each song and makes it as loud as the game's radios. |
| 🚗 **Acts like a game radio** | Keeps playing from the car when you get out, fades as you walk away, gets quieter during dialogue and cutscenes, and goes silent when paused or on the map. |
| 📱 **Portable radios** | It plays on the in-game devices too. |
| 🪟 **On-screen card and menu** | With each song's cover, in glass or Spotify style. |
| 🎛️ **All from the keyboard** | Numpad keys that you can change. |
| 🌎 **English and Spanish** | The installer and the in-game text, in both languages. |

---

## In the game

### The song card
It shows up when the song or the radio changes, with the cover and the time. The volume, repeat and shuffle notices share the same design.

<p align="center">
  <img src="docs/img/card_en.png" alt="Song card and volume notice, in glass style and Spotify style" width="100%" />
</p>

### The menu
**Num /** opens the menu: radios, songs, volume, card and keys, without leaving the game.

<p align="center">
  <img src="docs/img/menu_en.png" alt="OwnWave's in-game menu" width="380" />
</p>

---

## The installer

One program to install the mod, set up your radios and change every option.

<table>
  <tr>
    <td align="center" width="50%">
      <img src="docs/img/setup_install_en.png" alt="Install section" width="100%" /><br/>
      <sub><b>Install</b>: finds the game and tells you if everything went well</sub>
    </td>
    <td align="center" width="50%">
      <img src="docs/img/setup_radios_en.png" alt="My radios section" width="100%" /><br/>
      <sub><b>My radios</b>: PC music, YouTube and Spotify</sub>
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="docs/img/setup_station_en.png" alt="Radio wheel station section" width="100%" /><br/>
      <sub><b>Radio wheel station</b>: your name and your cover</sub>
    </td>
    <td align="center" width="50%">
      <img src="docs/img/setup_options_en.png" alt="Options section" width="100%" /><br/>
      <sub><b>Options</b>: volume, card and language</sub>
    </td>
  </tr>
</table>

---

## Installation

1. Install **[VISE](https://github.com/letilav0/VISE)**, the mod loader. On vodka it's under **Mods → VISE**.
2. Download **`OwnWave-1.0.0.zip`** from the [latest release](../../releases/latest) and **extract the whole zip**. The `archivos` folder must stay next to `OwnWave Setup.exe`.
3. With the game **closed**, run **`OwnWave Setup.exe`**, click **Detect**, then **Install**. To switch it to English, go to **Options → Idioma / Language**.
4. Set up your stations in **My radios** and click **Save changes**.
5. In the game, get in a car and pick **OwnWave** on the radio wheel.

> **Did you have the ScriptHook VI version?** The installer moves your settings over and removes the old one. It doesn't touch ScriptHook VI or your other mods.

> **Do I need ScriptHook VI?** No, you only need VISE to play.

> **Where does it install?** In the `plugins` folder, next to the `vodka.exe` that runs the game.

---

## Controls

With **Num Lock** on. You can change them in the installer or in the in-game menu.

<p align="center">
  <img src="docs/img/keys_en.png" alt="Numpad keys" width="100%" />
</p>

---

## Good to know

- **YouTube:** the playlist must be public or unlisted. The first time, the mod downloads `yt-dlp` and `deno`, about 70 MB.
- **Spotify:** it plays through its own app, so switching to that radio replaces whatever you were listening to. The first time, its window may pop up for a moment.
- **Volume:** 50 matches the game's radios.

## If it doesn't show up

- In the installer, the **Install** section tells you what happened the last time you launched the game.
- If it says VISE is missing, install it and launch the game again.
- If it still doesn't work, click **Copy diagnostics** and paste it into an [issue](../../issues). The text includes the path of your game folder: check it before posting.

---

## ☕ Support the project

OwnWave is free. If you like it, you can buy me a coffee on **[Ko-fi](https://ko-fi.com/O4E22CKP3T)**. Thank you!

---

<details>
<summary><b>Build from source</b></summary>

> This is for developers only. **You don't need ScriptHook VI to play, just VISE.**

- `radio_custom/`: the mod (C++, a VISE `.asi` plugin).
- `setup/`: the installer (C#, .NET Framework 4).

1. Clone [ScriptHook VI](https://github.com/modpapi/scripthook-vi) into `scripthook-vi/`, inside this folder, and apply `docs/scripthook-vi.patch` (it adds the `ownwave_vise` target). Its SDK and drawing layer are used.
2. `cmake -S scripthook-vi -B scripthook-vi/build`
3. `cmake --build scripthook-vi/build --config Release --target ownwave_vise`
4. `setup/build.ps1` builds the installer.
</details>

## License and credits

GPL-3.0. Uses the SDK and drawing layer from [ScriptHook VI](https://github.com/modpapi/scripthook-vi) (GPL-3.0) and the plugin interface from [VISE](https://github.com/letilav0/VISE) (MIT).
OwnWave is a fan project, not affiliated with Rockstar Games or Take-Two.
