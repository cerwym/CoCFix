/**
 * @file shader_types.h
 * @brief Small shared lighting types; no Direct3D dependency.
 */
#pragma once
#include <windows.h>
#include <string>
#include <vector>

namespace lighting {
/** @brief Shader stage. */
enum class Stage { Vertex, Pixel };
/** @brief A `#define` passed to shader sources. */
struct Macro { std::string name, value; };
/** @brief A named game shader. */
struct GameShaderRef { Stage stage; std::string name; };
/** @brief "VS" or "PS". */
inline const char* StageName(Stage s) { return s == Stage::Vertex ? "VS" : "PS"; }
}
