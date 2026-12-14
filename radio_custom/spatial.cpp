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
        const float tl = g_left.load(), tr = g_right.load(), tm = g_muffle.load();
        constexpr float kAlpha = 0.279f;  // pasa bajos de ~2300 Hz
        for (UINT32 i = 0; i < want; ++i) {
            float l, r;
            Pop(l, r);
            curL_ += (tl - curL_) * 0.004f;
            curR_ += (tr - curR_) * 0.004f;
            curM_ += (tm - curM_) * 0.004f;
            lpL_ += kAlpha * (l - lpL_);
            lpR_ += kAlpha * (r - lpR_);
            l = (l * (1 - curM_) + lpL_ * curM_) * curL_;
            r = (r * (1 - curM_) + lpR_ * curM_) * curR_;
            dst[2 * i] = static_cast<int16_t>(std::clamp(l, -32768.0f, 32767.0f));
            dst[2 * i + 1] = static_cast<int16_t>(std::clamp(r, -32768.0f, 32767.0f));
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
    float curL_ = 0, curR_ = 0, curM_ = 0, lpL_ = 0, lpR_ = 0;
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
