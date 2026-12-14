// OwnWave 2: textos de la radio en la pantalla del juego (GTA VI, build 1794606036).
//  - Pone el titulo y el artista del tema de OwnWave en la rueda de radio, debajo del nombre.
//  - Mira lo que muestra el aparato de radio a pie (radio portatil / parlante): si esta en nuestra
//    emisora, si el boton dice "Encender" o "Apagar" y el volumen elegido (bajo, medio, alto).
// Adaptado de LARP-SpotifyRadio (GPL-3.0-or-later), que a su vez toma la idea del PR #5 de SardineCat.
// Solo se instala si los bytes del juego coinciden con los conocidos; si no, no toca nada.
#pragma once
#include <cstdint>
#include <string>

namespace radioui {

using LogFn = void (*)(const std::string&);

// Pone los ganchos. Llamar una vez, cuando la emisora propia ya esta en la rueda.
bool Install(uintptr_t gameBase, LogFn log);
bool Installed();

// Nombre con el que se ve nuestra emisora (UTF-8), para reconocerla en pantalla.
void SetLabel(const std::string& name);

// Tema actual de OwnWave (UTF-8). Vacio = no mostrar nada.
void SetTrack(const std::string& title, const std::string& artist);

// Llamar en cada vuelta del script: pide refrescar el titulo cada tanto.
void Tick(bool paused);

// Aparato de radio a pie.
enum class Station { Unknown, Ours, Other };
enum class Power { Unknown, TurnOn, TurnOff };
struct Hints {
    Station station = Station::Unknown;
    Power prompt = Power::Unknown;
    unsigned volume = 0;     // 30 / 60 / 100, 0 = no se vio
    bool styleOff = false;   // el texto del tema esta en el estilo de "radio apagada"
    uint64_t labelAt = 0, promptAt = 0;
};
void SetPortableWatch(bool on);  // solo mirar cuando estas a pie
Hints Current();

}  // namespace radioui
