// Emisora propia en la rueda de radio del juego (GTA VI 1.0.2.1, build 1794606036).
//
// Se agrega una emisora nueva a la lista de la rueda copiando una emisora del juego que no este
// sonando, sin canciones (el juego no reproduce nada en ella: suena el mod). Su nombre en la rueda
// es el de la radio elegida en el mod. Todo se hace leyendo y escribiendo memoria del juego, con
// direcciones que solo valen para esta version: si algo no coincide no se toca nada.
//
// Llamar a Tick() desde el hilo de scripts del juego (ScriptMain), unas veces por segundo.
#pragma once

#include <cstdint>
#include <string>

namespace wheel {

using LogFn = void (*)(const std::string&);

void Init(LogFn log);

// Pone los ganchos, arma el nombre y agrega la emisora cuando el juego esta listo. Barato si ya esta.
void Tick();

// La emisora ya esta en la rueda.
bool OnWheel();
// La emisora elegida en la rueda del jugador es la nuestra.
bool IsCurrent();
// Ya no se va a intentar (version distinta del juego, o fallo varias veces).
bool GaveUp();
// Donde esta cargado el juego (0 si todavia no se encontro).
uintptr_t GameBase();

// Nombre que se ve en la rueda (UTF-8). Se puede cambiar en cualquier momento.
void SetName(const std::string& name);

// Las 6 barras de volumen del juego (Opciones > Audio), tal como las guarda. false si no se pueden leer.
bool GameSliders(int out[6]);

// Diagnostico: anota bytes de la radio que cambian pocas veces (para encontrar "radio apagada").
void WatchChanges(const char* why);

}  // namespace wheel
