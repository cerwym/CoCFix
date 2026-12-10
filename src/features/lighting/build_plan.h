/**
 * @file build_plan.h
 * @brief Decides which game shaders a profile replaces and how (pure logic, used by LightingManager).
 */
#pragma once
#include "features/lighting/lighting_profile.h"

namespace lighting {
/** @brief One shader replacement to build, from source or from a bytecode transform. */
struct BuildItem {
    std::string shader;
    Stage stage = Stage::Pixel;
    bool fromSource = true;
    std::string file, text;
    bool hlsl = false;
    std::string entry = "main", profile = "ps_2_0";
    std::string transform;
    std::vector<Macro> macros;
};
/** @brief Build items for a profile plus the shader names it references that the game does not have. */
struct Plan { std::vector<BuildItem> items; std::vector<std::string> missing; };

/** @brief Builds the plan for @p p against the shaders the game has loaded. */
Plan PlanBuilds(const Profile& p, const std::vector<GameShaderRef>& gameShaders);
/** @brief Stage of a source file: by extension, or by the profile in an .hlsl header. */
Stage SourceStage(const ShaderSource& s);
/** @brief Reads `entry:` and `profile:` from a leading `//` line; leaves the outputs unchanged if absent. */
void ParseHlslHeader(const std::string& text, std::string& entry, std::string& profile);
}
