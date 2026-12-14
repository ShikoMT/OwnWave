// ownwave_salida.exe <pid del juego> <diario>: espera a que el juego se cierre y devuelve la app
// (Spotify, YouTube Music...) a su salida de audio de siempre, si OwnWave 2 la habia cambiado.
// Si la app esta cerrada, espera hasta 10 minutos a que se abra; si no, lo hace el mod la proxima vez.
#include "app_route.h"
#include <objbase.h>
#include <shellapi.h>
#include <cwchar>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv || argc < 3) return 1;
    const DWORD gamePid = static_cast<DWORD>(_wtoi(argv[1]));
    const std::wstring journal = argv[2];
    if (HANDLE game = OpenProcess(SYNCHRONIZE, FALSE, gamePid)) {
        WaitForSingleObject(game, INFINITE);
        CloseHandle(game);
    }
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    RoInitialize(RO_INIT_MULTITHREADED);
    route::Policy policy;
    for (int i = 0; i < 300; ++i) {  // 10 minutos, cada 2 segundos
        if (route::RestoreJournal(policy, journal)) break;
        Sleep(2000);
    }
    return 0;
}
