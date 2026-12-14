// OwnWave 2: manda una app (Spotify, YouTube Music...) a una salida de audio que no se escucha
// (por ejemplo "CABLE Input" de VB-Audio), para que su sonido llegue solo por OwnWave.
// Es la misma eleccion que "Mezclador de volumen > Salida" de Windows, por app. Lo que se cambia se
// anota en un archivo (diario) para devolverlo aunque el juego se cierre de golpe.
//
// La interfaz interna de Windows (AudioPolicyConfig) es la misma que usan EarTrumpet y
// LARP-SpotifyRadio (GPL-3.0): metodos 25 (poner) y 26 (leer) de la tabla.
#pragma once
#include <windows.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <roapi.h>
#include <winstring.h>
#include <tlhelp32.h>
#include <string>
#include <vector>

namespace route {

inline std::wstring LowerW(std::wstring s) {
    CharLowerBuffW(s.data(), static_cast<DWORD>(s.size()));
    return s;
}

inline std::wstring ProcessImage(DWORD pid) {
    wchar_t image[MAX_PATH]{};
    DWORD size = ARRAYSIZE(image);
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return {};
    BOOL ok = QueryFullProcessImageNameW(h, 0, image, &size);
    CloseHandle(h);
    return ok ? std::wstring(image) : std::wstring();
}

// El proceso principal de una app por el nombre del .exe (sin ".exe", minusculas): el que no tiene
// de padre otro proceso con el mismo nombre. 0 si no esta abierta.
inline DWORD RootProcess(const std::wstring& exe) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    struct P { DWORD pid, parent; };
    std::vector<P> all, mine;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof e;
    const std::wstring want = LowerW(exe) + L".exe";
    for (BOOL more = Process32FirstW(snap, &e); more; more = Process32NextW(snap, &e)) {
        all.push_back({e.th32ProcessID, e.th32ParentProcessID});
        if (LowerW(e.szExeFile) == want) mine.push_back({e.th32ProcessID, e.th32ParentProcessID});
    }
    CloseHandle(snap);
    for (const P& p : mine) {
        bool childOfSame = false;
        for (const P& q : mine)
            if (q.pid == p.parent) childOfSame = true;
        if (!childOfSame) return p.pid;
    }
    return mine.empty() ? 0 : mine.front().pid;
}

// Un proceso abierto con esa ruta exacta (para devolver la salida). 0 si no hay.
inline DWORD ProcessByImage(const std::wstring& image) {
    const auto slash = image.find_last_of(L"\\/");
    std::wstring exe = image.substr(slash == std::wstring::npos ? 0 : slash + 1);
    if (exe.size() > 4) exe.resize(exe.size() - 4);
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof e;
    DWORD found = 0;
    const std::wstring want = LowerW(exe) + L".exe";
    for (BOOL more = Process32FirstW(snap, &e); more && !found; more = Process32NextW(snap, &e))
        if (LowerW(e.szExeFile) == want && _wcsicmp(ProcessImage(e.th32ProcessID).c_str(), image.c_str()) == 0)
            found = e.th32ProcessID;
    CloseHandle(snap);
    return found;
}

inline std::wstring EndpointId(IMMDevice* d) {
    LPWSTR id = nullptr;
    if (FAILED(d->GetId(&id))) return {};
    std::wstring r(id);
    CoTaskMemFree(id);
    return r;
}

inline std::wstring FriendlyName(IMMDevice* d) {
    IPropertyStore* ps = nullptr;
    std::wstring r;
    if (SUCCEEDED(d->OpenPropertyStore(STGM_READ, &ps))) {
        PROPVARIANT v;
        PropVariantInit(&v);
        if (SUCCEEDED(ps->GetValue(PKEY_Device_FriendlyName, &v)) && v.vt == VT_LPWSTR) r = v.pwszVal;
        PropVariantClear(&v);
        ps->Release();
    }
    return r;
}

// Salida que no se escucha: la primera activa cuyo nombre contiene "nombre" (sin importar mayusculas)
// y que no es la salida predeterminada de Windows. Devuelve su id ("" si no hay) y su nombre.
inline std::wstring FindSink(const std::wstring& nombre, std::wstring* shown = nullptr) {
    IMMDeviceEnumerator* en = nullptr;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en)))) return {};
    std::vector<std::wstring> defaults;
    for (ERole role : {eConsole, eMultimedia, eCommunications}) {
        IMMDevice* d = nullptr;
        if (SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, role, &d))) {
            defaults.push_back(EndpointId(d));
            d->Release();
        }
    }
    std::wstring result;
    IMMDeviceCollection* col = nullptr;
    UINT n = 0;
    if (SUCCEEDED(en->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &col)) && SUCCEEDED(col->GetCount(&n))) {
        const std::wstring want = LowerW(nombre);
        for (UINT i = 0; i < n && result.empty(); ++i) {
            IMMDevice* d = nullptr;
            if (FAILED(col->Item(i, &d))) continue;
            std::wstring id = EndpointId(d), name = FriendlyName(d);
            bool isDefault = false;
            for (auto& x : defaults) isDefault |= x == id;
            if (!isDefault && !want.empty() && LowerW(name).find(want) != std::wstring::npos) {
                result = id;
                if (shown) *shown = name;
            }
            d->Release();
        }
    }
    if (col) col->Release();
    en->Release();
    return result;
}

class Policy {
public:
    ~Policy() {
        if (policy_) policy_->Release();
    }
    bool Ready() {
        if (policy_) return true;
        constexpr GUID current{0xab3d4648, 0xe242, 0x459f, {0xb0, 0x2f, 0x54, 0x1c, 0x70, 0x30, 0x63, 0x24}};
        constexpr GUID older{0x2a59116d, 0x6c4f, 0x45e0, {0xa7, 0x4f, 0x70, 0x7e, 0x3f, 0xef, 0x92, 0x58}};
        constexpr wchar_t type[] = L"Windows.Media.Internal.AudioPolicyConfig";
        HSTRING name = nullptr;
        if (FAILED(WindowsCreateString(type, ARRAYSIZE(type) - 1, &name))) return false;
        HRESULT hr = RoGetActivationFactory(name, current, reinterpret_cast<void**>(&policy_));
        if (FAILED(hr)) hr = RoGetActivationFactory(name, older, reinterpret_cast<void**>(&policy_));
        WindowsDeleteString(name);
        return SUCCEEDED(hr) && policy_;
    }
    bool Get(DWORD pid, ERole role, std::wstring& out) {
        using Fn = HRESULT(STDMETHODCALLTYPE*)(IUnknown*, DWORD, EDataFlow, ERole, HSTRING*);
        HSTRING v = nullptr;
        auto table = *reinterpret_cast<void***>(policy_);
        HRESULT hr = reinterpret_cast<Fn>(table[26])(policy_, pid, eRender, role, &v);
        if (SUCCEEDED(hr)) out = v ? WindowsGetStringRawBuffer(v, nullptr) : L"";
        WindowsDeleteString(v);
        return SUCCEEDED(hr);
    }
    bool Set(DWORD pid, ERole role, const std::wstring& value) {
        using Fn = HRESULT(STDMETHODCALLTYPE*)(IUnknown*, DWORD, EDataFlow, ERole, HSTRING);
        HSTRING v = nullptr;
        if (!value.empty() && FAILED(WindowsCreateString(value.c_str(), static_cast<UINT32>(value.size()), &v))) return false;
        auto table = *reinterpret_cast<void***>(policy_);
        HRESULT hr = reinterpret_cast<Fn>(table[25])(policy_, pid, eRender, role, v);
        WindowsDeleteString(v);
        return SUCCEEDED(hr);
    }

private:
    IUnknown* policy_ = nullptr;
};

inline std::wstring PolicyEndpoint(const std::wstring& id) {
    return LR"(\\?\SWD#MMDEVAPI#)" + id + L"#{e6327cad-dcec-4949-ae8a-991e976a79d2}";
}

// Diario: [pendiente] imagen, consola, multimedia, destino.
inline void SaveJournal(const std::wstring& file, const std::wstring& image, const std::wstring& console,
                        const std::wstring& multimedia, const std::wstring& target) {
    WritePrivateProfileStringW(L"pendiente", L"imagen", image.c_str(), file.c_str());
    WritePrivateProfileStringW(L"pendiente", L"consola", console.empty() ? L"-" : console.c_str(), file.c_str());
    WritePrivateProfileStringW(L"pendiente", L"multimedia", multimedia.empty() ? L"-" : multimedia.c_str(), file.c_str());
    WritePrivateProfileStringW(L"pendiente", L"destino", target.c_str(), file.c_str());
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, file.c_str());
}

inline std::wstring ReadJournal(const std::wstring& file, const wchar_t* key) {
    wchar_t v[1024]{};
    GetPrivateProfileStringW(L"pendiente", key, L"", v, ARRAYSIZE(v), file.c_str());
    std::wstring r = v;
    return r == L"-" ? L"" : r;
}

// Devuelve la salida anotada en el diario si la app esta abierta. true si ya no queda nada pendiente.
inline bool RestoreJournal(Policy& policy, const std::wstring& file) {
    if (GetFileAttributesW(file.c_str()) == INVALID_FILE_ATTRIBUTES) return true;
    const std::wstring image = ReadJournal(file, L"imagen"), target = ReadJournal(file, L"destino");
    if (image.empty() || target.empty()) {
        DeleteFileW(file.c_str());
        return true;
    }
    DWORD pid = ProcessByImage(image);
    if (!pid || !policy.Ready()) return false;  // se devuelve cuando la app vuelva a abrirse
    bool ok = true;
    const std::wstring orig[2] = {ReadJournal(file, L"consola"), ReadJournal(file, L"multimedia")};
    for (int role = eConsole; role <= eMultimedia; ++role) {
        std::wstring now;
        if (!policy.Get(pid, static_cast<ERole>(role), now)) { ok = false; continue; }
        if (_wcsicmp(now.c_str(), target.c_str()) == 0 && !policy.Set(pid, static_cast<ERole>(role), orig[role])) ok = false;
    }
    if (ok) DeleteFileW(file.c_str());
    return ok;
}

}  // namespace route
