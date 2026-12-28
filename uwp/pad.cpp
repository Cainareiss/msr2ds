// SPDX-License-Identifier: GPL-3.0-or-later
#include "pad.h"
#include <algorithm>
#include <cmath>

namespace msr::uwp {
static double axis(double v) {
    if (!std::isfinite(v)) return 0;
    return std::clamp(v, -1.0, 1.0);
}
HidState map_pad(PadState p, bool menu) {
    const std::uint32_t from[] = { South, East, West, North, LB, RB, Menu, View, DUp, DDown, DLeft, DRight };
    const std::uint32_t to[] = { B, A, Y, X, L, R, Start, Select, Up, Down, Left, Right };
    HidState h{};
    for (unsigned i = 0; i < sizeof(from)/sizeof(*from); ++i)
        if (p.buttons & from[i]) h.buttons |= to[i];
    h.triggers = ((p.buttons & LT) ? 1u : 0u) | ((p.buttons & RT) ? 2u : 0u);
    if (menu) {
        const auto ab = h.buttons & (A | B);
        h.buttons &= ~(A | B);
        if (ab & A) h.buttons |= B;
        if (ab & B) h.buttons |= A;
    }
    double x = axis(p.lx), y = axis(p.ly);
    const double mag = std::sqrt(x*x + y*y), dead = 0.18;
    if (mag > dead) {
        const double scale = (std::min(mag, 1.0) - dead) / ((1.0 - dead) * mag);
        h.x = static_cast<std::int16_t>(std::lround(x * scale * 156));
        h.y = static_cast<std::int16_t>(std::lround(y * scale * 156));
    }
    x = axis(p.rx); y = axis(p.ry);
    if (std::max(std::abs(x), std::abs(y)) > 0.5) {
        if (std::abs(x) > std::abs(y)) h.buttons |= x > 0 ? Right : Left;
        else h.buttons |= y > 0 ? Up : Down;
    }
    return h;
}
}
