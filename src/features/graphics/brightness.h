/**
 * @file brightness.h
 * @brief Brightness curve selection (PC, Xbox or Custom), Custom curve profile files and the
 *        "Brightness" ImGui window that edits them.
 */
#pragma once
#include "features/graphics/gamma_ramp.h"

/** @brief The curve gamma.cpp remaps the game's ramp to. */
const BrightnessCurve& Brightness_Active();
/** @brief Value that changes whenever Brightness_Active() would return a different curve. */
LONG  Brightness_Serial();
/** @brief True while the Brightness window is shown. */
bool  Brightness_Visible();
/** @brief Shows or hides the Brightness window. */
void  Brightness_SetVisible(bool v);
/**
 * @brief Draws the window when visible; call inside Panel_Render's ImGui frame.
 */
void  Brightness_Draw();
/** @brief Records the slider notch detected in the game's last ramp (-1 = none). */
void  Brightness_NoteGameNotch(int notch);
