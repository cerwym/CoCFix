/**
 * @file shader_names.h
 * @brief Derives the names of the game's shaders (pure functions).
 */
#pragma once
#include "features/lighting/shader_types.h"

namespace lighting {
/** @brief Number of DWORDs in SM1-3 bytecode up to and including the end token (comments skipped); 0 if there is no end token within @p max. */
size_t TokenCount(const DWORD* tokens, size_t max);
/** @brief "X" from the `...PcShaders\X.vsh` path in the DBUG comment, or "" if there is none. */
std::string DebugPathName(const DWORD* tokens, size_t count);
/** @brief True for `...\SHADERS\<stem>.pso` or `.vso` (any case, / or \); gives the stem and stage. */
bool ShaderFileStem(const char* path, std::string& stem, Stage& stage);
}
