/**
 * @file padsdl.h
 * @brief Controller access through SDL3: any pad SDL knows, with or without Steam.
 */
#pragma once
#include "features/input/padmap.h"

bool        PadSdl_Read(PadState& st);                 ///< false when no controller is connected
void        PadSdl_Rumble(WORD left, WORD right);      ///< motor speeds of the current controller, until the next call
const char* PadSdl_Name();                             ///< name of the current controller, "none" without one
int         PadSdl_Id();                               ///< SDL instance id of the current controller, -1 without one
