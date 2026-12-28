// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
namespace msr::uwp {
// 3DS HID bits, matching native/runtime/input.c.
enum Hid : std::uint32_t {
    A=1u<<0, B=1u<<1, Select=1u<<2, Start=1u<<3, Right=1u<<4,
    Left=1u<<5, Up=1u<<6, Down=1u<<7, R=1u<<8, L=1u<<9,
    X=1u<<10, Y=1u<<11, CRight=1u<<28, CLeft=1u<<29, CUp=1u<<30, CDown=1u<<31
};
enum Pad : std::uint32_t {
    South=1u<<0, East=1u<<1, West=1u<<2, North=1u<<3, LB=1u<<4, RB=1u<<5,
    LT=1u<<6, RT=1u<<7, Menu=1u<<8, View=1u<<9, DUp=1u<<10, DDown=1u<<11,
    DLeft=1u<<12, DRight=1u<<13
};
struct PadState { std::uint32_t buttons; double lx, ly, rx, ry; };
struct HidState { std::uint32_t buttons; std::int16_t x, y; std::uint32_t triggers = 0; };
// Default mapping follows upstream gameplay. Menu mode swaps A/B to match Xbox menus.
HidState map_pad(PadState pad, bool menu);
}
