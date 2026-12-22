// Ver loudness.h.
#include "loudness.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <thread>

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

namespace loudness {
namespace {

struct Biquad {
    double b0, b1, b2, a1, a2, z1 = 0, z2 = 0;
    double Run(double x) {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

std::mutex g_mutex;
std::condition_variable g_cv;
std::map<std::wstring, float> g_known;
std::deque<fs::path> g_first, g_later;
fs::path g_cache;
bool g_started = false;

// Nombre y tamano: si el archivo cambia, se vuelve a medir.
std::wstring Key(const fs::path& f) {
    std::error_code ec;
    const auto size = fs::file_size(f, ec);
    return f.wstring() + L"|" + std::to_wstring(ec ? 0 : size);
}

std::string Utf8(const std::wstring& w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
std::wstring Wide(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

void Worker() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
    for (;;) {
        fs::path f;
        {
            std::unique_lock lock(g_mutex);
            g_cv.wait(lock, [] { return !g_first.empty() || !g_later.empty(); });
            auto& q = g_first.empty() ? g_later : g_first;
            f = q.front();
            q.pop_front();
        }
        const std::wstring key = Key(f);
        {
            std::lock_guard lock(g_mutex);
            if (g_known.count(key)) continue;
        }
        const float v = Measure(f);
        std::lock_guard lock(g_mutex);
        g_known[key] = v;  // si no se pudo, no se insiste en esta sesion
        if (v != kUnknown) std::ofstream(g_cache, std::ios::app) << v << "|" << Utf8(key) << "\n";
    }
}

}  // namespace

float Measure(const fs::path& file) {
    if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE))) return kUnknown;
    ComPtr<IMFSourceReader> rd;
    if (FAILED(MFCreateSourceReaderFromURL(file.c_str(), nullptr, &rd))) return kUnknown;
    rd->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
    constexpr DWORD kAudio = static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
    rd->SetStreamSelection(kAudio, TRUE);
    ComPtr<IMFMediaType> t;
    if (FAILED(MFCreateMediaType(&t))) return kUnknown;
    t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    t->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
    t->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
    t->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000);
    if (FAILED(rd->SetCurrentMediaType(kAudio, nullptr, t.Get()))) return kUnknown;

    Biquad a[2], b[2];
    for (int c = 0; c < 2; ++c) {
        a[c] = {1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585};
        b[c] = {1, -2, 1, -1.99004745483398, 0.99007225036621};
    }
    constexpr size_t kBlock = 48000 * 2 / 5 * 2;  // 400 ms, estereo
    std::vector<double> blocks;
    double sum = 0;
    size_t n = 0;
    for (;;) {
        DWORD flags = 0;
        ComPtr<IMFSample> s;
        if (FAILED(rd->ReadSample(kAudio, 0, nullptr, &flags, nullptr, &s)) || (flags & MF_SOURCE_READERF_ENDOFSTREAM)) break;
        if (!s) continue;
        ComPtr<IMFMediaBuffer> buf;
        BYTE* p = nullptr;
        DWORD len = 0;
        if (FAILED(s->ConvertToContiguousBuffer(&buf)) || FAILED(buf->Lock(&p, nullptr, &len))) break;
        const auto* f = reinterpret_cast<const float*>(p);
        for (size_t i = 0; i < len / sizeof(float); ++i) {
            const int c = static_cast<int>(i & 1);
            const double y = b[c].Run(a[c].Run(f[i]));
            sum += y * y;
            if (++n == kBlock) {
                blocks.push_back(sum / (kBlock / 2));
                sum = 0;
                n = 0;
            }
        }
        buf->Unlock();
    }
    // Promedio sin contar silencios ni partes muy bajas (como la norma BS.1770).
    auto mean = [&](double floor) {
        double total = 0;
        size_t k = 0;
        for (double v : blocks)
            if (v > floor) {
                total += v;
                ++k;
            }
        return k ? total / k : 0.0;
    };
    const double first = mean(std::pow(10.0, (-70 + 0.691) / 10));
    const double m = mean(first * 0.1);
    return m > 0 ? static_cast<float>(-0.691 + 10 * std::log10(m)) : kUnknown;
}

void Start(const fs::path& cacheFile) {
    std::lock_guard lock(g_mutex);
    if (g_started) return;
    g_started = true;
    g_cache = cacheFile;
    std::ifstream in(cacheFile);
    for (std::string line; std::getline(in, line);) {
        const size_t bar = line.find('|');
        if (bar == std::string::npos) continue;
        g_known[Wide(line.substr(bar + 1))] = std::strtof(line.c_str(), nullptr);
    }
    std::thread(Worker).detach();
}

float Get(const fs::path& file) {
    if (file.empty()) return kUnknown;
    const std::wstring key = Key(file);
    std::lock_guard lock(g_mutex);
    if (auto it = g_known.find(key); it != g_known.end()) return it->second;
    if (g_first.empty() || g_first.front() != file) {
        g_first.push_front(file);
        g_cv.notify_one();
    }
    return kUnknown;
}

void Prefetch(const std::vector<fs::path>& files) {
    std::lock_guard lock(g_mutex);
    g_later.insert(g_later.end(), files.begin(), files.end());
    g_cv.notify_one();
}

}  // namespace loudness
