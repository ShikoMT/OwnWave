// Dibuja una imagen (la caratula de la radio) sobre la imagen del juego, con Direct3D 12,
// desde el callback de present de ScriptHook VI. El fondo y el texto de la tarjeta los dibuja
// el script con el backend del juego; aca solo va la imagen, encima.
#pragma once

#include <shvi/shvi.h>

#include <cstdint>
#include <vector>

namespace card {

struct Image {
    uint64_t id = 0;              // cambia cuando cambia la imagen; 0 = sin imagen
    int w = 0, h = 0;
    std::vector<uint8_t> bgra;    // w*h*4, alfa sin premultiplicar
};

// Capas: 0 = la tarjeta, 1 = el menu (se dibuja encima), 2 = avisos.
// Cualquier hilo. La subida a la placa se hace en el siguiente present.
void SetImage(Image img, int layer = 0);

// Rectangulo en coordenadas de pantalla 0..1 (x, y = arriba a la izquierda). alpha 0..1.
// w <= 0: la imagen a su tamano en pixeles.
void SetRect(bool visible, float x, float y, float w, float h, float alpha, int layer = 0);

// true si el ultimo present pudo dibujar (hay callback de present y Direct3D 12 anduvo).
bool Working();

// Ancho / alto del back buffer del ultimo present (16/9 hasta el primero).
float ScreenAspect();
int ScreenWidth();
int ScreenHeight();

// Para api->present_register.
void OnPresent(const shvi_present_info* info, void* user);

}  // namespace card
