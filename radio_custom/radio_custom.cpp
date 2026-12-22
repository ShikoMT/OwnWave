// OwnWave - Custom Radio for GTA VI: radios propias para GTA VI (ScriptHook VI, modo historia).
//
// Radios: cada subcarpeta de "Radio Custom" (en la carpeta de larp) es una radio.
//   - Musica local: los archivos de la carpeta (mp3, m4a, aac, wav, flac, wma).
//   - Caratula: logo.png / logo.jpg / cover.jpg / folder.jpg de la carpeta.
//   - radio.ini (opcional): nombre; tipo = youtube + playlist = <enlace> para una playlist de YouTube
//     (la baja yt-dlp, ver "YouTube (yt-dlp)"); o para una radio de Spotify:
//       tipo = app, app = spotify|youtube, playlist = <enlace>, navegador = <.exe> (opcional)
//     Sin logo, la caratula de la playlist se baja sola (oEmbed) y se guarda como logo.jpg.
//
// Donde suena: en el lugar de "radio apagada" de la rueda de radio del juego.
// Tarjeta en pantalla: caratula + radio + tema, unos segundos al cambiar.
// Menu (Num /) y teclas en el teclado numerico, reasignables (Num 8 reproductor fijo con controles). Todo se guarda en ownwave.ini.
//
// Hilos: natives, menu y texto en el script (ScriptMain); audio, carpetas e imagenes en
// AudioThread; la imagen se dibuja en el present (card_overlay.cpp); teclado en OnKey.

#include "card_overlay.h"
#include "card_render.h"
#include "menu_render.h"
#include "loudness.h"
#include "wheel_station.h"
#include "pause_watch.h"
#include "radio_ui.h"
#include "wheel_logo.h"

#include <shvi/shvi.hpp>
#include <shvi/natives_full.hpp>
#include <shvi/ui.hpp>
#include <shvi/vi_ui.hpp>

#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Media.Core.h>
#include <winrt/Windows.Media.Playback.h>
#include <winrt/Windows.Storage.FileProperties.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Web.Http.h>
#include <winrt/Windows.Web.Http.Headers.h>

#include <algorithm>
#include <cstring>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cwctype>
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
using namespace winrt;
using namespace winrt::Windows::Graphics::Imaging;
using namespace winrt::Windows::Media;
using namespace winrt::Windows::Media::Control;
using namespace winrt::Windows::Media::Core;
using namespace winrt::Windows::Media::Playback;
using namespace winrt::Windows::Storage;
using namespace winrt::Windows::Storage::FileProperties;
using namespace winrt::Windows::Storage::Streams;

namespace {

// ------------------------------------------------------------------ utilidades

std::string Utf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring Wide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::wstring Lower(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), ::towlower);
    return s;
}

std::wstring Trim(std::wstring v) {
    if (auto c = v.find(L';'); c != std::wstring::npos) v.resize(c);  // comentario al final
    while (!v.empty() && iswspace(v.back())) v.pop_back();
    while (!v.empty() && iswspace(v.front())) v.erase(v.begin());
    return v;
}

std::wstring ReadIni(const std::wstring& file, const wchar_t* section, const wchar_t* key, const wchar_t* def) {
    wchar_t buf[2048];
    GetPrivateProfileStringW(section, key, def, buf, static_cast<DWORD>(std::size(buf)), file.c_str());
    return Trim(buf);
}

std::wstring ModuleDir() {
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&ModuleDir), &self);
    wchar_t buf[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(self, buf, static_cast<DWORD>(std::size(buf)));
    fs::path dir = fs::path(std::wstring(buf, n)).parent_path();
#ifdef OWNWAVE_VISE
    // La configuracion va al lado del .asi; si no esta, se usa la de una version vieja (vodka\\shvi\\plugins).
    static const fs::path shared = [&] {
        std::error_code ec;
        fs::path s = dir.parent_path() / L"shvi" / L"plugins";
        return !fs::exists(dir / L"ownwave.ini", ec) && fs::exists(s / L"ownwave.ini", ec) ? s : dir;
    }();
    dir = shared;
#endif
    return dir.wstring();
}

std::wstring Expand(const std::wstring& s) {
    wchar_t buf[MAX_PATH * 4];
    DWORD n = ExpandEnvironmentStringsW(s.c_str(), buf, static_cast<DWORD>(std::size(buf)));
    return (n > 0 && n <= std::size(buf)) ? std::wstring(buf) : s;
}

// ------------------------------------------------------------------ teclas

// Idioma de los textos del juego (idioma = es | en en ownwave.ini).
std::atomic<bool> g_en{false};
const char* T(const char* es, const char* en) { return g_en ? en : es; }
const wchar_t* T(const wchar_t* es, const wchar_t* en) { return g_en ? en : es; }

struct KeyName {
    UINT vk;
    const char* name;
};
const KeyName kKeys[] = {
    {0, "Ninguna"},   {0x70, "F1"},      {0x71, "F2"},      {0x72, "F3"},      {0x73, "F4"},
    {0x74, "F5"},     {0x75, "F6"},      {0x76, "F7"},      {0x77, "F8"},      {0x78, "F9"},
    {0x79, "F10"},    {0x7A, "F11"},     {0x7B, "F12"},     {0x60, "Num 0"},   {0x61, "Num 1"},
    {0x62, "Num 2"},  {0x63, "Num 3"},   {0x64, "Num 4"},   {0x65, "Num 5"},   {0x66, "Num 6"},
    {0x67, "Num 7"},  {0x68, "Num 8"},   {0x69, "Num 9"},   {0x6A, "Num *"},   {0x6B, "Num +"},
    {0x6D, "Num -"},  {0x6F, "Num /"},   {0x6E, "Num ."},   {0x2D, "Insert"},  {0x2E, "Supr"},
    {0x24, "Inicio"},
    {0x23, "Fin"},    {0x21, "RePag"},   {0x22, "AvPag"},
};
constexpr int kKeyCount = static_cast<int>(std::size(kKeys));

const char* KeyLabel(int i) {
    const char* n = kKeys[i].name;
    if (!g_en) return n;
    static const std::pair<const char*, const char*> tr[] = {{"Ninguna", "None"}, {"Supr", "Delete"}, {"Inicio", "Home"},
                                                            {"Fin", "End"}, {"RePag", "PgUp"}, {"AvPag", "PgDn"}};
    for (const auto& p : tr)
        if (std::strcmp(p.first, n) == 0) return p.second;
    return n;
}

int KeyIndex(UINT vk) {
    for (int i = 0; i < kKeyCount; ++i)
        if (kKeys[i].vk == vk) return i;
    return 0;
}

enum Bind { kMenu, kToggle, kNextRadio, kPrevRadio, kNextTrack, kPrevTrack, kVolDown, kVolUp,
            kPin, kPlayPause, kRepeat, kShuffle, kBindCount };
const wchar_t* kBindIni[kBindCount] = {L"tecla_menu",      L"tecla_encender",    L"tecla_radio_siguiente",
                                       L"tecla_radio_anterior", L"tecla_siguiente", L"tecla_anterior",
                                       L"tecla_volumen_menos", L"tecla_volumen_mas",
                                       L"tecla_reproductor", L"tecla_pausa", L"tecla_repetir", L"tecla_aleatorio"};
const char* kBindLabel[kBindCount] = {"Abrir menu",     "Encender / apagar", "Radio siguiente", "Radio anterior",
                                      "Siguiente tema", "Tema anterior",     "Bajar volumen",   "Subir volumen",
                                      "Reproductor fijo", "Play / pausa",    "Repetir tema",    "Aleatorio"};
const char* kBindLabelEn[kBindCount] = {"Open menu", "Turn on / off", "Next radio", "Previous radio", "Next song", "Previous song",
                                        "Volume down", "Volume up", "Pinned player", "Play / pause", "Repeat song", "Shuffle"};
// Todo en el teclado numerico (con Bloq Num activado): F1-F10 los usa larp (F7 primera persona,
// F9 panel, F10 ajustes).
const UINT kBindDefault[kBindCount] = {VK_DIVIDE, VK_NUMPAD0, VK_NUMPAD6, VK_NUMPAD4, VK_NUMPAD3, VK_NUMPAD1,
                                       VK_SUBTRACT, VK_ADD,
                                       VK_NUMPAD8, VK_NUMPAD5, VK_NUMPAD7, VK_NUMPAD9};

// ------------------------------------------------------------------ config

std::wstring g_ini;
std::wstring g_radiosDir;
std::mutex g_appMutex;
std::wstring g_appName;  // la app de la radio "App de musica" (con g_appMutex)

std::wstring AppName() {
    std::lock_guard lock(g_appMutex);
    return g_appName;
}

struct AppPreset {
    const char* label;
    const wchar_t* match;
    const char* labelEn;
};
const AppPreset kApps[] = {
    {"Spotify", L"spotify", "Spotify"},
    {"YouTube Music", L"youtube", "YouTube Music"},  // en cualquier navegador o en una app de YouTube Music
    {"Cualquiera que suene", L"", "Whatever is playing"},
};

// Nombre para mostrar de una app, a partir de su id de Windows o de lo que dice el ini
// ("spotify", "Spotify.exe", "chrome"...). Vacio si no se sabe cual es.
std::wstring AppLabel(const std::wstring& id) {
    std::wstring l = Lower(id);
    if (l.empty()) return L"";
    if (l.find(L"spotify") != std::wstring::npos) return L"Spotify";
    if (l.find(L"youtube") != std::wstring::npos || l.find(L"ytmusic") != std::wstring::npos ||
        l.find(L"chrome") != std::wstring::npos || l.find(L"msedge") != std::wstring::npos)
        return L"YouTube Music";
    return L"";
}

// Navegadores: una radio de YouTube Music en el navegador puede terminar en cualquiera (se abre en el
// predeterminado), asi que entre ellos vale cualquiera. Ids de Windows y nombres de .exe, en minusculas.
const wchar_t* kBrowsers[] = {L"msedge", L"chrome", L"brave", L"opera", L"firefox", L"vivaldi", L"zen"};
bool IsBrowserMatch(const std::wstring& m) {
    if (m == L"youtube") return true;  // la app de YouTube Music corre dentro de Edge o Chrome
    for (const wchar_t* b : kBrowsers)
        if (m == b) return true;
    return false;
}
// El .exe de la app de un id de Windows ("MSEdge", "Chrome", "Spotify.exe"...). Vacio si no se sabe.
std::wstring ExeOfAppId(std::wstring id) {
    id = Lower(id);
    if (id.find(L"spotify") != std::wstring::npos) return L"spotify";
    if (id.find(L"308046b0af4a39cb") != std::wstring::npos) return L"firefox";  // el id de Firefox
    for (const wchar_t* b : kBrowsers)
        if (id.find(b) != std::wstring::npos) return b;
    return L"";
}

std::atomic<bool> g_enabled{true};
std::atomic<int> g_volume{50};  // 50 = igual de fuerte que las radios del juego; vale para todas las radios
std::atomic<bool> g_shuffle{true};
std::atomic<bool> g_showCard{true};
std::atomic<bool> g_menuClassic{false};  // menu_estilo = clasico: el menu viejo (rectangulos del juego)
std::atomic<bool> g_cardImage{true};  // la caratula (imagen) dentro de la tarjeta
std::atomic<int> g_cardStyle{0};      // card::Style: 0 vidrio, 1 spotify
std::atomic<int> g_cardW{0}, g_cardH{0};  // tamano en pixeles de la ultima tarjeta armada
std::atomic<int> g_cardPos{0};       // 0 arriba izq, 1 arriba der, 2 abajo izq, 3 abajo der
std::atomic<int> g_cardSize{1};      // 0 chica, 1 mediana, 2 grande
std::atomic<int> g_cardSeconds{6};
std::atomic<bool> g_pinned{false};   // reproductor fijo: la tarjeta queda en pantalla con controles
std::atomic<bool> g_paused{false};   // pausa pedida con la tecla o el menu
std::atomic<int> g_repeat{1};        // musica local: 1 = repite la lista, 2 = repite el tema
std::atomic<int> g_where{0};         // 0 = en "radio apagada", 1 = siempre en vehiculos, 2 = estacion fija
std::atomic<int> g_fixedStation{-1};
std::atomic<bool> g_wheelStation{true};  // emisora propia en la rueda de radio del juego
std::wstring g_wheelNameFixed;      // nombre fijo en la rueda (vacio = el de la radio elegida)
std::wstring g_wheelLogo;           // imagen para el logo de la rueda (vacio = sin logo propio)
std::atomic<UINT> g_keys[kBindCount];
std::mutex g_lastRadioMutex;
std::wstring g_lastRadio;            // nombre de la radio elegida, para recordarla

int IniInt(const wchar_t* key, int def) {
    std::wstring v = ReadIni(g_ini, L"radio", key, L"");
    if (v.empty()) return def;
    try {
        return std::stoi(v, nullptr, 0);
    } catch (...) {
        return def;
    }
}

void IniWrite(const wchar_t* key, const std::wstring& value) {
    WritePrivateProfileStringW(L"radio", key, value.c_str(), g_ini.c_str());
}

std::wstring Hex(UINT v) {
    wchar_t b[16];
    swprintf_s(b, L"0x%02X", v);
    return b;
}

void LoadConfig() {
    g_ini = ModuleDir() + L"\\ownwave.ini";
    // Instalaciones viejas: si solo existe radio_custom.ini, se sigue usando ese.
    if (!fs::exists(g_ini) && fs::exists(ModuleDir() + L"\\radio_custom.ini")) g_ini = ModuleDir() + L"\\radio_custom.ini";
    fs::path larpRoot = fs::path(ModuleDir()).parent_path().parent_path().parent_path();
    std::wstring dir = ReadIni(g_ini, L"radio", L"carpeta_radios", L"");
    if (dir.empty()) dir = ReadIni(g_ini, L"radio", L"carpeta_musica", L"");  // nombre viejo
    g_radiosDir = dir.empty() ? (larpRoot / L"Radio Custom").wstring() : Expand(dir);
    g_en = Lower(ReadIni(g_ini, L"radio", L"idioma", L"es")) == L"en";
    g_menuClassic = Lower(ReadIni(g_ini, L"radio", L"menu_estilo", L"ownwave")) == L"clasico";
    g_appName = ReadIni(g_ini, L"radio", L"app", L"spotify");
    g_volume = std::clamp(IniInt(L"volumen_radio", 50), 0, 100);
    g_shuffle = IniInt(L"aleatorio", 1) != 0;
    g_enabled = true;  // siempre: la radio del auto o del aparato decide si suena
    g_showCard = IniInt(L"mostrar_tarjeta", IniInt(L"mostrar_titulos", 1)) != 0;
    g_cardImage = IniInt(L"tarjeta_imagen", 1) != 0;
    g_cardStyle = Lower(ReadIni(g_ini, L"radio", L"tarjeta_estilo", L"vidrio")) == L"spotify" ? 1 : 0;
    g_cardPos = std::clamp(IniInt(L"tarjeta_posicion", 0), 0, 3);
    g_cardSize = std::clamp(IniInt(L"tarjeta_tamano", 1), 0, 2);
    g_cardSeconds = std::clamp(IniInt(L"tarjeta_segundos", 6), 2, 30);
    g_pinned = IniInt(L"tarjeta_fija", 0) != 0;
    g_repeat = IniInt(L"repetir_tema", 0) != 0 ? 2 : 1;
    g_wheelStation = IniInt(L"emisora_en_rueda", 1) != 0;
    g_wheelNameFixed = ReadIni(g_ini, L"radio", L"nombre_rueda", L"OwnWave");
    g_wheelLogo = Expand(ReadIni(g_ini, L"radio", L"portada_rueda", L"ownwave_portada.jpg"));
    if (!g_wheelLogo.empty() && fs::path(g_wheelLogo).is_relative()) g_wheelLogo = ModuleDir() + L"\\" + g_wheelLogo;
    g_lastRadio = ReadIni(g_ini, L"radio", L"radio_actual", L"");
    std::wstring where = Lower(ReadIni(g_ini, L"radio", L"estacion_apagada", L"auto"));
    if (where == L"auto" || where.empty()) {
        g_where = 0;
    } else {
        int n = IniInt(L"estacion_apagada", -2);
        g_where = n == -1 ? 1 : 2;
        g_fixedStation = n;
    }
    for (int b = 0; b < kBindCount; ++b) g_keys[b] = static_cast<UINT>(IniInt(kBindIni[b], kBindDefault[b]));
}

void SaveConfig() {
    IniWrite(L"volumen_radio", std::to_wstring(g_volume.load()));
    IniWrite(L"aleatorio", g_shuffle ? L"1" : L"0");
    IniWrite(L"encendida_al_inicio", g_enabled ? L"1" : L"0");
    IniWrite(L"mostrar_tarjeta", g_showCard ? L"1" : L"0");
    IniWrite(L"tarjeta_imagen", g_cardImage ? L"1" : L"0");
    IniWrite(L"tarjeta_estilo", g_cardStyle == 1 ? L"spotify" : L"vidrio");
    IniWrite(L"tarjeta_posicion", std::to_wstring(g_cardPos.load()));
    IniWrite(L"tarjeta_tamano", std::to_wstring(g_cardSize.load()));
    IniWrite(L"tarjeta_segundos", std::to_wstring(g_cardSeconds.load()));
    IniWrite(L"tarjeta_fija", g_pinned ? L"1" : L"0");
    IniWrite(L"repetir_tema", g_repeat == 2 ? L"1" : L"0");
    IniWrite(L"emisora_en_rueda", g_wheelStation ? L"1" : L"0");
    IniWrite(L"app", AppName());
    {
        std::lock_guard lock(g_lastRadioMutex);
        IniWrite(L"radio_actual", g_lastRadio);
    }
    IniWrite(L"estacion_apagada", g_where == 0 ? L"auto" : g_where == 1 ? L"-1" : std::to_wstring(g_fixedStation.load()));
    for (int b = 0; b < kBindCount; ++b) IniWrite(kBindIni[b], Hex(g_keys[b]));
}

// ------------------------------------------------------------------ radios

struct Station {
    std::wstring name;
    fs::path dir;               // vacio para la radio "App de musica"
    bool app = false;
    std::wstring appMatch;      // parte del id de la app (vacio = cualquiera)
    std::wstring playlist;      // enlace de Spotify / YouTube Music
    std::wstring browser;       // .exe del navegador elegido en el Setup (vacio = el predeterminado)
    fs::path logo;              // caratula de la radio (puede no existir)
    bool logoOnly = false;      // radio.ini caratula = radio: siempre el logo, nunca la tapa del tema
    std::vector<fs::path> files;
    bool builtinApp = false;
    bool yt = false;            // playlist de YouTube / YouTube Music: la baja yt-dlp y suena aca mismo
};

const wchar_t* kAudioExt[] = {L".mp3", L".m4a", L".aac", L".wav", L".flac", L".wma"};
const wchar_t* kLogoNames[] = {L"logo.png", L"logo.jpg", L"logo.jpeg", L"cover.png", L"cover.jpg", L"folder.jpg", L"folder.png"};

bool IsAudio(const fs::path& p) {
    std::wstring ext = Lower(p.extension().wstring());
    return std::find(std::begin(kAudioExt), std::end(kAudioExt), ext) != std::end(kAudioExt);
}

fs::path FindLogo(const fs::path& dir) {
    std::error_code ec;
    for (const wchar_t* n : kLogoNames)
        if (fs::is_regular_file(dir / n, ec)) return dir / n;
    // Si no hay ninguno con esos nombres pero hay una sola imagen en la carpeta, esa es la portada.
    fs::path only;
    int images = 0;
    for (auto it = fs::directory_iterator(dir, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        std::wstring ext = Lower(it->path().extension().wstring());
        if (it->is_regular_file(ec) && (ext == L".jpg" || ext == L".jpeg" || ext == L".png")) {
            only = it->path();
            ++images;
        }
    }
    return images == 1 ? only : fs::path{};
}

std::vector<fs::path> AudioFiles(const fs::path& dir, bool recursive) {
    std::vector<fs::path> out;
    std::error_code ec;
    if (recursive) {
        for (auto it = fs::recursive_directory_iterator(dir, fs::directory_options::skip_permission_denied, ec);
             it != fs::recursive_directory_iterator(); it.increment(ec)) {
            if (ec) break;
            if (it->is_regular_file(ec) && IsAudio(it->path())) out.push_back(it->path());
        }
    } else {
        for (auto it = fs::directory_iterator(dir, ec); !ec && it != fs::directory_iterator(); it.increment(ec))
            if (it->is_regular_file(ec) && IsAudio(it->path())) out.push_back(it->path());
    }
    return out;
}

std::vector<Station> ScanStations() {
    std::vector<Station> out;
    std::error_code ec;
    fs::path root = g_radiosDir;
    fs::create_directories(root, ec);
    // Musica suelta en la carpeta principal: una radio "OwnWave".
    if (auto loose = AudioFiles(root, false); !loose.empty()) {
        Station s;
        s.name = L"OwnWave";
        s.dir = root;
        s.files = std::move(loose);
        s.logo = FindLogo(root);
        out.push_back(std::move(s));
    }
    std::vector<fs::path> dirs;
    for (auto it = fs::directory_iterator(root, ec); !ec && it != fs::directory_iterator(); it.increment(ec))
        if (it->is_directory(ec)) dirs.push_back(it->path());
    std::sort(dirs.begin(), dirs.end());
    for (const auto& d : dirs) {
        Station s;
        s.dir = d;
        std::wstring ini = (d / L"radio.ini").wstring();
        s.name = ReadIni(ini, L"radio", L"nombre", d.filename().wstring().c_str());
        const std::wstring tipo = Lower(ReadIni(ini, L"radio", L"tipo", L"local"));
        s.app = tipo == L"app";
        s.appMatch = Lower(ReadIni(ini, L"radio", L"app", L"spotify"));
        s.playlist = ReadIni(ini, L"radio", L"playlist", L"");
        s.browser = ReadIni(ini, L"radio", L"navegador", L"");
        s.logo = FindLogo(d);
        s.logoOnly = Lower(ReadIni(ini, L"radio", L"caratula", L"tema")) == L"radio";
        // YouTube: tipo = youtube, o una radio vieja de YouTube Music en el navegador (tipo = app) con enlace.
        const std::wstring low = Lower(s.playlist);
        const bool ytLink = low.find(L"youtube.com") != std::wstring::npos || low.find(L"youtu.be") != std::wstring::npos;
        if (tipo == L"youtube" || (s.app && s.appMatch.find(L"spotify") == std::wstring::npos && ytLink)) {
            s.yt = true;
            s.app = false;
            if (s.playlist.empty()) continue;  // sin enlace no hay nada que poner
        }
        if (s.app && s.playlist.empty()) continue;  // solo playlists: ya no se controla lo que suene en la app
        if (!s.app && !s.yt) {
            // carpeta = <ruta>: la musica esta en otra carpeta (asi no hay que copiarla).
            const std::wstring src = Expand(ReadIni(ini, L"radio", L"carpeta", L""));
            std::error_code ec2;
            s.files = AudioFiles(!src.empty() && fs::is_directory(src, ec2) ? fs::path(src) : d, true);
            if (s.files.empty()) continue;  // carpeta sin musica: no es una radio
        }
        out.push_back(std::move(s));
    }
    // Sin ninguna radio: una vacia, para que siempre haya algo que mostrar.
    if (out.empty()) {
        Station s;
        s.name = L"OwnWave";
        s.dir = root;
        out.push_back(std::move(s));
    }
    return out;
}

// ------------------------------------------------------------------ estado compartido

std::atomic<bool> g_wantPlay{false};
// Volumen por distancia (1 = al lado; baja al alejarte del auto con la radio prendida).
std::atomic<float> g_distGain{1.0f};
// Baja la musica en llamadas, charlas y escenas (1 = normal).
std::atomic<float> g_duckGain{1.0f};
std::atomic<int> g_nextRequests{0};
std::atomic<int> g_prevRequests{0};
std::atomic<int> g_radioStep{0};       // +1 / -1 por teclas
std::atomic<int> g_radioPick{-1};      // elegida en el menu
std::atomic<bool> g_rescan{false};     // volver a leer las carpetas
std::atomic<bool> g_reshuffle{false};
std::atomic<bool> g_menuOpen{false};
std::atomic<bool> g_saveSoon{false};

std::mutex g_msgMutex;
std::vector<std::string> g_logQueue;
std::string g_helpText;                // aviso corto en el cuadro de ayuda
std::deque<shvi::ui::Action> g_menuInput;

// Cuando hay que mostrar la tarjeta (con g_msgMutex). La imagen ya la armo el hilo de audio.
struct CardInfo {
    uint64_t seq = 0;                  // cambia cada vez que hay que mostrarla
} g_card;
std::atomic<bool> g_curIsApp{false};   // la radio actual es de Spotify / YouTube Music
std::atomic<bool> g_cardTest{false};   // menu: mostrar la tarjeta ahora (vista previa)
std::atomic<bool> g_cardTestShow{false};  // la proxima tarjeta es de prueba: se ve aunque estes a pie
std::atomic<int> g_shuffleToggle{0};   // teclas: cambiar aleatorio / repetir (los atiende el hilo de audio)
std::atomic<int> g_repeatToggle{0};

// Estado que muestran los controles de la tarjeta (solo el hilo de audio).
struct Controls {
    bool playing = true, shuffle = false;
    int repeat = 1;
} g_ctl;

// Lista de radios para el menu (con g_msgMutex).
std::vector<std::string> g_radioNames;
std::atomic<int> g_radioIndex{0};
std::atomic<uint64_t> g_radiosVersion{0};

void QueueLog(const std::string& s) {
    std::lock_guard lock(g_msgMutex);
    g_logQueue.push_back("ownwave: " + s);
}

// Avisos con el diseno de la tarjeta, pegados a ella. Se dibujan en un hilo aparte: el de audio puede estar
// ocupado (bajando una portada, hablando con Spotify) y el volumen tiene que responder enseguida.
std::mutex g_noticeMutex;
std::condition_variable g_noticeCv;
card::Notice g_notice;
card::Image g_noticeCover;  // la tapa de la tarjeta, para el color
uint64_t g_noticeSeq = 0;
std::atomic<ULONGLONG> g_noticeUntil{0};
std::atomic<int> g_noticeW{0}, g_noticeH{0};
std::atomic<float> g_noticeScale{1.0f};

float CardScale() {
    const float sizes[] = {0.8f, 1.0f, 1.25f};
    return sizes[std::clamp(g_cardSize.load(), 0, 2)] * std::max(480, card::ScreenHeight()) / 1080.0f;
}

void NoticeThread() {
    init_apartment(apartment_type::multi_threaded);
    uint64_t done = 0;
    for (;;) {
        card::Notice n;
        {
            std::unique_lock lock(g_noticeMutex);
            g_noticeCv.wait(lock, [&] { return g_noticeSeq != done; });
            done = g_noticeSeq;
            n = g_notice;
            n.cover = g_noticeCover;
        }
        const float scale = CardScale();
        card::Image img = card::RenderNotice(n, static_cast<card::Style>(std::clamp(g_cardStyle.load(), 0, card::kStyleCount - 1)), scale);
        if (img.bgra.empty()) continue;
        g_noticeW = img.w;
        g_noticeH = img.h;
        g_noticeScale = scale;
        card::SetImage(std::move(img), 2);
        g_noticeUntil = GetTickCount64() + (n.value >= 0 ? 1800 : n.text.size() > 45 ? 6000 : 2500);
    }
}

void Help(const std::string& s, int icon = card::kInfo, bool off = false, int value = -1) {
    if (!card::Working()) {  // sin la capa de imagen: el cuadro de ayuda comun
        std::lock_guard lock(g_msgMutex);
        g_helpText = value >= 0 ? s + " " + std::to_string(value) : s;
        return;
    }
    std::string t;
    for (size_t i = 0; i < s.size(); ++i) {  // sin los colores del juego (~b~)
        if (s[i] == '~' && i + 2 < s.size() && s[i + 2] == '~') i += 2;
        else t += s[i];
    }
    if (t.rfind("OwnWave: ", 0) == 0) t.erase(0, 9);
    if (!t.empty()) t[0] = static_cast<char>(toupper(static_cast<unsigned char>(t[0])));
    static std::once_flag once;
    std::call_once(once, [] { std::thread(NoticeThread).detach(); });
    std::lock_guard lock(g_noticeMutex);
    g_notice = {};
    g_notice.icon = icon;
    g_notice.off = off;
    g_notice.text = std::wstring(winrt::to_hstring(t));
    g_notice.value = value;
    ++g_noticeSeq;
    g_noticeCv.notify_one();
}

// Arma la tarjeta (solo desde el hilo de audio). show = true la muestra de nuevo; false solo la
// actualiza si ya se esta viendo (barra de progreso, cambio de estilo).
card::Content g_lastCard;
void RenderCard(card::Content c, bool show) {
    g_lastCard = c;  // con la tapa, por si despues se vuelve a prender la caratula
    if (!g_cardImage) c.cover = {};
    {
        std::lock_guard lock(g_noticeMutex);
        g_noticeCover = c.cover;
    }
    c.controls = g_pinned;
    c.playing = g_ctl.playing;
    c.shuffle = g_ctl.shuffle;
    c.repeat = g_ctl.repeat;
    const float scale = CardScale();
    card::Image img = card::Render(c, static_cast<card::Style>(std::clamp(g_cardStyle.load(), 0, card::kStyleCount - 1)), scale);
    if (img.bgra.empty()) return;
    g_cardW = img.w;
    g_cardH = img.h;
    card::SetImage(std::move(img));
    if (show) {
        std::lock_guard lock(g_msgMutex);
        ++g_card.seq;
    }
}

std::wstring Upper(std::wstring s) {
    CharUpperBuffW(s.data(), static_cast<DWORD>(s.size()));
    return s;
}

std::wstring Clock(double seconds) {
    if (seconds < 0) seconds = 0;
    int t = static_cast<int>(seconds);
    wchar_t b[32];
    if (t >= 3600) swprintf_s(b, L"%d:%02d:%02d", t / 3600, t / 60 % 60, t % 60);
    else swprintf_s(b, L"%d:%02d", t / 60, t % 60);
    return b;
}

// ------------------------------------------------------------------ volumen por app (mezclador de Windows)

// Spotify y YouTube Music emparejan sus temas a unos -14 LUFS: con esto quedan como las radios del juego.
constexpr float kAppGain = 0.47f;

// Pone el volumen de la app (Spotify, YouTube Music...) en el mezclador de Windows mientras suena su radio
// (parejo con las del juego; menos lejos del auto o de la radio portatil, llamadas, charlas) y lo devuelve como estaba.
// Si el juego se cierra de golpe con la app bajada, al volver a abrir se devuelve (ow_app_bajada en el ini).
class AppDimmer {
public:
    // level = volumen final de la app, 0..1; negativo = devolverle el suyo.
    void Apply(const std::wstring& match, float level) {
        if (level < 0 || match.empty()) {
            Restore();
            return;
        }
        if (match != match_) Restore();
        if (vols_.empty()) {
            Grab(match);
            if (vols_.empty()) return;
            match_ = match;
            IniWrite(L"ow_app_bajada", match_ + L"|" + std::to_wstring(vols_.front().second));
        }
        level = std::min(level, 1.0f);
        if (std::abs(level - last_) < 0.004f) return;
        last_ = level;
        for (auto& [v, base] : vols_) v->SetMasterVolume(level, nullptr);
    }
    void Restore() {
        if (vols_.empty()) return;
        for (auto& [v, base] : vols_) v->SetMasterVolume(base, nullptr);
        vols_.clear();
        match_.clear();
        last_ = -1;
        IniWrite(L"ow_app_bajada", L"");
    }
    // Al arrancar: si quedo una app bajada de la vez anterior, se le devuelve el volumen.
    void RestoreLeftover() {
        const std::wstring s = ReadIni(g_ini, L"radio", L"ow_app_bajada", L"");
        const size_t bar = s.find(L'|');
        if (bar == std::wstring::npos) return;
        const float base = std::clamp(std::wcstof(s.c_str() + bar + 1, nullptr), 0.0f, 1.0f);
        Grab(s.substr(0, bar));
        for (auto& [v, b] : vols_) v->SetMasterVolume(base, nullptr);
        vols_.clear();
        IniWrite(L"ow_app_bajada", L"");
    }

private:
    void Grab(const std::wstring& match) {
        try {
            com_ptr<IMMDeviceEnumerator> en;
            check_hresult(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(en.put())));
            com_ptr<IMMDevice> dev;
            check_hresult(en->GetDefaultAudioEndpoint(eRender, eConsole, dev.put()));
            com_ptr<IAudioSessionManager2> mgr;
            check_hresult(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, mgr.put_void()));
            com_ptr<IAudioSessionEnumerator> sessions;
            check_hresult(mgr->GetSessionEnumerator(sessions.put()));
            int count = 0;
            sessions->GetCount(&count);
            for (int i = 0; i < count; ++i) {
                com_ptr<IAudioSessionControl> ctl;
                if (FAILED(sessions->GetSession(i, ctl.put()))) continue;
                auto ctl2 = ctl.try_as<IAudioSessionControl2>();
                DWORD pid = 0;
                if (!ctl2 || FAILED(ctl2->GetProcessId(&pid)) || pid == 0) continue;
                HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
                if (!h) continue;
                wchar_t path[MAX_PATH];
                DWORD len = MAX_PATH;
                const bool ok = QueryFullProcessImageNameW(h, 0, path, &len) != 0;
                CloseHandle(h);
                if (!ok) continue;
                const std::wstring exe = Lower(fs::path(std::wstring(path, len)).filename().wstring());
                if (exe.find(match) == std::wstring::npos) continue;
                auto vol = ctl.try_as<ISimpleAudioVolume>();
                float v = 0;
                if (vol && SUCCEEDED(vol->GetMasterVolume(&v))) vols_.emplace_back(vol, v);
            }
        } catch (...) {
        }
    }
    std::vector<std::pair<com_ptr<ISimpleAudioVolume>, float>> vols_;
    std::wstring match_;
    float last_ = -1;
};

// ------------------------------------------------------------------ imagenes

std::atomic<uint64_t> g_imageIds{1};

// Decodifica una imagen (png, jpg...) a BGRA, como mucho de 256 px de lado.
card::Image Decode(IRandomAccessStream const& stream) {
    card::Image img;
    try {
        auto dec = BitmapDecoder::CreateAsync(stream).get();
        uint32_t w = dec.OrientedPixelWidth(), h = dec.OrientedPixelHeight();
        if (w == 0 || h == 0) return img;
        double k = std::min(1.0, 256.0 / std::max(w, h));
        BitmapTransform tr;
        tr.ScaledWidth(std::max<uint32_t>(1, static_cast<uint32_t>(w * k)));
        tr.ScaledHeight(std::max<uint32_t>(1, static_cast<uint32_t>(h * k)));
        tr.InterpolationMode(BitmapInterpolationMode::Fant);
        auto pd = dec.GetPixelDataAsync(BitmapPixelFormat::Bgra8, BitmapAlphaMode::Straight, tr,
                                        ExifOrientationMode::RespectExifOrientation,
                                        ColorManagementMode::DoNotColorManage).get();
        auto px = pd.DetachPixelData();
        img.w = static_cast<int>(tr.ScaledWidth());
        img.h = static_cast<int>(tr.ScaledHeight());
        img.bgra.assign(px.begin(), px.end());
        if (img.bgra.size() != static_cast<size_t>(img.w) * img.h * 4) return {};
        img.id = g_imageIds++;
    } catch (...) {
        return {};
    }
    return img;
}

card::Image ImageFromFile(const fs::path& p) {
    try {
        auto file = StorageFile::GetFileFromPathAsync(p.wstring()).get();
        return Decode(file.OpenReadAsync().get());
    } catch (...) {
        return {};
    }
}

// La tapa que trae el archivo de musica (si la tiene).
card::Image ImageFromTrack(const fs::path& p) {
    try {
        auto file = StorageFile::GetFileFromPathAsync(p.wstring()).get();
        auto th = file.GetThumbnailAsync(ThumbnailMode::MusicView, 256, ThumbnailOptions::UseCurrentScale).get();
        if (!th || th.Type() != ThumbnailType::Image) return {};
        return Decode(th);
    } catch (...) {
        return {};
    }
}

// Titulo y artista de las etiquetas del archivo; si no tiene, del nombre "Artista - Titulo".
void TrackTags(const fs::path& p, std::wstring& title, std::wstring& artist) {
    title = p.stem().wstring();
    artist.clear();
    if (p.empty()) return;
    try {
        auto file = StorageFile::GetFileFromPathAsync(p.wstring()).get();
        auto m = file.Properties().GetMusicPropertiesAsync().get();
        if (!m.Title().empty()) title = std::wstring(m.Title());
        artist = std::wstring(m.Artist());
        if (artist.empty()) artist = std::wstring(m.AlbumArtist());
    } catch (...) {
    }
    if (artist.empty()) {
        if (auto k = title.find(L" - "); k != std::wstring::npos) {
            artist = title.substr(0, k);
            title = title.substr(k + 3);
        }
    }
}

// Baja la caratula de una playlist de Spotify / YouTube (oEmbed) y la guarda como logo.jpg.
fs::path FetchPlaylistLogo(const Station& s) {
    if (s.playlist.empty() || s.dir.empty()) return {};
    std::wstring link = s.playlist, oembed;
    std::wstring low = Lower(link);
    auto enc = [](const std::wstring& u) { return std::wstring(winrt::Windows::Foundation::Uri::EscapeComponent(u)); };
    if (low.find(L"spotify") != std::wstring::npos) {
        if (low.rfind(L"spotify:", 0) == 0) {  // spotify:playlist:ID -> enlace web
            std::wstring rest = link.substr(8);
            std::replace(rest.begin(), rest.end(), L':', L'/');
            link = L"https://open.spotify.com/" + rest;
        }
        oembed = L"https://open.spotify.com/oembed?url=" + enc(link);
    } else if (low.find(L"youtube") != std::wstring::npos || low.find(L"youtu.be") != std::wstring::npos) {
        if (auto p = low.find(L"list="); p != std::wstring::npos) {
            std::wstring id = link.substr(p + 5);
            if (auto amp = id.find(L'&'); amp != std::wstring::npos) id.resize(amp);
            link = L"https://www.youtube.com/playlist?list=" + id;
        }
        oembed = L"https://www.youtube.com/oembed?format=json&url=" + enc(link);
    } else {
        return {};
    }
    try {
        winrt::Windows::Web::Http::HttpClient http;
        std::wstring json(http.GetStringAsync(winrt::Windows::Foundation::Uri(oembed)).get());
        auto k = json.find(L"\"thumbnail_url\"");
        if (k == std::wstring::npos) return {};
        auto a = json.find(L'"', json.find(L':', k) + 1);
        auto b = json.find(L'"', a + 1);
        if (a == std::wstring::npos || b == std::wstring::npos) return {};
        std::wstring url = json.substr(a + 1, b - a - 1);
        for (size_t i; (i = url.find(L"\\/")) != std::wstring::npos;) url.replace(i, 2, L"/");
        auto buf = http.GetBufferAsync(winrt::Windows::Foundation::Uri(url)).get();
        fs::path out = s.dir / L"logo.jpg";
        std::ofstream f(out, std::ios::binary);
        f.write(reinterpret_cast<const char*>(buf.data()), buf.Length());
        f.close();
        QueueLog("caratula de la playlist guardada: " + Utf8(out.wstring()));
        return out;
    } catch (hresult_error const& e) {
        QueueLog("no se pudo bajar la caratula de la playlist: " + Utf8(std::wstring(e.message())));
    } catch (...) {
    }
    return {};
}

// Spotify y los navegadores se ponen adelante al abrir un enlace y te sacan del juego. Si el juego esta
// adelante: se les prohibe robar el foco y, si igual una ventana de esas aparece encima en los proximos
// segundos, se minimiza y se vuelve al juego. Otras ventanas (si cambiaste vos) no se tocan.
// La ventana del juego: la de adelante si es nuestra, si no la ventana visible mas grande del proceso.
HWND GameWindow() {
    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    if (fg) GetWindowThreadProcessId(fg, &pid);
    if (fg && pid == GetCurrentProcessId()) return fg;
    struct Best {
        HWND w = nullptr;
        LONG area = 0;
    } best;
    EnumWindows(
        [](HWND w, LPARAM p) -> BOOL {
            DWORD id = 0;
            GetWindowThreadProcessId(w, &id);
            if (id != GetCurrentProcessId() || !IsWindowVisible(w) || GetWindow(w, GW_OWNER)) return TRUE;
            RECT r{};
            GetWindowRect(w, &r);
            LONG a = (r.right - r.left) * (r.bottom - r.top);
            auto* b = reinterpret_cast<Best*>(p);
            if (a > b->area) *b = {w, a};
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&best));
    return best.w;
}

// Trae el juego adelante aunque Windows no quiera (se engancha al hilo de la ventana de adelante).
void BringToFront(HWND w) {
    HWND fg = GetForegroundWindow();
    DWORD fgThread = fg ? GetWindowThreadProcessId(fg, nullptr) : 0, me = GetCurrentThreadId();
    bool attached = fgThread && fgThread != me && AttachThreadInput(me, fgThread, TRUE);
    if (IsIconic(w)) ShowWindow(w, SW_RESTORE);
    SetForegroundWindow(w);
    SetFocus(w);
    if (attached) AttachThreadInput(me, fgThread, FALSE);
}

void KeepGameInFront(std::wstring extra = L"") {
    HWND game = GameWindow();
    if (!game) {
        QueueLog("ownwave: no se encontro la ventana del juego para cuidarla");
        return;
    }
    LockSetForegroundWindow(LSFW_LOCK);  // solo sirve si el juego esta adelante, si no no hace nada
    std::thread([game, extra] {
        auto exeOf = [](HWND w) {
            DWORD p = 0;
            GetWindowThreadProcessId(w, &p);
            std::wstring name;
            if (HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, p)) {
                wchar_t path[MAX_PATH];
                DWORD len = MAX_PATH;
                if (QueryFullProcessImageNameW(h, 0, path, &len)) name = Lower(fs::path(std::wstring(path, len)).stem().wstring());
                CloseHandle(h);
            }
            return name;
        };
        auto isIntruder = [&](const std::wstring& exe) {
            bool intruder = exe == L"spotify" || exe == L"launcher" ||  // Opera arranca con launcher.exe
                            exe.find(L"youtube") != std::wstring::npos ||  // apps de YouTube Music
                            (!extra.empty() && exe == extra);  // la app elegida en el Setup (ytm-rs...)
            for (const wchar_t* b : kBrowsers)
                if (exe == b) intruder = true;
            return intruder;
        };
        // Solo si lo que estaba adelante antes era el juego: si vos te fuiste a otra ventana, no se toca nada.
        HWND before = game;
        for (int i = 0; i < 200; ++i) {  // 20 segundos (Spotify cerrado tarda en abrir)
            Sleep(100);
            if (!IsWindow(game)) break;
            HWND fg = GetForegroundWindow();
            if (!fg) continue;
            if (fg == game) {
                before = game;
                // Chrome a veces aparece encima del juego sin quedarse con el foco: se minimizan las ventanas
                // de esas apps que esten por encima del juego (EnumWindows va de arriba hacia abajo).
                struct Scan {
                    HWND game;
                    std::vector<HWND> above;
                } scan{game, {}};
                EnumWindows(
                    [](HWND w, LPARAM p) -> BOOL {
                        auto* sc = reinterpret_cast<Scan*>(p);
                        if (w == sc->game) return FALSE;
                        if (IsWindowVisible(w) && !IsIconic(w) && !GetWindow(w, GW_OWNER)) sc->above.push_back(w);
                        return TRUE;
                    },
                    reinterpret_cast<LPARAM>(&scan));
                for (HWND w : scan.above) {
                    std::wstring exe = exeOf(w);
                    if (!isIntruder(exe)) continue;
                    RECT r{};
                    GetWindowRect(w, &r);
                    if (r.right - r.left < 200 || r.bottom - r.top < 150) continue;  // avisos chiquitos no
                    RECT g{}, both{};
                    GetWindowRect(game, &g);
                    if (!IntersectRect(&both, &r, &g)) continue;  // en otro monitor: no tapa el juego
                    ShowWindow(w, SW_SHOWMINNOACTIVE);
                    QueueLog("ownwave: " + Utf8(exe) + " quedo encima del juego; se minimizo");
                }
                continue;
            }
            std::wstring exe = exeOf(fg);
            bool intruder = isIntruder(exe);
            if (!intruder) {
                before = fg;
                continue;
            }
            if (before != game) continue;
            ShowWindow(fg, SW_SHOWMINNOACTIVE);
            BringToFront(game);
            QueueLog("ownwave: " + Utf8(exe) + " se puso adelante; se minimizo y se volvio al juego");
        }
        LockSetForegroundWindow(LSFW_UNLOCK);
    }).detach();
}

// Hay un proceso con ese .exe abierto ("ytm-rs").
bool ExeRunning(const std::wstring& stem) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W pe{sizeof(pe)};
    bool found = false;
    for (BOOL ok = Process32FirstW(snap, &pe); ok && !found; ok = Process32NextW(snap, &pe))
        found = Lower(fs::path(pe.szExeFile).stem().wstring()) == stem;
    CloseHandle(snap);
    return found;
}

// La app de musica elegida en el Setup en vez de un navegador (ytm-rs, YouTube Music...): el nombre de su .exe.
std::wstring CustomAppStem(const Station& s) {
    if (s.browser.empty()) return L"";
    std::wstring stem = Lower(fs::path(s.browser).stem().wstring());
    for (const wchar_t* b : kBrowsers)
        if (stem == b) return L"";
    return stem;
}

// Abre la playlist en su app o en el navegador. YouTube Music arranca solo con "watch?list=".
void OpenPlaylist(const Station& s) {
    if (s.playlist.empty()) return;
    std::wstring link = s.playlist, low = Lower(link);
    if (low.find(L"open.spotify.com/") != std::wstring::npos) {  // a la app de Spotify
        std::wstring rest = link.substr(low.find(L"open.spotify.com/") + 17);
        if (auto q = rest.find(L'?'); q != std::wstring::npos) rest.resize(q);
        std::replace(rest.begin(), rest.end(), L'/', L':');
        // Sin autoplay Spotify solo muestra la playlist y sigue sonando lo de antes.
        link = L"spotify:" + rest + L"?autoplay=true";
    } else if (low.find(L"music.youtube.com/playlist") != std::wstring::npos) {
        if (auto p = low.find(L"list="); p != std::wstring::npos) link = L"https://music.youtube.com/watch?" + link.substr(p);
    }
    // Una app propia que no entiende enlaces de playlist (ytm-rs): si ya esta abierta no se la vuelve a
    // lanzar (solo se pondria adelante); el mod le da play a lo que tenga. Si esta cerrada, se abre.
    if (std::wstring stem = CustomAppStem(s); !stem.empty() && ExeRunning(stem)) {
        QueueLog("playlist: " + Utf8(stem) + " ya esta abierto, se le da play sin abrirlo de nuevo");
        return;
    }
    // En el navegador elegido en el Setup o el predeterminado (o en la app de Spotify), sin ponerse adelante.
    KeepGameInFront(CustomAppStem(s));
    std::error_code ec;
    bool own = !s.browser.empty() && link.rfind(L"spotify:", 0) != 0 && fs::exists(s.browser, ec);
    if (own)
        ShellExecuteW(nullptr, L"open", s.browser.c_str(), (L"\"" + link + L"\"").c_str(), nullptr, SW_SHOWMINNOACTIVE);
    else
        ShellExecuteW(nullptr, L"open", link.c_str(), nullptr, nullptr, SW_SHOWMINNOACTIVE);
    QueueLog("playlist abierta: " + Utf8(link) + (own ? " con " + Utf8(s.browser) : std::string()));
}

// YouTube Music en el navegador no deja cambiar aleatorio / repetir desde Windows, pero tiene teclas
// propias ("s" aleatorio, "r" repetir). Se le mandan a su ventana sin traerla adelante. Anda si la
// pestana de YouTube Music es la que se ve en esa ventana (aunque este minimizada).
// Algun navegador esta sacando sonido ahora (en el mezclador de Windows).
bool BrowserAudioActive() {
    try {
        com_ptr<IMMDeviceEnumerator> en;
        check_hresult(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(en.put())));
        com_ptr<IMMDevice> dev;
        check_hresult(en->GetDefaultAudioEndpoint(eRender, eConsole, dev.put()));
        com_ptr<IAudioSessionManager2> mgr;
        check_hresult(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, mgr.put_void()));
        com_ptr<IAudioSessionEnumerator> sessions;
        check_hresult(mgr->GetSessionEnumerator(sessions.put()));
        int count = 0;
        sessions->GetCount(&count);
        for (int i = 0; i < count; ++i) {
            com_ptr<IAudioSessionControl> ctl;
            if (FAILED(sessions->GetSession(i, ctl.put()))) continue;
            AudioSessionState state = AudioSessionStateInactive;
            if (FAILED(ctl->GetState(&state)) || state != AudioSessionStateActive) continue;
            auto ctl2 = ctl.try_as<IAudioSessionControl2>();
            DWORD pid = 0;
            if (!ctl2 || FAILED(ctl2->GetProcessId(&pid)) || pid == 0) continue;
            HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (!h) continue;
            wchar_t path[MAX_PATH];
            DWORD len = MAX_PATH;
            bool ok = QueryFullProcessImageNameW(h, 0, path, &len) != 0;
            CloseHandle(h);
            if (!ok) continue;
            std::wstring exe = Lower(fs::path(std::wstring(path, len)).stem().wstring());
            for (const wchar_t* b : kBrowsers)
                if (exe == b) return true;
        }
    } catch (...) {
    }
    return false;
}

// Estado de la ventana de YouTube Music segun su titulo: -1 no hay, 1 sin tema ("YouTube Music - Opera"),
// 0 con un tema puesto ("Tema - YouTube Music"). Sirve aunque el navegador no avise nada a Windows.
int YtMusicWindowState() {
    int state = -1;
    EnumWindows(
        [](HWND w, LPARAM p) -> BOOL {
            if (!IsWindowVisible(w)) return TRUE;
            wchar_t title[512];
            if (!GetWindowTextW(w, title, 512)) return TRUE;
            if (!wcsstr(title, L"YouTube Music")) return TRUE;
            int* st = reinterpret_cast<int*>(p);
            int now = wcsncmp(title, L"YouTube Music", 13) == 0 ? 1 : 0;
            if (*st != 0) *st = now;  // si alguna ventana tiene un tema, gana
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&state));
    return state;
}

bool SendYtMusicKey(wchar_t ch) {
    struct Find {
        HWND w = nullptr;
    } f;
    EnumWindows(
        [](HWND w, LPARAM p) -> BOOL {
            wchar_t title[512];
            if (!IsWindowVisible(w) || !GetWindowTextW(w, title, 512)) return TRUE;
            if (!wcsstr(title, L"YouTube Music")) return TRUE;
            reinterpret_cast<Find*>(p)->w = w;
            return FALSE;
        },
        reinterpret_cast<LPARAM>(&f));
    if (!f.w) return false;
    // La pestana que se ve: al cerrar pestanas quedan otras piezas ocultas que ya no reciben teclas.
    HWND target = nullptr;
    for (HWND tab = FindWindowExW(f.w, nullptr, L"Chrome_RenderWidgetHostHWND", nullptr); tab;
         tab = FindWindowExW(f.w, tab, L"Chrome_RenderWidgetHostHWND", nullptr))
        if (IsWindowVisible(tab)) target = tab;
    if (!target) target = f.w;
    UINT vk = static_cast<UINT>(towupper(ch));
    UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    LPARAM down = 1 | (static_cast<LPARAM>(scan) << 16);
    LPARAM up = down | (1LL << 30) | (1LL << 31);
    PostMessageW(target, WM_KEYDOWN, vk, down);
    PostMessageW(target, WM_CHAR, ch, down);
    PostMessageW(target, WM_KEYUP, vk, up);
    QueueLog(std::string("tecla '") + static_cast<char>(ch) + "' mandada a YouTube Music");
    return true;
}

// ------------------------------------------------------------------ reproduccion local

// Radios del juego, medidas adentro del auto: entre -20 y -23 LUFS.
constexpr float kGameLoudness = -21.0f;

// Volumen (0..1000) para que el tema quede tan fuerte como las radios del juego. gain se acerca de a poco si la
// medida llega con el tema ya sonando; 0 = tema nuevo.
int PlayerVolume(const fs::path& file, float& gain) {
    float l = loudness::Get(file);
    if (l == loudness::kUnknown) l = -8.0f;  // todavia no se midio: como un tema fuerte, para no asustar
    const float want = std::pow(10.0f, (kGameLoudness - l) / 20.0f);
    gain = gain <= 0 ? want : gain + (want - gain) * 0.3f;
    return static_cast<int>(1000 * std::clamp(gain * g_volume.load() / 50.0f * g_distGain.load() * g_duckGain.load(), 0.0f, 1.0f));
}

class LocalPlayer {
public:
    void Start(const Station& s) {
        Stop();
        files_ = s.files;
        if (g_shuffle) {
            std::mt19937 rng(static_cast<unsigned>(GetTickCount64()));
            std::shuffle(files_.begin(), files_.end(), rng);
        } else {
            std::sort(files_.begin(), files_.end());
        }
        if (files_.empty()) return;
        player_ = MediaPlayer();
        player_.AudioCategory(MediaPlayerAudioCategory::GameMedia);
        player_.CommandManager().IsEnabled(false);
        player_.MediaEnded([this](auto&&, auto&&) { ended_ = true; });
        player_.MediaFailed([this](auto&&, MediaPlayerFailedEventArgs const& e) {
            QueueLog("no se pudo reproducir: " + Utf8(std::wstring(e.ErrorMessage())));
            failed_ = true;
            ended_ = true;
        });
        lastVolume_ = -1;
        Load(0);
    }

    // Devuelve true si cambio el tema (para mostrar la tarjeta).
    bool Tick(bool want, int next, int prev) {
        if (!player_ || files_.empty()) return false;
        if (int v = PlayerVolume(path_, gain_); v != lastVolume_) {
            lastVolume_ = v;
            player_.Volume(v / 1000.0);
        }
        size_t n = files_.size();
        bool changed = false;
        bool ended = ended_.exchange(false), failed = failed_.exchange(false);
        if (ended && !failed && g_repeat == 2 && next == 0 && prev == 0) {  // repetir el tema
            Load(index_);
            if (want) player_.Play();
        } else if (ended || next > 0) {
            Load((index_ + std::max(next, 1)) % n);
            changed = true;
        } else if (prev > 0) {
            Load((index_ + n - (prev % n)) % n);
            changed = true;
        }
        if (changed && want) player_.Play();
        if (want && !playing_) {
            player_.Play();
            playing_ = true;
        } else if (!want && playing_) {
            player_.Pause();
            playing_ = false;
        }
        return changed;
    }

    // Cambia el orden sin cortar el tema que suena: queda primero y el resto se mezcla u ordena.
    void SetShuffle(bool on) {
        if (files_.empty()) return;
        fs::path cur = files_[index_];
        files_.erase(files_.begin() + static_cast<std::ptrdiff_t>(index_));
        if (on) {
            std::mt19937 rng(static_cast<unsigned>(GetTickCount64()));
            std::shuffle(files_.begin(), files_.end(), rng);
        } else {
            std::sort(files_.begin(), files_.end());
        }
        files_.insert(files_.begin(), cur);
        index_ = 0;
    }

    void Stop() {
        if (player_) player_.Close();
        player_ = nullptr;
        playing_ = false;
        files_.clear();
    }

    std::wstring Title() const { return files_.empty() ? L"" : files_[index_].stem().wstring(); }

    // Segundos: por donde va y cuanto dura el tema (dur 0 = no se sabe todavia).
    void Progress(double& pos, double& dur) const {
        pos = dur = 0;
        if (!player_) return;
        try {
            auto ps = player_.PlaybackSession();
            pos = std::chrono::duration<double>(ps.Position()).count();
            dur = std::chrono::duration<double>(ps.NaturalDuration()).count();
        } catch (...) {
        }
    }
    fs::path Current() const { return files_.empty() ? fs::path() : files_[index_]; }

private:
    void Load(size_t i) {
        index_ = i;
        path_ = files_[i];
        gain_ = 0;
        try {
            auto file = StorageFile::GetFileFromPathAsync(files_[i].wstring()).get();
            player_.Source(MediaSource::CreateFromStorageFile(file));
        } catch (hresult_error const& e) {
            QueueLog("no se pudo abrir " + Utf8(files_[i].filename().wstring()) + ": " + Utf8(std::wstring(e.message())));
            ended_ = true;
        }
    }

    std::vector<fs::path> files_;
    size_t index_ = 0;
    MediaPlayer player_{nullptr};
    std::atomic<bool> ended_{false};
    std::atomic<bool> failed_{false};
    bool playing_ = false;
    int lastVolume_ = -1;
    fs::path path_;    // lo que suena
    float gain_ = 0;
};

// ------------------------------------------------------------------ YouTube (yt-dlp)
//
// Radio de YouTube / YouTube Music: yt-dlp lee la playlist y baja el audio de cada tema (m4a) a una cache,
// y suena con el mismo reproductor que la musica local, sin navegador. yt-dlp y deno (que yt-dlp necesita
// para YouTube) se bajan solos la primera vez a ownwave_youtube\ (al lado del mod); yt-dlp se actualiza
// una vez por dia. Todo eso corre en un hilo aparte (YtWorker): el hilo de audio solo pide temas.

struct YtEntry {
    std::wstring id, title, artist;
};

std::wstring YtDir() { return ModuleDir() + L"\\ownwave_youtube"; }
fs::path YtCacheDir() { return fs::path(YtDir()) / L"cache"; }
fs::path YtExe() { return fs::path(YtDir()) / L"yt-dlp.exe"; }
fs::path DenoExe() { return fs::path(YtDir()) / L"deno.exe"; }

// Va al log del mod y tambien a ownwave_youtube\registro.txt (se empieza de nuevo en cada sesion).
void YtLog(const std::string& s) {
    QueueLog(s);
    static std::mutex m;
    static bool fresh = true;
    std::lock_guard lk(m);
    std::error_code ec;
    fs::create_directories(YtDir(), ec);
    std::ofstream f(fs::path(YtDir()) / L"registro.txt", fresh ? std::ios::trunc : std::ios::app);
    fresh = false;
    SYSTEMTIME t;
    GetLocalTime(&t);
    char ts[32];
    sprintf_s(ts, "[%02d:%02d:%02d] ", t.wHour, t.wMinute, t.wSecond);
    f << ts << s << "\n";
}

std::wstring TrimWs(std::wstring v) {
    while (!v.empty() && iswspace(v.back())) v.pop_back();
    while (!v.empty() && iswspace(v.front())) v.erase(v.begin());
    return v;
}

// La playlist del enlace: list=ID -> la pagina de la playlist (sirve para YouTube y YouTube Music).
std::wstring YtListUrl(const std::wstring& link) {
    std::wstring low = Lower(link);
    if (auto p = low.find(L"list="); p != std::wstring::npos) {
        std::wstring id = link.substr(p + 5);
        if (auto amp = id.find_first_of(L"&#"); amp != std::wstring::npos) id.resize(amp);
        if (!id.empty() && id.rfind(L"RD", 0) != 0) return L"https://www.youtube.com/playlist?list=" + id;
    }
    return link;
}

// Archivo donde se guarda la lista leida, para que la proxima vez arranque enseguida.
fs::path YtListFile(const std::wstring& url) {
    std::wstring low = Lower(url), k;
    auto p = low.find(L"list=");
    for (wchar_t c : p != std::wstring::npos ? url.substr(p + 5) : url)
        if (iswalnum(c) || c == L'-' || c == L'_') k += c;
    if (k.size() > 60) k.resize(60);
    return YtCacheDir() / ((k.empty() ? std::wstring(L"lista") : k) + L".lista.txt");
}

// El audio ya bajado de un tema (vacio si todavia no esta).
fs::path YtCached(const std::wstring& id) {
    static const wchar_t* exts[] = {L".m4a", L".webm", L".mp4", L".opus", L".mp3"};
    std::error_code ec;
    for (const wchar_t* e : exts) {
        fs::path p = YtCacheDir() / (id + e);
        if (fs::is_regular_file(p, ec)) return p;
    }
    return {};
}

// "LiSA Official YouTube Channel" -> "LiSA", "Akano - Topic" -> "Akano".
std::wstring YtCleanArtist(std::wstring a) {
    static const wchar_t* tails[] = {L" - topic", L"vevo", L" official youtube channel", L" official youtube",
                                     L" official channel", L" official", L" channel"};
    for (bool again = true; again;) {
        again = false;
        a = TrimWs(a);
        std::wstring low = Lower(a);
        for (const wchar_t* t : tails) {
            std::wstring tl = t;
            if (low == TrimWs(tl)) return L"";
            if (low.size() > tl.size() && low.compare(low.size() - tl.size(), tl.size(), tl) == 0) {
                a.resize(a.size() - tl.size());
                again = true;
                break;
            }
        }
    }
    return a;
}

std::vector<std::wstring> SplitTabs(const std::wstring& line) {
    std::vector<std::wstring> out;
    size_t a = 0;
    for (size_t b; (b = line.find(L'\t', a)) != std::wstring::npos; a = b + 1) out.push_back(line.substr(a, b - a));
    out.push_back(line.substr(a));
    return out;
}

std::vector<std::wstring> Lines(const std::string& utf8) {
    std::vector<std::wstring> out;
    std::wstring all = Wide(utf8), cur;
    for (wchar_t c : all) {
        if (c == L'\n') {
            if (!cur.empty() && cur.back() == L'\r') cur.pop_back();
            out.push_back(std::move(cur));
            cur.clear();
        } else {
            cur += c;
        }
    }
    if (!cur.empty()) out.push_back(std::move(cur));
    return out;
}

std::string ReadFileUtf8(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

// La ultima linea con "ERROR" de lo que escribio yt-dlp (para el log).
std::string YtError(const std::string& out) {
    std::string last;
    for (const auto& l : Lines(out))
        if (l.find(L"ERROR") != std::wstring::npos) last = Utf8(l);
    if (last.empty() && !out.empty()) last = out.substr(out.size() > 300 ? out.size() - 300 : 0);
    return last;
}

// Los procesos de yt-dlp se cierran solos si se cierra el juego.
HANDLE YtJob() {
    static HANDLE job = [] {
        HANDLE j = CreateJobObjectW(nullptr, nullptr);
        if (j) {
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION li{};
            li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            SetInformationJobObject(j, JobObjectExtendedLimitInformation, &li, sizeof(li));
        }
        return j;
    }();
    return job;
}

// Corre un programa sin ventana (en ownwave_youtube) y junta lo que escribe. Devuelve su codigo de
// salida, o -1 si no arranco o tardo mas de timeoutMs (entonces se lo corta).
int RunHidden(std::wstring cmd, std::string& out, DWORD timeoutMs) {
    out.clear();
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return -1;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdInput = nul;
    si.hStdOutput = wr;
    si.hStdError = wr;
    PROCESS_INFORMATION pi{};
    const std::wstring dir = YtDir();
    BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE,
                             CREATE_NO_WINDOW | CREATE_SUSPENDED | IDLE_PRIORITY_CLASS, nullptr, dir.c_str(), &si, &pi);
    CloseHandle(wr);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!ok) {
        CloseHandle(rd);
        return -1;
    }
    if (HANDLE j = YtJob()) AssignProcessToJobObject(j, pi.hProcess);
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    const ULONGLONG until = GetTickCount64() + timeoutMs;
    ULONGLONG exitedAt = 0;
    bool timedOut = false;
    char buf[4096];
    for (;;) {
        DWORD avail = 0;
        if (!PeekNamedPipe(rd, nullptr, 0, nullptr, &avail, nullptr)) break;  // nadie mas escribe: termino
        if (avail) {
            DWORD got = 0;
            if (!ReadFile(rd, buf, std::min<DWORD>(avail, sizeof(buf)), &got, nullptr) || got == 0) break;
            out.append(buf, got);
            continue;
        }
        const ULONGLONG now = GetTickCount64();
        if (WaitForSingleObject(pi.hProcess, 0) == WAIT_OBJECT_0) {
            if (!exitedAt) exitedAt = now;
            else if (now - exitedAt > 1500) break;  // termino y quedo algun hijo con la tuberia abierta
        }
        if (now > until) {
            timedOut = true;
            break;
        }
        Sleep(50);
    }
    if (timedOut) {
        if (HANDLE j = YtJob()) TerminateJobObject(j, 1);  // solo corre uno a la vez: es este
        else TerminateProcess(pi.hProcess, 1);
    }
    WaitForSingleObject(pi.hProcess, 5000);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(rd);
    return timedOut ? -1 : static_cast<int>(code);
}

// Baja un archivo (siguiendo redirecciones) a dest. false si fallo.
bool DownloadTo(const std::wstring& url, const fs::path& dest, uint64_t minBytes) {
    fs::path part = dest;
    part += L".part";
    std::error_code ec;
    uint64_t total = 0;
    try {
        using namespace winrt::Windows::Web::Http;
        HttpClient http;
        http.DefaultRequestHeaders().UserAgent().TryParseAdd(L"OwnWave");
        auto resp = http.GetAsync(winrt::Windows::Foundation::Uri(url), HttpCompletionOption::ResponseHeadersRead).get();
        resp.EnsureSuccessStatusCode();
        auto in = resp.Content().ReadAsInputStreamAsync().get();
        std::ofstream f(part, std::ios::binary | std::ios::trunc);
        Buffer b(1 << 20);
        for (;;) {
            auto r = in.ReadAsync(b, b.Capacity(), InputStreamOptions::None).get();
            if (r.Length() == 0) break;
            f.write(reinterpret_cast<const char*>(r.data()), r.Length());
            total += r.Length();
        }
        f.close();
        if (!f) throw hresult_error(E_FAIL, L"no se pudo escribir el archivo");
    } catch (hresult_error const& e) {
        YtLog("no se pudo bajar " + Utf8(url) + ": " + Utf8(std::wstring(e.message())));
        fs::remove(part, ec);
        return false;
    } catch (...) {
        fs::remove(part, ec);
        return false;
    }
    if (total < minBytes) {
        YtLog("no se pudo bajar " + Utf8(url) + ": llego incompleto");
        fs::remove(part, ec);
        return false;
    }
    fs::remove(dest, ec);
    fs::rename(part, dest, ec);
    return !ec;
}

std::wstring YtCmd() {
    return L"\"" + YtExe().wstring() + L"\" --ignore-config --encoding utf-8 --no-warnings --js-runtimes \"deno:" +
           DenoExe().wstring() + L"\"";
}

// Deja yt-dlp y deno listos (los baja la primera vez; yt-dlp se actualiza una vez por dia).
bool YtEnsureTools() {
    std::error_code ec;
    fs::create_directories(YtCacheDir(), ec);
    const fs::path yt = YtExe(), deno = DenoExe(), stamp = fs::path(YtDir()) / L"yt-dlp_actualizado.txt";
    const bool fresh = !fs::exists(yt, ec) || !fs::exists(deno, ec);
    if (fresh) {
        Help(T("~b~OwnWave~s~: preparando YouTube (solo la primera vez: baja unos 70 MB)...",
               "~b~OwnWave~s~: getting YouTube ready (first time only: about 70 MB download)..."));
        YtLog("youtube: bajando yt-dlp y deno a " + Utf8(YtDir()));
    }
    if (!fs::exists(yt, ec) && !DownloadTo(L"https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp.exe", yt, 5000000))
        return false;
    if (!fs::exists(deno, ec)) {
        const fs::path zip = fs::path(YtDir()) / L"deno.zip";
        if (!DownloadTo(L"https://github.com/denoland/deno/releases/latest/download/deno-x86_64-pc-windows-msvc.zip", zip, 10000000))
            return false;
        wchar_t sys[MAX_PATH];
        GetSystemDirectoryW(sys, MAX_PATH);
        std::string out;
        int rc = RunHidden(L"\"" + std::wstring(sys) + L"\\tar.exe\" -xf deno.zip deno.exe", out, 180000);
        fs::remove(zip, ec);
        if (rc != 0 || !fs::exists(deno, ec)) {
            YtLog("youtube: no se pudo descomprimir deno: " + out);
            return false;
        }
    }
    auto t = fs::last_write_time(stamp, ec);
    if (!fresh && (ec || fs::file_time_type::clock::now() - t > std::chrono::hours(20))) {
        std::string out;
        int rc = RunHidden(L"\"" + yt.wstring() + L"\" -U", out, 180000);
        auto lines = Lines(out);
        YtLog("youtube: yt-dlp -U (" + std::to_string(rc) + "): " + (lines.empty() ? std::string() : Utf8(lines.back())));
    }
    if (fresh || ec || fs::file_time_type::clock::now() - t > std::chrono::hours(20)) std::ofstream(stamp) << "yt-dlp -U\n";
    if (fresh) {
        YtLog("youtube: herramientas listas");
        Help(T("~b~OwnWave~s~: YouTube listo", "~b~OwnWave~s~: YouTube ready"));
    }
    return true;
}

std::vector<YtEntry> YtLoadList(const std::wstring& url) {
    std::vector<YtEntry> out;
    std::error_code ec;
    const fs::path f = YtListFile(url);
    if (!fs::is_regular_file(f, ec)) return out;
    for (const auto& l : Lines(ReadFileUtf8(f))) {
        auto p = SplitTabs(l);
        if (p.size() >= 3 && p[0].size() == 11) out.push_back({p[0], p[1], p[2]});
    }
    return out;
}

void YtSaveList(const std::wstring& url, const std::vector<YtEntry>& list) {
    std::wstring all;
    for (const auto& e : list) all += e.id + L"\t" + e.title + L"\t" + e.artist + L"\n";
    std::ofstream(YtListFile(url), std::ios::binary | std::ios::trunc) << Utf8(all);
}

// Lee los temas de la playlist (sin bajar nada). false si no se pudo.
bool YtFetchList(const std::wstring& url, std::vector<YtEntry>& out) {
    out.clear();
    std::string txt;
    int rc = RunHidden(YtCmd() + L" --flat-playlist --ignore-errors --print \"OW\t%(id)s\t%(title|)s\t%(channel,uploader|)s\" \"" + url + L"\"",
                       txt, 240000);
    std::set<std::wstring> seen;
    for (const auto& l : Lines(txt)) {
        auto p = SplitTabs(l);
        if (p.size() < 4 || p[0] != L"OW" || p[1].size() != 11 || !seen.insert(p[1]).second) continue;
        std::wstring low = Lower(p[2]);
        if (low == L"[private video]" || low == L"[deleted video]") continue;
        out.push_back({p[1], p[2], p[3]});
    }
    YtLog("youtube: playlist con " + std::to_string(out.size()) + " temas (" + std::to_string(rc) + ")");
    if (out.empty()) YtLog("youtube: no se pudo leer la playlist: " + YtError(txt));
    return !out.empty();
}

// Baja el audio de un tema. 0 = listo, 1 = fallo (se puede reintentar), 2 = no se puede (privado, borrado...).
int YtDownload(const std::wstring& id) {
    std::error_code ec;
    const fs::path cover = YtCacheDir() / (id + L".jpg");
    if (!fs::exists(cover, ec)) DownloadTo(L"https://i.ytimg.com/vi/" + id + L"/mqdefault.jpg", cover, 1000);
    // Se baja a cache\bajando y pasa a la cache recien cuando yt-dlp termina: yt-dlp escribe el archivo y despues
    // lo vuelve a armar, y si el reproductor lo abre en el medio se corta enseguida.
    const fs::path staging = YtCacheDir() / L"bajando";
    fs::remove_all(staging, ec);
    fs::create_directories(staging, ec);
    std::string txt;
    const ULONGLONG t0 = GetTickCount64();
    int rc = RunHidden(YtCmd() + L" -f \"140/bestaudio[ext=m4a]/bestaudio\" --no-playlist --no-mtime -o \"" + staging.wstring() +
                           L"\\%(id)s.%(ext)s\" --print \"after_move:OW\t%(track|)s\t%(artist|)s\" \"https://www.youtube.com/watch?v=" + id + L"\"",
                       txt, 600000);
    for (const auto& l : Lines(txt)) {
        auto p = SplitTabs(l);
        if (p.size() >= 3 && p[0] == L"OW" && !TrimWs(p[1]).empty())
            std::ofstream(YtCacheDir() / (id + L".txt"), std::ios::binary | std::ios::trunc) << Utf8(TrimWs(p[1]) + L"\t" + TrimWs(p[2]));
    }
    for (auto it = fs::directory_iterator(staging, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        const fs::path f = it->path();
        const std::wstring ext = Lower(f.extension().wstring());
        if (f.stem().wstring() != id || ext == L".part" || ext == L".ytdl") continue;  // "id.m4a" (no "id.temp.m4a")
        std::error_code e2;
        fs::rename(f, YtCacheDir() / f.filename(), e2);
        if (e2) YtLog("youtube: no se pudo pasar a la cache " + Utf8(f.filename().wstring()) + ": " + e2.message());
        break;
    }
    fs::remove_all(staging, ec);
    if (!YtCached(id).empty()) {
        YtLog("youtube: bajado " + Utf8(id) + " en " + std::to_string((GetTickCount64() - t0) / 1000) + " s");
        return 0;
    }
    std::string err = YtError(txt), low = err;
    std::transform(low.begin(), low.end(), low.begin(), [](char c) { return static_cast<char>(::tolower(static_cast<unsigned char>(c))); });
    YtLog("youtube: no se pudo bajar " + Utf8(id) + " (" + std::to_string(rc) + "): " + err);
    for (const char* k : {"private video", "video unavailable", "has been removed", "confirm your age", "not available",
                          "members-only", "premium", "copyright", "terminated", "in your country", "inappropriate"})
        if (low.find(k) != std::string::npos) return 2;
    return 1;
}

// Borra lo mas viejo de la cache si se pasa del limite (youtube_cache_mb en ownwave.ini, 2048 de base).
void YtTrimCache(const std::vector<std::wstring>& keep) {
    long long limit = _wtoi(ReadIni(g_ini, L"radio", L"youtube_cache_mb", L"2048").c_str());
    if (limit < 200) limit = 200;
    limit *= 1024 * 1024;
    struct F {
        fs::path p;
        uint64_t size;
        fs::file_time_type t;
    };
    std::vector<F> files;
    uint64_t total = 0;
    std::error_code ec;
    for (auto it = fs::directory_iterator(YtCacheDir(), ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        std::wstring ext = Lower(it->path().extension().wstring());
        if (ext != L".m4a" && ext != L".webm" && ext != L".mp4" && ext != L".opus" && ext != L".mp3") continue;
        std::error_code e2;
        F f{it->path(), it->file_size(e2), it->last_write_time(e2)};
        total += f.size;
        files.push_back(std::move(f));
    }
    if (total <= static_cast<uint64_t>(limit)) return;
    std::sort(files.begin(), files.end(), [](const F& a, const F& b) { return a.t < b.t; });
    for (const auto& f : files) {
        if (total <= static_cast<uint64_t>(limit)) break;
        if (std::find(keep.begin(), keep.end(), f.p.stem().wstring()) != keep.end()) continue;
        std::error_code e2;
        fs::remove(f.p, e2);
        fs::remove(fs::path(f.p).replace_extension(L".jpg"), e2);
        fs::remove(fs::path(f.p).replace_extension(L".txt"), e2);
        total -= f.size;
    }
}

struct YtState {
    std::mutex m;
    std::condition_variable cv;
    bool wantTools = false;             // una radio de YouTube quiere sonar: preparar las herramientas
    int tools = 0;                      // 0 sin probar, 1 listas, -1 fallaron (se reintenta en un rato)
    std::wstring listUrl;               // playlist pedida
    uint64_t listReq = 0, listDone = 0;
    std::vector<YtEntry> list;          // la ultima leida
    bool listOk = false;
    std::vector<std::wstring> wantIds;  // temas a bajar; el primero es el que tiene que sonar ya
    std::set<std::wstring> bad;         // no se pueden bajar
    std::map<std::wstring, int> tries;
} g_yt;

void YtWorker() {
    init_apartment(apartment_type::multi_threaded);
    ULONGLONG retryToolsAt = 0;
    for (;;) {
        std::wstring listUrl, dl;
        uint64_t listReq = 0;
        bool needTools = false;
        {
            std::unique_lock lk(g_yt.m);
            g_yt.cv.wait_for(lk, std::chrono::milliseconds(1000));
            if (!g_yt.wantTools) continue;
            if (g_yt.tools != 1) {
                if (GetTickCount64() < retryToolsAt) continue;
                needTools = true;
            } else {
                auto pending = [&](const std::wstring& id) { return !g_yt.bad.count(id) && YtCached(id).empty(); };
                // Primero el tema que tiene que sonar ya, despues releer la playlist, despues los que siguen.
                if (!g_yt.wantIds.empty() && pending(g_yt.wantIds[0])) {
                    dl = g_yt.wantIds[0];
                } else if (g_yt.listReq != g_yt.listDone) {
                    listUrl = g_yt.listUrl;
                    listReq = g_yt.listReq;
                } else {
                    for (const auto& id : g_yt.wantIds)
                        if (pending(id)) {
                            dl = id;
                            break;
                        }
                    if (dl.empty()) continue;
                }
            }
        }
        if (needTools) {
            bool ok = YtEnsureTools();
            {
                std::lock_guard lk(g_yt.m);
                g_yt.tools = ok ? 1 : -1;
            }
            if (!ok) {
                retryToolsAt = GetTickCount64() + 60000;
                Help(T("~b~OwnWave~s~: no se pudo bajar yt-dlp para YouTube (hay internet?). Se reintenta en un minuto",
                       "~b~OwnWave~s~: couldn't download yt-dlp for YouTube (no internet?). Retrying in a minute"));
            }
            continue;
        }
        if (!listUrl.empty()) {
            std::vector<YtEntry> list;
            bool ok = YtFetchList(listUrl, list);
            if (ok) YtSaveList(listUrl, list);
            std::lock_guard lk(g_yt.m);
            g_yt.list = std::move(list);
            g_yt.listOk = ok;
            g_yt.listDone = listReq;
            continue;
        }
        int r = YtDownload(dl);
        std::vector<std::wstring> keep;
        {
            std::lock_guard lk(g_yt.m);
            if (r == 2 || (r == 1 && ++g_yt.tries[dl] >= 3)) g_yt.bad.insert(dl);
            keep = g_yt.wantIds;
        }
        if (r == 0) YtTrimCache(keep);
        else Sleep(3000);
    }
}

class YtPlayer {
public:
    void Start(const Station& s) {
        Stop();
        static std::once_flag once;
        std::call_once(once, [] { std::thread(YtWorker).detach(); });
        url_ = YtListUrl(s.playlist);
        entries_ = YtLoadList(url_);  // la de la vez anterior; se vuelve a leer por si cambio
        Arrange(L"");
        StartOnCached();
        // La playlist se vuelve a leer como mucho cada 15 minutos (no cada vez que se vuelve a esta radio).
        static std::map<std::wstring, ULONGLONG> lastRead;
        const ULONGLONG now = GetTickCount64();
        const bool reread = entries_.empty() || !lastRead.count(url_) || now - lastRead[url_] > 15 * 60 * 1000;
        gotList_ = listFailed_ = listWarned_ = false;
        {
            std::lock_guard lk(g_yt.m);
            g_yt.wantIds.clear();
            if (reread) {
                g_yt.listUrl = url_;
                listReq_ = ++g_yt.listReq;
                lastRead[url_] = now;
            } else {
                gotList_ = true;
            }
        }
        g_yt.cv.notify_all();
        YtLog("youtube: radio " + Utf8(s.name) + ", " + std::to_string(entries_.size()) + " temas guardados" +
              (order_.empty() ? std::string() : ", arranca con " + Utf8(order_[index_].id) + (YtCached(order_[index_].id).empty() ? " (hay que bajarlo)" : " (ya bajado)")));
        player_ = MediaPlayer();
        player_.AudioCategory(MediaPlayerAudioCategory::GameMedia);
        player_.CommandManager().IsEnabled(false);
        player_.MediaEnded([this](auto&&, auto&&) { ended_ = true; });
        player_.MediaFailed([this](auto&&, MediaPlayerFailedEventArgs const& e) {
            YtLog("youtube: no se pudo reproducir: " + Utf8(std::wstring(e.ErrorMessage())));
            failed_ = true;
            ended_ = true;
        });
        lastVolume_ = -1;
        loaded_.clear();
        waitSince_ = 0;
        warned_.clear();
    }

    void Stop() {
        if (player_) player_.Close();
        player_ = nullptr;
        playing_ = false;
        entries_.clear();
        order_.clear();
        loaded_.clear();
        std::lock_guard lk(g_yt.m);
        g_yt.wantIds.clear();
    }

    // Devuelve true cuando empieza a sonar otro tema (para mostrar la tarjeta).
    bool Tick(bool want, int next, int prev) {
        if (!player_) return false;
        int tools = 0;
        bool newList = false;
        {
            std::lock_guard lk(g_yt.m);
            if (want && !g_yt.wantTools) {
                g_yt.wantTools = true;
                g_yt.cv.notify_all();
            }
            if (!gotList_ && g_yt.listDone == listReq_) {
                gotList_ = true;
                if (g_yt.listOk) {
                    entries_ = g_yt.list;
                    newList = true;
                } else {
                    listFailed_ = true;
                }
            }
            tools = g_yt.tools;
        }
        if (newList) {
            if (g_shuffle && !order_.empty()) Merge();  // sin volver a mezclar: los que ya se bajaron siguen siendo los proximos
            else Arrange(!loaded_.empty() ? loaded_ : order_.empty() ? L"" : order_[index_].id);
        }
        if (order_.empty()) {
            if (want && listFailed_ && !listWarned_) {
                Help(T("~b~OwnWave~s~: no se pudo leer la playlist de YouTube (tiene que ser publica o no listada)",
                       "~b~OwnWave~s~: couldn't read the YouTube playlist (it must be public or unlisted)"));
                listWarned_ = true;
            }
            return false;
        }
        if (int v = PlayerVolume(path_, gain_); v != lastVolume_) {
            lastVolume_ = v;
            player_.Volume(v / 1000.0);
        }
        const size_t n = order_.size();
        const bool ended = ended_.exchange(false), failed = failed_.exchange(false);
        if (ended) {
            double pos = 0, dur = 0;
            Progress(pos, dur);
            YtLog("youtube: termino " + Utf8(loaded_) + (failed ? " (fallo)" : "") + " en " + std::to_string(static_cast<int>(pos)) + " de " +
                     std::to_string(static_cast<int>(dur)) + " s");
        }
        bool moved = false;
        if (ended && !failed && g_repeat == 2 && next == 0 && prev == 0 && !loaded_.empty()) {  // repetir el tema
            Load(YtCached(loaded_));
            if (want) player_.Play();
        } else if (ended || next > 0) {
            index_ = (index_ + std::max(next, 1)) % n;
            moved = true;
        } else if (prev > 0) {
            index_ = (index_ + n - (prev % n)) % n;
            moved = true;
        }
        if (moved) {
            loaded_.clear();
            waitSince_ = 0;
            if (playing_) player_.Pause();
            playing_ = false;
        }
        bool changed = false;
        if (loaded_.empty()) {
            {
                std::lock_guard lk(g_yt.m);
                for (size_t k = 0; k < n && g_yt.bad.count(order_[index_].id); ++k) index_ = (index_ + 1) % n;
            }
            const YtEntry& e = order_[index_];
            if (fs::path f = YtCached(e.id); !f.empty()) {
                if (Load(f)) {
                    loaded_ = e.id;
                    changed = true;
                    std::error_code ec;
                    fs::last_write_time(f, fs::file_time_type::clock::now(), ec);  // la cache borra primero lo que no suena hace mas
                    if (want) {
                        player_.Play();
                        playing_ = true;
                    }
                }
            } else if (want && tools == 1) {
                const ULONGLONG now = GetTickCount64();
                if (!waitSince_) waitSince_ = now;
                else if (now - waitSince_ > 2500 && warned_ != e.id) {
                    Help(T("~b~OwnWave~s~: bajando el tema de YouTube...", "~b~OwnWave~s~: downloading the YouTube song..."));
                    warned_ = e.id;
                }
            }
        }
        if (want) {  // el que suena y los tres que siguen
            std::vector<std::wstring> ids;
            for (size_t k = 0; k < std::min<size_t>(4, n); ++k) ids.push_back(order_[(index_ + k) % n].id);
            std::lock_guard lk(g_yt.m);
            if (g_yt.wantIds != ids) {
                g_yt.wantIds = std::move(ids);
                g_yt.cv.notify_all();
            }
        }
        if (!loaded_.empty()) {
            if (want && !playing_) {
                player_.Play();
                playing_ = true;
            } else if (!want && playing_) {
                player_.Pause();
                playing_ = false;
            }
        }
        return changed;
    }

    // Cambia el orden sin cortar el tema que suena.
    void SetShuffle() {
        if (!order_.empty()) Arrange(!loaded_.empty() ? loaded_ : order_[index_].id);
    }

    bool Loaded() const { return !loaded_.empty(); }

    // Titulo, artista y tapa del tema que suena.
    void Info(std::wstring& title, std::wstring& artist, fs::path& cover) const {
        title.clear();
        artist.clear();
        cover.clear();
        if (loaded_.empty() || order_.empty()) return;
        const YtEntry& e = order_[index_];
        std::error_code ec;
        const fs::path meta = YtCacheDir() / (e.id + L".txt");
        if (fs::is_regular_file(meta, ec)) {  // YouTube Music sabe el titulo y el artista de verdad
            auto p = SplitTabs(Wide(ReadFileUtf8(meta)));
            title = p[0];
            if (p.size() > 1) artist = p[1];
        }
        if (title.empty()) {
            title = TrimWs(e.title);
            artist = YtCleanArtist(e.artist);
            if (auto k = title.find(L" - "); k != std::wstring::npos) {  // "Artista - Tema (Official Video)"
                artist = title.substr(0, k);
                title = title.substr(k + 3);
            }
        }
        if (title.empty()) title = L"YouTube";
        if (fs::path c = YtCacheDir() / (e.id + L".jpg"); fs::is_regular_file(c, ec)) cover = c;
    }

    void Progress(double& pos, double& dur) const {
        pos = dur = 0;
        if (!player_ || loaded_.empty()) return;
        try {
            auto ps = player_.PlaybackSession();
            pos = std::chrono::duration<double>(ps.Position()).count();
            dur = std::chrono::duration<double>(ps.NaturalDuration()).count();
        } catch (...) {
        }
    }

private:
    bool Load(const fs::path& f) {
        if (f.empty()) return false;
        path_ = f;
        gain_ = 0;
        try {
            auto file = StorageFile::GetFileFromPathAsync(f.wstring()).get();
            player_.Source(MediaSource::CreateFromStorageFile(file));
            return true;
        } catch (hresult_error const& e) {
            YtLog("youtube: no se pudo abrir " + Utf8(f.filename().wstring()) + ": " + Utf8(std::wstring(e.message())));
            ended_ = true;
            failed_ = true;
            return false;
        }
    }

    // Playlist releida con aleatorio: se deja el orden que habia, se sacan los temas que ya no estan y los
    // nuevos se meten en lugares al azar despues del que suena.
    void Merge() {
        std::map<std::wstring, const YtEntry*> fresh;
        for (const auto& e : entries_) fresh[e.id] = &e;
        const std::wstring cur = order_[index_].id;
        std::vector<YtEntry> out;
        size_t at = 0;
        std::set<std::wstring> have;
        for (const auto& e : order_) {
            auto it = fresh.find(e.id);
            if (it == fresh.end() && e.id != cur) continue;
            if (e.id == cur) at = out.size();
            out.push_back(it != fresh.end() ? *it->second : e);
            have.insert(e.id);
        }
        std::mt19937 rng(static_cast<unsigned>(GetTickCount64()));
        for (const auto& e : entries_) {
            if (have.count(e.id)) continue;
            std::uniform_int_distribution<size_t> pos(at + 1, out.size());
            out.insert(out.begin() + static_cast<std::ptrdiff_t>(pos(rng)), e);
        }
        order_ = std::move(out);
        index_ = at;
    }

    // Si el primero no esta bajado pero hay otros que si, arranca con uno de esos: suena enseguida.
    void StartOnCached() {
        const size_t n = order_.size();
        if (n == 0 || !YtCached(order_[index_].id).empty()) return;
        for (size_t k = 1; k < n; ++k) {
            const size_t i = (index_ + k) % n;
            if (YtCached(order_[i].id).empty()) continue;
            if (g_shuffle) std::iter_swap(order_.begin() + static_cast<std::ptrdiff_t>(index_), order_.begin() + static_cast<std::ptrdiff_t>(i));
            else index_ = i;
            return;
        }
    }

    // Arma el orden (aleatorio o el de la playlist). keepId: el tema que suena, que sigue sonando.
    void Arrange(const std::wstring& keepId) {
        YtEntry keepEntry;
        bool hadKeep = false;
        for (const auto& e : order_)
            if (e.id == keepId) {
                keepEntry = e;
                hadKeep = true;
            }
        order_ = entries_;
        if (g_shuffle) {
            std::mt19937 rng(static_cast<unsigned>(GetTickCount64()));
            std::shuffle(order_.begin(), order_.end(), rng);
        }
        index_ = 0;
        if (keepId.empty()) return;
        auto it = std::find_if(order_.begin(), order_.end(), [&](const YtEntry& e) { return e.id == keepId; });
        if (it == order_.end()) {
            if (hadKeep) order_.insert(order_.begin(), keepEntry);  // ya no esta en la playlist: termina igual
        } else if (g_shuffle) {
            std::iter_swap(order_.begin(), it);
        } else {
            index_ = static_cast<size_t>(it - order_.begin());
        }
    }

    std::wstring url_;
    std::vector<YtEntry> entries_, order_;
    size_t index_ = 0;
    uint64_t listReq_ = 0;
    bool gotList_ = false, listFailed_ = false, listWarned_ = false;
    std::wstring loaded_, warned_;
    ULONGLONG waitSince_ = 0;
    MediaPlayer player_{nullptr};
    std::atomic<bool> ended_{false};
    std::atomic<bool> failed_{false};
    bool playing_ = false;
    int lastVolume_ = -1;
    fs::path path_;    // lo que suena
    float gain_ = 0;
};

// ------------------------------------------------------------------ control de apps

class AppRemote {
public:
    void Start(std::wstring match) {
        match_ = Lower(std::move(match));
        wasWanted_ = false;
        warned_ = false;
        lastTitle_.clear();
        if (manager_) return;
        try {
            manager_ = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
        } catch (hresult_error const& e) {
            QueueLog("no se pudo abrir el control multimedia de Windows: " + Utf8(std::wstring(e.message())));
        }
    }

    // Segundos por donde va el tema y cuanto dura, segun la app (0 si no lo informa).
    void Progress(double& pos, double& dur) {
        pos = dur = 0;
        auto session = FindSession();
        if (!session) return;
        try {
            auto tl = session.GetTimelineProperties();
            pos = std::chrono::duration<double>(tl.Position()).count();
            dur = std::chrono::duration<double>(tl.EndTime() - tl.StartTime()).count();
            auto pb = session.GetPlaybackInfo();
            if (pb.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing) {
                // La app avisa la posicion de vez en cuando: sumar lo que paso desde el ultimo aviso.
                double since = std::chrono::duration<double>(winrt::clock::now() - tl.LastUpdatedTime()).count();
                if (since > 0 && since < 3600) pos += since;
            }
            if (dur > 0) pos = std::min(pos, dur);
        } catch (...) {
        }
    }

    // Devuelve true si cambio el tema; deja titulo, artista y tapa en title / artist / thumb.
    bool Tick(bool want, int next, int prev, std::wstring& title, std::wstring& artist, card::Image* thumb) {
        if (!manager_) return false;
        auto session = FindSession();
        if (!session) {
            if (want && !warned_) {
                std::wstring l = AppLabel(match_);
                Help(T("OwnWave: abri ", "OwnWave: open ") + (l.empty() ? std::string(T("tu app de musica", "your music app")) : Utf8(l)) + T(" y pone algo", " and play something"));
                warned_ = true;
            }
            return false;
        }
        warned_ = false;
        bool changed = false;
        try {
            if (want && !wasWanted_) session.TryPlayAsync().get();
            if (!want && wasWanted_) session.TryPauseAsync().get();
            for (int i = 0; i < next; ++i) session.TrySkipNextAsync().get();
            for (int i = 0; i < prev; ++i) session.TrySkipPreviousAsync().get();
            if (want && GetTickCount64() - lastCheck_ > 1500) {
                lastCheck_ = GetTickCount64();
                auto props = session.TryGetMediaPropertiesAsync().get();
                std::wstring t = std::wstring(props.Artist());
                t += t.empty() ? L"" : L" - ";
                t += std::wstring(props.Title());
                if (t != lastTitle_) {
                    lastTitle_ = t;
                    title = std::wstring(props.Title());
                    artist = std::wstring(props.Artist());
                    changed = true;
                    if (thumb && props.Thumbnail()) *thumb = Decode(props.Thumbnail().OpenReadAsync().get());
                }
            }
        } catch (hresult_error const& e) {
            QueueLog("error controlando la app: " + Utf8(std::wstring(e.message())));
        }
        wasWanted_ = want;
        return changed;
    }

    // Artista y tema que tiene puestos la app, suene o no.
    std::wstring CurrentTitle() {
        auto session = FindSession();
        if (!session) return L"";
        try {
            auto p = session.TryGetMediaPropertiesAsync().get();
            return std::wstring(p.Artist()) + L" - " + std::wstring(p.Title());
        } catch (...) {
            return L"";
        }
    }

    bool PauseIfPlaying() {
        auto session = FindSession();
        if (!session) return false;
        try {
            if (session.GetPlaybackInfo().PlaybackStatus() != GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing) return false;
            return session.TryPauseAsync().get();
        } catch (...) {
            return false;
        }
    }

    // Le da play a la app si existe y no esta sonando. false si todavia no aparecio.
    bool PlayIfPaused() {
        auto session = FindSession();
        if (!session) return false;
        try {
            if (session.GetPlaybackInfo().PlaybackStatus() != GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing)
                session.TryPlayAsync().get();
        } catch (...) {
        }
        return true;
    }

    // Lo que dice la app: si suena, aleatorio y repetir (0 no, 1 lista, 2 tema). false si no hay app.
    bool State(bool& playing, bool& shuffle, int& repeat) {
        auto session = FindSession();
        if (!session) return false;
        try {
            auto pb = session.GetPlaybackInfo();
            playing = pb.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
            if (auto sh = pb.IsShuffleActive()) shuffle = sh.Value();
            if (auto rp = pb.AutoRepeatMode())
                repeat = rp.Value() == MediaPlaybackAutoRepeatMode::Track ? 2 : rp.Value() == MediaPlaybackAutoRepeatMode::List ? 1 : 0;
            return true;
        } catch (...) {
            return false;
        }
    }

    // Prende / apaga aleatorio en la app. Devuelve false si la app no lo permite.
    bool ToggleShuffle(bool known, bool& now) {
        auto session = FindSession();
        if (!session) return false;
        try {
            auto pb = session.GetPlaybackInfo();
            if (!pb.Controls().IsShuffleEnabled()) return false;
            now = !known;
            return session.TryChangeShuffleActiveAsync(now).get();
        } catch (...) {
            return false;
        }
    }

    // Deja el aleatorio / repetir como se pide (para deshacer un cambio que la app hizo por su cuenta).
    void ForceShuffle(bool on) {
        if (auto session = FindSession()) {
            try {
                session.TryChangeShuffleActiveAsync(on).get();
            } catch (...) {
            }
        }
    }
    void ForceRepeat(int r) {
        if (auto session = FindSession()) {
            try {
                session.TryChangeAutoRepeatModeAsync(r == 2   ? MediaPlaybackAutoRepeatMode::Track
                                                     : r == 1 ? MediaPlaybackAutoRepeatMode::List
                                                              : MediaPlaybackAutoRepeatMode::None)
                    .get();
            } catch (...) {
            }
        }
    }

    // Repetir: no -> lista -> tema -> no (como Spotify). Devuelve false si la app no lo permite.
    bool CycleRepeat(int known, int& now) {
        auto session = FindSession();
        if (!session) return false;
        try {
            auto pb = session.GetPlaybackInfo();
            if (!pb.Controls().IsRepeatEnabled()) return false;
            auto mode = known == 2 ? MediaPlaybackAutoRepeatMode::Track
                        : known == 1 ? MediaPlaybackAutoRepeatMode::List : MediaPlaybackAutoRepeatMode::None;
            auto next = mode == MediaPlaybackAutoRepeatMode::None   ? MediaPlaybackAutoRepeatMode::List
                        : mode == MediaPlaybackAutoRepeatMode::List ? MediaPlaybackAutoRepeatMode::Track
                                                                     : MediaPlaybackAutoRepeatMode::None;
            now = next == MediaPlaybackAutoRepeatMode::Track ? 2 : next == MediaPlaybackAutoRepeatMode::List ? 1 : 0;
            return session.TryChangeAutoRepeatModeAsync(next).get();
        } catch (...) {
            return false;
        }
    }

    const std::wstring& Match() const { return match_; }

    // El .exe de la app que se esta controlando (para el volumen). Vacio si no hay ninguna.
    std::wstring FoundExe() {
        if (auto s = FindSession()) {
            try {
                return ExeOfAppId(std::wstring(s.SourceAppUserModelId()));
            } catch (...) {
            }
        }
        return L"";
    }

    // "Spotify" / "YouTube Music": la app elegida o, si es "cualquiera", la que esta sonando. Vacio si no se sabe.
    std::wstring Label() {
        if (auto l = AppLabel(match_); !l.empty()) return l;
        if (auto s = FindSession()) {
            try {
                return AppLabel(std::wstring(s.SourceAppUserModelId()));
            } catch (...) {
            }
        }
        return L"";
    }

    void ForgetTitle() {
        lastTitle_.clear();
        lastCheck_ = 0;
    }

    void Stop() {
        if (wasWanted_) {
            if (auto s = FindSession()) {
                try {
                    s.TryPauseAsync().get();
                } catch (...) {
                }
            }
        }
        wasWanted_ = false;
    }

private:
    GlobalSystemMediaTransportControlsSession FindSession() {
        if (!manager_) return nullptr;
        GlobalSystemMediaTransportControlsSession other{nullptr}, otherPlaying{nullptr};
        const bool browser = IsBrowserMatch(match_);
        for (auto const& s : manager_.GetSessions()) {
            std::wstring id = Lower(std::wstring(s.SourceAppUserModelId()));
            if (match_.empty() || id.find(match_) != std::wstring::npos) return s;
            // Pediste Chrome pero el enlace se abrio en Edge (o al reves): sirve igual.
            const std::wstring exe = ExeOfAppId(id);
            if (browser && !exe.empty() && exe != L"spotify") {
                if (!other) other = s;
                try {
                    if (!otherPlaying && s.GetPlaybackInfo().PlaybackStatus() ==
                                             GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing)
                        otherPlaying = s;
                } catch (...) {
                }
            }
        }
        return otherPlaying ? otherPlaying : other;
    }

    GlobalSystemMediaTransportControlsSessionManager manager_{nullptr};
    std::wstring match_;
    bool wasWanted_ = false;
    bool warned_ = false;
    ULONGLONG lastCheck_ = 0;
    std::wstring lastTitle_;
};

// ------------------------------------------------------------------ hilo de audio

void PublishRadios(const std::vector<Station>& st) {
    std::vector<std::string> names;
    for (const auto& s : st) {
        std::wstring label = s.builtinApp ? AppLabel(AppName()) : L"";  // la radio de la app: "Spotify"...
        names.push_back(Utf8(label.empty() ? s.name : label));
    }
    {
        std::lock_guard lock(g_msgMutex);
        g_radioNames = std::move(names);
    }
    ++g_radiosVersion;
}

void AudioThread() {
    init_apartment(apartment_type::multi_threaded);
    LocalPlayer local;
    AppRemote app;
    YtPlayer yt;
    AppDimmer dimmer;  // baja Spotify / YT Music al alejarte o en llamadas
    dimmer.RestoreLeftover();
    loudness::Start(fs::path(ModuleDir()) / L"ownwave_niveles.txt");
    ULONGLONG openedAt = 0, nextHush = 0;  // cuando se abrio la playlist en Spotify
    std::wstring lastPlaylist, leftTitle;  // la ultima abierta y el tema en el que quedo
    std::vector<Station> stations = ScanStations();
    int current = 0;
    {
        std::lock_guard lock(g_lastRadioMutex);
        for (size_t i = 0; i < stations.size(); ++i)
            if (stations[i].name == g_lastRadio) current = static_cast<int>(i);
    }
    QueueLog("radios: " + std::to_string(stations.size()) + " en " + Utf8(g_radiosDir));
    PublishRadios(stations);

    bool started = false;
    bool openedPlaylist = false;
    ULONGLONG stationAt = 0;   // cuando se eligio la radio actual (la playlist se abre si te quedas en ella)
    int startedIndex = -1;     // radio que estaba sonando antes del cambio
    ULONGLONG ytKickAt = 0;  // YouTube Music en el navegador: cuando revisar si arranco solo
    int ytKicks = 0;
    bool wasWant = false;
    card::Image logo;      // caratula de la radio actual (si tiene)
    std::wstring builtinMatch = AppName();

    // Al elegir la radio se ve su portada; el tema (con su tapa) se muestra cuando esa tarjeta termina.
    ULONGLONG holdUntil = 0;       // hasta cuando se ve la tarjeta de la radio
    ULONGLONG cardUntil = 0;       // hasta cuando se ve la tarjeta actual (para la barra de progreso)
    ULONGLONG nextRefresh = 0;
    bool cardIsTrack = false;
    bool trackPending = false;
    card::Content pending;
    int lastStyle = g_cardStyle, lastSize = g_cardSize;
    bool lastImage = g_cardImage;
    bool lastPinned = g_pinned;
    ULONGLONG nextState = 0;
    bool checkCtl = false;    // revisar que la app no haya cambiado el otro boton
    Controls expected;

    auto cardSeconds = [] { return static_cast<ULONGLONG>(g_cardSeconds.load()) * 1000; };

    // Nombre que se muestra: el de la carpeta, o el de la app (Spotify, YouTube Music) en la radio de la app.
    auto shownName = [&](const Station& s) {
        if (!s.builtinApp) return s.name;
        std::wstring l = app.Label();
        if (l.empty()) l = AppLabel(AppName());
        return l.empty() ? s.name : l;
    };
    // Para los avisos: "Spotify", "YouTube Music" o "la app".
    auto appWord = [&] {
        std::wstring l = app.Label();
        return l.empty() ? std::string(T("la app", "the app")) : Utf8(l);
    };

    // Tarjeta del tema. Si todavia se ve la de la radio, queda esperando.
    auto showTrack = [&](const Station& s, card::Image img, const std::wstring& title, const std::wstring& artist) {
        radioui::SetTrack(Utf8(title), Utf8(artist));  // titulo y artista en la rueda del juego
        card::Content c;
        c.kicker = Upper(shownName(s));
        c.title = title;
        c.subtitle = artist;
        c.cover = (s.logoOnly || img.id == 0) ? logo : std::move(img);  // sin tapa: la portada de la radio
        c.progress = 0;
        if (GetTickCount64() < holdUntil) {
            pending = std::move(c);
            trackPending = true;
            return;
        }
        RenderCard(std::move(c), true);
        cardIsTrack = true;
        cardUntil = GetTickCount64() + cardSeconds();
        nextRefresh = 0;  // la barra se completa enseguida
    };

    auto localTrack = [&](const Station& s) {
        std::wstring title, artist;
        TrackTags(local.Current(), title, artist);
        showTrack(s, s.logoOnly ? card::Image{} : ImageFromTrack(local.Current()), title, artist);
    };
    auto ytTrack = [&](const Station& s) {
        if (!yt.Loaded()) return;
        std::wstring title, artist;
        fs::path cover;
        yt.Info(title, artist, cover);
        showTrack(s, s.logoOnly || cover.empty() ? card::Image{} : ImageFromFile(cover), title, artist);
    };

    // Tarjeta de la radio, con su portada. Despues aparece el tema.
    auto announceStation = [&](const Station& s) {
        card::Content c;
        c.kicker = L"RADIO CUSTOM";
        c.title = shownName(s);
        if (s.builtinApp) c.subtitle = shownName(s) == s.name ? T(L"Lo que suena en tu app de musica", L"What's playing in your music app") : T(L"Lo que suena en ", L"What's playing in ") + shownName(s);
        else if (s.yt) c.subtitle = T(L"Playlist de YouTube", L"YouTube playlist");
        else if (s.app) c.subtitle = Lower(s.appMatch).find(L"spotify") != std::wstring::npos ? T(L"Playlist de Spotify", L"Spotify playlist")
                                                                                             : T(L"Playlist de YouTube Music", L"YouTube Music playlist");
        else c.subtitle = std::to_wstring(s.files.size()) + (s.files.size() == 1 ? T(L" tema", L" song") : T(L" temas", L" songs"));
        c.cover = logo;
        RenderCard(std::move(c), true);
        cardIsTrack = false;
        cardUntil = GetTickCount64() + cardSeconds();
        holdUntil = logo.id ? cardUntil : GetTickCount64() + 2500;  // sin portada, la de la radio dura menos
        trackPending = false;
        if (s.yt) ytTrack(s);
        else if (!s.app) localTrack(s);  // queda esperando a que termine la de la radio
    };

    auto startStation = [&](bool announce) {
        local.Stop();
        // De una radio de la app a otra de la misma app: no se pausa en el medio (Spotify se trababa).
        {
            const Station& nx = stations[static_cast<size_t>(current)];
            auto eff = [](const Station& s) { return s.builtinApp ? Lower(AppName()) : s.appMatch; };  // vacio = cualquiera
            bool sameApp = false;
            if (startedIndex >= 0 && startedIndex < static_cast<int>(stations.size())) {
                const Station& pv = stations[static_cast<size_t>(startedIndex)];
                const std::wstring a = eff(pv), b = eff(nx);
                sameApp = pv.app && nx.app && (a == b || a.empty() || b.empty());
            }
            if (!sameApp) app.Stop();
            if (openedPlaylist) leftTitle = app.CurrentTitle();
        }
        startedIndex = current;
        stationAt = GetTickCount64();
        yt.Stop();
        Station& s = stations[static_cast<size_t>(current)];
        openedPlaylist = false;
        ytKickAt = 0;
        g_paused = false;  // radio nueva: suena
        checkCtl = false;
        if ((s.app || s.yt) && !s.playlist.empty() && s.logo.empty()) s.logo = FetchPlaylistLogo(s);
        logo = s.logo.empty() ? card::Image{} : ImageFromFile(s.logo);
        if (s.app) {
            builtinMatch = AppName();
            app.Start(s.builtinApp ? builtinMatch : !CustomAppStem(s).empty() ? CustomAppStem(s) : s.appMatch);
        } else if (s.yt) {
            yt.Start(s);
        } else {
            local.Start(s);
            loudness::Prefetch(s.files);
        }
        if (s.yt) {
            std::vector<fs::path> got;
            std::error_code ec;
            for (auto it = fs::directory_iterator(YtCacheDir(), ec); !ec && it != fs::directory_iterator(); it.increment(ec))
                if (it->path().extension() == L".m4a") got.push_back(it->path());
            loudness::Prefetch(got);
        }
        g_radioIndex = current;
        {
            std::lock_guard lock(g_lastRadioMutex);
            g_lastRadio = s.name;
        }
        g_saveSoon = true;
        PublishRadios(stations);  // la radio de la app lleva el nombre de la app elegida
        QueueLog("radio: " + Utf8(s.name));
        if (announce) announceStation(s);
    };

    for (;;) {
        if (g_rescan.exchange(false)) {
            std::wstring name = stations[static_cast<size_t>(current)].name;
            stations = ScanStations();
            current = 0;
            for (size_t i = 0; i < stations.size(); ++i)
                if (stations[i].name == name) current = static_cast<int>(i);
            PublishRadios(stations);
            QueueLog("radios: " + std::to_string(stations.size()));
            Help("OwnWave: " + std::to_string(stations.size()) + " radios");
            started = false;
        }
        int n = static_cast<int>(stations.size());
        bool switchRadio = false;
        if (int pick = g_radioPick.exchange(-1); pick >= 0 && pick < n && pick != current) {
            current = pick;
            switchRadio = true;
        }
        if (int step = g_radioStep.exchange(0); step != 0 && n == 1) {
            Help(T("OwnWave: hay una sola radio (agrega carpetas en la carpeta de radios)", "OwnWave: there's only one radio (add folders to the radios folder)"));
        } else if (step != 0) {
            current = ((current + step) % n + n) % n;
            switchRadio = true;
        }
        bool reshuffle = g_reshuffle.exchange(false);  // menu: orden aleatorio, sin cortar el tema
        Station& s = stations[static_cast<size_t>(current)];
        if (s.builtinApp && AppName() != builtinMatch) switchRadio = true;  // cambio la app en el menu
        if (!started || switchRadio) {
            startStation(started);  // la primera vez no se anuncia: se anuncia al subir al auto
            started = true;
        }

        bool want = g_enabled.load() && g_wantPlay.load() && !g_paused.load() && !pausewatch::Paused();
        int next = g_nextRequests.exchange(0);
        int prev = g_prevRequests.exchange(0);
        Station& cur = stations[static_cast<size_t>(current)];
        g_curIsApp = cur.app;
        if (cur.app) {
            // Spotify sigue en la playlist donde quedo: play y listo, sin volver a abrirla (se ponia adelante del juego).
            if (want && !openedPlaylist && cur.playlist == lastPlaylist && !leftTitle.empty() && app.CurrentTitle() == leftTitle) {
                openedPlaylist = true;
                openedAt = 0;
                QueueLog("la playlist ya estaba puesta: sigue donde quedo");
            }
            if (want && !openedPlaylist && !cur.playlist.empty() && GetTickCount64() - stationAt >= 1500) {
                OpenPlaylist(cur);
                openedPlaylist = true;
                openedAt = GetTickCount64();
                lastPlaylist = cur.playlist;
                if (Lower(cur.playlist).find(L"youtube") != std::wstring::npos || !CustomAppStem(cur).empty()) {
                    ytKickAt = GetTickCount64() + 8000;
                    ytKicks = 0;
                }
            }
            // Algunos navegadores (Opera GX...) no dejan que la playlist arranque sola: si a los segundos no
            // suena nada, se le da play con la tecla de YouTube Music (espacio), sin traer la ventana.
            if (ytKickAt && GetTickCount64() >= ytKickAt) {
                if (!CustomAppStem(cur).empty()) {  // app propia: play por el control de Windows cuando cargo la playlist
                    bool playing = false, sh = false;
                    int rp = 0;
                    if ((app.State(playing, sh, rp) && playing) || ytKicks >= 3 || !want) {
                        ytKickAt = 0;
                    } else {
                        if (app.PlayIfPaused()) QueueLog("la app no arranco sola: se le dio play");
                        ++ytKicks;
                        ytKickAt = GetTickCount64() + 4000;
                    }
                } else {
                // No se mira el sonido del navegador: Opera GX tiene sonidos propios y parece que suena.
                bool playing = false, sh = false;
                int rp = 0;
                bool known = app.State(playing, sh, rp);
                int win = YtMusicWindowState();
                if (!want || (known && playing) || win == 0 || ytKicks >= 4) {
                    QueueLog(std::string("YouTube Music: revision terminada (") + (!want ? "radio en pausa" : (known && playing) ? "ya suena" : win == 0 ? "ya tiene un tema" : "no arranco") + ")");
                    ytKickAt = 0;
                } else if (win == 1 && SendYtMusicKey(L' ')) {
                    ++ytKicks;
                    ytKickAt = GetTickCount64() + 5000;
                    QueueLog("YouTube Music no arranco solo: se le dio play");
                } else {
                    ++ytKicks;
                    ytKickAt = GetTickCount64() + 3000;  // la pagina todavia no cargo
                }
                }  // navegador
            }
            std::wstring title, artist;
            card::Image thumb;
            // Hasta que carga la playlist no se da play: sonaba lo que habia antes en Spotify.
            const bool ready = openedPlaylist && GetTickCount64() - openedAt >= 2500;
            if (app.Tick(want && ready, next, prev, title, artist, cur.logoOnly ? nullptr : &thumb))
                showTrack(cur, std::move(thumb), title, artist);
        } else if (cur.yt) {
            if (reshuffle) yt.SetShuffle();
            if (yt.Tick(want, next, prev)) ytTrack(cur);
        } else {
            if (reshuffle) local.SetShuffle(g_shuffle);
            if (local.Tick(want, next, prev)) localTrack(cur);
        }
        if (want && !wasWant) {  // al subir al auto: el tema que suena (la portada es solo al elegir la radio)
            if (cur.app)
                app.ForgetTitle();  // la app vuelve a mandar el tema y su tapa
            else if (cur.yt)
                ytTrack(cur);
            else
                localTrack(cur);
        }
        ULONGLONG now = GetTickCount64();
        if (trackPending && now >= holdUntil) {
            trackPending = false;
            card::Content c = std::move(pending);
            RenderCard(std::move(c), true);
            cardIsTrack = true;
            cardUntil = now + cardSeconds();
            nextRefresh = 0;
        }

        // Vista previa pedida en el menu: la ultima tarjeta (o la de la radio si no hubo ninguna).
        if (g_cardTest.exchange(false)) {
            card::Content c = g_lastCard;
            if (c.title.empty()) {
                c.kicker = L"RADIO CUSTOM";
                c.title = shownName(cur);
                c.subtitle = T(L"Vista previa", L"Preview");
                c.cover = logo;
            }
            g_cardTestShow = true;
            RenderCard(std::move(c), true);
            cardUntil = now + cardSeconds();
        }

        // La playlist recien abierta arranca sola unos segundos despues: si ya cambiaste de radio, se vuelve a pausar.
        if (openedAt && !(cur.app && want) && GetTickCount64() - openedAt < 12000 && GetTickCount64() >= nextHush) {
            nextHush = GetTickCount64() + 300;
            if (app.PauseIfPlaying()) {
                leftTitle = app.CurrentTitle();
                QueueLog("la app arranco tarde: se pauso");
            }
        }

        // Spotify / YT Music: mas bajo al alejarte del auto o de la radio portatil, y en llamadas y charlas.
        {
            std::wstring match = cur.app ? app.Match() : L"";
            if (cur.app) {
                std::wstring found = app.FoundExe();
                if (!found.empty() && (match.empty() || IsBrowserMatch(match))) match = found;
            }
            const float level = kAppGain * g_volume.load() / 50.0f * g_distGain.load() * g_duckGain.load();
            dimmer.Apply(match, cur.app && want ? level : -1.0f);
        }

        // Aleatorio y repetir (teclas o menu): en la app de musica o en la radio local.
        auto ytWeb = [&] { return IsBrowserMatch(app.Match()) || IsBrowserMatch(app.FoundExe()); };
        Controls before = g_ctl;
        bool ctlChanged = false;
        if (g_shuffleToggle.exchange(0) != 0) {
            if (cur.app) {
                bool on = false;
                if (app.ToggleShuffle(g_ctl.shuffle, on)) {
                    g_ctl.shuffle = on;
                    Help(on ? T("~b~OwnWave~s~: aleatorio prendido", "~b~OwnWave~s~: shuffle on") : T("~b~OwnWave~s~: aleatorio apagado", "~b~OwnWave~s~: shuffle off"), card::kShuffle, !on);
                } else {
                    if (ytWeb() && SendYtMusicKey(L's')) {
                        g_ctl.shuffle = !g_ctl.shuffle;
                        Help(g_ctl.shuffle ? T("~b~OwnWave~s~: aleatorio prendido", "~b~OwnWave~s~: shuffle on") : T("~b~OwnWave~s~: aleatorio apagado", "~b~OwnWave~s~: shuffle off"), card::kShuffle, !g_ctl.shuffle);
                    } else
                        Help("OwnWave: " + appWord() + T(" no deja cambiar el aleatorio desde afuera", " doesn't allow changing shuffle from outside"));
                }
            } else {
                g_shuffle = !g_shuffle.load();
                local.SetShuffle(g_shuffle);
                yt.SetShuffle();
                g_saveSoon = true;
                Help(g_shuffle ? T("~b~OwnWave~s~: aleatorio prendido", "~b~OwnWave~s~: shuffle on") : T("~b~OwnWave~s~: aleatorio apagado", "~b~OwnWave~s~: shuffle off"), card::kShuffle, !g_shuffle);
            }
            ctlChanged = true;
        }
        if (g_repeatToggle.exchange(0) != 0) {
            if (cur.app) {
                int r = 0;
                if (app.CycleRepeat(g_ctl.repeat, r)) {
                    g_ctl.repeat = r;
                    Help(r == 2 ? T("~b~OwnWave~s~: repetir el tema", "~b~OwnWave~s~: repeat song") : r == 1 ? T("~b~OwnWave~s~: repetir la lista", "~b~OwnWave~s~: repeat list")
                                                                               : T("~b~OwnWave~s~: sin repetir", "~b~OwnWave~s~: no repeat"), r == 2 ? card::kRepeatOne : card::kRepeat, r == 0);
                } else {
                    if (ytWeb() && SendYtMusicKey(L'r')) {  // YouTube Music: no -> lista -> tema
                        g_ctl.repeat = (g_ctl.repeat + 1) % 3;
                        r = g_ctl.repeat;
                        Help(r == 2 ? T("~b~OwnWave~s~: repetir el tema", "~b~OwnWave~s~: repeat song") : r == 1 ? T("~b~OwnWave~s~: repetir la lista", "~b~OwnWave~s~: repeat list") : T("~b~OwnWave~s~: sin repetir", "~b~OwnWave~s~: no repeat"), r == 2 ? card::kRepeatOne : card::kRepeat, r == 0);
                    } else
                        Help("OwnWave: " + appWord() + T(" no deja cambiar repetir desde afuera", " doesn't allow changing repeat from outside"));
                }
            } else {
                g_repeat = g_repeat == 2 ? 1 : 2;
                g_saveSoon = true;
                Help(g_repeat == 2 ? T("~b~OwnWave~s~: repetir el tema", "~b~OwnWave~s~: repeat song") : T("~b~OwnWave~s~: repetir la lista", "~b~OwnWave~s~: repeat list"), g_repeat == 2 ? card::kRepeatOne : card::kRepeat, g_repeat == 0);
            }
            ctlChanged = true;
        }
        // Spotify a veces cambia el otro boton (repetir prende el aleatorio): un rato despues se revisa
        // y se deja como estaba. Mientras tanto no se lee el estado (la app lo informa tarde).
        if (cur.app && ctlChanged) {
            checkCtl = true;
            expected = g_ctl;
            nextState = now + 1500;
        }
        if (cur.app && checkCtl && now >= nextState) {
            checkCtl = false;
            Controls real = expected;
            if (app.State(real.playing, real.shuffle, real.repeat)) {
                if (real.shuffle != expected.shuffle) {
                    app.ForceShuffle(expected.shuffle);
                    QueueLog("la app cambio el aleatorio sola: se vuelve a dejar como estaba");
                }
                if (real.repeat != expected.repeat) app.ForceRepeat(expected.repeat);
            }
            nextState = now + 1500;
        }
        // Estado de los controles: el de la app (una vez por segundo) o el de la radio local.
        {
            Controls ctl = g_ctl;
            if (cur.app) {
                if (now >= nextState && !checkCtl) {
                    nextState = now + 1000;
                    app.State(ctl.playing, ctl.shuffle, ctl.repeat);
                }
            } else {
                ctl = {want, g_shuffle.load(), g_repeat.load()};
            }
            if (ctl.playing != g_ctl.playing || ctl.shuffle != g_ctl.shuffle || ctl.repeat != g_ctl.repeat) ctlChanged = true;
            g_ctl = ctl;
        }

        // Mientras se ve la tarjeta del tema: barra de progreso al dia, una vez por segundo.
        // Si cambia el estilo, el tamano o la caratula en el menu, se vuelve a armar.
        bool look = g_cardStyle != lastStyle || g_cardSize != lastSize || g_cardImage != lastImage ||
                    g_pinned != lastPinned || ctlChanged;
        bool shown = now < cardUntil || (g_pinned && g_wantPlay);  // reproductor fijo: siempre al dia
        if (look) {
            lastStyle = g_cardStyle;
            lastSize = g_cardSize;
            lastImage = g_cardImage;
            lastPinned = g_pinned;
        }
        if ((cardIsTrack && shown && now >= nextRefresh) || (look && shown)) {
            nextRefresh = now + 1000;
            double pos = 0, dur = 0;
            if (cur.app) app.Progress(pos, dur);
            else if (cur.yt) yt.Progress(pos, dur);
            else local.Progress(pos, dur);
            card::Content c = g_lastCard;
            if (c.title.empty()) {  // todavia no hubo tarjeta: la de la radio
                c.kicker = L"RADIO CUSTOM";
                c.title = shownName(cur);
                c.cover = logo;
            }
            if (cardIsTrack && dur > 1) {
                c.progress = static_cast<float>(pos / dur);
                c.time = Clock(pos) + L" / " + Clock(dur);
            } else if (cardIsTrack) {
                c.progress = -1;  // la app no informa la duracion: sin barra
                c.time.clear();
            }
            RenderCard(std::move(c), false);
        }
        wasWant = want;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}

// ------------------------------------------------------------------ teclado

void PushMenu(shvi::ui::Action a) {
    std::lock_guard lock(g_msgMutex);
    if (g_menuInput.size() < 64) g_menuInput.push_back(a);
}

shvi::ui::Action NavAction(UINT vk) {
    using shvi::ui::Action;
    switch (vk) {
    case VK_UP: case VK_NUMPAD8: return Action::Up;
    case VK_DOWN: case VK_NUMPAD2: return Action::Down;
    case VK_LEFT: case VK_NUMPAD4: return Action::Left;
    case VK_RIGHT: case VK_NUMPAD6: return Action::Right;
    case VK_RETURN: case VK_NUMPAD5: return Action::Select;
    case VK_BACK: case VK_NUMPAD0: return Action::Back;
    default: return Action::None;
    }
}

void ChangeVolume(int step) {
    g_volume = std::clamp(g_volume.load() + step, 0, 100);
    g_saveSoon = true;
    Help(T("volumen", "volume"), card::kVolume, false, g_volume.load());
}

void TogglePause() {
    g_paused = !g_paused.load();
    Help(g_paused ? T("~b~OwnWave~s~: pausa", "~b~OwnWave~s~: paused") : "~b~OwnWave~s~: play", g_paused ? card::kPause : card::kPlay);
}

void OnKey(uint32_t vk, int isDown, void*) {
    if (!isDown || vk == 0) return;
    // Con el menu abierto el teclado numerico navega (8/2/4/6, 5 elige, 0 vuelve) antes que las teclas del mod.
    if (g_menuOpen) {
        if (auto a = NavAction(vk); a != shvi::ui::Action::None) {
            PushMenu(a);
            return;
        }
    }
    if (vk == g_keys[kMenu]) {
        PushMenu(shvi::ui::Action::Open);
        return;
    }
    if (false) {  // ya no hay tecla para apagar OwnWave: lo deciden la radio del auto o el aparato
    } else if (vk == g_keys[kNextRadio]) {
        ++g_radioStep;
    } else if (vk == g_keys[kPrevRadio]) {
        --g_radioStep;
    } else if (vk == g_keys[kNextTrack] && g_enabled) {
        ++g_nextRequests;
    } else if (vk == g_keys[kPrevTrack] && g_enabled) {
        ++g_prevRequests;
    } else if (vk == g_keys[kPin]) {
        g_pinned = !g_pinned.load();
        g_saveSoon = true;
        Help(g_pinned ? T("~b~OwnWave~s~: reproductor fijo en pantalla", "~b~OwnWave~s~: player pinned on screen") : T("~b~OwnWave~s~: reproductor oculto", "~b~OwnWave~s~: player hidden"));
    } else if (vk == g_keys[kPlayPause] && g_enabled) {
        TogglePause();
    } else if (vk == g_keys[kRepeat] && g_enabled) {
        ++g_repeatToggle;
    } else if (vk == g_keys[kShuffle] && g_enabled) {
        ++g_shuffleToggle;
    } else if (vk == g_keys[kVolUp]) {
        ChangeVolume(+5);
    } else if (vk == g_keys[kVolDown]) {
        ChangeVolume(-5);
    }
}

// ------------------------------------------------------------------ juego, menu y tarjeta

bool HasNatives() {
    const char* need[] = {"PLAYER_PED_ID", "IS_PED_IN_ANY_VEHICLE", "GET_PLAYER_RADIO_STATION_INDEX"};
    bool ok = true;
    for (const char* n : need) {
        if (!shvi::native_exists(n)) {
            shvi::api()->log((std::string("ownwave: falta el native ") + n).c_str());
            ok = false;
        }
    }
    return ok;
}

void ShowHelp(const std::string& text) {
    const shvi_api* a = shvi::api();
    static uint64_t lastHelp = 0;
    if (SHVI_API_HAS(a, hud_help_clear)) {
        if (lastHelp) a->hud_help_clear(lastHelp);
        uint64_t id = 0;
        if (a->hud_help_show(text.c_str(), 4000, &id) == SHVI_OK) {
            lastHelp = id;
            return;
        }
    }
    if (SHVI_API_HAS(a, hud_subtitle_show)) a->hud_subtitle_show(text.c_str(), 4000);
}

// Ubica la tarjeta (la imagen ya armada por el hilo de audio) con una entrada suave.
// appear 0..1 = cuanto entro; alpha = opacidad.
bool g_cardOn = false;           // solo el hilo del script
float g_cardY = 0, g_cardHn = 0;

// El aviso va pegado a la tarjeta (arriba si la tarjeta esta abajo); sin tarjeta, ocupa su lugar.
void DrawNotice() {
    const int nw = g_noticeW.load(), nh = g_noticeH.load();
    if (nw <= 0 || GetTickCount64() >= g_noticeUntil.load()) {
        card::SetRect(false, 0, 0, 0, 0, 0, 2);
        return;
    }
    const float sw = static_cast<float>(std::max(1, card::ScreenWidth())), sh = static_cast<float>(std::max(1, card::ScreenHeight()));
    const float w = nw / sw, h = nh / sh;
    const float join = 30 * g_noticeScale.load() / sh;  // las sombras se superponen: quedan 10 px entre los dos
    const int pos = g_cardPos.load();
    const bool rightSide = pos == 1 || pos == 3, bottom = pos >= 2;
    float y = bottom ? 1.0f - 0.20f - h : 0.06f;
    if (g_cardOn) y = bottom ? g_cardY - h + join : g_cardY + g_cardHn - join;
    card::SetRect(true, rightSide ? 1.0f - 0.012f - w : 0.012f, y, 0, 0, 1, 2);
}

void DrawCard(float appear, float alpha) {
    int cw = g_cardW.load(), ch = g_cardH.load();
    g_cardOn = false;
    if (alpha <= 0.0f || cw <= 0 || ch <= 0) {
        card::SetRect(false, 0, 0, 0, 0, 0);
        return;
    }
    float sw = static_cast<float>(std::max(1, card::ScreenWidth())), sh = static_cast<float>(std::max(1, card::ScreenHeight()));
    float w = cw / sw, h = ch / sh;
    int pos = g_cardPos.load();
    bool rightSide = pos == 1 || pos == 3, bottom = pos >= 2;
    float x = rightSide ? 1.0f - 0.012f - w : 0.012f;
    float y = bottom ? 1.0f - 0.20f - h : 0.06f;
    float ease = 1.0f - (1.0f - appear) * (1.0f - appear) * (1.0f - appear);  // entra rapido y frena
    float slide = (1.0f - ease) * 0.03f;
    x += rightSide ? slide : -slide;
    g_cardOn = true;
    g_cardY = y;
    g_cardHn = h;
    card::SetRect(true, x, y, w, h, alpha * ease);
}

std::string KeyText(UINT vk) {
    int i = KeyIndex(vk);
    if (i == 0 && vk != 0) {
        char b[16];
        std::snprintf(b, sizeof(b), "0x%02X", vk);
        return b;
    }
    return KeyLabel(i);
}

// ------------------------------------------------------------------ menu con el estilo de OwnWave Setup
// El menu se arma como imagen (menu_render) en un hilo aparte, solo cuando cambia algo, y card_overlay
// la dibuja encima del juego. Si la capa de imagen no anda, se usa el menu viejo del kit.

std::mutex g_menuImgMutex;
std::condition_variable g_menuImgCv;
card::MenuView g_menuWant;
float g_menuWantScale = 1.0f;
uint64_t g_menuWantId = 0;               // pedido nuevo
std::atomic<uint64_t> g_menuDoneId{0};   // ultimo pedido ya dibujado y entregado a la capa
std::atomic<int> g_menuImgW{0}, g_menuImgH{0};

void MenuRenderThread() {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    uint64_t done = 0;
    for (;;) {
        card::MenuView v;
        float scale;
        uint64_t id;
        {
            std::unique_lock lock(g_menuImgMutex);
            g_menuImgCv.wait(lock, [&] { return g_menuWantId != done; });
            v = g_menuWant;
            scale = g_menuWantScale;
            id = g_menuWantId;
        }
        done = id;
        card::Image img = card::RenderMenu(v, scale);
        if (img.w > 0) {
            g_menuImgW = img.w;
            g_menuImgH = img.h;
            card::SetImage(std::move(img), 1);
        }
        g_menuDoneId = id;
    }
}

uint64_t RequestMenuImage(const card::MenuView& v, float scale) {
    static std::once_flag started;
    std::call_once(started, [] { std::thread(MenuRenderThread).detach(); });
    uint64_t id;
    {
        std::lock_guard lock(g_menuImgMutex);
        g_menuWant = v;
        g_menuWantScale = scale;
        id = ++g_menuWantId;
    }
    g_menuImgCv.notify_one();
    return id;
}

// Lo que se ve del menu ahora, para dibujarlo.
card::MenuView BuildMenuView(const shvi::ui::Menu& menu, const shvi::ui::Style& st) {
    namespace ui = shvi::ui;
    card::MenuView v;
    const ui::Page& p = menu.Current();
    const auto& items = p.Items();
    const int n = static_cast<int>(items.size());
    const int vis = std::max(1, st.maxVisible);
    const int top = menu.ScrollTop(st);
    const int shown = std::min(vis, n - top);
    const int cur = menu.Cursor();

    // RADIO, o RADIO  /  TARJETA en un submenu.
    std::string crumbs = menu.Breadcrumb("\x1f");
    std::vector<std::string> parts;
    for (size_t a = 0;;) {
        size_t b = crumbs.find('\x1f', a);
        parts.push_back(crumbs.substr(a, b == std::string::npos ? std::string::npos : b - a));
        if (b == std::string::npos) break;
        a = b + 1;
    }
    if (!parts.empty()) parts[0] = st.rootCaption;
    std::string caption;
    for (const auto& s : parts) caption += (caption.empty() ? "" : "  /  ") + s;
    v.caption = Wide(caption);
    auto [k, total] = menu.Position();
    v.count = std::to_wstring(k) + L" / " + std::to_wstring(total);
    v.first = top;
    v.total = n;
    v.visible = vis;

    for (int row = 0; row < shown; ++row) {
        const int idx = top + row;
        const ui::Item& it = items[static_cast<size_t>(idx)];
        card::MenuRow r;
        switch (it.kind) {
        case ui::Item::Section: r.kind = card::MenuRow::Section; break;
        case ui::Item::Toggle: r.kind = card::MenuRow::Toggle; break;
        case ui::Item::Submenu: r.kind = card::MenuRow::Submenu; break;
        case ui::Item::Int:
        case ui::Item::Float:
        case ui::Item::Choice: r.kind = card::MenuRow::Value; break;
        default: r.kind = card::MenuRow::Button; break;
        }
        r.label = Wide(it.label);
        if (r.kind == card::MenuRow::Value) r.value = Wide(ui::ValueText(it, false));
        r.on = it.flag && *it.flag;
        r.tag = Wide(it.tag);
        r.tagRgba = (uint32_t(it.tagColor.r) << 24) | (uint32_t(it.tagColor.g) << 16) | (uint32_t(it.tagColor.b) << 8) |
                    uint32_t(it.tagColor.a);
        r.dim = it.dim;
        r.selected = idx == cur && it.Selectable();
        v.rows.push_back(std::move(r));
    }

    if (cur >= 0 && cur < n) {
        const ui::Item& it = items[static_cast<size_t>(cur)];
        std::string hint = it.hint;
        if (hint.empty()) switch (it.kind) {
            case ui::Item::Toggle: hint = T("Enter  prender / apagar", "Enter  switch on / off"); break;
            case ui::Item::Int:
            case ui::Item::Float:
            case ui::Item::Choice: hint = T("Izquierda / derecha  cambiar", "Left / Right  change"); break;
            case ui::Item::Submenu: hint = T("Enter  abrir      Retroceso  volver", "Enter  open      Backspace  back"); break;
            case ui::Item::Button: hint = T("Enter  usar", "Enter  run"); break;
            default: break;
            }
        v.hint = Wide(hint);
    }
    return v;
}

struct MenuState {
    bool enabled, shuffle, showCard, cardImage, pinned, wheelStation;
    int cardStyle;
    int volume, where, cardPos, cardSize, cardSeconds, app, radio;
    int keys[kBindCount];
    std::vector<std::string> appNames;
    std::vector<std::wstring> appMatch;
    std::vector<std::string> radioNames;
};

// Arma el menu (se vuelve a armar cuando cambia la lista de radios).
void BuildMenu(shvi::ui::Menu& menu, MenuState& m) {
    namespace ui = shvi::ui;
    auto save = [] { g_saveSoon = true; };
    std::vector<std::string> keyNames;
    for (int i = 0; i < kKeyCount; ++i) keyNames.push_back(KeyLabel(i));
    ui::Page& card = menu.AddPage(T("TARJETA", "CARD"));
    ui::Page& opts = menu.AddPage(T("OPCIONES", "OPTIONS"));
    ui::Page& keys = menu.AddPage(T("TECLAS", "KEYS"));
    menu.Root()
        .Choice("Radio", &m.radio, m.radioNames.empty() ? std::vector<std::string>{T("(ninguna)", "(none)")} : m.radioNames,
                [&m] { g_radioPick = m.radio; })
        .Hint(T("Cada subcarpeta de la carpeta de radios es una radio", "Each subfolder of the radios folder is a radio"))
        .Button(T("Siguiente tema", "Next song"), [] { ++g_nextRequests; })
        .Button(T("Tema anterior", "Previous song"), [] { ++g_prevRequests; })
        .Toggle(T("Reproductor fijo", "Pinned player"), &m.pinned, [&m, save] { g_pinned = m.pinned; save(); })
        .Hint(T("La tarjeta queda en pantalla con play, repetir y aleatorio", "The card stays on screen with play, repeat and shuffle"))
        .Button(T("Play / pausa", "Play / pause"), [] { TogglePause(); })
        .Button(T("Repetir tema", "Repeat song"), [] { ++g_repeatToggle; })
        .Button(T("Aleatorio", "Shuffle"), [] { ++g_shuffleToggle; })
        .Int(T("Volumen", "Volume"), &m.volume, 0, 100, 5, [&m, save] { g_volume = m.volume; save(); })
        .Hint(T("50 = como las radios del juego. Vale para todas las radios", "50 = same as the game's radios. Applies to every radio"))
        .Button(T("Recargar radios", "Reload radios"), [] { g_rescan = true; })
        .Hint(T("Vuelve a leer la carpeta de radios", "Reads the radios folder again"))
        .Submenu(T("Tarjeta en pantalla", "On-screen card"), card)
        .Submenu(T("Opciones", "Options"), opts)
        .Submenu(T("Teclas", "Keys"), keys);
    card.Toggle(T("Mostrar tarjeta", "Show card"), &m.showCard, [&m, save] { g_showCard = m.showCard; save(); })
        .Choice(T("Estilo", "Style"), &m.cardStyle, {T("Vidrio (Mica)", "Glass (Mica)"), "Spotify"}, [&m, save] {
            g_cardStyle = m.cardStyle;
            g_cardTest = true;
            save();
        })
        .Button(T("Probar tarjeta", "Test card"), [] { g_cardTest = true; })
        .Hint(T("La muestra ahora, aunque estes a pie", "Shows it now, even on foot"))
        .Toggle(T("Mostrar caratula", "Show cover"), &m.cardImage, [&m, save] { g_cardImage = m.cardImage; save(); })
        .Hint(T("Apagada: la tarjeta muestra solo el texto", "Off: the card shows text only"))
        .Choice(T("Posicion", "Position"), &m.cardPos, {T("Arriba izquierda", "Top left"), T("Arriba derecha", "Top right"), T("Abajo izquierda", "Bottom left"), T("Abajo derecha", "Bottom right")},
                [&m, save] { g_cardPos = m.cardPos; save(); })
        .Choice(T("Tamano", "Size"), &m.cardSize, {T("Chica", "Small"), T("Mediana", "Medium"), T("Grande", "Large")}, [&m, save] { g_cardSize = m.cardSize; save(); })
        .Int(T("Segundos en pantalla", "Seconds on screen"), &m.cardSeconds, 2, 30, 1, [&m, save] { g_cardSeconds = m.cardSeconds; save(); });
    opts.Toggle(T("Emisora en la rueda", "Wheel station"), &m.wheelStation, [&m, save] {
            g_wheelStation = m.wheelStation;
            save();
        })
        .Hint(T("Tu radio aparece en la rueda del juego. Apagada: se va al reiniciar el juego", "Your radio shows on the game's wheel. Off: removed after restarting the game"));
    opts.Choice(T("Donde suena", "Where it plays"), &m.where, {T("En 'radio apagada'", "In 'radio off'"), T("Siempre en vehiculos", "Always in vehicles")}, [&m, save] {
            g_where = m.where;
            save();
        })
        .Hint(T("Si la emisora no esta en la rueda: 'radio apagada' (elegis apagada y suena la tuya)", "If the station isn't on the wheel: 'radio off' (pick off and yours plays)"))
        .Toggle(T("Orden aleatorio", "Shuffle"), &m.shuffle, [&m, save] {
            g_shuffle = m.shuffle;
            g_reshuffle = true;
            save();
        });
    for (int b = 0; b < kBindCount; ++b) {
        if (b == kToggle) continue;  // ya no hay tecla para apagar OwnWave
        keys.Choice(T(kBindLabel[b], kBindLabelEn[b]), &m.keys[b], keyNames, [&m, b, save] {
            g_keys[b] = kKeys[m.keys[b]].vk;
            save();
        });
        keys.Hint(T("Izquierda / derecha para elegir la tecla", "Left / right to pick the key"));
    }
}

// Version del mod: la misma que Program.Version del Setup (subirlas juntas).
constexpr const char* kVersion = "1.0.0";

// "1.10.0" > "1.9.2"; lo que no es numero cuenta como 0.
int CompareVersions(const std::string& a, const std::string& b) {
    size_t i = 0, j = 0;
    while (i < a.size() || j < b.size()) {
        long x = 0, y = 0;
        while (i < a.size() && a[i] != '.') { if (isdigit((unsigned char)a[i])) x = x * 10 + (a[i] - '0'); ++i; }
        while (j < b.size() && b[j] != '.') { if (isdigit((unsigned char)b[j])) y = y * 10 + (b[j] - '0'); ++j; }
        if (x != y) return x < y ? -1 : 1;
        ++i; ++j;
    }
    return 0;
}

// Una vez por partida: si en GitHub hay una version mas nueva, avisa en pantalla que se actualiza desde el Setup.
void UpdateCheckThread() {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    std::this_thread::sleep_for(std::chrono::seconds(40));
    std::string latest;
    try {
        winrt::Windows::Web::Http::HttpClient http;
        http.DefaultRequestHeaders().UserAgent().TryParseAdd(L"OwnWave");
        std::wstring json(http.GetStringAsync(winrt::Windows::Foundation::Uri(L"https://api.github.com/repos/ShikoMT/OwnWave/releases/latest")).get());
        auto k = json.find(L"\"tag_name\"");
        if (k != std::wstring::npos) {
            auto a = json.find(L'"', json.find(L':', k) + 1);
            auto b = json.find(L'"', a + 1);
            if (a != std::wstring::npos && b != std::wstring::npos) latest = Utf8(json.substr(a + 1, b - a - 1));
        }
    } catch (...) {}
    while (!latest.empty() && (latest[0] == 'v' || latest[0] == 'V')) latest.erase(0, 1);
    if (latest.empty()) { QueueLog("no se pudo buscar actualizaciones"); return; }
    // 2.0.0 fue la ultima para ScriptHook VI, anterior a esta aunque el numero sea mas alto.
    if (latest == "2.0.0" || CompareVersions(latest, kVersion) <= 0) { QueueLog(std::string("al dia (v") + kVersion + ")"); return; }
    QueueLog("hay una version nueva: v" + latest + " (esta es v" + kVersion + ")");
    std::string msg = T("~b~OwnWave~s~: hay una version nueva (v", "~b~OwnWave~s~: a new version is out (v") + latest +
                      T("). Abri OwnWave Setup para actualizar.", "). Open OwnWave Setup to update.");
    for (int i = 0; i < 2; ++i) {
        Help(msg);
        std::this_thread::sleep_for(std::chrono::seconds(30));
    }
}

void ScriptMain(void*) {
    using namespace shvi::nativedb::all;
    namespace ui = shvi::ui;
    const shvi_api* a = shvi::api();
    a->log("ownwave: iniciado");
    static std::once_flag updateCheck;
    std::call_once(updateCheck, [] { std::thread(UpdateCheckThread).detach(); });
    if (!HasNatives()) {
        a->log("ownwave: sin los natives necesarios en esta version del juego; no hace nada");
        return;
    }
    a->log(("ownwave: menu con " + KeyText(g_keys[kMenu])).c_str());

    MenuState m{};
    m.enabled = g_enabled;
    m.shuffle = g_shuffle;
    m.showCard = g_showCard;
    m.cardImage = g_cardImage;
    m.pinned = g_pinned;
    m.wheelStation = g_wheelStation;
    m.cardStyle = g_cardStyle;
    m.volume = g_volume;
    m.where = std::min(g_where.load(), 1);
    m.cardPos = g_cardPos;
    m.cardSize = g_cardSize;
    m.cardSeconds = g_cardSeconds;
    for (int b = 0; b < kBindCount; ++b) m.keys[b] = KeyIndex(g_keys[b]);
    for (const auto& p : kApps) {
        m.appNames.push_back(T(p.label, p.labelEn));
        m.appMatch.push_back(p.match);
    }
    m.app = -1;
    std::wstring cur = Lower(AppName());
    if (cur == L"chrome" || cur == L"msedge") cur = L"youtube";  // antes se elegia el navegador
    for (size_t i = 0; i < m.appMatch.size(); ++i)
        if (m.appMatch[i] == cur) m.app = static_cast<int>(i);
    if (m.app < 0) {
        m.appNames.push_back(T("Otra: ", "Other: ") + Utf8(AppName()));
        m.appMatch.push_back(cur);
        m.app = static_cast<int>(m.appMatch.size() - 1);
    }

    ui::Style style;
    style.rootCaption = "RADIO";
    style.accent = {40, 160, 230, 255};
    auto menu = std::make_unique<ui::Menu>("OWNWAVE");
    uint64_t menuVersion = ~0ull;

    shvi::vi::EngineBackend backend;
    const bool haveCount = shvi::native_exists("GET_NUM_UNLOCKED_RADIO_STATIONS");
    int lastStation = -999;
    wheel::Init([](const std::string& s) { QueueLog(s); });
    std::string wheelName;
    bool lastOursCurrent = false;
    const bool haveRadioOn = shvi::native_exists("_0x2D6C7D8A73506B74");
    bool lastRadioOn = true, radioOnSeen = false;
    // El aviso de radio prendida/apagada funciona (visto en el log), asi que se le cree de entrada.
    // radio_auto_ok = 0 en el ini vuelve a lo viejo: solo se le cree despues de verla prendida y apagada.
    bool radioOnTrusted = ReadIni(g_ini, L"radio", L"radio_auto_ok", L"1") == L"1";
    bool radioOffSeen = false, enteredLogged = false;
    int lastSliders[6] = {-1, -1, -1, -1, -1, -1};
    bool lastInVehicle = false, lastEnabled = g_enabled;
    bool inVehicle = false;
    shvi_entity_ref lastCar{}, parkedCar{};  // auto en el que vas / auto del que te bajaste con la radio sonando
    bool parked = false;
    ULONGLONG oursInCarAt = 0;  // ultima vez que sonaba OwnWave arriba del auto
    bool listening = false;      // en un vehiculo o con radio portatil / auriculares en nuestra emisora
    // Radio portatil / parlante en nuestra emisora (suena desde donde la prendiste, mas bajo al alejarte).
    const bool haveRetune = shvi::native_exists("IS_RADIO_RETUNING");
    int lastStationIdx = -1;
    bool footOursNow = false;
    bool portOn = false, portPending = false, portPrevPreview = false, portOff = false, portPrevOffState = false, portAnchored = false;
    radioui::Power portPrevPrompt = radioui::Power::Unknown;
    ULONGLONG portIdleSince = 0, portStarted = 0;
    float portX = 0, portY = 0, portZ = 0;
    unsigned portVolume = 100;
    bool footArmed = false, footWasVehicle = false, lastFootOurs = false;
    int lastFootStation = -2;
    ULONGLONG nextPoll = 0;
    uint64_t cardSeq = 0;
    ULONGLONG cardUntil = 0;
    ULONGLONG cardShown = 0;
    bool cardTest = false;
    bool pinWas = false;
    ULONGLONG pinStart = 0;
    // Menu como imagen: lo ultimo pedido, y desde que pedido se puede mostrar (no una imagen vieja al abrir).
    std::wstring menuKey;
    float menuScale = 0;
    uint64_t menuShowFrom = ~0ull;
    bool menuWasOpen = false;
    ULONGLONG menuOpenedAt = 0;
    for (;;) {
        // --- menu (se rearma si cambio la lista de radios)
        if (uint64_t v = g_radiosVersion.load(); v != menuVersion) {
            menuVersion = v;
            {
                std::lock_guard lock(g_msgMutex);
                m.radioNames = g_radioNames;
            }
            bool open = menu->IsOpen();
            auto path = menu->Path();
            menu = std::make_unique<ui::Menu>("OWNWAVE");
            BuildMenu(*menu, m);
            menu->RestorePath(path);
            menu->SetOpen(open);
        }
        m.radio = std::clamp(g_radioIndex.load(), 0, std::max(0, static_cast<int>(m.radioNames.size()) - 1));
        if (g_enabled != lastEnabled) {
            lastEnabled = g_enabled;
            m.enabled = lastEnabled;
        }
        m.volume = g_volume;
        m.pinned = g_pinned;
        m.shuffle = g_shuffle;
        std::deque<ui::Action> input;
        {
            std::lock_guard lock(g_msgMutex);
            input.swap(g_menuInput);
        }
        for (ui::Action act : input) menu->Handle(act);
        g_menuOpen = menu->IsOpen();
        if (menu->IsOpen()) shvi::vi::DisableMenuControls();
        const bool fancyMenu = !g_menuClassic && card::Working();
        if (menu->IsOpen() && fancyMenu) {
            const float sh = static_cast<float>(std::max(480, card::ScreenHeight()));
            const float sc = sh / 1080.0f;
            card::MenuView view = BuildMenuView(*menu, style);
            std::wstring key = view.Key();
            if (!menuWasOpen || key != menuKey || sc != menuScale) {
                uint64_t id = RequestMenuImage(view, sc);
                if (!menuWasOpen || sc != menuScale) menuShowFrom = id;
                menuKey = std::move(key);
                menuScale = sc;
            }
            if (!menuWasOpen) menuOpenedAt = GetTickCount64();
            menuWasOpen = true;
            const int iw = g_menuImgW.load();
            if (g_menuDoneId.load() >= menuShowFrom && iw > 0) {
                const float sw = static_cast<float>(std::max(1, card::ScreenWidth()));
                const float margin = std::round(24 * sc);  // la sombra alrededor de la imagen
                float t = std::min(1.0f, (GetTickCount64() - menuOpenedAt) / 220.0f);
                float ease = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
                float x = 0.97f - (iw - margin) / sw + (1.0f - ease) * 0.02f;
                float y = 0.085f - margin / sh;
                card::SetRect(true, x, y, 0, 0, ease, 1);
            } else {
                card::SetRect(false, 0, 0, 0, 0, 0, 1);
            }
        } else {
            if (menuWasOpen) card::SetRect(false, 0, 0, 0, 0, 0, 1);
            menuWasOpen = false;
            if (!fancyMenu) ui::Submit(backend, menu->Layout(style));
        }
        if (g_saveSoon.exchange(false)) SaveConfig();

        // --- estado del juego, 4 veces por segundo
        ULONGLONG now = GetTickCount64();
        if (now >= nextPoll) {
            nextPoll = now + 250;
            auto ped = PLAYER_PED_ID();
            inVehicle = IS_PED_IN_ANY_VEHICLE(ped, false, false, false);
            int station = GET_PLAYER_RADIO_STATION_INDEX();
            lastStationIdx = station;
            int count = haveCount ? GET_NUM_UNLOCKED_RADIO_STATIONS() : -1;
            if (inVehicle && station != lastStation) {
                a->log(("ownwave: estacion de radio del juego = " + std::to_string(station) +
                        " (emisoras desbloqueadas: " + std::to_string(count) + ")").c_str());
                lastStation = station;
            }
            if (inVehicle != lastInVehicle) {
                enteredLogged = false;
                a->log(inVehicle ? "ownwave: subiste a un vehiculo" : "ownwave: bajaste del vehiculo");
                lastInVehicle = inVehicle;
            }
            // Emisora propia en la rueda: se agrega cuando el juego esta listo y lleva el nombre de la radio.
            if (g_wheelStation) {
                wheel::Tick();
                const std::string wantName = !g_wheelNameFixed.empty() ? Utf8(g_wheelNameFixed)
                                             : !m.radioNames.empty()   ? m.radioNames[m.radio]
                                                                       : std::string();
                if (!wantName.empty() && wantName != wheelName) {
                    wheelName = wantName;
                    wheel::SetName(wheelName);
                    radioui::SetLabel(wheelName);
                }
            }
            const bool useWheel = g_wheelStation && wheel::OnWheel();
            const bool oursCurrent = useWheel && wheel::IsCurrent();
            if (inVehicle && oursCurrent != lastOursCurrent) {
                a->log((std::string("ownwave: ") + (oursCurrent ? "elegiste la emisora propia" : "dejaste la emisora propia") +
                        " (indice " + std::to_string(station) + ")").c_str());
                lastOursCurrent = oursCurrent;
            }
            // Radio del auto prendida (_GET_ENTITY_RADIO_IS_ON del vehiculo): apagarla en la rueda deja
            // elegida la misma emisora, asi que sin esto la nuestra seguiria sonando.
            bool radioOn = true;
            if (haveRadioOn && inVehicle) {
                auto veh = GET_VEHICLE_PED_IS_USING(ped, false);
                const bool on = shvi::nativedb::_UNNAMED::_0x2D6C7D8A73506B74(veh, false);
                if (!enteredLogged) {
                    a->log(on ? "ownwave: al subir, la radio del auto esta prendida" : "ownwave: al subir, la radio del auto esta apagada");
                    enteredLogged = true;
                }
                // Hasta saber que el aviso funciona (verlo prendido y apagado alguna vez), se toma como prendida.
                if (on) radioOnSeen = true; else radioOffSeen = true;
                if (!radioOnTrusted && radioOnSeen && radioOffSeen) {
                    radioOnTrusted = true;
                    IniWrite(L"radio_auto_ok", L"1");
                }
                radioOn = on || !(radioOnTrusted || radioOnSeen);
                if (radioOn != lastRadioOn) {
                    a->log(radioOn ? "ownwave: radio del auto prendida" : "ownwave: radio del auto apagada");
                    lastRadioOn = radioOn;
                }
            }
            // Volumen del juego (barras de Opciones > Audio): se anota cuando cambia, para saber cual es la radio.
            if (int sliders[6]; wheel::GameSliders(sliders) && memcmp(sliders, lastSliders, sizeof sliders) != 0) {
                memcpy(lastSliders, sliders, sizeof sliders);
                char b[160];
                std::snprintf(b, sizeof b, "ownwave: volumenes del juego %d %d %d %d %d %d", sliders[0], sliders[1],
                              sliders[2], sliders[3], sliders[4], sliders[5]);
                a->log(b);
            }
            // A pie (radio portatil, parlante del mundo o auriculares): la emisora elegida es la misma del
            // administrador de radio. Si al bajar del auto ya estaba la nuestra, se espera a que la vuelvas a elegir.
            bool footOurs = false;
            if (!inVehicle) {
                if (footWasVehicle) footArmed = !oursCurrent;
                if (!oursCurrent) footArmed = true;
                footOurs = useWheel && footArmed && oursCurrent;
                if (station != lastFootStation || footOurs != lastFootOurs) {
                    a->log(("ownwave: a pie: estacion " + std::to_string(station) + (oursCurrent ? " (la nuestra)" : "") +
                            (footOurs ? " -> suena OwnWave" : "")).c_str());
                    lastFootStation = station;
                    lastFootOurs = footOurs;
                }
            } else {
                lastFootStation = -2;
            }
            const bool footWasVehicleExit = footWasVehicle && !inVehicle;
            footWasVehicle = inVehicle;
            bool onOurs;
            if (useWheel) onOurs = oursCurrent && radioOn;
            else switch (g_where.load()) {
            case 0: onOurs = station < 0 || (count > 0 && station >= count) || station >= 255; break;
            case 1: onOurs = true; break;
            default: onOurs = station == g_fixedStation; break;
            }
            // Bajarte con la radio sonando: sigue sonando desde el auto, mas bajo cuanto mas lejos (hasta 35 m).
            float gain = 1.0f;
            if (inVehicle) {
                lastCar = GET_VEHICLE_PED_IS_USING(ped, false);
                if (onOurs) oursInCarAt = GetTickCount64();
                if (parked) {
                    parked = false;
                    a->log("ownwave: subiste a un auto: deja de sonar el que estaba estacionado");
                }
            } else if (footWasVehicleExit) {
                // Al bajar, el juego suelta la emisora casi al mismo tiempo: vale si sonaba hace menos de 2 s.
                if (oursInCarAt && GetTickCount64() - oursInCarAt < 2000 && (lastCar.lo || lastCar.hi)) {
                    parked = true;
                    parkedCar = lastCar;
                    a->log("ownwave: te bajaste con la radio sonando: ahora suena desde el auto");
                }
            }
            if (parked && !inVehicle) {
                if (!DOES_ENTITY_EXIST(parkedCar)) {
                    parked = false;
                    a->log("ownwave: el auto ya no esta: deja de sonar");
                } else if (haveRadioOn && radioOnTrusted &&
                           !shvi::nativedb::_UNNAMED::_0x2D6C7D8A73506B74(parkedCar, false)) {
                    parked = false;
                    a->log("ownwave: la radio del auto se apago");
                } else {
                    const auto me = GET_ENTITY_COORDS(ped, true), car = GET_ENTITY_COORDS(parkedCar, true);
                    const float dx = me.x - car.x, dy = me.y - car.y, dz = me.z - car.z;
                    const float t = std::clamp(1.0f - std::sqrt(dx * dx + dy * dy + dz * dz) / 35.0f, 0.0f, 1.0f);
                    gain = t * t;
                }
            }
            const bool parkedNear = parked && !inVehicle && gain > 0.01f;
            const bool portPlaying = portOn && portAnchored && !inVehicle;  // su volumen lo pone la radio portatil
            if (!portPlaying) g_distGain = (parkedNear && !footOurs) ? gain : 1.0f;
            g_wantPlay = (inVehicle && onOurs) || footOurs || parkedNear || portPlaying;
            listening = inVehicle || footOurs || parkedNear || portPlaying;
            footOursNow = footOurs;

            // Pausa, mapa y pantalla de las radios: se leen de la memoria del juego (cuando ya se lo encontro).
            if (const uintptr_t base = wheel::GameBase(); base) {
                pausewatch::Start(base, [](const std::string& s) { QueueLog(s); });
                static bool uiTried = false;
                if (!uiTried && !wheelName.empty()) {
                    uiTried = true;
                    radioui::SetLabel(wheelName);
                    radioui::Install(base, [](const std::string& s) { QueueLog(s); });
                }
            }
            // Llamadas, charlas y escenas: la musica baja, como las radios del juego.
            {
                static ULONGLONG talkUntil = 0;
                static float lastDuck = 1.0f;
                const ULONGLONG now = GetTickCount64();
                if (_IS_ANY_CONVERSATION_PLAYING(false) || IS_ANY_SPEECH_PLAYING(ped)) talkUntil = now + 1500;
                const float duck = IS_CINEMATIC_CAM_RENDERING() ? 0.35f : now < talkUntil ? 0.45f : 1.0f;
                if (duck != lastDuck) {
                    a->log(duck < 0.4f ? "ownwave: escena: musica mas baja"
                           : duck < 1.0f ? "ownwave: llamada o charla: musica mas baja"
                                         : "ownwave: volumen normal");
                    lastDuck = duck;
                }
                g_duckGain = duck;
            }

            std::vector<std::string> logs;
            std::string help;
            {
                std::lock_guard lock(g_msgMutex);
                logs.swap(g_logQueue);
                help.swap(g_helpText);
            }
            for (auto& l : logs) a->log(l.c_str());
            if (!help.empty()) ShowHelp(help);
        }

        // --- radio portatil / parlante (adaptado de LARP-SpotifyRadio): a pie, sin emisora propia del jugador,
        // y la pantalla del aparato muestra la nuestra un momento -> suena desde ahi, mas bajo al alejarte.
        {
            const ULONGLONG t = GetTickCount64();
            const bool onFoot = !inVehicle;
            radioui::SetPortableWatch(onFoot && radioui::Installed());
            radioui::Tick(false);
            const auto h = radioui::Current();
            const bool tunerIdle = lastStationIdx < 0 || lastStationIdx >= 255;
            const bool retuning = haveRetune && IS_RADIO_RETUNING();
            const bool idle = onFoot && tunerIdle && !retuning && !footOursNow && radioui::Installed();
            const bool candidate = idle && h.station == radioui::Station::Ours;
            // Encender / apagar: el boton dice "Encender" = esta apagada.
            if (!candidate) {
                if (h.station == radioui::Station::Other || !idle) portOff = false;  // sin la pantalla no se olvida "apagada"
                portPrevPrompt = radioui::Power::Unknown;
            } else {
                if (h.prompt == radioui::Power::TurnOn) portOff = true;
                else if (h.prompt == radioui::Power::TurnOff) portOff = false;
                portPrevPrompt = h.prompt;
            }
            const bool off = portOff || h.styleOff;
            const bool preview = candidate && !off;
            const bool resume = candidate && portPrevOffState && !off && portAnchored;
            portPrevOffState = candidate && off;
            const bool rising = preview && !portPrevPreview;
            portPrevPreview = preview;
            bool placed = false;
            const bool wasOn = portOn;
            if (!idle) {
                portIdleSince = 0;
                portPending = portOn = false;
            } else {
                if (!portIdleSince) portIdleSince = t;
                if (resume && preview && !portOn) {
                    portPending = false;
                    portOn = true;
                } else {
                    if (!preview) {  // sin la pantalla del aparato sigue sonando: se corta con otra emisora o "Apagar"
                        portPending = false;
                        if (h.station == radioui::Station::Other || (candidate && off)) portOn = false;
                    }
                    else if (rising && t - portIdleSince >= 800) {
                        portPending = true;
                        portStarted = t;
                    }
                    if (portPending && t - portStarted >= 650) {
                        portPending = false;
                        portOn = placed = true;
                    }
                }
            }
            if (candidate && h.volume) portVolume = h.volume;
            if (!candidate && !portOn) portVolume = 100;
            if (!portOn && !candidate) portAnchored = false;
            if (placed) {
                auto me = GET_ENTITY_COORDS(PLAYER_PED_ID(), true);
                portX = me.x;
                portY = me.y;
                portZ = me.z;
                portAnchored = true;
            }
            if (portOn != wasOn) {
                a->log(portOn ? (placed ? "ownwave: radio portatil en nuestra emisora: suena desde ahi"
                                        : "ownwave: radio portatil prendida de nuevo")
                              : "ownwave: radio portatil: deja de sonar");
            }
            static unsigned loggedVolume = 0;
            if (portOn && portVolume != loggedVolume) {
                loggedVolume = portVolume;
                a->log(("ownwave: radio portatil, volumen " + std::to_string(portVolume)).c_str());
            }
            if (portOn && portAnchored && onFoot) {  // volumen por distancia (hasta 35 m) y el del aparato
                auto me = GET_ENTITY_COORDS(PLAYER_PED_ID(), true);
                const float dx = portX - me.x, dy = portY - me.y, dz = portZ - me.z;
                const float g = std::clamp(1.0f - std::sqrt(dx * dx + dy * dy + dz * dz) / 35.0f, 0.0f, 1.0f);
                g_distGain = g * g * (0.5f + 0.5f * portVolume / 100.0f);  // bajo 65 %, medio 80 %, alto 100 %
                if (g <= 0.0f && std::sqrt(dx * dx + dy * dy + dz * dz) > 60.0f) {  // muy lejos: se deja
                    portOn = portAnchored = false;
                    a->log("ownwave: radio portatil: te fuiste lejos, deja de sonar");
                }
            }
        }

        // --- tarjeta: se muestra unos segundos cuando cambia la radio o el tema
        {
            std::lock_guard lock(g_msgMutex);
            if (g_card.seq != cardSeq) {
                cardSeq = g_card.seq;
                cardShown = now;
                cardTest = g_cardTestShow.exchange(false);
                cardUntil = now + static_cast<ULONGLONG>(g_cardSeconds.load()) * 1000;
            }
        }
        float alpha = 0.0f, appear = 0.0f;
        // A pie o con el menu abierto solo se ve la de prueba.
        bool canShow = cardTest || (g_showCard && g_enabled && listening && !menu->IsOpen());
        if (canShow && now < cardUntil) {
            ULONGLONG left = cardUntil - now;
            alpha = left < 450 ? left / 450.0f : 1.0f;  // se apaga suave al final
            appear = std::min(1.0f, (now - cardShown) / 320.0f);
        }
        // Reproductor fijo: queda en pantalla mientras suena tu radio en el auto (aunque este en pausa).
        bool pinShow = g_pinned && g_showCard && g_enabled && listening && g_wantPlay && !menu->IsOpen();
        if (pinShow) {
            if (!pinWas) pinStart = now;
            alpha = 1.0f;
            appear = std::min(1.0f, (now - pinStart) / 320.0f);
        }
        pinWas = pinShow;
        DrawCard(appear, alpha);
        DrawNotice();
        shvi::wait(0);
    }
}

}  // namespace

extern "C" SHVI_PLUGIN_EXPORT int shvi_plugin_load(const shvi_api* a) {
    if (!shvi_api_compatible(a)) return SHVI_E_ABI_MISMATCH;
    shvi::api() = a;
    LoadConfig();
    if (g_wheelStation && !g_wheelLogo.empty()) logo::Start(g_wheelLogo, [](const std::string& s) { QueueLog(s); });
    if (int rc = a->keyboard_register(&OnKey, nullptr); rc != SHVI_OK) return rc;
    if (SHVI_API_HAS(a, present_register)) a->present_register(&card::OnPresent, nullptr);
    std::thread(AudioThread).detach();
    return a->script_register(SHVI_THIS_MODULE, ScriptMain, nullptr);
}
