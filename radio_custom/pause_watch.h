// Pausa del juego y mapa abierto, leidos de la memoria del juego (adaptado de LARP-SpotifyRadio, GPL-3.0).
#pragma once
#include <cstdint>
#include <string>

namespace pausewatch {
using LogFn = void (*)(const std::string&);
// Empieza a mirar (una sola vez), con la direccion donde esta cargado el juego.
void Start(uintptr_t gameBase, LogFn log);
bool Paused();
}  // namespace pausewatch
