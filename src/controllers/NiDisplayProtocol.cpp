#include "controllers/NiDisplayProtocol.h"
#include <algorithm>
#include <cstring>

namespace minidaw {

static constexpr uint8_t kNiDisplayFooter[NiDisplayProtocol::kFooterSize] = {
    0x03, 0x00, 0x00, 0x00,
    0x40, 0x00, 0x00, 0x00
};

void NiDisplayProtocol::imageToRgb565(const juce::Image& image, std::vector<uint16_t>& outPixels) {
    outPixels.resize((size_t)(kWidth * kHeight));
    const int w = juce::jmin(kWidth, image.getWidth());
    const int h = juce::jmin(kHeight, image.getHeight());
    if (w < kWidth || h < kHeight)
        std::fill(outPixels.begin(), outPixels.end(), (uint16_t)0);

    juce::Image::BitmapData data(image, juce::Image::BitmapData::readOnly);
    for (int y = 0; y < h; ++y) {
        uint16_t* dst = outPixels.data() + (size_t)y * (size_t)kWidth;
        for (int x = 0; x < w; ++x) {
            const auto c = data.getPixelColour(x, y);
            dst[x] = colourToRgb565(c.getRed(), c.getGreen(), c.getBlue());
        }
    }
}

NiDisplayRect NiDisplayProtocol::computeDirtyRect(const std::vector<uint16_t>& previous,
                                                  const std::vector<uint16_t>& current) {
    if (current.size() != (size_t)(kWidth * kHeight))
        return {};
    if (previous.size() != current.size())
        return { 0, 0, kWidth, kHeight };

    int minX = kWidth, minY = kHeight, maxX = -1, maxY = -1;
    for (int y = 0; y < kHeight; ++y) {
        const size_t row = (size_t)y * (size_t)kWidth;
        const uint16_t* a = previous.data() + row;
        const uint16_t* b = current.data() + row;
        if (std::memcmp(a, b, (size_t)kWidth * sizeof(uint16_t)) == 0)
            continue;
        if (y < minY) minY = y;
        if (y > maxY) maxY = y;
        for (int x = 0; x < kWidth; ++x) {
            if (a[x] != b[x]) {
                if (x < minX) minX = x;
                if (x > maxX) maxX = x;
            }
        }
    }
    if (maxX < minX || maxY < minY)
        return {};

    // NI display bulk transfers require even x and even width.
    if ((minX & 1) != 0) --minX;
    int w = (maxX - minX + 1);
    if ((w & 1) != 0) {
        if (minX + w < kWidth) ++w;
        else if (minX >= 2) { minX -= 2; w += 2; }
        else --w;
    }
    if (w <= 0) return {};
    return { minX, minY, w, maxY - minY + 1 };
}

size_t NiDisplayProtocol::frameByteSize(int w, int h) noexcept {
    if (w <= 0 || h <= 0 || (w & 1) != 0) return 0;
    return (size_t)kHeaderSize + (size_t)w * (size_t)h * 2u + (size_t)kFooterSize;
}

bool NiDisplayProtocol::encodeFrame(int screenIndex, NiDisplayRect rect,
                                    const std::vector<uint16_t>& fullFrame,
                                    std::vector<uint8_t>& outPacket) {
    if (screenIndex < 0 || screenIndex > 1 || rect.isEmpty()) return false;
    if (rect.x < 0 || rect.y < 0 || rect.x + rect.w > kWidth || rect.y + rect.h > kHeight) return false;
    if ((rect.x & 1) != 0 || (rect.w & 1) != 0) return false;
    if (fullFrame.size() != (size_t)(kWidth * kHeight)) return false;

    const size_t totalBytes = frameByteSize(rect.w, rect.h);
    outPacket.resize(totalBytes);
    uint8_t* frame = outPacket.data();
    std::memset(frame, 0, kHeaderSize);

    frame[0] = 0x84;
    frame[2] = (uint8_t)screenIndex;
    frame[3] = 0x60;
    frame[8]  = (uint8_t)((rect.x >> 8) & 0xff);
    frame[9]  = (uint8_t)(rect.x & 0xff);
    frame[10] = (uint8_t)((rect.y >> 8) & 0xff);
    frame[11] = (uint8_t)(rect.y & 0xff);
    frame[12] = (uint8_t)((rect.w >> 8) & 0xff);
    frame[13] = (uint8_t)(rect.w & 0xff);
    frame[14] = (uint8_t)((rect.h >> 8) & 0xff);
    frame[15] = (uint8_t)(rect.h & 0xff);

    const int sizeField = (rect.w * rect.h) / 2;
    frame[16] = (uint8_t)((sizeField >> 24) & 0xff);
    frame[17] = (uint8_t)((sizeField >> 16) & 0xff);
    frame[18] = (uint8_t)((sizeField >> 8) & 0xff);
    frame[19] = (uint8_t)(sizeField & 0xff);

    uint8_t* dst = frame + kHeaderSize;
    for (int row = 0; row < rect.h; ++row) {
        const uint16_t* src = fullFrame.data() + (size_t)(rect.y + row) * (size_t)kWidth + (size_t)rect.x;
        for (int col = 0; col < rect.w; ++col) {
            const uint16_t px = src[col];
            *dst++ = (uint8_t)((px >> 8) & 0xff);
            *dst++ = (uint8_t)(px & 0xff);
        }
    }

    std::memcpy(frame + totalBytes - kFooterSize, kNiDisplayFooter, kFooterSize);
    return true;
}

} // namespace minidaw
