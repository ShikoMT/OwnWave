// OwnWave 2: ver radio_ui.h. Basado en MetadataPreview.h / MetadataUiPass.h / PortableUi.h de
// LARP-SpotifyRadio v2.0.1 (GPL-3.0-or-later), cambiado para reconocer nuestra emisora por su nombre.
#include "radio_ui.h"

#include <windows.h>
#include <intrin.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace radioui {
namespace {

// Direcciones y claves de la build 1794606036 (las mismas que usa LARP-SpotifyRadio).
constexpr uintptr_t textClass = 0x61a2c90;
constexpr uintptr_t updateRva = 0x22b8850;
constexpr uintptr_t setterRva = 0xb84d20;
constexpr uintptr_t dispatchReturn = 0x2a2239a;
constexpr uintptr_t passRva = 0x530d5e0;
constexpr uint32_t screenId = 0x2c790e9c;
constexpr uint32_t mediaTitle = 0xf73ec61a;
constexpr uint32_t songTitle = 0x9809dd82;
constexpr uint32_t artistName = 0x9cd9cb41;
constexpr uint32_t textProperty = 0xb5a7cd47;
constexpr uint32_t rawProperty = 0x6844ca32;
constexpr uint32_t styleProperty = 0xb90f95b4;
constexpr uint32_t radioOffStyle = 0x44fe7615;
constexpr size_t kCap = 192;

LogFn g_log = nullptr;
uintptr_t g_base = 0;
std::atomic<bool> g_installed{false};

void Log(const std::string& s) {
    if (g_log) g_log(s);
}

bool ReadMem(uintptr_t at, void* out, size_t n) {
    SIZE_T got = 0;
    return at && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(at), out, n, &got) && got == n;
}
template <class T> bool Rd(uintptr_t at, T& out) { return ReadMem(at, &out, sizeof out); }
template <size_t N> bool Matches(uintptr_t at, const uint8_t (&bytes)[N]) {
    uint8_t b[N];
    return ReadMem(at, b, N) && memcmp(b, bytes, N) == 0;
}

// ---- datos que llegan de OwnWave (sin bloquear el hilo del juego)

struct Text {
    char s[kCap]{};
};
// Nombre: dos buffers y un indice, se escribe el que no se usa.
Text g_labels[2];
std::atomic<int> g_labelIdx{0};
std::atomic<bool> g_haveLabel{false};

SRWLOCK g_trackLock = SRWLOCK_INIT;
Text g_title, g_artist;
std::atomic<long> g_trackSeq{0};

void CopyUtf8(char (&dst)[kCap], const std::string& s) {
    size_t n = std::min(s.size(), kCap - 1);
    while (n && (static_cast<unsigned char>(s[n]) & 0xc0) == 0x80) --n;  // no cortar una letra a la mitad
    memcpy(dst, s.data(), n);
    dst[n] = 0;
}

// ---- lectura del texto de un widget de la interfaz

enum class Match { Equal, Different, Unavailable };

char LowerAscii(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }

Match Compare(uintptr_t widget, const char* expected, bool ignoreCase = false) {
    uintptr_t raw = 0;
    if (!Rd(widget + 0x190, raw)) return Match::Unavailable;
    if (!raw) return *expected ? Match::Different : Match::Equal;
    const size_t bytes = strlen(expected) + 1;
    if (bytes > kCap) return Match::Unavailable;
    for (size_t i = 0; i < bytes; ++i) {
        char ch = 0;
        if (!Rd(raw + i, ch)) return Match::Unavailable;
        if (ignoreCase ? LowerAscii(ch) != LowerAscii(expected[i]) : ch != expected[i]) return Match::Different;
    }
    return Match::Equal;
}
bool RawEquals(uintptr_t w, const char* e, bool ic = false) { return Compare(w, e, ic) == Match::Equal; }

template <size_t N> void Describe(uintptr_t widget, char (&text)[N]) {
    text[0] = 0;
    uintptr_t raw = 0;
    if (!widget || !Rd(widget + 0x190, raw) || !raw) return;
    for (size_t i = 0; i + 1 < N; ++i) {
        char v = 0;
        if (!Rd(raw + i, v) || !v) {
            text[i] = 0;
            return;
        }
        text[i] = static_cast<unsigned char>(v) < 32 ? ' ' : v;
        text[i + 1] = 0;
    }
}

bool RadioTextName(uintptr_t widget, uint32_t& name) {
    uint32_t scope = 0;
    uintptr_t vt = 0;
    return widget && Rd(widget + 0x134, name) && (name == mediaTitle || name == songTitle || name == artistName) &&
           Rd(widget, vt) && vt == g_base + textClass && Rd(widget + 0x80, scope) && scope == screenId;
}

bool IsOurs(uintptr_t widget) {
    if (!widget || !g_haveLabel.load(std::memory_order_acquire)) return false;
    return RawEquals(widget, g_labels[g_labelIdx.load(std::memory_order_acquire)].s, true);
}

// ---- aparato de radio a pie (radio portatil / parlante)

std::atomic<bool> g_watch{false};
std::atomic<Station> g_station{Station::Unknown};
std::atomic<Power> g_prompt{Power::Unknown};
std::atomic<unsigned> g_level{0};
std::atomic<bool> g_styleOff{false};
std::atomic<uint64_t> g_labelAt{0}, g_promptAt{0};

struct Prompt {
    Power power = Power::Unknown;
    unsigned volume = 0;
};
// "Encender" / "Apagar" / "Volumen bajo|medio|alto" (y en ingles), como LARP-SpotifyRadio.
Prompt ParsePrompt(const char* text) {
    char words[128]{};
    size_t len = 0;
    for (; *text && len + 1 < sizeof words; ++text) {
        char ch = LowerAscii(*text);
        if (ch >= 'a' && ch <= 'z') words[len++] = ch;
        else if (len && words[len - 1] != ' ') words[len++] = ' ';
    }
    if (len && words[len - 1] == ' ') words[len - 1] = 0;
    auto eq = [&](const char* v) { return strcmp(words, v) == 0; };
    if (eq("turn on") || eq("encender")) return {Power::TurnOn, 0};
    if (eq("turn off") || eq("apagar")) return {Power::TurnOff, 0};
    const char* setting = nullptr;
    for (const char* w = words; *w;) {
        if (!strncmp(w, "volume ", 7)) { setting = w + 7; break; }
        if (!strncmp(w, "volumen ", 8)) { setting = w + 8; break; }
        const char* sp = strchr(w, ' ');
        if (!sp) break;
        w = sp + 1;
    }
    if (!setting) return {};
    auto lv = [&](const char* v) { return strcmp(setting, v) == 0; };
    if (lv("high") || lv("loud") || lv("alto")) return {Power::Unknown, 100};
    if (lv("medium") || lv("mid") || lv("normal") || lv("medio")) return {Power::Unknown, 60};
    if (lv("low") || lv("quiet") || lv("bajo")) return {Power::Unknown, 30};
    return {};
}

void ObserveStation(Station kind) {
    if (!g_watch.load(std::memory_order_relaxed)) return;
    if (g_station.exchange(kind) != kind) {
        g_prompt = Power::Unknown;
        g_level = 0;
        g_styleOff = false;
        g_promptAt = 0;
    }
    g_labelAt = kind == Station::Ours ? GetTickCount64() : 0;
}
void ObservePrompt(const char* text) {
    if (!g_watch.load(std::memory_order_relaxed) || g_station.load() != Station::Ours) return;
    Prompt p = ParsePrompt(text);
    if (p.power != Power::Unknown) {
        g_prompt = p.power;
        g_promptAt = GetTickCount64();
    }
    if (p.volume) g_level = p.volume;
}

// ---- gancho 1: actualizacion de textos (tabla virtual del widget de texto)

using Update = void (*)(uintptr_t, const uint32_t*);
using SetRaw = void (*)(uintptr_t, const char*);
Update g_original = nullptr;
SetRaw g_setRaw = nullptr;
thread_local bool t_setting = false;
thread_local uintptr_t t_refreshing = 0;
thread_local bool t_sawRaw = false;
std::atomic<uint32_t> g_mediaIndex{UINT32_MAX}, g_titleIndex{UINT32_MAX}, g_artistIndex{UINT32_MAX};
std::atomic<uint32_t> g_previewSlot{UINT32_MAX};
std::atomic<uint64_t> g_selectorAt{0};
std::atomic<bool> g_rebound{false};
std::atomic<int> g_labelLogs{0};
std::atomic<bool> g_ourSeenLogged{false};

void ObserveLabel(bool ours, uint32_t index) {
    const bool ok = ours && index != UINT32_MAX;
    g_previewSlot.store(ok ? index : UINT32_MAX, std::memory_order_release);
    g_selectorAt.store(ok ? GetTickCount64() : 0, std::memory_order_release);
    if (ok) g_rebound = true;
}

void HookUpdate(uintptr_t widget, const uint32_t* property) {
    if (t_setting) {
        if (widget == t_refreshing && property && *property == rawProperty) t_sawRaw = true;
        g_original(widget, property);
        return;
    }
    if (!property || reinterpret_cast<uintptr_t>(_ReturnAddress()) != g_base + dispatchReturn) {
        g_original(widget, property);
        return;
    }
    const uint32_t key = *property;
    uint32_t name = 0;
    if ((key != rawProperty && key != textProperty && key != styleProperty) || !RadioTextName(widget, name)) {
        // Otros textos de la misma pantalla: los botones del aparato ("Apagar", "Volumen alto"...).
        uintptr_t vt = 0;
        uint32_t scope = 0, other = 0;
        auto action = [&] {
            return Rd(widget, vt) && vt == g_base + textClass && Rd(widget + 0x80, scope) && scope == screenId &&
                   Rd(widget + 0x134, other) && other != mediaTitle && other != songTitle && other != artistName;
        };
        const bool observe = (key == rawProperty || key == textProperty) && g_watch.load(std::memory_order_relaxed) &&
                             g_station.load(std::memory_order_relaxed) == Station::Ours && action();
        char incoming[128]{};
        if (observe) Describe(widget, incoming);
        g_original(widget, property);
        if (observe && action()) {
            char text[128]{};
            Describe(widget, text);
            if (!ParsePrompt(text).volume && ParsePrompt(incoming).volume) ObservePrompt(incoming);
            ObservePrompt(text);
        }
        return;
    }
    const bool stationUpdate = name == mediaTitle && key == rawProperty;
    uint32_t index = UINT32_MAX;
    if (Rd(widget + 0x130, index)) (name == mediaTitle ? g_mediaIndex : name == songTitle ? g_titleIndex : g_artistIndex) = index;
    const bool before = stationUpdate && IsOurs(widget);
    if (stationUpdate && before) ObserveLabel(true, index);
    g_original(widget, property);
    if (!stationUpdate) {
        if (name == songTitle && (key == styleProperty || key == textProperty) && g_watch.load(std::memory_order_relaxed)) {
            uint32_t cur = 0, style = 0;
            if (RadioTextName(widget, cur) && cur == songTitle && Rd(widget + 0x12c, style)) {
                if (g_station.load() == Station::Ours) g_styleOff = style == radioOffStyle;
            }
        }
        return;
    }
    uint32_t curName = 0, curIndex = UINT32_MAX;
    if (!RadioTextName(widget, curName) || curName != name || !Rd(widget + 0x130, curIndex) || curIndex != index) return;
    const bool after = IsOurs(widget);
    if (after && !before) ObserveLabel(true, index);
    if (!after && !before) ObserveLabel(false, index);
    if (g_watch.load(std::memory_order_relaxed)) {
        const Match visible = Compare(widget, "");
        if (after || (before && visible != Match::Different)) ObserveStation(Station::Ours);
        else if (visible == Match::Different) ObserveStation(Station::Other);
    }
    if ((after || before) && !g_ourSeenLogged.exchange(true)) Log("ownwave2: se ve nuestra emisora en la pantalla de la radio");
    // Diagnostico: los primeros nombres de emisora que se ven (para saber si el nuestro coincide).
    if (g_labelLogs.load(std::memory_order_relaxed) < 12) {
        char text[96]{};
        Describe(widget, text);
        if (text[0]) {
            ++g_labelLogs;
            Log(std::string("ownwave2: en pantalla la emisora \"") + text + "\"" + (after ? " (la nuestra)" : ""));
        }
    }
}

// ---- gancho 2: pase de armado de la interfaz (escribe titulo y artista)

using LayoutPass = void (*)(uintptr_t);
LayoutPass g_originalPass = nullptr;
std::atomic<long> g_pending{0};
std::atomic<unsigned> g_epoch{0};

struct Registry {
    uintptr_t slots = 0;
    uint32_t count = 0;
};
bool ReadRegistry(uintptr_t ctx, Registry& r) {
    return ctx && Rd(ctx + 0x12e4, r.count) && Rd(ctx + 0x12e8, r.slots) && r.slots && r.count;
}
uintptr_t LiveText(Registry r, uint32_t index, uint32_t expected) {
    uintptr_t widget = 0;
    uint32_t actual = 0, name = 0;
    if (!r.slots || index >= r.count || !Rd(r.slots + static_cast<size_t>(index) * sizeof(uintptr_t), widget) ||
        !RadioTextName(widget, name) || name != expected || !Rd(widget + 0x130, actual) || actual != index)
        return 0;
    return widget;
}
struct Field {
    uintptr_t widget = 0;
    uint32_t index = UINT32_MAX;
    bool ambiguous = false;
};
Field Recover(Registry r, uint32_t name) {
    if (r.count > 512) return {0, UINT32_MAX, true};
    Field f{};
    for (uint32_t i = 0; i < r.count; ++i) {
        uintptr_t w = LiveText(r, i, name);
        if (!w) continue;
        if (f.widget) return {0, UINT32_MAX, true};
        f = {w, i, false};
    }
    return f;
}
Field Resolve(Registry r, uint32_t index, uint32_t name) {
    if (uintptr_t w = LiveText(r, index, name)) return {w, index, false};
    return Recover(r, name);
}
Field ResolveLabel(Registry r) {
    const uint32_t cur = g_mediaIndex.load(std::memory_order_relaxed);
    if (uintptr_t w = LiveText(r, cur, mediaTitle)) return {w, cur, false};
    const uint32_t prev = g_previewSlot.load(std::memory_order_relaxed);
    if (uintptr_t w = LiveText(r, prev, mediaTitle)) return {w, prev, false};
    const uint64_t at = g_selectorAt.load(std::memory_order_relaxed), now = GetTickCount64();
    const bool recent = at && at <= now && now - at <= 250;
    if (!recent && !LiveText(r, g_titleIndex.load(), songTitle) && !LiveText(r, g_artistIndex.load(), artistName)) return {};
    return Recover(r, mediaTitle);
}

bool StillCurrent(uintptr_t ctx, Field label, Field field, uint32_t name) {
    Registry r{};
    return ReadRegistry(ctx, r) && IsOurs(LiveText(r, label.index, mediaTitle)) && LiveText(r, field.index, name) == field.widget;
}

int Bind(uintptr_t ctx, Field label, Field field, uint32_t name, const char* value) {
    const uintptr_t w = field.widget;
    if (!w) return 0;
    if (!StillCurrent(ctx, label, field, name)) return -1;
    if (t_setting || Compare(w, value) != Match::Different) return 0;
    t_setting = true;
    t_refreshing = w;
    g_original(w, &textProperty);
    t_sawRaw = false;
    int result = -1;
    if (StillCurrent(ctx, label, field, name)) {
        g_setRaw(w, value);
        if (t_sawRaw) result = 1;
        else if (StillCurrent(ctx, label, field, name) && RawEquals(w, value)) {
            g_original(w, &rawProperty);
            result = 2;
        } else {
            result = -2;
        }
    }
    t_refreshing = 0;
    t_setting = false;
    return result;
}

void Refresh(uintptr_t ctx) {
    Registry r{};
    if (!ReadRegistry(ctx, r)) return;
    const Field label = ResolveLabel(r);
    if (!IsOurs(label.widget)) return;
    g_labelAt = g_station.load() == Station::Ours ? GetTickCount64() : g_labelAt.load();
    const Field title = Resolve(r, g_titleIndex.load(), songTitle);
    Field artist = Resolve(r, g_artistIndex.load(), artistName);
    if (!title.widget) return;
    const bool single = !artist.widget && !artist.ambiguous;
    if (!artist.widget && !single) return;
    uint32_t style = 0;
    if (!Rd(title.widget + 0x12c, style)) return;
    if (g_watch.load(std::memory_order_relaxed) && g_station.load() == Station::Ours) g_styleOff = style == radioOffStyle;
    if (style == radioOffStyle) return;  // radio apagada: no escribir nada
    char t[kCap]{}, a[kCap]{};
    if (!TryAcquireSRWLockShared(&g_trackLock)) return;
    memcpy(t, g_title.s, kCap);
    memcpy(a, g_artist.s, kCap);
    ReleaseSRWLockShared(&g_trackLock);
    if (!t[0]) return;
    if (single && a[0] && strcmp(t, a) != 0) {  // un solo renglon: "Tema - Artista"
        size_t tl = strlen(t), al = strlen(a);
        if (tl + 3 + al < kCap) {
            memcpy(t + tl, " - ", 3);
            memcpy(t + tl + 3, a, al + 1);
        }
    }
    const int tr = Bind(ctx, label, title, songTitle, t);
    if (tr) {
        if (!StillCurrent(ctx, label, title, songTitle) || !ReadRegistry(ctx, r)) return;
        artist = Resolve(r, artist.index, artistName);
        if ((!artist.widget && artist.ambiguous) || (artist.widget != 0) == single) return;
    }
    if (artist.widget) Bind(ctx, label, artist, artistName, a);
}

void HookLayout(uintptr_t ctx) {
    const long seq = g_trackSeq.load(std::memory_order_acquire);
    const bool requested = g_pending.load(std::memory_order_acquire) != 0 || g_previewSlot.load() != UINT32_MAX;
    if (seq && !t_setting && requested) {
        struct Attempt {
            uintptr_t ctx;
            unsigned epoch;
            long seq;
            uint64_t retryAt;
        };
        static thread_local Attempt attempts[64]{};
        const uint64_t now = GetTickCount64();
        const unsigned epoch = g_epoch.load(std::memory_order_acquire);
        const size_t first = ((ctx >> 4) ^ (ctx >> 12)) & 63;
        Attempt* slot = &attempts[first];
        for (size_t i = 0; i < 8; ++i) {
            auto& c = attempts[(first + i) & 63];
            if (c.ctx == ctx || !c.ctx) {
                slot = &c;
                break;
            }
            if (c.retryAt < slot->retryAt) slot = &c;
        }
        if (slot->ctx != ctx || slot->epoch != epoch || slot->seq != seq || now >= slot->retryAt) {
            *slot = {ctx, epoch, seq, now + 250};
            Refresh(ctx);
        }
    }
    g_originalPass(ctx);
}

bool InstallText() {
    constexpr uint8_t dispatch[]{0xff, 0x90, 0x68, 0x01, 0x00, 0x00};
    constexpr uint8_t updater[]{0x56, 0x48, 0x83, 0xec, 0x30, 0x8b, 0x02, 0x3d, 0x31, 0xca, 0x44, 0x68};
    constexpr uint8_t setter[]{0x56, 0x48, 0x83, 0xec, 0x20, 0x48, 0x89, 0xce, 0xe8, 0x23, 0x03, 0, 0};
    constexpr uint8_t styleLookup[]{0x48, 0x89, 0xce, 0x8b, 0x89, 0x2c, 0x01, 0, 0};
    const uintptr_t base = g_base;
    if (!Matches(base + dispatchReturn - sizeof dispatch, dispatch) || !Matches(base + updateRva, updater) ||
        !Matches(base + setterRva, setter) || !Matches(base + 0x669f9b, styleLookup))
        return false;
    const uintptr_t slotAddr = base + textClass + 0x168;
    uintptr_t current = 0;
    if (!Rd(slotAddr, current) || current != base + updateRva) return false;
    auto* slot = reinterpret_cast<void* volatile*>(slotAddr);
    DWORD prot = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(slotAddr), sizeof(void*), PAGE_READWRITE, &prot)) return false;
    g_original = reinterpret_cast<Update>(current);
    g_setRaw = reinterpret_cast<SetRaw>(base + setterRva);
    void* expected = reinterpret_cast<void*>(current);
    const bool ok = InterlockedCompareExchangePointer(slot, reinterpret_cast<void*>(&HookUpdate), expected) == expected;
    DWORD tmp = 0;
    VirtualProtect(reinterpret_cast<void*>(slotAddr), sizeof(void*), prot, &tmp);
    return ok;
}

bool InstallLayout() {
    constexpr uint8_t prologue[]{0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x20, 0x8b};
    constexpr uint8_t callSite[]{0x48, 0x89, 0xf1, 0xe8, 0xe6, 0x01, 0x00, 0x00};
    constexpr uint8_t tableRead[]{0x48, 0x8b, 0x86, 0xe8, 0x12, 0x00, 0x00, 0x48, 0x8b, 0x0c, 0xf8};
    const uintptr_t site = g_base + passRva;
    if (site % alignof(LONG64) || !Matches(site, prologue) || !Matches(g_base + 0x530d3f2, callSite) ||
        !Matches(g_base + 0x530d61d, tableRead))
        return false;
    using Alloc2 = PVOID(WINAPI*)(HANDLE, PVOID, SIZE_T, ULONG, ULONG, MEM_EXTENDED_PARAMETER*, ULONG);
    auto allocNear = reinterpret_cast<Alloc2>(GetProcAddress(GetModuleHandleW(L"KernelBase.dll"), "VirtualAlloc2"));
    if (!allocNear) return false;
    MEM_ADDRESS_REQUIREMENTS range{};
    range.LowestStartingAddress = reinterpret_cast<void*>((site - 0x70000000ull + 0xffffull) & ~0xffffull);
    range.HighestEndingAddress = reinterpret_cast<void*>((site + 0x70000000ull) | 0xffffull);
    MEM_EXTENDED_PARAMETER param{};
    param.Type = MemExtendedParameterAddressRequirements;
    param.Pointer = &range;
    constexpr size_t page = 4096;
    auto* relay = static_cast<uint8_t*>(allocNear(GetCurrentProcess(), nullptr, page, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE, &param, 1));
    if (!relay) return false;
    constexpr uint8_t jump[]{0xff, 0x25, 0x00, 0x00, 0x00, 0x00};
    constexpr size_t entry = 7, trampOff = 32;
    uint8_t* tramp = relay + trampOff;
    const uintptr_t callback = reinterpret_cast<uintptr_t>(&HookLayout), resume = site + entry;
    memcpy(relay, jump, sizeof jump);
    memcpy(relay + sizeof jump, &callback, sizeof callback);
    memcpy(tramp, prologue, entry);
    memcpy(tramp + entry, jump, sizeof jump);
    memcpy(tramp + entry + sizeof jump, &resume, sizeof resume);
    DWORD prot = 0;
    if (!VirtualProtect(relay, page, PAGE_EXECUTE_READ, &prot) || !FlushInstructionCache(GetCurrentProcess(), relay, page) ||
        !VirtualProtect(reinterpret_cast<void*>(site), sizeof prologue, PAGE_EXECUTE_READWRITE, &prot)) {
        VirtualFree(relay, 0, MEM_RELEASE);
        return false;
    }
    g_originalPass = reinterpret_cast<LayoutPass>(tramp);
    uint8_t redirected[]{0xe9, 0, 0, 0, 0, 0x90, 0x90, prologue[entry]};
    const auto delta = static_cast<LONG>(reinterpret_cast<intptr_t>(relay) - static_cast<intptr_t>(site + 5));
    memcpy(redirected + 1, &delta, sizeof delta);
    LONG64 before = 0, after = 0;
    memcpy(&before, prologue, sizeof before);
    memcpy(&after, redirected, sizeof after);
    const bool ok = InterlockedCompareExchange64(reinterpret_cast<volatile LONG64*>(site), after, before) == before;
    DWORD unused = 0;
    VirtualProtect(reinterpret_cast<void*>(site), sizeof prologue, prot, &unused);
    if (ok) FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(site), sizeof prologue);
    else VirtualFree(relay, 0, MEM_RELEASE);
    return ok;
}

}  // namespace

bool Install(LogFn log) {
    if (g_installed) return true;
    g_log = log;
    g_base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (!InstallText()) {
        Log("ownwave2: los textos de la radio no coinciden con esta version del juego (sin titulo en la rueda ni radio portatil)");
        return false;
    }
    g_installed = true;
    const bool layout = InstallLayout();
    Log(layout ? "ownwave2: titulo y artista en la rueda, y radio portatil: listo"
               : "ownwave2: radio portatil lista; el titulo en la rueda no se pudo poner en esta version");
    return true;
}

bool Installed() { return g_installed.load(); }

void SetLabel(const std::string& name) {
    const int next = 1 - g_labelIdx.load();
    CopyUtf8(g_labels[next].s, name);
    g_labelIdx.store(next, std::memory_order_release);
    g_haveLabel.store(!name.empty(), std::memory_order_release);
}

void SetTrack(const std::string& title, const std::string& artist) {
    AcquireSRWLockExclusive(&g_trackLock);
    CopyUtf8(g_title.s, title);
    CopyUtf8(g_artist.s, artist);
    ReleaseSRWLockExclusive(&g_trackLock);
    g_trackSeq.fetch_add(1, std::memory_order_release);
}

void Tick(bool paused) {
    static uint64_t nextCheck = 0;
    static long lastSeq = 0;
    const long seq = g_trackSeq.load();
    const uint64_t now = GetTickCount64();
    if (paused) {
        g_pending = 0;
        return;
    }
    if (seq != lastSeq || g_rebound.exchange(false) || now >= nextCheck) {
        nextCheck = now + 500;
        g_pending = seq ? seq : 0;
        ++g_epoch;
    }
    lastSeq = seq;
}

void SetPortableWatch(bool on) {
    if (g_watch.exchange(on) && !on) {
        g_station = Station::Unknown;
        g_prompt = Power::Unknown;
        g_level = 0;
        g_styleOff = false;
        g_labelAt = 0;
        g_promptAt = 0;
    }
}

Hints Current() {
    return {g_station.load(), g_prompt.load(), g_level.load(), g_styleOff.load(), g_labelAt.load(), g_promptAt.load()};
}

}  // namespace radioui
