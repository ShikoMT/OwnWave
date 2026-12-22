// OwnWave para VISE: hace de ScriptHook VI encima de VISE, para que el resto del mod no cambie.
// VISE llama a vise_plugin_init; aca se arma una tabla shvi_api con funciones que traducen a VISE
// y se llama al shvi_plugin_load de siempre. El script corre en una fibra que avanza en cada tick.
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <string>
#include <thread>
#include <chrono>

#include <shvi/shvi.hpp>

#include "core/log.h"
#include "core/overlay_d3d12.h"
#include "engine/draw.h"

#include "vise.h"

extern "C" int shvi_plugin_load(const shvi_api* a);

namespace {

constexpr DWORD kBuild = 1794606036;  // TimeDateStamp del juego que conocemos

const vise_host_api_v1* g_host = nullptr;
vise_handle_t g_tick{};
bool g_tickOn = false;
std::atomic<bool> g_stopping{false};

// --- script en fibra
shvi_script_fn g_scriptFn = nullptr;
void* g_scriptUser = nullptr;
void* g_scriptFiber = nullptr;
void* g_callerFiber = nullptr;
DWORD g_tickThread = 0;
ULONGLONG g_wakeAt = 0;
bool g_finished = false;

// --- teclado (VISE no avisa teclas: se miran en cada tick)
shvi_keyboard_fn g_keyFn = nullptr;
void* g_keyUser = nullptr;
bool g_keyDown[256] = {};

// --- natives: ScriptHook VI los pide por nombre (hash propio), VISE por el hash de siempre
struct NativeMap { const char* name; uint64_t vise; };
constexpr NativeMap kNatives[] = {
    {"DOES_ENTITY_EXIST", 0xD1F0E9882BD42914ull},
    {"GET_ENTITY_COORDS", 0x6C660BB25792A0F9ull},
    {"GET_FINAL_RENDERED_CAM_ROT", 0x7A22D9359FD97A42ull},
    {"GET_NUM_UNLOCKED_RADIO_STATIONS", 0xAF1FE2180E9DF134ull},
    {"GET_PLAYER_RADIO_STATION_INDEX", 0x3F95236C1750883Bull},
    {"GET_VEHICLE_PED_IS_USING", 0xE5D157829F6B52FEull},
    {"IS_CINEMATIC_CAM_RENDERING", 0xCE552407408387F8ull},
    {"IS_PED_IN_ANY_VEHICLE", 0xE2DA35F466854298ull},
    {"IS_RADIO_RETUNING", 0xB5DEB19A5EAE58C6ull},
    {"PLAYER_PED_ID", 0x6471F11FF69D8A77ull},
    {"_IS_ANY_CONVERSATION_PLAYING", 0x0FE6A1905D353621ull},
    {"_0x2D6C7D8A73506B74", 0x2D6C7D8A73506B74ull},  // radio del auto prendida
    {"IS_ANY_SPEECH_PLAYING", 0xA05C61368D6F8DCAull},
};

uint64_t ToVise(uint64_t hash) {
    for (const auto& n : kNatives)
        if (shvi::sdk::EngineHash(n.name) == hash) return n.vise;
    return 0;
}

vise_native_ctx_v1 g_call{};
uint64_t g_callHash = 0;
uint64_t g_result[8] = {};

void Log(const char* s) {
    if (g_host && g_host->log && s) g_host->log(g_host->ctx, VISE_LOG_INFO, {s, std::strlen(s)});
}

// --- funciones de la tabla shvi_api
void ApiLog(const char* m) { Log(m); }
const char* ApiGameName() { return "gta6"; }
uint32_t ApiGameBuild() { return kBuild; }
int ApiBlocked() { return 0; }

int ApiScriptRegister(void*, shvi_script_fn fn, void* user) {
    if (!fn || g_scriptFn) return SHVI_E_INVALID_ARG;
    g_scriptFn = fn;
    g_scriptUser = user;
    return SHVI_OK;
}
void ApiModuleUnregister(void*) {}

void ApiWait(uint32_t ms) {
    if (!g_callerFiber) return;  // fuera de la fibra del script: no hay a donde volver
    g_wakeAt = GetTickCount64() + ms;
    SwitchToFiber(g_callerFiber);
}

// --- dibujo en pantalla (menu, tarjeta, avisos): el overlay D3D12 de ScriptHook VI (GPL-3.0) va dentro del mod.
// UI_DRAW_RECT / UI_DRAW_TEXT / UI_DISABLE_MENU_CONTROLS no son del juego: los atiende el mod.
constexpr uint64_t kUiRect = shvi::sdk::EngineHash("UI_DRAW_RECT");
constexpr uint64_t kUiText = shvi::sdk::EngineHash("UI_DRAW_TEXT");
constexpr uint64_t kUiDisable = shvi::sdk::EngineHash("UI_DISABLE_MENU_CONTROLS");
constexpr uint64_t kDisableControlAction = 0xF863094301664992ull;
bool g_overlayOn = false;
uint64_t g_rawHash = 0;

constexpr uint32_t Joaat(const char* s) {
    uint32_t h = 0;
    for (; *s; ++s) {
        char c = *s;
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        h += static_cast<uint8_t>(c);
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    h += h << 15;
    return h;
}
constexpr uint32_t kMenuControls[] = {
    Joaat("INPUT_FRONTEND_UP"),    Joaat("INPUT_FRONTEND_DOWN"),   Joaat("INPUT_FRONTEND_LEFT"),
    Joaat("INPUT_FRONTEND_RIGHT"), Joaat("INPUT_FRONTEND_ACCEPT"), Joaat("INPUT_FRONTEND_CANCEL"),
    Joaat("INPUT_FRONTEND_RDOWN"), Joaat("INPUT_FRONTEND_RRIGHT"), Joaat("INPUT_PHONE"),
    Joaat("INPUT_CHARACTER_WHEEL"), Joaat("INPUT_SELECT_WEAPON_UNARMED"), Joaat("INPUT_ATTACK"),
    Joaat("INPUT_AIM"),            Joaat("INPUT_MELEE_ATTACK"),
};

float ArgF(int i) { return shvi_u2f(g_call.args[i]); }

void ApiNativeInit(uint64_t hash) {
    g_rawHash = hash;
    g_callHash = ToVise(hash);
    g_call = {};
    g_call.size = sizeof g_call;
}
void ApiNativePush(uint64_t v) {
    if (g_call.arg_count < VISE_NATIVE_MAX_ARGS) g_call.args[g_call.arg_count++] = v;
}
uint64_t* ApiNativeCall() {
    std::fill(std::begin(g_result), std::end(g_result), 0);
    if (g_rawHash == kUiRect) {
        if (g_call.arg_count >= 5)
            shvi::draw::Rect(ArgF(0), ArgF(1), ArgF(2), ArgF(3), static_cast<uint32_t>(g_call.args[4]));
        return g_result;
    }
    if (g_rawHash == kUiText) {
        if (g_call.arg_count >= 7 && g_call.args[0])
            shvi::draw::Text(reinterpret_cast<const char*>(g_call.args[0]), ArgF(1), ArgF(2), ArgF(3),
                             static_cast<int32_t>(g_call.args[4]), static_cast<uint32_t>(g_call.args[5]),
                             static_cast<int32_t>(g_call.args[6]));
        return g_result;
    }
    if (g_rawHash == kUiDisable) {  // que las flechas y Enter del menu no muevan al personaje
        for (uint32_t c : kMenuControls) {
            vise_native_ctx_v1 ctx{};
            ctx.size = sizeof ctx;
            ctx.arg_count = 3;
            ctx.args[0] = 0;
            ctx.args[1] = c;
            ctx.args[2] = 0;
            if (g_host) g_host->invoke_native(g_host->ctx, kDisableControlAction, &ctx);
        }
        return g_result;
    }
    if (g_host && g_callHash && g_host->invoke_native(g_host->ctx, g_callHash, &g_call) == VISE_OK)
        std::copy_n(g_call.returns, (std::min)(g_call.return_count, VISE_NATIVE_MAX_RETURNS), g_result);
    return g_result;
}
int ApiNativeExists(uint64_t hash) {
    if (hash == kUiRect || hash == kUiText || hash == kUiDisable) return g_overlayOn ? 1 : 0;
    return ToVise(hash) != 0;
}

// Avisos ("volumen 35"...): un cartel arriba a la izquierda unos segundos.
std::string g_helpText;
ULONGLONG g_helpUntil = 0;
uint64_t g_helpId = 0;
std::string StripCodes(const char* s) {  // saca los ~b~ ~s~ de colores del juego
    std::string out;
    for (; *s; ++s) {
        if (*s == '~') {
            const char* e = std::strchr(s + 1, '~');
            if (e && e - s <= 4) {
                s = e;
                continue;
            }
        }
        out += *s;
    }
    return out;
}
void DrawHelp() {
    if (g_helpText.empty() || GetTickCount64() >= g_helpUntil) return;
    const float w = 0.02f + 0.0062f * static_cast<float>(g_helpText.size());
    shvi::draw::Rect(0.012f, 0.03f, w, 0.045f, 0x000000C0u);
    shvi::draw::Text(g_helpText.c_str(), 0.022f, 0.04f, 0.35f, 0, 0xFFFFFFFFu, 0);
}

uint64_t* ApiGlobal(int32_t) { return nullptr; }
void KeyLoop();
std::thread g_keyThread;
int ApiKeyboard(shvi_keyboard_fn fn, void* user) {
    g_keyFn = fn;
    g_keyUser = user;
    if (!g_keyThread.joinable()) g_keyThread = std::thread(KeyLoop);
    return SHVI_OK;
}
int ApiTick(void*, shvi_tick_fn, void*) { return SHVI_E_UNSUPPORTED; }
int ApiWorld(uint32_t, shvi_entity_ref*, int) { return SHVI_E_UNSUPPORTED; }
void* ApiEntityPtr(const shvi_entity_ref*) { return nullptr; }
void* ApiStatic(uint32_t, uint32_t, uint32_t) { return nullptr; }
struct PresentReg {
    shvi_present_fn fn;
    void* user;
};
void OnOverlayPresent(const shvi::overlay::PresentContext& c, void* u) {
    auto* r = static_cast<PresentReg*>(u);
    shvi_present_info info{sizeof(shvi_present_info), c.width, c.height, c.format, c.swapChain, c.device,
                           c.queue, c.list, c.backBufferIndex};
    r->fn(&info, r->user);
}
int ApiPresent(shvi_present_fn fn, void* user) {
    if (!fn || !g_overlayOn) return SHVI_E_UNSUPPORTED;
    return shvi::overlay::RegisterPresent(&OnOverlayPresent, new PresentReg{fn, user});
}
int ApiPresentOff(shvi_present_fn, void*) { return SHVI_E_UNSUPPORTED; }
int ApiHelp(const char* text, int32_t ms, uint64_t* id) {
    if (!g_overlayOn || !text) return SHVI_E_UNSUPPORTED;
    g_helpText = StripCodes(text);
    g_helpUntil = GetTickCount64() + static_cast<ULONGLONG>(ms > 0 ? ms : 4000);
    if (id) *id = ++g_helpId;
    return SHVI_OK;
}
int ApiSubtitle(const char* text, int32_t ms) { return ApiHelp(text, ms, nullptr); }
int ApiClear0() {
    g_helpText.clear();
    return SHVI_OK;
}
int ApiClear1(uint64_t id) {
    if (id == g_helpId) g_helpText.clear();
    return SHVI_OK;
}

shvi_api MakeApi() {
    shvi_api a{};
    a.size = sizeof a;  // lo que VISE no tiene queda en nullptr o devuelve "no soportado"
    a.abi_major = SHVI_ABI_MAJOR;
    a.abi_minor = SHVI_ABI_MINOR;
    a.log = ApiLog;
    a.game_name = ApiGameName;
    a.game_build = ApiGameBuild;
    a.is_blocked = ApiBlocked;
    a.script_register = ApiScriptRegister;
    a.module_unregister = ApiModuleUnregister;
    a.script_wait = ApiWait;
    a.native_init = ApiNativeInit;
    a.native_push64 = ApiNativePush;
    a.native_call = ApiNativeCall;
    a.global_ptr = ApiGlobal;
    a.keyboard_register = ApiKeyboard;
    a.tick_register = ApiTick;
    a.world_get_all = ApiWorld;
    a.entity_ptr = ApiEntityPtr;
    a.static_ptr = ApiStatic;
    a.present_register = ApiPresent;
    a.present_unregister = ApiPresentOff;
    a.native_exists = ApiNativeExists;
    a.hud_subtitle_show = ApiSubtitle;
    a.hud_subtitle_clear = ApiClear0;
    a.hud_help_show = ApiHelp;
    a.hud_help_clear = ApiClear1;
    return a;
}
shvi_api g_api{};

// --- teclas: solo con la ventana del juego al frente
void PollKeys() {
    if (!g_keyFn) return;
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    const bool focused = pid == GetCurrentProcessId();
    for (int vk = 1; vk < 256; ++vk) {
        const bool down = focused && (GetAsyncKeyState(vk) & 0x8000) != 0;
        if (down != g_keyDown[vk]) {
            g_keyDown[vk] = down;
            g_keyFn(static_cast<uint32_t>(vk), down ? 1 : 0, g_keyUser);
        }
    }
}

// VISE da solo unos 17 pasos por segundo: mirando ahi las teclas se perdian los toques cortos.
// OnKey solo anota pedidos (atomicos o con mutex), asi que se puede llamar desde este hilo.
void KeyLoop() {
    while (!g_stopping) {
        PollKeys();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

// --- fibra del script
void CALLBACK FiberMain(void*) {
    g_scriptFn(g_scriptUser);
    g_finished = true;
    SwitchToFiber(g_callerFiber);
}

void Resume() {
    const bool wasFiber = IsThreadAFiber() != FALSE;
    g_callerFiber = wasFiber ? GetCurrentFiber() : ConvertThreadToFiberEx(nullptr, FIBER_FLAG_FLOAT_SWITCH);
    if (!g_callerFiber) return;
    SwitchToFiber(g_scriptFiber);
    g_callerFiber = nullptr;
    if (!wasFiber) ConvertFiberToThread();
    if (g_finished && g_scriptFiber) {
        DeleteFiber(g_scriptFiber);
        g_scriptFiber = nullptr;
    }
}

void VISE_CALL Tick(void*, double) {
    if (g_stopping) return;
    const DWORD thread = GetCurrentThreadId();
    if (g_tickThread && thread != g_tickThread) return;
    if (g_finished || !g_scriptFn || GetTickCount64() < g_wakeAt) return;
    if (!g_scriptFiber) {
        int32_t natives = 0;
        if (g_host->query_capability(g_host->ctx, {"natives", 7}, &natives) != VISE_OK || !natives) {
            g_wakeAt = GetTickCount64() + 1000;  // todavia no se pueden llamar funciones del juego
            return;
        }
        g_scriptFiber = CreateFiberEx(0, 0, FIBER_FLAG_FLOAT_SWITCH, FiberMain, nullptr);
        if (!g_scriptFiber) {
            g_finished = true;
            return;
        }
        g_tickThread = thread;
    }
    Resume();
    DrawHelp();
    shvi::draw::FinishTick(true);  // lo que dibujo el script en este tick pasa a la pantalla
}

}  // namespace

VISE_PLUGIN_ENTRY(const vise_host_api_v1* api, vise_plugin_info_v1* info) {
    if (!api || !info) return VISE_ERR_INVALID_ARG;
    if (!vise_host_compatible(api)) return VISE_ERR_ABI_MISMATCH;
    if (g_host || g_stopping) return VISE_ERR_ALREADY_REGISTERED;
    if (!api->register_tick || !api->unregister_tick || !api->query_capability || !api->invoke_native)
        return VISE_ERR_NOT_SUPPORTED;
    *info = {sizeof *info, VISE_ABI_MAJOR, VISE_ABI_MINOR, {"OwnWave", 7}, {"1.0.0", 5}, {"ShikoMT", 7}};
    g_host = api;
    {  // dibujo en pantalla propio (VISE no lo da): registro en OwnWave_pantalla.log junto al .asi
        HMODULE self = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&Tick), &self);
        wchar_t path[MAX_PATH] = {};
        GetModuleFileNameW(self, path, MAX_PATH);
        std::wstring logPath(path);
        logPath = logPath.substr(0, logPath.find_last_of(L"\\/") + 1) + L"OwnWave_pantalla.log";
        shvi::log::Init(logPath);
        g_overlayOn = shvi::overlay::Install(&shvi::draw::List());
        Log(g_overlayOn ? "OwnWave: dibujo en pantalla listo (menu, tarjeta y avisos)"
                        : "OwnWave: no se pudo preparar el dibujo en pantalla");
    }
    g_api = MakeApi();
    if (shvi_plugin_load(&g_api) != SHVI_OK) {
        Log("OwnWave: no pudo arrancar");
        g_stopping = true;
        if (g_keyThread.joinable()) g_keyThread.join();
        g_host = nullptr;
        return VISE_ERR_INTERNAL;
    }
    const vise_status_t st = g_host->register_tick(g_host->ctx, Tick, nullptr, &g_tick);
    g_tickOn = st == VISE_OK;
    if (!g_tickOn) {
        g_stopping = true;
        if (g_keyThread.joinable()) g_keyThread.join();
        g_host = nullptr;
    }
    return st;
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* api) {
    if (!g_host || api != g_host) return;
    g_stopping = true;
    if (g_keyThread.joinable()) g_keyThread.join();
    if (g_tickOn) g_host->unregister_tick(g_host->ctx, g_tick);
    // VISE puede cerrar desde otro hilo: nunca seguir el script ahi.
    if (g_scriptFiber && !g_callerFiber) {
        DeleteFiber(g_scriptFiber);
        g_scriptFiber = nullptr;
    }
    g_host = nullptr;
}
