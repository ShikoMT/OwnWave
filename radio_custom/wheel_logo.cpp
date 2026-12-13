// Logo propio para la emisora de la rueda. Ver wheel_logo.h.
//
// Datos de GTA VI 1.0.2.1 (game_scarlett_master.exe, stamp 1794606036):
//   - El logo de Thrillbilly Mud Club Radio (radio_mudclub) esta en data\ttdb\ui\ttdb_ui.ttpf, en la
//     posicion 0xDE2B600: 55167 bytes en zlib que se inflan a 65536 bytes. Es 256x256 BC7 (bloques de
//     4x4 de 16 bytes) en el orden de la consola: baldosas de 4 KiB de 16x16 bloques, una fila de
//     baldosas detras de otra, y dentro de cada baldosa el bloque va en la posicion que forman los
//     bits y0 y1 x0 x1 y2 x2 y3 x3 (del menos al mas significativo).
//   - El juego importa DStorageGetFactory de XCRDAPI.dll (el runner lo provee); su direccion esta en
//     game+0x6793FB8. La fabrica crea colas (metodo 10) y cada cola recibe pedidos con su metodo 3.
//   - Un pedido ocupa 0x48 bytes (ver Request). En options el bit 0 es zlib, los bits 1-4 otros
//     formatos, el bit 21 destino por paginas y el bit 22 origen en memoria.
// Se reemplaza el metodo 3 de la tabla de metodos que comparten todas las colas: el pedido del logo
// se cambia por uno que lee la imagen propia desde memoria, sin comprimir. Lo demas pasa igual.
#include "wheel_logo.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>

namespace logo {
namespace detail {

namespace {

constexpr int kBlocks = kSize / 4;  // 64 bloques por lado

// Posicion (en bytes) del bloque (bx, by) en la textura de la consola.
size_t BlockOffset(int bx, int by) {
    const int x = bx & 15, y = by & 15;
    const unsigned inTile = (y & 1) | ((y >> 1 & 1) << 1) | ((x & 1) << 2) | ((x >> 1 & 1) << 3) |
                            ((y >> 2 & 1) << 4) | ((x >> 2 & 1) << 5) | ((y >> 3 & 1) << 6) | ((x >> 3 & 1) << 7);
    const size_t tile = size_t(by / 16) * (kBlocks / 16) + size_t(bx / 16);
    return tile * 4096 + inTile * 16;
}

// Pesos de interpolacion de BC7 con indices de 4 bits.
constexpr int kW4[16] = {0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};

int Lerp(int a, int b, int w) { return ((64 - w) * a + w * b + 32) >> 6; }

struct Block6 {
    int e[2][4]{};  // extremos de 7 bits (RGBA)
    int pb[2]{};    // bit p de cada extremo
    int idx[16]{};
    long long err = -1;
};

// Elige el mejor indice de cada pixel para extremos dados (ya cuantizados).
void Assign(const int px[16][4], Block6& b) {
    int c[2][4], pal[16][4];
    for (int s = 0; s < 2; ++s)
        for (int ch = 0; ch < 4; ++ch) c[s][ch] = (b.e[s][ch] << 1) | b.pb[s];
    for (int k = 0; k < 16; ++k)
        for (int ch = 0; ch < 4; ++ch) pal[k][ch] = Lerp(c[0][ch], c[1][ch], kW4[k]);
    b.err = 0;
    for (int i = 0; i < 16; ++i) {
        long long best = -1;
        for (int k = 0; k < 16; ++k) {
            long long d = 0;
            for (int ch = 0; ch < 4; ++ch) {
                const long long t = px[i][ch] - pal[k][ch];
                d += t * t;
            }
            if (best < 0 || d < best) best = d, b.idx[i] = k;
        }
        b.err += best;
    }
}

// Prueba las cuatro combinaciones de bits p para extremos en 8 bits (como numeros reales).
Block6 Quantize(const int px[16][4], const double lo[4], const double hi[4]) {
    Block6 best;
    for (int p0 = 0; p0 < 2; ++p0)
        for (int p1 = 0; p1 < 2; ++p1) {
            Block6 b;
            b.pb[0] = p0, b.pb[1] = p1;
            for (int ch = 0; ch < 4; ++ch) {
                b.e[0][ch] = std::clamp((int)std::lround((lo[ch] - p0) / 2.0), 0, 127);
                b.e[1][ch] = std::clamp((int)std::lround((hi[ch] - p1) / 2.0), 0, 127);
            }
            Assign(px, b);
            if (best.err < 0 || b.err < best.err) best = b;
        }
    return best;
}

// Un bloque de 4x4 en BC7 modo 6 (dos extremos RGBA, 16 niveles): eje principal de los colores,
// extremos en las puntas y dos vueltas de ajuste por minimos cuadrados.
void EncodeBlock(const int px[16][4], uint8_t out[16]) {
    double mean[4] = {};
    for (int i = 0; i < 16; ++i)
        for (int ch = 0; ch < 4; ++ch) mean[ch] += px[i][ch] / 16.0;
    double cov[4][4] = {};
    for (int i = 0; i < 16; ++i)
        for (int a = 0; a < 4; ++a)
            for (int b = 0; b < 4; ++b) cov[a][b] += (px[i][a] - mean[a]) * (px[i][b] - mean[b]);
    double axis[4] = {1, 1, 1, 1};
    for (int it = 0; it < 12; ++it) {
        double n[4] = {}, len = 0;
        for (int a = 0; a < 4; ++a) {
            for (int b = 0; b < 4; ++b) n[a] += cov[a][b] * axis[b];
            len += n[a] * n[a];
        }
        len = std::sqrt(len);
        if (len < 1e-9) break;
        for (int a = 0; a < 4; ++a) axis[a] = n[a] / len;
    }
    double tmin = 0, tmax = 0;
    for (int i = 0; i < 16; ++i) {
        double t = 0;
        for (int ch = 0; ch < 4; ++ch) t += (px[i][ch] - mean[ch]) * axis[ch];
        tmin = std::min(tmin, t), tmax = std::max(tmax, t);
    }
    double lo[4], hi[4];
    for (int ch = 0; ch < 4; ++ch) {
        lo[ch] = std::clamp(mean[ch] + tmin * axis[ch], 0.0, 255.0);
        hi[ch] = std::clamp(mean[ch] + tmax * axis[ch], 0.0, 255.0);
    }
    Block6 best = Quantize(px, lo, hi);
    for (int round = 0; round < 2 && best.err > 0; ++round) {
        // Extremos que mejor explican los pixeles con los indices elegidos.
        double s00 = 0, s01 = 0, s11 = 0, r0[4] = {}, r1[4] = {};
        for (int i = 0; i < 16; ++i) {
            const double w = kW4[best.idx[i]] / 64.0, v = 1 - w;
            s00 += v * v, s01 += v * w, s11 += w * w;
            for (int ch = 0; ch < 4; ++ch) r0[ch] += v * px[i][ch], r1[ch] += w * px[i][ch];
        }
        const double det = s00 * s11 - s01 * s01;
        if (std::fabs(det) < 1e-9) break;
        for (int ch = 0; ch < 4; ++ch) {
            lo[ch] = std::clamp((s11 * r0[ch] - s01 * r1[ch]) / det, 0.0, 255.0);
            hi[ch] = std::clamp((s00 * r1[ch] - s01 * r0[ch]) / det, 0.0, 255.0);
        }
        Block6 b = Quantize(px, lo, hi);
        if (b.err < best.err) best = b;
        else break;
    }
    // El primer indice se guarda con 3 bits: tiene que ser menor que 8 (si no, se dan vuelta los extremos).
    if (best.idx[0] >= 8) {
        for (int ch = 0; ch < 4; ++ch) std::swap(best.e[0][ch], best.e[1][ch]);
        std::swap(best.pb[0], best.pb[1]);
        for (int& i : best.idx) i = 15 - i;
    }
    memset(out, 0, 16);
    int bit = 0;
    auto put = [&](unsigned v, int n) {
        for (int k = 0; k < n; ++k, ++bit)
            if (v >> k & 1) out[bit >> 3] |= uint8_t(1u << (bit & 7));
    };
    put(0x40, 7);  // modo 6: seis ceros y un uno
    for (int ch = 0; ch < 4; ++ch) put(best.e[0][ch], 7), put(best.e[1][ch], 7);
    put(best.pb[0], 1), put(best.pb[1], 1);
    put(best.idx[0], 3);
    for (int i = 1; i < 16; ++i) put(best.idx[i], 4);
}

bool DecodeBlock(const uint8_t in[16], int px[16][4]) {
    if ((in[0] & 0x7F) != 0x40) return false;  // solo modo 6
    int bit = 7;
    auto get = [&](int n) {
        unsigned v = 0;
        for (int k = 0; k < n; ++k, ++bit) v |= unsigned(in[bit >> 3] >> (bit & 7) & 1) << k;
        return int(v);
    };
    int e[2][4];
    for (int ch = 0; ch < 4; ++ch) e[0][ch] = get(7), e[1][ch] = get(7);
    const int p0 = get(1), p1 = get(1);
    for (int i = 0; i < 16; ++i) {
        const int k = get(i == 0 ? 3 : 4);
        for (int ch = 0; ch < 4; ++ch) px[i][ch] = Lerp(e[0][ch] << 1 | p0, e[1][ch] << 1 | p1, kW4[k]);
    }
    return true;
}

}  // namespace

std::vector<uint8_t> LoadRgba(const std::wstring& path, std::string& msg) {
    using Microsoft::WRL::ComPtr;
    std::vector<uint8_t> rgba;
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    {
        ComPtr<IWICImagingFactory> f;
        ComPtr<IWICBitmapDecoder> dec;
        ComPtr<IWICBitmapFrameDecode> frame;
        ComPtr<IWICBitmapClipper> clip;
        ComPtr<IWICBitmapScaler> scale;
        ComPtr<IWICFormatConverter> conv;
        UINT w = 0, h = 0;
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))))
            msg = "no esta el decodificador de imagenes de Windows";
        else if (FAILED(f->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec)))
            msg = "no se pudo abrir la imagen (no existe o no es una imagen)";
        else if (FAILED(dec->GetFrame(0, &frame)) || FAILED(frame->GetSize(&w, &h)) || !w || !h)
            msg = "no se pudo leer la imagen";
        else {
            // Se recorta al cuadrado del centro y se achica a 256x256.
            const UINT side = std::min(w, h);
            const WICRect r{INT((w - side) / 2), INT((h - side) / 2), INT(side), INT(side)};
            if (FAILED(f->CreateBitmapClipper(&clip)) || FAILED(clip->Initialize(frame.Get(), &r)) ||
                FAILED(f->CreateBitmapScaler(&scale)) ||
                FAILED(scale->Initialize(clip.Get(), kSize, kSize, WICBitmapInterpolationModeHighQualityCubic)) ||
                FAILED(f->CreateFormatConverter(&conv)) ||
                FAILED(conv->Initialize(scale.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                        WICBitmapPaletteTypeCustom)))
                msg = "no se pudo convertir la imagen";
            else {
                rgba.resize(size_t(kSize) * kSize * 4);
                if (FAILED(conv->CopyPixels(nullptr, kSize * 4, UINT(rgba.size()), rgba.data()))) {
                    rgba.clear();
                    msg = "no se pudo convertir la imagen";
                }
            }
        }
    }
    if (SUCCEEDED(co)) CoUninitialize();
    return rgba;
}

std::vector<uint8_t> EncodeTiled(const std::vector<uint8_t>& rgba) {
    std::vector<uint8_t> tex(kTexBytes);
    for (int by = 0; by < kBlocks; ++by)
        for (int bx = 0; bx < kBlocks; ++bx) {
            int px[16][4];
            for (int i = 0; i < 16; ++i) {
                const uint8_t* s = &rgba[((size_t(by) * 4 + i / 4) * kSize + size_t(bx) * 4 + i % 4) * 4];
                for (int ch = 0; ch < 4; ++ch) px[i][ch] = s[ch];
            }
            EncodeBlock(px, &tex[BlockOffset(bx, by)]);
        }
    return tex;
}

std::vector<uint8_t> DecodeTiled(const std::vector<uint8_t>& tex, int* notMode6) {
    std::vector<uint8_t> rgba(size_t(kSize) * kSize * 4);
    int bad = 0;
    for (int by = 0; by < kBlocks; ++by)
        for (int bx = 0; bx < kBlocks; ++bx) {
            int px[16][4] = {};
            if (!DecodeBlock(&tex[BlockOffset(bx, by)], px)) ++bad;
            for (int i = 0; i < 16; ++i) {
                uint8_t* d = &rgba[((size_t(by) * 4 + i / 4) * kSize + size_t(bx) * 4 + i % 4) * 4];
                for (int ch = 0; ch < 4; ++ch) d[ch] = uint8_t(px[i][ch]);
            }
        }
    if (notMode6) *notMode6 = bad;
    return rgba;
}

}  // namespace detail

// ------------------------------------------------------------------ DirectStorage

namespace {

constexpr uint32_t kGameStamp = 1794606036u;
constexpr uintptr_t kGetFactoryIatRva = 0x06793FB8;
constexpr uint64_t kLogoOffset = 0xDE2B600;
constexpr uint32_t kLogoPacked = 55167;
constexpr GUID kFactoryIid = {0x62959D11, 0xD45F, 0x4884, {0xA0, 0xA3, 0xF7, 0x86, 0x2E, 0xA2, 0x43, 0xAE}};
constexpr int kCreateQueueMethod = 10, kEnqueueMethod = 3;

constexpr uint64_t kCompressionMask = 0x1F;  // bit 0 zlib, bits 1-4 otros formatos
constexpr uint64_t kZlib = 1;
constexpr uint64_t kPageDestination = 1ull << 21;
constexpr uint64_t kMemorySource = 1ull << 22;

struct Request {
    uint64_t options;
    void* destination;
    uint64_t pageOffset;
    uint32_t destinationSize;
    uint32_t pad;
    const void* source;  // objeto de archivo, o una direccion con kMemorySource
    uint64_t offset;
    uint32_t sourceSize;
    uint32_t intermediateSize;
    uint64_t tag;
    const char* name;
};
static_assert(sizeof(Request) == 0x48, "pedido de DirectStorage");

struct QueueDesc {
    uint64_t sourceType;
    uint16_t capacity;
    int8_t priority;
    const char* name;
    uint64_t device;
};

using GetFactoryFn = HRESULT (*)(const GUID*, void**);
using CreateQueueFn = HRESULT (*)(void*, const QueueDesc*, const GUID*, void**);
using EnqueueFn = void (*)(void*, const Request*);

LogFn g_log;
std::vector<uint8_t> g_texture;  // listo antes de enganchar; no cambia despues
std::atomic<EnqueueFn> g_enqueue{nullptr};
std::atomic<int> g_swaps{0};

void Log(const char* fmt, ...) {
    if (!g_log) return;
    char b[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    g_log(std::string("logo: ") + b);
}

void Enqueue(void* queue, const Request* r) {
    const EnqueueFn next = g_enqueue.load(std::memory_order_acquire);
    if (r && r->offset == kLogoOffset && r->sourceSize == kLogoPacked && r->destinationSize == detail::kTexBytes &&
        (r->options & kCompressionMask) == kZlib && !(r->options & (kMemorySource | kPageDestination))) {
        Request mine = *r;
        mine.options = (r->options & ~kCompressionMask) | kMemorySource;
        mine.source = g_texture.data();
        mine.offset = 0;
        mine.sourceSize = uint32_t(detail::kTexBytes);
        mine.intermediateSize = 0;
        if (g_swaps.fetch_add(1) < 3) Log("el juego cargo el logo de la emisora: va la portada propia");
        next(queue, &mine);
        return;
    }
    next(queue, r);
}

bool Readable(const void* p, size_t n, bool code) {
    MEMORY_BASIC_INFORMATION m{};
    if (!p || !VirtualQuery(p, &m, sizeof m) || m.State != MEM_COMMIT || (m.Protect & (PAGE_GUARD | PAGE_NOACCESS)))
        return false;
    if (code && !(m.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)))
        return false;
    return static_cast<const uint8_t*>(p) + n <= static_cast<const uint8_t*>(m.BaseAddress) + m.RegionSize;
}

uintptr_t FindGame() {
    // El juego lo mapea el runner (no es un modulo cargado): se busca su cabecera en la memoria.
    MEMORY_BASIC_INFORMATION m{};
    for (uintptr_t a = 0x10000; VirtualQuery(reinterpret_cast<void*>(a), &m, sizeof m); a += m.RegionSize) {
        if (m.State != MEM_COMMIT || m.AllocationBase != m.BaseAddress || (m.Protect & (PAGE_GUARD | PAGE_NOACCESS)) ||
            m.RegionSize < 0x1000)
            continue;
        __try {
            auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(a);
            if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0 || dos->e_lfanew > 0x800) continue;
            auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(a + dos->e_lfanew);
            if (nt->Signature == IMAGE_NT_SIGNATURE && nt->FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64 &&
                nt->FileHeader.TimeDateStamp == kGameStamp)
                return a;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
    return 0;
}

HRESULT SafeGetFactory(GetFactoryFn fn, void** out) {
    __try {
        return fn(&kFactoryIid, out);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return E_FAIL;
    }
}

HRESULT SafeCreateQueue(CreateQueueFn fn, void* factory, const QueueDesc* d, void** out) {
    __try {
        return fn(factory, d, nullptr, out);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return E_FAIL;
    }
}

// "" si quedo enganchado; si no, por que (y si vale la pena reintentar).
std::string Hook(bool& retry) {
    retry = true;
    const uintptr_t game = FindGame();
    if (!game) return "no se encontro el juego";
    auto** iat = reinterpret_cast<void**>(game + kGetFactoryIatRva);
    if (!Readable(iat, sizeof(void*), false)) return retry = false, "no se puede leer la importacion de DirectStorage";
    auto getFactory = reinterpret_cast<GetFactoryFn>(*iat);
    if (!Readable(reinterpret_cast<void*>(getFactory), 1, true)) return "DirectStorage todavia no esta listo";
    void* factory = nullptr;
    if (FAILED(SafeGetFactory(getFactory, &factory)) || !Readable(factory, 8, false))
        return "DirectStorage no entrego su fabrica";
    auto** fm = *static_cast<void***>(factory);
    if (!Readable(fm, sizeof(void*) * (kCreateQueueMethod + 1), false) || !Readable(fm[kCreateQueueMethod], 1, true))
        return retry = false, "la fabrica de DirectStorage es distinta de la esperada";
    // Una cola propia (queda abierta y vacia) muestra la tabla de metodos que usan todas las colas.
    const QueueDesc d{0, 64, 0, "ownwave logo", 1};
    void* queue = nullptr;
    if (FAILED(SafeCreateQueue(reinterpret_cast<CreateQueueFn>(fm[kCreateQueueMethod]), factory, &d, &queue)) ||
        !Readable(queue, 8, false))
        return retry = false, "DirectStorage no creo la cola";
    auto** qm = *static_cast<void***>(queue);
    if (!Readable(qm, sizeof(void*) * (kEnqueueMethod + 1), false) || !Readable(qm[kEnqueueMethod], 1, true))
        return retry = false, "la cola de DirectStorage es distinta de la esperada";
    if (qm[kEnqueueMethod] == reinterpret_cast<void*>(&Enqueue)) return {};
    g_enqueue.store(reinterpret_cast<EnqueueFn>(qm[kEnqueueMethod]), std::memory_order_release);
    DWORD old = 0;
    if (!VirtualProtect(&qm[kEnqueueMethod], sizeof(void*), PAGE_READWRITE, &old))
        return retry = false, "no se pudo cambiar la cola de DirectStorage";
    InterlockedExchangePointer(&qm[kEnqueueMethod], reinterpret_cast<void*>(&Enqueue));
    VirtualProtect(&qm[kEnqueueMethod], sizeof(void*), old, &old);
    return {};
}

}  // namespace

void Start(const std::wstring& imagePath, LogFn log) {
    g_log = std::move(log);
    std::thread([imagePath] {
        std::string msg;
        auto rgba = detail::LoadRgba(imagePath, msg);
        if (rgba.empty()) {
            Log("sin portada propia: %s", msg.c_str());
            return;
        }
        g_texture = detail::EncodeTiled(rgba);
        std::string why;
        for (int i = 0; i < 120; ++i) {  // hasta un minuto
            bool retry = false;
            why = Hook(retry);
            if (why.empty()) {
                Log("portada lista; se pone cuando el juego cargue los logos de la rueda");
                return;
            }
            if (!retry) break;
            Sleep(500);
        }
        Log("sin portada propia: %s", why.c_str());
    }).detach();
}

}  // namespace logo
