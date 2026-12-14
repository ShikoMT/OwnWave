// Emisora propia en la rueda de radio. Ver wheel_station.h.
//
// Datos de GTA VI 1.0.2.1 (game_scarlett_master.exe, sello 1794606036), comprobados en el .exe:
//   +0x0AB5CDF8  (en .data) puntero al administrador de radio del juego
//   +0x004FFE10  busqueda de un texto en un diccionario: (diccionario, hash) -> objeto de texto
//   +0x04E7E0F0  busqueda en los metadatos de audio: (almacen, hash, tipo) -> objeto
//   +0x09F15E94  (en .data) las barras de volumen de Opciones > Audio (6 enteros)
// Administrador de radio:
//   +0x008 tabla de la rueda (registros de 0x18: hash de emisora, texto, logo, 0)
//   +0x010 cantidad de registros (u16) y +0x012 capacidad (u16)
//   +0x040 lista de emisoras (punteros): primero las de la rueda, despues las ocultas
//   +0x840 total de emisoras, +0x964 cuantas van en la rueda, +0x978 "la lista cambio"
//   +0xF60 emisora elegida
// Emisora (0x668 bytes): +0x360 sus ajustes (objeto de metadatos con el hash en +8).
// La idea (copiar una emisora y sumarla a la rueda) viene del mod GTA6-FM de PS5 y de su port a PC.

#include "wheel_station.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace wheel {
namespace {

// ------------------------------------------------------------------ datos del juego

constexpr uint32_t kBuild = 1794606036;
constexpr uintptr_t kRadioManagerRva = 0x0AB5CDF8;
constexpr uintptr_t kTextLookupRva = 0x004FFE10;
constexpr uintptr_t kMetaLookupRva = 0x04E7E0F0;
constexpr uintptr_t kVolumeSlidersRva = 0x09F15E94;  // (en .data) 6 enteros: las barras de Opciones > Audio

// Primeros bytes de cada funcion (instrucciones enteras, sin direcciones relativas): si no estan,
// es otra version y no se engancha nada.
constexpr uint8_t kTextLookupStart[14] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0x89, 0xC8,
                                          0xF7, 0xD0, 0xA9, 0xFF, 0xFF, 0x3F, 0x00};
constexpr uint8_t kMetaLookupStart[16] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x45,
                                          0x31, 0xC9, 0x44, 0x89, 0xC7, 0x48, 0x89, 0xCB};

constexpr uint32_t kMgrTable = 0x008, kMgrTableCount = 0x010, kMgrList = 0x040, kMgrTotal = 0x840;
constexpr uint32_t kMgrWheel = 0x964, kMgrDirty = 0x978, kMgrCurrent = 0xF60;
constexpr uint32_t kStationSize = 0x668, kStationSettings = 0x360;
constexpr uint32_t kUiRecord = 0x18;
constexpr uint32_t kMetaRadioStationSettings = 0x36;  // tipo de los ajustes de una emisora
constexpr uint32_t kHiddenStation = 0xFD094486u;      // Thrillbilly Mud Club Radio: no esta en la rueda
constexpr uint32_t kSpareLogoStation = 0x914C61B6u;   // otra emisora de la que se puede usar el logo

constexpr uint32_t Joaat(const char* s) {
    uint32_t h = 0;
    for (; *s; ++s) {
        char c = *s;
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
        h += static_cast<uint8_t>(c);
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    h += h << 15;
    return h;
}
// Hash de nuestra emisora y de su nombre (los dos son el mismo, como las del juego).
constexpr uint32_t kOurHash = Joaat("RADIO_CUSTOM_SHVI");

// ------------------------------------------------------------------ memoria segura

bool Read(uintptr_t at, void* out, size_t n) {
    if (at < 0x10000) return false;
    __try {
        memcpy(out, reinterpret_cast<const void*>(at), n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool Write(uintptr_t at, const void* in, size_t n) {
    if (at < 0x10000) return false;
    __try {
        memcpy(reinterpret_cast<void*>(at), in, n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
uint64_t U64(uintptr_t at) {
    uint64_t v = 0;
    Read(at, &v, 8);
    return v;
}
uint32_t U32(uintptr_t at) {
    uint32_t v = 0;
    Read(at, &v, 4);
    return v;
}

// ------------------------------------------------------------------ estado

LogFn g_log = nullptr;
void Log(const char* fmt, ...) {
    if (!g_log) return;
    char b[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    g_log(std::string("rueda: ") + b);
}

uintptr_t g_game = 0;   // donde esta cargado el juego
bool g_gaveUp = false;
int g_failures = 0;
ULONGLONG g_nextTry = 0;

// Una sola reserva de memoria nuestra, ejecutable (tiene los trampolines):
//   +0x0000 la emisora copiada (0x668) y +0x0700 sus ajustes copiados
//   +0x1000 trampolin de la busqueda de textos, +0x1040 el de los metadatos
//   +0x1100 objeto de texto del nombre (vtable + puntero al texto)
//   +0x1200 y +0x1600 los dos buffers del nombre (se alterna para no escribir el que se esta leyendo)
//   +0x2000 tabla de la rueda agrandada, si la del juego no tiene lugar
constexpr size_t kMemSize = 0x6000;
constexpr size_t kStation = 0x0000, kSettings = 0x0700, kSettingsMax = 0x400;
constexpr size_t kTextTramp = 0x1000, kMetaTramp = 0x1040, kNameObj = 0x1100;
constexpr size_t kNameBuf[2] = {0x1200, 0x1600}, kNameBufSize = 0x400;
constexpr size_t kBigTable = 0x2000, kBigTableSize = 0x4000;
uint8_t* g_mem = nullptr;

bool g_built = false;                  // la emisora copiada esta armada
uintptr_t g_builtFor = 0;              // administrador de radio para el que se armo
std::atomic<bool> g_nameReady{false};  // el objeto de texto del nombre esta listo
int g_textKind = 0;                    // 1 = UTF-8, 2 = UTF-16 (como los textos del juego)
int g_nameBuf = 0;                     // buffer que se esta mostrando
std::string g_name = "OwnWave";
bool g_nameDirty = true;

uintptr_t Manager() { return g_game ? static_cast<uintptr_t>(U64(g_game + kRadioManagerRva)) : 0; }
uintptr_t Ours() { return g_built ? reinterpret_cast<uintptr_t>(g_mem + kStation) : 0; }

// ------------------------------------------------------------------ juego en memoria

// larp carga el juego a mano (no es un modulo de Windows): se busca una imagen con su sello.
uintptr_t FindGame() {
    MEMORY_BASIC_INFORMATION mbi{};
    uintptr_t at = 0;
    while (VirtualQuery(reinterpret_cast<LPCVOID>(at), &mbi, sizeof mbi) == sizeof mbi) {
        auto region = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
        if (mbi.RegionSize == 0) break;
        if (mbi.State == MEM_COMMIT && mbi.BaseAddress == mbi.AllocationBase && !(mbi.Protect & PAGE_GUARD) &&
            !(mbi.Protect & PAGE_NOACCESS) && mbi.RegionSize >= 0x1000) {
            IMAGE_DOS_HEADER dos{};
            IMAGE_NT_HEADERS64 nt{};
            if (Read(region, &dos, sizeof dos) && dos.e_magic == IMAGE_DOS_SIGNATURE && dos.e_lfanew > 0 &&
                dos.e_lfanew < 0x800 && Read(region + dos.e_lfanew, &nt, sizeof nt) &&
                nt.Signature == IMAGE_NT_SIGNATURE && nt.FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64 &&
                nt.FileHeader.TimeDateStamp == kBuild && nt.OptionalHeader.SizeOfImage > kRadioManagerRva)
                return region;
        }
        at = region + mbi.RegionSize;
    }
    return 0;
}

// ------------------------------------------------------------------ ganchos

// Salta a `to` desde `at`, guardando en `tramp` las instrucciones que se pisan y la vuelta.
bool Hook(uintptr_t at, const uint8_t* expect, size_t n, uint8_t* tramp, void* to, const char* what) {
    uint8_t cur[16] = {};
    if (!Read(at, cur, n) || memcmp(cur, expect, n) != 0) {
        Log("%s: la funcion no es la esperada (otra version del juego?), no se engancha", what);
        return false;
    }
    // jmp qword [rip+0] seguido de la direccion: 14 bytes.
    auto jump = [](uint8_t* p, uint64_t dest) {
        p[0] = 0xFF;
        p[1] = 0x25;
        memset(p + 2, 0, 4);
        memcpy(p + 6, &dest, 8);
    };
    memcpy(tramp, expect, n);
    jump(tramp + n, at + n);
    FlushInstructionCache(GetCurrentProcess(), tramp, n + 14);

    uint8_t patch[16];
    memset(patch, 0x90, sizeof patch);  // nop en lo que sobre
    jump(patch, reinterpret_cast<uint64_t>(to));
    DWORD old = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(at), n, PAGE_EXECUTE_READWRITE, &old)) return false;
    memcpy(reinterpret_cast<void*>(at), patch, n);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(at), n);
    VirtualProtect(reinterpret_cast<void*>(at), n, old, &old);
    Log("%s: enganchada", what);
    return true;
}

using TextLookupFn = void*(__fastcall*)(uint32_t dictionary, uint32_t hash);
using MetaLookupFn = void*(__fastcall*)(void* store, uint32_t hash, uint32_t type);
TextLookupFn g_textLookup = nullptr;  // la original (por el trampolin)
MetaLookupFn g_metaLookup = nullptr;

// Textos: para el hash de nuestra emisora devuelve nuestro objeto; todo lo demas sigue igual.
// Nombres de las emisoras de la rueda (los textos que el juego pide al mostrarla) y el primero que se
// vio pedir: sirve de modelo para el nuestro. Tambien se anotan los diccionarios que se usan.
constexpr int kMaxLabels = 64, kMaxDicts = 8;
std::atomic<uint32_t> g_wheelLabels[kMaxLabels];
std::atomic<int> g_wheelLabelCount{0};
std::atomic<void*> g_seenModel{nullptr};
std::atomic<uint32_t> g_seenModelLabel{0};
std::atomic<uint32_t> g_dicts[kMaxDicts];
std::atomic<int> g_dictCount{0};

void* __fastcall TextLookup(uint32_t dictionary, uint32_t hash) {
    if (hash == kOurHash && g_nameReady.load(std::memory_order_acquire)) return g_mem + kNameObj;
    void* found = g_textLookup(dictionary, hash);
    if (found && !g_seenModel.load(std::memory_order_relaxed)) {
        const int n = g_wheelLabelCount.load(std::memory_order_acquire);
        for (int i = 0; i < n; ++i)
            if (g_wheelLabels[i].load(std::memory_order_relaxed) == hash) {
                g_seenModelLabel.store(hash, std::memory_order_relaxed);
                g_seenModel.store(found, std::memory_order_release);
                break;
            }
    }
    if (found && dictionary != 0xFFFFFFFFu) {
        const int n = g_dictCount.load(std::memory_order_acquire);
        bool known = false;
        for (int i = 0; i < n && !known; ++i) known = g_dicts[i].load(std::memory_order_relaxed) == dictionary;
        if (!known && n < kMaxDicts) {
            g_dicts[n].store(dictionary, std::memory_order_relaxed);
            g_dictCount.store(n + 1, std::memory_order_release);
        }
    }
    return found;
}

// Metadatos: el juego busca los ajustes de una emisora por su hash (por ejemplo al cargar una
// partida en la que sonaba la nuestra). Los nuestros no estan en sus archivos: se los damos.
void* __fastcall MetaLookup(void* store, uint32_t hash, uint32_t type) {
    if (hash == kOurHash && type == kMetaRadioStationSettings && g_built) return g_mem + kSettings;
    return g_metaLookup(store, hash, type);
}

bool g_hooked = false;
bool InstallHooks() {
    if (g_hooked) return true;
    bool text = Hook(g_game + kTextLookupRva, kTextLookupStart, sizeof kTextLookupStart, g_mem + kTextTramp,
                     reinterpret_cast<void*>(&TextLookup), "busqueda de textos");
    if (!text) return false;
    g_textLookup = reinterpret_cast<TextLookupFn>(g_mem + kTextTramp);
    // Sin este gancho la emisora igual funciona desde la rueda; solo no vuelve sola al cargar una partida.
    if (Hook(g_game + kMetaLookupRva, kMetaLookupStart, sizeof kMetaLookupStart, g_mem + kMetaTramp,
             reinterpret_cast<void*>(&MetaLookup), "busqueda de emisoras"))
        g_metaLookup = reinterpret_cast<MetaLookupFn>(g_mem + kMetaTramp);
    g_hooked = true;
    return true;
}

// ------------------------------------------------------------------ nombre

void* SafeTextLookup(uint32_t dictionary, uint32_t hash) {
    __try {
        return g_textLookup(dictionary, hash);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

// 1 = texto UTF-8, 2 = UTF-16, 0 = no parece texto.
int TextKind(uintptr_t p) {
    uint8_t b[96] = {};
    if (p < 0x10000 || p > 0x7FFFFFFFFFFFull || !Read(p, b, sizeof b)) return 0;
    size_t n = 0;
    while (n < sizeof b && b[n] >= 0x20) ++n;
    if (n >= 2 && n < sizeof b && b[n] == 0) return 1;
    size_t w = 0;
    while (w * 2 + 1 < sizeof b && b[w * 2] >= 0x20 && b[w * 2 + 1] == 0) ++w;
    if (w >= 2 && w * 2 + 1 < sizeof b && b[w * 2] == 0 && b[w * 2 + 1] == 0) return 2;
    return 0;
}

void FillName(uint8_t* buf, const std::string& name) {
    memset(buf, 0, kNameBufSize);
    if (g_textKind == 1) {
        size_t n = std::min(name.size(), kNameBufSize - 1);
        while (n > 0 && n < name.size() && (static_cast<uint8_t>(name[n]) & 0xC0) == 0x80) --n;  // letra entera
        memcpy(buf, name.data(), n);
    } else {
        int n = MultiByteToWideChar(CP_UTF8, 0, name.data(), static_cast<int>(name.size()),
                                    reinterpret_cast<wchar_t*>(buf), static_cast<int>(kNameBufSize / 2 - 1));
        if (n <= 0) memset(buf, 0, kNameBufSize);
    }
}

// Un objeto de texto del juego: vtable dentro del juego y en +8 el texto. Devuelve el tipo (0 = no).
int TextObject(uintptr_t obj, uint64_t& vtable) {
    vtable = U64(obj);
    if (vtable < g_game || vtable >= g_game + 0x10000000ull) return 0;
    return TextKind(static_cast<uintptr_t>(U64(obj + 8)));
}

// Copia un texto del juego (el nombre de otra emisora) como modelo y lo apunta a nuestro buffer.
bool BuildName(uintptr_t mgr) {
    if (g_nameReady) return true;
    // Los nombres de las emisoras de la rueda: cuando el juego pida alguno, ese texto es el modelo.
    uintptr_t table = static_cast<uintptr_t>(U64(mgr + kMgrTable));
    uint16_t count = 0;
    Read(mgr + kMgrTableCount, &count, 2);
    if (g_wheelLabelCount.load() == 0) {
        int n = 0;
        for (uint16_t i = 0; i < count && i < 256 && n < kMaxLabels; ++i) {
            uint32_t label = U32(table + i * kUiRecord + 4);
            if (label && label != kOurHash) g_wheelLabels[n++].store(label, std::memory_order_relaxed);
        }
        g_wheelLabelCount.store(n, std::memory_order_release);
    }
    uintptr_t model = reinterpret_cast<uintptr_t>(g_seenModel.load(std::memory_order_acquire));
    uint32_t modelLabel = g_seenModelLabel.load();
    uint64_t vtable = 0;
    int kind = model ? TextObject(model, vtable) : 0;
    // Si el juego todavia no los pidio: se buscan en los diccionarios que ya uso.
    for (int i = 0, n = g_wheelLabelCount.load(); !kind && i < n; ++i) {
        uint32_t label = g_wheelLabels[i].load();
        for (int d = -1, nd = g_dictCount.load(); !kind && d < nd; ++d) {
            model = reinterpret_cast<uintptr_t>(SafeTextLookup(d < 0 ? 0xFFFFFFFFu : g_dicts[d].load(), label));
            if (model) kind = TextObject(model, vtable);
            if (kind) modelLabel = label;
        }
    }
    if (!kind) return false;  // los textos todavia no estan cargados: se prueba de nuevo
    g_textKind = kind;
    memcpy(g_mem + kNameObj, &vtable, 8);
    FillName(g_mem + kNameBuf[0], g_name);
    uint64_t p = reinterpret_cast<uint64_t>(g_mem + kNameBuf[0]);
    memcpy(g_mem + kNameObj + 8, &p, 8);
    g_nameBuf = 0;
    g_nameDirty = false;
    g_nameReady.store(true, std::memory_order_release);
    Log("nombre listo (%s), modelo el texto %08X", kind == 1 ? "UTF-8" : "UTF-16", modelLabel);
    return true;
}

void UpdateName() {
    if (!g_nameReady || !g_nameDirty) return;
    g_nameDirty = false;
    int next = g_nameBuf ^ 1;
    FillName(g_mem + kNameBuf[next], g_name);
    // Cambio del puntero en una sola escritura: quien lea ve el nombre viejo o el nuevo, nunca a medias.
    InterlockedExchange64(reinterpret_cast<volatile LONG64*>(g_mem + kNameObj + 8),
                          static_cast<LONG64>(reinterpret_cast<uintptr_t>(g_mem + kNameBuf[next])));
    g_nameBuf = next;
}

// ------------------------------------------------------------------ la emisora

uint32_t StationHash(uintptr_t station) {
    uintptr_t settings = static_cast<uintptr_t>(U64(station + kStationSettings));
    return settings ? U32(settings + 8) : 0;
}

// Una emisora de la rueda que no esta sonando y tiene la forma conocida (punteros a si misma).
uintptr_t PickModel(uintptr_t mgr, uint32_t wheelCount) {
    uintptr_t current = static_cast<uintptr_t>(U64(mgr + kMgrCurrent));
    for (uint32_t i = 1; i < wheelCount; ++i) {
        uintptr_t s = static_cast<uintptr_t>(U64(mgr + kMgrList + 8ull * i));
        if (!s || s == current) continue;
        if (U64(s) == s && U64(s + 0x18) == s + 0x20 && U64(s + 0x190) == s + 0x198 && U64(s + 0x268) == s + 0x270)
            return s;
    }
    return 0;
}

// Copia la emisora modelo y la deja quieta y sin canciones, con nuestros ajustes (hash propio).
bool BuildStation(uintptr_t model) {
    uint8_t* st = g_mem + kStation;
    memset(st, 0, kSettings + kSettingsMax);
    if (!Read(model, st, kStationSize)) {
        Log("no se pudo leer la emisora modelo");
        return false;
    }
    // Punteros que apuntan dentro de la emisora modelo: que apunten dentro de la copia.
    const uintptr_t mine = reinterpret_cast<uintptr_t>(st);
    for (uint32_t off = 0; off + 8 <= kStationSize; off += 8) {
        uint64_t v;
        memcpy(&v, st + off, 8);
        if (v >= model && v < model + kStationSize) {
            v = mine + (v - model);
            memcpy(st + off, &v, 8);
        }
    }
    auto set32 = [&](uint32_t off, uint32_t v) { memcpy(st + off, &v, 4); };
    auto set64 = [&](uint32_t off, uint64_t v) { memcpy(st + off, &v, 8); };
    // Estado de reproduccion de una emisora recien creada.
    set32(0x14, 0);
    memset(st + 0x20, 0, 0x100);  // lista interna vacia
    set32(0x120, 10);
    set64(0x124, 0);
    set32(0x12C, 0);
    set64(0x330, 0xFFFFFFFFull);
    set32(0x338, 0);
    set64(0x340, 0x7F);
    set64(0x348, 0x7F);
    memset(st + 0x350, 0, 0x10);
    memset(st + 0x368, 0, 0x38);  // incluye el genero (+0x380): nadie en el mundo la elige sola
    set64(0x3A0, 0xBFF0000000000000ull);  // -1.0
    memset(st + 0x3E7, 0, 0x60A - 0x3E7);
    set32(0x61C, 0xFFFFFFFFu);
    set64(0x3C0, 0);  // listas de canciones copiadas: vacias
    set64(0x3D8, 0);

    // Ajustes: copia de los del modelo, con nuestro hash y sin listas de canciones.
    uintptr_t settings = static_cast<uintptr_t>(U64(model + kStationSettings));
    uint8_t* mineSettings = g_mem + kSettings;
    if (!settings || !Read(settings, mineSettings, kSettingsMax)) {
        Log("no se pudieron leer los ajustes de la emisora modelo");
        return false;
    }
    // Donde termina el objeto: empieza el siguiente objeto de metadatos.
    uint32_t len = kSettingsMax;
    for (uint32_t k = 12; k + 5 <= kSettingsMax; ++k) {
        const uint8_t* p = mineSettings + k;
        if (p[0] == 0x10 && p[2] == 0xA0 && p[3] == 0xAA && p[4] == 0xAA) {
            len = k;
            break;
        }
    }
    memset(mineSettings + len, 0, kSettingsMax - len);
    memcpy(mineSettings + 8, &kOurHash, 4);
    memset(mineSettings + 0x38, 0, 4);
    if (len > 0x48) memset(mineSettings + 0x3C, 0, len - 0x3C);
    uint64_t sp = reinterpret_cast<uint64_t>(mineSettings);
    memcpy(st + kStationSettings, &sp, 8);
    g_built = true;
    Log("emisora armada desde %08X (ajustes de %u bytes)", StationHash(model), len);
    return true;
}

// Registro de la rueda {hash, texto, logo}: el logo es el de la emisora oculta (si no, otro).
void AddUiRecord(uintptr_t mgr) {
    uintptr_t table = static_cast<uintptr_t>(U64(mgr + kMgrTable));
    uint16_t count = 0, capacity = 0;
    Read(mgr + kMgrTableCount, &count, 2);
    Read(mgr + kMgrTableCount + 2, &capacity, 2);
    if (!table || !count || count > 200) {
        Log("la tabla de la rueda no es la esperada (%u)", count);
        return;
    }
    uint64_t logo = 0;
    for (uint32_t want : {kHiddenStation, kSpareLogoStation}) {
        for (uint16_t i = 0; i < count && !logo; ++i)
            if (U32(table + i * kUiRecord) == want) logo = U64(table + i * kUiRecord + 8);
        if (logo) break;
    }
    for (uint16_t i = 0; i < count; ++i)
        if (U32(table + i * kUiRecord) == kOurHash) return;  // ya estaba

    uint8_t rec[kUiRecord] = {};
    memcpy(rec, &kOurHash, 4);
    memcpy(rec + 4, &kOurHash, 4);
    memcpy(rec + 8, &logo, 8);
    const uint16_t more = count + 1;
    if (capacity > count && capacity < 1024) {
        if (Write(table + count * kUiRecord, rec, sizeof rec) && Write(mgr + kMgrTableCount, &more, 2))
            Log("registro de la rueda agregado (%u)", count);
        return;
    }
    // Sin lugar: la tabla pasa a una copia nuestra mas grande (la del juego queda como estaba).
    if ((count + 1u) * kUiRecord > kBigTableSize || !Read(table, g_mem + kBigTable, count * kUiRecord)) {
        Log("no se pudo agrandar la tabla de la rueda");
        return;
    }
    memcpy(g_mem + kBigTable + count * kUiRecord, rec, sizeof rec);
    uint64_t big = reinterpret_cast<uint64_t>(g_mem + kBigTable);
    bool ok = Write(mgr + kMgrTable, &big, 8) && Write(mgr + kMgrTableCount, &more, 2) &&
              Write(mgr + kMgrTableCount + 2, &more, 2);
    Log("tabla de la rueda movida a una copia propia: %s", ok ? "ok" : "fallo");
}

bool OnWheelNow(uintptr_t mgr) {
    if (!mgr || !g_built) return false;
    uint32_t wheelCount = U32(mgr + kMgrWheel);
    if (wheelCount == 0 || wheelCount > 64) return false;
    for (uint32_t i = 0; i < wheelCount; ++i)
        if (static_cast<uintptr_t>(U64(mgr + kMgrList + 8ull * i)) == Ours()) return true;
    return false;
}

bool AddToWheel(uintptr_t mgr) {
    const uint32_t total = U32(mgr + kMgrTotal), wheelCount = U32(mgr + kMgrWheel);
    if (total < 100 || total > 250 || wheelCount < 10 || wheelCount > 40) {
        Log("la lista de emisoras no es la esperada (%u / %u), no se toca", total, wheelCount);
        return false;
    }
    uint64_t list[256] = {};
    if (!Read(mgr + kMgrList, list, 8ull * (total + 1))) return false;
    if (!g_built || g_builtFor != mgr) {  // primera vez, o el juego volvio a crear su radio
        g_built = false;
        uintptr_t model = PickModel(mgr, wheelCount);
        if (!model) {
            Log("no hay una emisora libre para copiar");
            return false;
        }
        if (!BuildStation(model)) return false;
        g_builtFor = mgr;
    }
    for (uint32_t i = 0; i < total; ++i)
        if (static_cast<uintptr_t>(list[i]) == Ours()) {
            Log("la emisora esta en la lista pero fuera de la rueda; no se vuelve a agregar");
            return false;
        }
    // Va al final de la rueda; las ocultas se corren un lugar (mismo orden).
    const uint64_t ours = Ours();
    const uint32_t total1 = total + 1, wheel1 = wheelCount + 1;
    const uint8_t one = 1;
    bool ok = Write(mgr + kMgrList + 8ull * (wheelCount + 1), &list[wheelCount], 8ull * (total - wheelCount)) &&
              Write(mgr + kMgrTotal, &total1, 4) && Write(mgr + kMgrList + 8ull * wheelCount, &ours, 8) &&
              Write(mgr + kMgrWheel, &wheel1, 4) && Write(mgr + kMgrDirty, &one, 1);
    if (!ok) {
        Log("no se pudo escribir la lista de emisoras");
        return false;
    }
    Log("emisora agregada a la rueda en el lugar %u (%u en la rueda, %u en total)", wheelCount, wheel1, total1);
    AddUiRecord(mgr);
    return true;
}

}  // namespace

void Init(LogFn log) { g_log = log; }

void Tick() {
    if (g_gaveUp) return;
    ULONGLONG now = GetTickCount64();
    if (now < g_nextTry) return;
    g_nextTry = now + 2000;

    if (!g_game) {
        g_game = FindGame();
        if (!g_game) return;  // larp todavia no cargo el juego
        Log("juego encontrado en %p", reinterpret_cast<void*>(g_game));
        g_mem = static_cast<uint8_t*>(VirtualAlloc(nullptr, kMemSize, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (!g_mem) {
            Log("sin memoria");
            g_gaveUp = true;
            return;
        }
        memset(g_mem, 0, kMemSize);
    }
    if (!InstallHooks()) {
        g_gaveUp = true;  // otra version: no se toca nada mas
        return;
    }
    uintptr_t mgr = Manager();
    if (!mgr) return;  // la radio del juego todavia no existe
    // Primero el nombre (asi la rueda nunca muestra un texto vacio); si tarda, se agrega igual.
    if (!BuildName(mgr) && g_failures++ < 15) return;
    UpdateName();
    if (OnWheelNow(mgr)) return;
    if (AddToWheel(mgr)) {
        g_failures = 0;
        return;
    }
    if (++g_failures >= 25) {
        Log("no se pudo agregar la emisora; queda el modo 'radio apagada'");
        g_gaveUp = true;
    }
}

bool OnWheel() { return OnWheelNow(Manager()); }

bool IsCurrent() {
    uintptr_t mgr = Manager();
    return mgr && g_built && static_cast<uintptr_t>(U64(mgr + kMgrCurrent)) == Ours();
}

bool GaveUp() { return g_gaveUp; }

// Diagnostico: bytes del administrador de radio y de la emisora propia que cambian pocas veces.
// Un contador por byte descarta los que cambian todo el tiempo (relojes, posiciones de audio).
void WatchChanges(const char* why) {
    constexpr uint32_t kMgrBytes = 0x1000;
    static uint8_t prev[kMgrBytes + kStationSize];
    static uint8_t changes[kMgrBytes + kStationSize];
    static bool have = false;
    static int logged = 0;
    uintptr_t mgr = Manager();
    if (!mgr || !g_built || logged > 400) return;
    uint8_t cur[kMgrBytes + kStationSize];
    if (!Read(mgr, cur, kMgrBytes) || !Read(Ours(), cur + kMgrBytes, kStationSize)) return;
    if (have) {
        for (uint32_t i = 0; i < sizeof cur; ++i) {
            if (cur[i] == prev[i] || changes[i] == 0xFF) continue;
            if (++changes[i] <= 6 && logged++ <= 400)
                Log("cambio (%s) %s+%03X: %02X -> %02X", why, i < kMgrBytes ? "admin" : "emisora",
                    i < kMgrBytes ? i : i - kMgrBytes, prev[i], cur[i]);
        }
    }
    memcpy(prev, cur, sizeof cur);
    have = true;
}

void SetName(const std::string& name) {
    if (name.empty() || name == g_name) return;
    g_name = name;
    g_nameDirty = true;
    UpdateName();
}

bool GameSliders(int out[6]) {
    if (!g_game) return false;
    return Read(g_game + kVolumeSlidersRva, out, 6 * sizeof(int));
}

}  // namespace wheel

namespace wheel {
uintptr_t GameBase() { return g_game; }
}  // namespace wheel
