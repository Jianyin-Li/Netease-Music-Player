#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/Result.h"

namespace nmp {

/// Plain QR matrix, deliberately free of any GUI type: the Qt frontend paints
/// it into a QImage, the GTK frontend into a Cairo surface.
struct QrMatrix {
    int size = 0;
    std::vector<std::uint8_t> modules; // size * size, 1 = dark module

    bool dark(int x, int y) const
    {
        return modules[static_cast<std::size_t>(y) * static_cast<std::size_t>(size)
                       + static_cast<std::size_t>(x)]
            != 0;
    }
};

Result<QrMatrix> makeQrMatrix(const std::string& text);

} // namespace nmp
