// OwnWave 2: sonido segun donde estas (auto, afuera, charlas) y apps (Spotify, YouTube Music)
// que suenan a traves de OwnWave en vez de directo por Windows.
#pragma once
#include <string>

namespace spatial {

using LogFn = void (*)(const std::string&);

// Arranca el hilo de captura y el vigilante que devuelve la salida de la app si el juego se cierra.
// dir = carpeta del mod.
void Init(const std::wstring& dir, LogFn log);

// Lo que pide el juego en este momento (ya suavizado): ganancia izquierda / derecha 0..1 y cuanto
// "de afuera" suena (0 = normal, 1 = apagado como desde otro lado).
void SetMix(float left, float right, float muffle);

// Para el reproductor de Windows (musica local y YouTube): volumen 0..1 y balance -1..1.
void ForPlayer(double baseVolume, double& volume, double& balance);

// App a capturar: nombre del .exe sin ".exe" ("spotify", "msedge"...); vacio = ninguna.
// sinkName: parte del nombre de la salida que no se escucha ("CABLE Input").
void WantCapture(const std::wstring& exe, const std::wstring& sinkName);

// El sonido de la app esta pasando por OwnWave (se puede mover y bajar con la distancia).
bool Capturing();

}  // namespace spatial
