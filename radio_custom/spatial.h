// OwnWave 2: sonido segun donde estas (auto, afuera, charlas) y apps (Spotify, YouTube Music)
// que suenan a traves de OwnWave en vez de directo por Windows.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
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

// Volumen parejo entre temas en la musica propia (local y YouTube).
void SetEvenVolume(bool on);

// Empieza a mirar la pausa del juego (con la direccion donde esta cargado).
void StartPauseWatch(uintptr_t gameBase);

// Reproductor propio para la musica local y YouTube: decodifica con Windows (Media Foundation) y
// suena con la misma mezcla que las apps (distancia, lado, apagado de afuera, pausa del juego).
class Player {
public:
    Player();
    ~Player();
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;
    // Se llaman desde el hilo del reproductor: solo anotar y volver.
    std::function<void()> onEnded;
    std::function<void(const std::string&)> onFailed;
    // Abre un archivo (queda en pausa al principio). false y el motivo si no se puede.
    bool Open(const std::wstring& path, std::string& why);
    void Play();
    void Pause();
    void SetVolume(double v);  // volumen de OwnWave 0..1
    double Position() const;   // segundos
    double Duration() const;   // segundos, 0 si no se sabe

private:
    struct Impl;
    std::unique_ptr<Impl> d_;
};

}  // namespace spatial
