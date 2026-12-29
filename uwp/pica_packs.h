// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "pica_batch.h"
#include <array>
#include <memory>
#include <vector>
// Keeps replacement pixels alive while the batch snapshots them.
struct MsrPicaPackDraw {
    MsrPicaDraw draw;
    std::array<uint32_t,768> regs;
    std::shared_ptr<const std::vector<uint8_t>> pixels[3];
    explicit MsrPicaPackDraw(const MsrPicaDraw& source);
};
