#include "core/QrCode.h"

#include <qrcodegen.hpp>

#include <cstdint>

namespace nmp {

Result<QrMatrix> makeQrMatrix(const std::string& text)
{
    try {
        const qrcodegen::QrCode code =
            qrcodegen::QrCode::encodeText(text.c_str(), qrcodegen::QrCode::Ecc::MEDIUM);

        const int size = code.getSize();
        QrMatrix matrix;
        matrix.size = size;
        matrix.modules.assign(static_cast<std::size_t>(size) * static_cast<std::size_t>(size), 0);
        for (int y = 0; y < size; ++y) {
            for (int x = 0; x < size; ++x) {
                matrix.modules[static_cast<std::size_t>(y) * static_cast<std::size_t>(size)
                               + static_cast<std::size_t>(x)]
                    = code.getModule(x, y) ? 1 : 0;
            }
        }
        return Result<QrMatrix>::ok(std::move(matrix));
    } catch (const std::exception& error) {
        return Result<QrMatrix>::fail(-1, std::string("QR encode failed: ") + error.what());
    }
}

} // namespace nmp
