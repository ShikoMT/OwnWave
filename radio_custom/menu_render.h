// Arma el menu del mod como una imagen, con el estilo de OwnWave Setup: fondo oscuro con manchas de
// color, el logo de la onda, fila elegida con el degrade rosa -> violeta -> azul y switches redondos.
// card_overlay la dibuja despues sobre el juego (capa 1).
#pragma once

#include "card_overlay.h"

#include <cstdint>
#include <string>
#include <vector>

namespace card {

struct MenuRow {
    enum Kind { Button, Toggle, Value, Submenu, Section } kind = Button;
    std::wstring label;
    std::wstring value;      // Value: el valor que se ve a la derecha
    std::wstring tag;        // etiqueta chica antes del valor
    uint32_t tagRgba = 0x5A5A64E6;
    bool selected = false;
    bool dim = false;
    bool on = false;         // Toggle
};

struct MenuView {
    std::wstring caption;    // donde estas (RADIO, o RADIO / TARJETA)
    std::wstring count;      // "1 / 14"
    std::wstring hint;       // abajo: que hace la fila elegida
    std::vector<MenuRow> rows;  // solo las que se ven
    int first = 0, total = 0, visible = 12;  // para la barra de desplazamiento

    std::wstring Key() const;  // para saber si cambio algo
};

// Devuelve BGRA premultiplicado. scale 1.0 = tamano pensado para 1080p.
// Corre en un hilo con COM iniciado. Si algo falla devuelve una imagen vacia.
Image RenderMenu(const MenuView& v, float scale);

}  // namespace card
