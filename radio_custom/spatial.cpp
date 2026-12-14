// OwnWave 2: ver spatial.h.
//
// Apps: la app (Spotify, YouTube Music en el navegador o en su app...) se manda a una salida que no se
// escucha (app_route.h) y su sonido se toma directo del proceso (captura de proceso de Windows 10 2004+,
// la misma idea que LARP-SpotifyRadio) para volver a sacarlo por la salida normal con el volumen y el
// lado que pide el juego. Sin salida muda no se toca nada y la app suena como siempre.

#include "spatial.h"
#include "app_route.h"

#include <unknwn.h>
#include <winrt/base.h>
#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <mmdeviceapi.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <ksmedia.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <thread>
#include <vector>

namespace spatial {
namespace {

LogFn g_log = nullptr;
std::wstring g_dir;
std::atomic<float> g_left{1.0f}, g_right{1.0f}, g_muffle{0.0f};
std::atomic<bool> g_capturing{false};
std::mutex g_wantMutex;
std::wstring g_wantExe, g_wantSink;

void Log(const std::string& s) {
    if (g_log) g_log(s);
}

std::string Narrow(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::string Hex(HRESULT hr) {
    char b[16];
    snprintf(b, sizeof b, "%08lx", static_cast<unsigned long>(hr));
    return b;
}

std::wstring Journal() { return g_dir + L"\\ownwave_salida_app.ini"; }

struct Completion : winrt::implements<Completion, IActivateAudioInterfaceCompletionHandler> {
    HANDLE done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HRESULT result = E_FAIL;
    winrt::com_ptr<IAudioClient> client;
    ~Completion() { CloseHandle(done); }
    HRESULT STDMETHODCALLTYPE ActivateCompleted(IActivateAudioInterfaceAsyncOperation* op) noexcept override {
        HRESULT act = E_FAIL;
        winrt::com_ptr<IUnknown> unk;
        result = op->GetActivateResult(&act, unk.put());
        if (SUCCEEDED(result)) result = act;
        if (SUCCEEDED(result) && unk) result = unk->QueryInterface(IID_PPV_ARGS(client.put()));
        SetEvent(done);
        return S_OK;
    }
};

HRESULT OpenProcessCapture(DWORD pid, winrt::com_ptr<IAudioClient>& out) {
    AUDIOCLIENT_ACTIVATION_PARAMS params{};
    params.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
    params.ProcessLoopbackParams.TargetProcessId = pid;
    params.ProcessLoopbackParams.ProcessLoopbackMode = PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;
    PROPVARIANT args{};
    args.vt = VT_BLOB;
    args.blob.cbSize = sizeof params;
    args.blob.pBlobData = reinterpret_cast<BYTE*>(&params);
    auto handler = winrt::make_self<Completion>();
    winrt::com_ptr<IActivateAudioInterfaceAsyncOperation> op;
    HRESULT hr = ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof(IAudioClient), &args,
                                             handler.get(), op.put());
    if (FAILED(hr)) return hr;
    if (WaitForSingleObject(handler->done, 5000) != WAIT_OBJECT_0) return E_ABORT;
    if (FAILED(handler->result)) return handler->result;
    out = handler->client;
    return out ? S_OK : E_FAIL;
}

std::atomic<bool> g_gamePaused{false};
std::atomic<bool> g_even{true};

// Lo que se le hace a cada muestra: volumen parejo (solo musica propia), apagado de afuera, lado y
// volumen del juego, pausa del juego, y un limite suave para que nunca sature.
struct Shaper {
    Shaper(int rate, bool normalize) : norm(normalize) {
        alpha = 1.0f - std::exp(-2.0f * 3.14159265f * 2300.0f / rate);  // pasa bajos ~2300 Hz
        k = 1.0f - std::exp(-1.0f / (0.03f * rate));                     // cambios de volumen en ~30 ms
        msK = 1.0f / (3.0f * rate);                                       // nivel medio de ~3 s
    }
    void Begin() {
        tl = g_left.load();
        tr = g_right.load();
        tm = g_muffle.load();
        if (g_gamePaused.load()) tl = tr = 0;
        doNorm = norm && g_even.load();
    }
    void Process(float& l, float& r) {
        curL += (tl - curL) * k;
        curR += (tr - curR) * k;
        curM += (tm - curM) * k;
        if (doNorm) {
            ms += ((l * l + r * r) * 0.5f - ms) * msK;
            if (ms > 1e-5f) {  // en silencio se mantiene lo que habia
                float want = std::clamp(0.126f / std::sqrt(ms), 0.5f, 2.0f);
                ng += (want - ng) * msK;
            }
            l *= ng;
            r *= ng;
        }
        lpL += alpha * (l - lpL);
        lpR += alpha * (r - lpR);
        l = (l * (1 - curM) + lpL * curM) * curL * volume;
        r = (r * (1 - curM) + lpR * curM) * curR * volume;
        l = Soft(l);
        r = Soft(r);
    }
    static float Soft(float x) {
        const float a = std::abs(x);
        if (a <= 0.9f) return x;
        const float y = 0.9f + 0.1f * std::tanh((a - 0.9f) / 0.1f);
        return x < 0 ? -y : y;
    }
    bool norm, doNorm = false;
    float alpha, k, msK;
    float tl = 0, tr = 0, tm = 0, curL = 0, curR = 0, curM = 0, lpL = 0, lpR = 0;
    float ms = 0.0159f, ng = 1.0f;
    float volume = 1.0f;
};

// Pausa del juego y mapa: la misma lectura que LARP-SpotifyRadio (tabla de "apps" de la interfaz del
// juego), solo si los bytes del ejecutable coinciden con los conocidos. Si no, no hace nada.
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
        Log("ownwave2: no se reconoce la pausa en esta version del juego (en pausa la musica sigue sonando)");
        return;
    }
    Log("ownwave2: con el juego en pausa o el mapa abierto, la musica se calla");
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
            Log(published ? "ownwave2: juego en pausa: silencio" : "ownwave2: sigue el juego");
        }
        previous = s;
        Sleep(60);
    }
}

constexpr int kRate = 44100;
const WAVEFORMATEX kFormat{WAVE_FORMAT_PCM, 2, kRate, kRate * 4, 4, 16, 0};

// Una sesion de captura: app -> (ganancia, filtro) -> salida normal.
class Bridge {
public:
    ~Bridge() { Close(); }

    bool Open(const std::wstring& exe, const std::wstring& sinkName, std::string& why) {
        pid_ = route::RootProcess(exe);
        if (!pid_) {
            why = "la app no esta abierta";
            return false;
        }
        std::wstring sinkShown;
        const std::wstring sink = route::FindSink(sinkName, &sinkShown);
        if (sink.empty()) {
            why = "no hay una salida de audio que no se escuche (\"" + Narrow(sinkName) + "\")";
            return false;
        }
        image_ = route::ProcessImage(pid_);
        process_ = OpenProcess(SYNCHRONIZE, FALSE, pid_);
        if (!policy_.Ready()) {
            why = "Windows no deja cambiar la salida de la app";
            return false;
        }
        // Primero capturar: si eso no anda, la app queda como estaba.
        winrt::com_ptr<IAudioClient> cap;
        HRESULT hr = OpenProcessCapture(pid_, cap);
        if (SUCCEEDED(hr))
            hr = cap->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 2000000, 0, &kFormat, nullptr);
        if (SUCCEEDED(hr)) hr = cap->GetService(IID_PPV_ARGS(reader_.put()));
        if (FAILED(hr)) {
            why = "no se pudo tomar el sonido de la app (" + Hex(hr) + ")";
            return false;
        }
        capture_ = cap;
        winrt::com_ptr<IMMDeviceEnumerator> en;
        winrt::com_ptr<IMMDevice> dev;
        hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(en.put()));
        if (SUCCEEDED(hr)) hr = en->GetDefaultAudioEndpoint(eRender, eConsole, dev.put());
        if (SUCCEEDED(hr))
            hr = dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, render_.put_void());
        if (SUCCEEDED(hr))
            hr = render_->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                     AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                                     1000000, 0, &kFormat, nullptr);
        if (SUCCEEDED(hr)) hr = render_->GetService(IID_PPV_ARGS(writer_.put()));
        if (SUCCEEDED(hr)) hr = render_->GetBufferSize(&capacity_);
        if (FAILED(hr)) {
            why = "no se pudo abrir la salida de audio (" + Hex(hr) + ")";
            return false;
        }
        if (route::EndpointId(dev.get()) == sink) {
            why = "la salida muda es la misma que la normal";
            return false;
        }
        // Mandar la app a la salida muda, anotandolo antes para poder devolverlo.
        target_ = route::PolicyEndpoint(sink);
        if (!policy_.Get(pid_, eConsole, orig_[0]) || !policy_.Get(pid_, eMultimedia, orig_[1])) {
            why = "no se pudo leer la salida de la app";
            return false;
        }
        route::SaveJournal(Journal(), image_, orig_[0], orig_[1], target_);
        routed_ = true;
        if (!policy_.Set(pid_, eConsole, target_) || !policy_.Set(pid_, eMultimedia, target_)) {
            why = "no se pudo mandar la app a la salida muda";
            return false;
        }
        if (FAILED(capture_->Start()) || FAILED(render_->Start())) {
            why = "no arranco el audio";
            return false;
        }
        ring_.assign(kRate * 2 / 2 * 2, 0);  // medio segundo, estereo
        Log("ownwave2: " + Narrow(exe) + " suena a traves de OwnWave (la app va a \"" + Narrow(sinkShown) + "\")");
        return true;
    }

    // false = hay que cerrar y volver a abrir (la app se cerro, cambio la salida...).
    bool Pump() {
        if (process_ && WaitForSingleObject(process_, 0) == WAIT_OBJECT_0) return false;
        UINT32 frames = 0;
        for (;;) {
            HRESULT hr = reader_->GetNextPacketSize(&frames);
            if (FAILED(hr)) return false;
            if (!frames) break;
            BYTE* data = nullptr;
            DWORD flags = 0;
            if (FAILED(reader_->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) return false;
            const int16_t* pcm = reinterpret_cast<const int16_t*>(data);
            for (UINT32 i = 0; i < frames; ++i) {
                int16_t l = 0, r = 0;
                if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT) && data) {
                    l = pcm[2 * i];
                    r = pcm[2 * i + 1];
                }
                Push(l, r);
                if (l > 300 || l < -300) ++loud_;
                ++frames_;
            }
            reader_->ReleaseBuffer(frames);
        }
        UINT32 padding = 0;
        if (FAILED(render_->GetCurrentPadding(&padding))) return false;
        // Mantener ~60 ms en la salida: poco retraso y sin cortes.
        const UINT32 target = kRate * 60 / 1000;
        if (!primed_ && count_ < kRate * 30 / 1000) return true;
        primed_ = true;
        if (padding >= target) return true;
        UINT32 want = std::min<UINT32>(target - padding, capacity_ - padding);
        want = std::min<UINT32>(want, static_cast<UINT32>(count_));
        if (!want) {
            if (padding == 0) primed_ = false;  // se quedo sin sonido: volver a juntar un poco
            return true;
        }
        BYTE* out = nullptr;
        if (FAILED(writer_->GetBuffer(want, &out))) return false;
        int16_t* dst = reinterpret_cast<int16_t*>(out);
        shaper_.Begin();
        for (UINT32 i = 0; i < want; ++i) {
            float l, r;
            Pop(l, r);
            l /= 32768.0f;
            r /= 32768.0f;
            shaper_.Process(l, r);
            dst[2 * i] = static_cast<int16_t>(std::clamp(l * 32768.0f, -32768.0f, 32767.0f));
            dst[2 * i + 1] = static_cast<int16_t>(std::clamp(r * 32768.0f, -32768.0f, 32767.0f));
        }
        writer_->ReleaseBuffer(want, 0);
        return true;
    }

    void Close() {
        if (capture_) Log("ownwave2: sonido de la app: " + std::to_string(frames_ / kRate) + " s tomados, " + std::to_string(loud_ / kRate) + " s con sonido");
        if (capture_) capture_->Stop();
        if (render_) render_->Stop();
        reader_ = nullptr;
        writer_ = nullptr;
        capture_ = nullptr;
        render_ = nullptr;
        if (routed_) {
            bool ok = true;
            for (int role = eConsole; role <= eMultimedia; ++role) {
                std::wstring now;
                if (policy_.Get(pid_, static_cast<ERole>(role), now) && _wcsicmp(now.c_str(), target_.c_str()) == 0 &&
                    !policy_.Set(pid_, static_cast<ERole>(role), orig_[role]))
                    ok = false;
            }
            // Si la app ya se cerro, queda en el diario y se devuelve cuando vuelva a abrirse.
            if (ok && process_ && WaitForSingleObject(process_, 0) != WAIT_OBJECT_0) DeleteFileW(Journal().c_str());
            routed_ = false;
            Log("ownwave2: la app vuelve a su salida de siempre");
        }
        if (process_) CloseHandle(process_);
        process_ = nullptr;
    }

private:
    void Push(int16_t l, int16_t r) {
        const size_t cap = ring_.size() / 2;
        if (count_ == cap) {  // lleno: tirar lo mas viejo (no acumular retraso)
            head_ = (head_ + 1) % cap;
            --count_;
        }
        size_t at = (head_ + count_) % cap;
        ring_[2 * at] = l;
        ring_[2 * at + 1] = r;
        ++count_;
    }
    void Pop(float& l, float& r) {
        const size_t cap = ring_.size() / 2;
        l = ring_[2 * head_];
        r = ring_[2 * head_ + 1];
        head_ = (head_ + 1) % cap;
        --count_;
    }

    route::Policy policy_;
    DWORD pid_ = 0;
    HANDLE process_ = nullptr;
    std::wstring image_, target_, orig_[2];
    bool routed_ = false;
    winrt::com_ptr<IAudioClient> capture_, render_;
    winrt::com_ptr<IAudioCaptureClient> reader_;
    winrt::com_ptr<IAudioRenderClient> writer_;
    UINT32 capacity_ = 0;
    std::vector<int16_t> ring_;
    size_t head_ = 0, count_ = 0;
    bool primed_ = false;
    uint64_t frames_ = 0, loud_ = 0;
    Shaper shaper_{kRate, false};
};

void CaptureThread() {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    std::unique_ptr<Bridge> bridge;
    std::wstring activeExe, lastWhyExe;
    std::string lastWhy;
    ULONGLONG nextTry = 0, nextRestore = 0;
    route::Policy restorer;
    for (;;) {
        std::wstring exe, sink;
        {
            std::lock_guard lock(g_wantMutex);
            exe = g_wantExe;
            sink = g_wantSink;
        }
        const ULONGLONG now = GetTickCount64();
        if (bridge && (exe != activeExe || !bridge->Pump())) {
            bridge.reset();
            g_capturing = false;
            activeExe.clear();
            nextTry = now + 1000;
        }
        if (!bridge && !exe.empty() && now >= nextTry) {
            auto b = std::make_unique<Bridge>();
            std::string why;
            if (b->Open(exe, sink, why)) {
                bridge = std::move(b);
                activeExe = exe;
                g_capturing = true;
                lastWhy.clear();
            } else {
                b.reset();  // devuelve la salida si llego a cambiarla
                if (why != lastWhy || exe != lastWhyExe) Log("ownwave2: " + Narrow(exe) + " suena directo: " + why);
                lastWhy = why;
                lastWhyExe = exe;
                nextTry = now + 3000;
            }
        }
        if (!bridge && now >= nextRestore) {  // algo quedo anotado de otra vez (juego cerrado de golpe)
            nextRestore = now + 5000;
            route::RestoreJournal(restorer, Journal());
        }
        Sleep(bridge ? 4 : 50);
    }
}

void StartWatcher() {
    // Vigilante aparte: si el juego se cierra con la app mandada a la salida muda, la devuelve.
    std::wstring exe = g_dir + L"\\ownwave_salida.exe";
    if (GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES) {
        Log("ownwave2: falta ownwave_salida.exe (si el juego se cierra de golpe, la app queda muda hasta abrirlo)");
        return;
    }
    std::wstring cmd = L"\"" + exe + L"\" " + std::to_wstring(GetCurrentProcessId()) + L" \"" + Journal() + L"\"";
    STARTUPINFOW si{sizeof si};
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | IDLE_PRIORITY_CLASS,
                       nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

}  // namespace

void Init(const std::wstring& dir, LogFn log) {
    g_dir = dir;
    g_log = log;
    StartWatcher();
    std::thread(CaptureThread).detach();
}

void SetMix(float left, float right, float muffle) {
    g_left = left;
    g_right = right;
    g_muffle = muffle;
}

void ForPlayer(double baseVolume, double& volume, double& balance) {
    const double l = g_left.load(), r = g_right.load();
    const double m = std::max(l, r);
    volume = baseVolume * m;
    balance = m > 0.001 ? std::clamp((r - l) / m, -1.0, 1.0) : 0.0;
}

void WantCapture(const std::wstring& exe, const std::wstring& sinkName) {
    std::lock_guard lock(g_wantMutex);
    g_wantExe = exe;
    g_wantSink = sinkName;
}

bool Capturing() { return g_capturing.load(); }

}  // namespace spatial

// ------------------------------------------------------------------ reproductor propio

namespace spatial {

struct Player::Impl {
    explicit Impl(Player* o) : owner(o) { th = std::thread([this] { Run(); }); }
    ~Impl() {
        quit = true;
        th.join();
    }

    Player* owner;
    mutable std::mutex m;
    winrt::com_ptr<IMFSourceReader> reader;
    int rate = 0, ch = 0;
    std::vector<float> q;  // estereo intercalado
    size_t qHead = 0;
    bool eos = false, playing = false, endedFired = true;
    winrt::com_ptr<IAudioClient> client;
    winrt::com_ptr<IAudioRenderClient> writer;
    UINT32 cap = 0;
    int clientRate = 0;
    bool started = false;
    std::unique_ptr<Shaper> shaper;
    uint64_t written = 0;
    std::atomic<double> pos{0}, dur{0};
    std::atomic<float> vol{1};
    std::atomic<bool> quit{false};
    std::thread th;

    size_t Frames() const { return (q.size() - qHead) / 2; }

    bool EnsureClient() {
        if (client && clientRate == rate) return true;
        if (client && started) client->Stop();
        client = nullptr;
        writer = nullptr;
        started = false;
        winrt::com_ptr<IMMDeviceEnumerator> en;
        winrt::com_ptr<IMMDevice> dev;
        HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(en.put()));
        if (SUCCEEDED(hr)) hr = en->GetDefaultAudioEndpoint(eRender, eConsole, dev.put());
        if (SUCCEEDED(hr)) hr = dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, client.put_void());
        WAVEFORMATEXTENSIBLE wf{};
        wf.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
        wf.Format.nChannels = 2;
        wf.Format.nSamplesPerSec = static_cast<DWORD>(rate);
        wf.Format.wBitsPerSample = 32;
        wf.Format.nBlockAlign = 8;
        wf.Format.nAvgBytesPerSec = static_cast<DWORD>(rate) * 8;
        wf.Format.cbSize = sizeof(wf) - sizeof(WAVEFORMATEX);
        wf.Samples.wValidBitsPerSample = 32;
        wf.dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
        wf.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
        if (SUCCEEDED(hr))
            hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                    AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY, 2000000, 0,
                                    &wf.Format, nullptr);
        if (SUCCEEDED(hr)) hr = client->GetService(IID_PPV_ARGS(writer.put()));
        if (SUCCEEDED(hr)) hr = client->GetBufferSize(&cap);
        if (FAILED(hr)) {
            Log("ownwave2: no se pudo abrir la salida de audio (" + Hex(hr) + ")");
            client = nullptr;
            writer = nullptr;
            return false;
        }
        clientRate = rate;
        shaper = std::make_unique<Shaper>(rate, true);
        if (playing) {
            client->Start();
            started = true;
        }
        return true;
    }

    // Una vuelta: decodificar un poco, llenar la salida y ver si termino. Devuelve que avisar.
    void Step(bool& fireEnded, std::string& fireFailed) {
        if (!reader) return;
        while (!eos && Frames() < static_cast<size_t>(rate) * 4 / 10) {
            DWORD flags = 0, idx = 0;
            LONGLONG ts = 0;
            winrt::com_ptr<IMFSample> sample;
            HRESULT hr = reader->ReadSample(MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, &idx, &flags, &ts, sample.put());
            if (FAILED(hr)) {
                fireFailed = "error al leer el archivo (" + Hex(hr) + ")";
                eos = true;
                break;
            }
            if (flags & MF_SOURCE_READERF_ENDOFSTREAM) eos = true;
            if (!sample) continue;
            winrt::com_ptr<IMFMediaBuffer> buf;
            if (FAILED(sample->ConvertToContiguousBuffer(buf.put()))) continue;
            BYTE* data = nullptr;
            DWORD len = 0;
            if (FAILED(buf->Lock(&data, nullptr, &len))) continue;
            const float* f = reinterpret_cast<const float*>(data);
            const size_t frames = len / sizeof(float) / static_cast<size_t>(ch);
            for (size_t i = 0; i < frames; ++i) {
                const float l = f[i * ch], r = ch > 1 ? f[i * ch + 1] : l;
                q.push_back(l);
                q.push_back(r);
            }
            buf->Unlock();
        }
        if (qHead > (1u << 16)) {
            q.erase(q.begin(), q.begin() + static_cast<std::ptrdiff_t>(qHead));
            qHead = 0;
        }
        if (!playing || !EnsureClient()) return;
        UINT32 padding = 0;
        if (FAILED(client->GetCurrentPadding(&padding))) {  // cambio la salida de Windows: abrirla de nuevo
            client = nullptr;
            clientRate = 0;
            return;
        }
        pos = written > padding ? static_cast<double>(written - padding) / rate : 0.0;
        const UINT32 target = static_cast<UINT32>(rate) * 12 / 100;
        if (padding < target) {
            UINT32 n = std::min<UINT32>(target - padding, cap - padding);
            n = std::min<UINT32>(n, static_cast<UINT32>(Frames()));
            BYTE* out = nullptr;
            if (n && SUCCEEDED(writer->GetBuffer(n, &out))) {
                float* dst = reinterpret_cast<float*>(out);
                shaper->volume = vol.load();
                shaper->Begin();
                for (UINT32 i = 0; i < n; ++i) {
                    float l = q[qHead++], r = q[qHead++];
                    shaper->Process(l, r);
                    dst[2 * i] = l;
                    dst[2 * i + 1] = r;
                }
                writer->ReleaseBuffer(n, 0);
                written += n;
            }
        }
        if (eos && Frames() == 0 && padding == 0 && !endedFired) {
            endedFired = true;
            playing = false;
            if (started) client->Stop();
            started = false;
            fireEnded = true;
        }
    }

    void Run() {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        MFStartup(MF_VERSION, MFSTARTUP_LITE);
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
        while (!quit) {
            bool ended = false, busy = false;
            std::string failed;
            {
                std::lock_guard lock(m);
                Step(ended, failed);
                busy = playing;
            }
            if (!failed.empty() && owner->onFailed) owner->onFailed(failed);
            if (ended && owner->onEnded) owner->onEnded();
            Sleep(busy ? 5 : 20);
        }
        std::lock_guard lock(m);
        if (client && started) client->Stop();
        reader = nullptr;
        client = nullptr;
        writer = nullptr;
        MFShutdown();
    }
};

Player::Player() : d_(std::make_unique<Impl>(this)) {}
Player::~Player() { d_.reset(); }

bool Player::Open(const std::wstring& path, std::string& why) {
    MFStartup(MF_VERSION, MFSTARTUP_LITE);  // por si se llama antes que el hilo
    winrt::com_ptr<IMFSourceReader> reader;
    HRESULT hr = MFCreateSourceReaderFromURL(path.c_str(), nullptr, reader.put());
    if (SUCCEEDED(hr)) hr = reader->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE);
    if (SUCCEEDED(hr)) hr = reader->SetStreamSelection(MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE);
    winrt::com_ptr<IMFMediaType> want, got;
    if (SUCCEEDED(hr)) hr = MFCreateMediaType(want.put());
    if (SUCCEEDED(hr)) hr = want->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    if (SUCCEEDED(hr)) hr = want->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
    if (SUCCEEDED(hr)) hr = reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, want.get());
    if (SUCCEEDED(hr)) hr = reader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, got.put());
    UINT32 rate = 0, ch = 0;
    if (SUCCEEDED(hr)) hr = got->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
    if (SUCCEEDED(hr)) hr = got->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &ch);
    if (FAILED(hr) || !rate || !ch) {
        why = "no se pudo abrir (" + Hex(hr) + ")";
        MFShutdown();
        return false;
    }
    double duration = 0;
    PROPVARIANT pv;
    PropVariantInit(&pv);
    if (SUCCEEDED(reader->GetPresentationAttribute(MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &pv)) && pv.vt == VT_UI8)
        duration = pv.uhVal.QuadPart / 1e7;
    PropVariantClear(&pv);
    std::lock_guard lock(d_->m);
    if (d_->client && d_->started) {
        d_->client->Stop();
        d_->client->Reset();
    }
    d_->started = false;
    d_->reader = reader;
    d_->rate = static_cast<int>(rate);
    d_->ch = static_cast<int>(ch);
    d_->q.clear();
    d_->qHead = 0;
    d_->eos = false;
    d_->playing = false;
    d_->endedFired = false;
    d_->written = 0;
    d_->pos = 0;
    d_->dur = duration;
    MFShutdown();
    return true;
}

void Player::Play() {
    std::lock_guard lock(d_->m);
    if (!d_->reader || d_->endedFired) return;
    d_->playing = true;
    if (d_->client && !d_->started && d_->clientRate == d_->rate) {
        d_->client->Start();
        d_->started = true;
    }
}

void Player::Pause() {
    std::lock_guard lock(d_->m);
    d_->playing = false;
    if (d_->client && d_->started) d_->client->Stop();
    d_->started = false;
}

void Player::SetVolume(double v) { d_->vol = static_cast<float>(std::clamp(v, 0.0, 1.0)); }
double Player::Position() const { return d_->pos.load(); }
double Player::Duration() const { return d_->dur.load(); }

void SetEvenVolume(bool on) { g_even = on; }

void StartPauseWatch(uintptr_t gameBase) {
    static std::once_flag once;
    std::call_once(once, [gameBase] { std::thread(PauseThread, gameBase).detach(); });
}

}  // namespace spatial
