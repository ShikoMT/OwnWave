// Logo propio para la emisora de la rueda (GTA VI 1.0.2.1).
//
// La emisora propia usa el logo de Thrillbilly Mud Club Radio, que no esta en la rueda. Ese logo es
// una textura de 256x256 en BC7 que el juego lee de ttdb_ui.ttpf con DirectStorage. Este modulo
// convierte una imagen cualquiera a ese formato y, cuando el juego pide esa lectura, le entrega la
// imagen desde memoria en vez del archivo.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace logo {

using LogFn = std::function<void(const std::string&)>;

// Convierte la imagen y engancha la lectura (en un hilo propio, reintentando hasta que DirectStorage
// este listo). Llamarla lo antes posible: el juego carga los logos al principio.
void Start(const std::wstring& imagePath, LogFn log);

// Partes sueltas, para probar la conversion fuera del juego.
namespace detail {
constexpr int kSize = 256;
constexpr size_t kTexBytes = 65536;
// Imagen RGBA (kSize x kSize) desde un archivo, escalada. Vacio si falla (error en msg).
std::vector<uint8_t> LoadRgba(const std::wstring& path, std::string& msg);
// RGBA -> textura BC7 en el orden de bloques de la consola, y al reves (solo bloques modo 6).
std::vector<uint8_t> EncodeTiled(const std::vector<uint8_t>& rgba);
std::vector<uint8_t> DecodeTiled(const std::vector<uint8_t>& tex, int* notMode6 = nullptr);
}  // namespace detail

}  // namespace logo
