// Pausa del juego y mapa abierto (adaptado de LARP-SpotifyRadio PauseSignal.h, GPL-3.0-or-later).
#define NOMINMAX
#include <windows.h>

#include <atomic>
#include <cstring>
#include <mutex>
#include <thread>

#include "pause_watch.h"

namespace pausewatch {
namespace {
std::atomic<bool> g_gamePaused{false};
LogFn g_log = nullptr;
void Log(const char* s) {
    if (g_log) g_log(s);
}
bool ReadMem(uintptr_t at, void* out, size_t n) {
    SIZE_T got = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(at), out, n, &got) && got == n;
}
template <class T> bool ReadMem(uintptr_t at, T& out) { return ReadMem(at, &out, sizeof out); }
template <size_t N> bool Matches(uintptr_t at, const uint8_t (&bytes)[N]) {
    uint8_t b[N];
    return ReadMem(at, b, N) && memcmp(b, bytes, N) == 0;
}

void PauseThread(uintptr_t base) {
    constexpr uintptr_t appManager = 0x999abd8, appStateGetter = 0x4df8430;
    constexpr uint32_t mapApp = 0x8646b488, pauseApp = 0x01c46ad2;
    constexpr uint8_t query[]{0x56, 0x66, 0x85, 0xd2, 0x74, 0x57, 0x0f, 0xb7, 0xd2};
    constexpr uint8_t manager[]{0x48, 0x8b, 0x05, 0x81, 0x20, 0xad, 0x04, 0xc3};
    constexpr uint8_t state[]{0x48, 0x8d, 0x41, 0x18, 0xc3};
    constexpr uint8_t mapCall[]{0x0f, 0xb7, 0x50, 0x28, 0x48, 0x8b, 0x48, 0x20, 0x41, 0xb8, 0x88, 0xb4, 0x46, 0x86};
    constexpr uint8_t pauseCall[]{0x0f, 0xb7, 0x50, 0x28, 0x48, 0x8b, 0x48, 0x20, 0x41, 0xb8, 0xd2, 0x6a, 0xc4, 0x01};
    if (!(Matches(base + 0x6e640, query) && Matches(base + 0x4ec8b50, manager) && Matches(base + appStateGetter, state) &&
          Matches(base + 0x119a790, mapCall) && Matches(base + 0x119a7b6, pauseCall))) {
        Log("ownwave: no se reconoce la pausa en esta version del juego (en pausa la musica sigue sonando)");
        return;
    }
    Log("ownwave: con el juego en pausa o el mapa abierto, la musica se calla");
    struct Entry {
        uint32_t key;
        uintptr_t app;
    };
    auto status = [&](uintptr_t table, uint16_t count, uint32_t key) -> int {
        size_t first = 0, end = count;
        while (first < end) {
            size_t mid = first + (end - first) / 2;
            Entry e{};
            if (!ReadMem(table + mid * sizeof e, e)) return 0;
            if (e.key < key) first = mid + 1;
            else end = mid;
        }
        if (first == count) return 1;
        Entry e{};
        if (!ReadMem(table + first * sizeof e, e)) return 0;
        if (e.key != key || !e.app) return 1;
        uintptr_t vt = 0, getter = 0;
        uint8_t st = 0;
        if (!ReadMem(e.app, vt) || !vt || !ReadMem(vt + 0x28, getter) || getter != base + appStateGetter ||
            !ReadMem(e.app + 0x3a, st))
            return 0;
        return st >= 2 ? 2 : 1;
    };
    int previous = 0;
    bool published = false;
    for (;;) {
        uintptr_t mgr = 0, table = 0, again = 0;
        uint16_t count = 0, againCount = 0;
        int s = 0;
        if (ReadMem(base + appManager, mgr) && mgr && ReadMem(mgr + 0x20, table) && table && ReadMem(mgr + 0x28, count) &&
            count && count <= 1024) {
            const int map = status(table, count, mapApp), pause = status(table, count, pauseApp);
            if (ReadMem(mgr + 0x20, again) && again == table && ReadMem(mgr + 0x28, againCount) && againCount == count) {
                if (map == 2 || pause == 2) s = 2;
                else if (map == 1 && pause == 1) s = 1;
            }
        }
        if (s == previous && s != 0 && (s == 2) != published) {  // dos lecturas iguales seguidas
            published = s == 2;
            g_gamePaused = published;
            Log(published ? "ownwave: juego en pausa: silencio" : "ownwave: sigue el juego");
        }
        previous = s;
        Sleep(60);
    }
}
}  // namespace

void Start(uintptr_t gameBase, LogFn log) {
    static std::once_flag once;
    std::call_once(once, [&] {
        g_log = log;
        std::thread(PauseThread, gameBase).detach();
    });
}
bool Paused() { return g_gamePaused.load(); }
}  // namespace pausewatch
