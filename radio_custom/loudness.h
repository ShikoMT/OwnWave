// Mide que tan fuerte esta grabado cada tema (LUFS, con el filtro K) para que todas las radios suenen parejas.
// Se mide una sola vez por archivo, en un hilo aparte, y queda guardado.
#pragma once

#include <filesystem>
#include <vector>

namespace loudness {

constexpr float kUnknown = 1000.0f;

// Decodifica el archivo y devuelve sus LUFS (kUnknown si no se pudo). Tarda: no llamarlo desde el juego.
float Measure(const std::filesystem::path& file);

// Donde guardar lo medido. Arranca el hilo.
void Start(const std::filesystem::path& cacheFile);

// Lo medido, o kUnknown si todavia no se sabe (y lo pide, antes que los demas).
float Get(const std::filesystem::path& file);

// Para medir de a poco, sin apuro.
void Prefetch(const std::vector<std::filesystem::path>& files);

}  // namespace loudness
