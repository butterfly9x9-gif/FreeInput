/*
  Simple DirectMedia Layer
  Copyright (C) 1997-2026 Sam Lantinga <slouken@libsdl.org>

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.
*/
/* This driver supports both simplified reports and the extended input reports enabled by Steam.
   Code and logic contributed by Valve Corporation under the SDL zlib license.
*/
// Altered/mechanically extracted from SDL 3.4.16 SDL_hidapi_ps4.c (PS4StatePacket_t).
// Source SHA256: A082F9F2309DBD628CB1349CA8DE04AFF9D7A8F46F0794A394432127E9E2F013
#pragma once
#include <cstdint>
namespace mapper::input::protocols::wire {
struct PS4StatePacket_t {
    std::uint8_t ucLeftJoystickX;
    std::uint8_t ucLeftJoystickY;
    std::uint8_t ucRightJoystickX;
    std::uint8_t ucRightJoystickY;
    std::uint8_t rgucButtonsHatAndCounter[3];
    std::uint8_t ucTriggerLeft;
    std::uint8_t ucTriggerRight;
    std::uint8_t rgucTimestamp[2];
    std::uint8_t _rgucPad0[1];
    std::uint8_t rgucGyroX[2];
    std::uint8_t rgucGyroY[2];
    std::uint8_t rgucGyroZ[2];
    std::uint8_t rgucAccelX[2];
    std::uint8_t rgucAccelY[2];
    std::uint8_t rgucAccelZ[2];
    std::uint8_t _rgucPad1[5];
    std::uint8_t ucBatteryLevel;
    std::uint8_t _rgucPad2[4];
    std::uint8_t ucTouchpadCounter1;
    std::uint8_t rgucTouchpadData1[3];
    std::uint8_t ucTouchpadCounter2;
    std::uint8_t rgucTouchpadData2[3];
    std::uint8_t rgucDeviceSpecific[12];
};
static_assert(sizeof(PS4StatePacket_t)==54);
}
