/**
 * @file bytecode_transforms.h
 * @brief Named edits of a game shader's own bytecode; no source needed.
 */
#pragma once
#include "features/lighting/shader_types.h"

namespace lighting {
/** @brief A bytecode transform. */
struct Transform {
    const char* id;            ///< id stored in profiles
    const char* description;   ///< shown in the panel
    bool (*applies)(Stage, const std::string& shaderName);   ///< which shaders it targets
    bool (*apply)(std::vector<DWORD>& tokens, std::string& log);   ///< false: pattern not found, tokens unchanged
};
/** @brief All transforms. */
const std::vector<Transform>& AllTransforms();
/** @brief Transform with this id, or null. */
const Transform* FindTransform(const std::string& id);
}
