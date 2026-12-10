/**
 * @file keytokens.h
 * @brief Keyboard-mode expansion of the {TOKEN} control markers used in Xbox game text.
 *
 * Xbox strings mark controls as `{@USE}` (the key bound to an action) or {A} (a pad button). With
 * a controller they are drawn as glyphs; with the keyboard they must be replaced by key names.
 */
#pragma once
#include <string>

/**
 * @brief Replaces every {...} token in @p src with text for keyboard play.
 * @param src       Source text.
 * @param actionKey Returns the key name bound to an action such as "USE" or "JUMP"; empty means unknown.
 *
 * {A} becomes Enter, {B} and {START} Esc, {BACK} Tab, the D-pad tokens arrow key names. Other
 * tokens keep their name without braces. A '{' without a closing '}' is left as is.
 */
std::string ExpandKeyboardTokens(const char* src, const char* (*actionKey)(const char* action));
