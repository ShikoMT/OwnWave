// Arma la tarjeta completa (fondo, tapa, textos, sombra) como una imagen, con Direct2D y DirectWrite.
// card_overlay la dibuja despues sobre el juego tal cual.
#pragma once

#include "card_overlay.h"

#include <string>

namespace card {

struct Content {
    std::wstring kicker;    // linea chica de arriba, en mayusculas (ej. "RADIO CUSTOM")
    std::wstring title;     // linea grande
    std::wstring subtitle;  // artista, o datos de la radio
    Image cover;            // BGRA sin premultiplicar; id 0 = sin tapa
    float progress = -1;    // 0..1 del tema; < 0 = sin barra
    std::wstring time;      // "1:23 / 3:45"
    // Fila de controles abajo (reproductor fijo): aleatorio, anterior, play/pausa, siguiente, repetir.
    bool controls = false;
    bool playing = true;
    bool shuffle = false;
    int repeat = 1;         // 0 = no repite, 1 = repite la lista, 2 = repite el tema
};

// Vidrio: translucido y esmerilado (estilo Mica / glassmorphism). Spotify: oscuro con el color de la tapa.
enum Style { kGlass = 0, kSpotify = 1, kStyleCount };

// Devuelve BGRA premultiplicado (w*h*4). scale 1.0 = tamano pensado para 1080p.
// Corre en un hilo con COM iniciado. Si algo falla devuelve una imagen vacia.
Image Render(const Content& c, Style style, float scale);

// Aviso chico que va pegado a la tarjeta, con el mismo diseno: volumen (con barra), aleatorio, repetir...
enum NoticeIcon { kInfo = 0, kVolume, kShuffle, kRepeat, kRepeatOne, kPlay, kPause };
struct Notice {
    int icon = kInfo;
    bool off = false;       // icono apagado (aleatorio apagado, sin repetir)
    std::wstring text;
    int value = -1;         // 0..100: dibuja la barra; < 0 = solo texto
    Image cover;            // tapa de la tarjeta, para usar el mismo color
};
Image RenderNotice(const Notice& n, Style style, float scale);

}  // namespace card
