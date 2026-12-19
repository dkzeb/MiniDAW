#pragma once

#include <JuceHeader.h>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace minidaw {

// Native Instruments 480x272 big-endian RGB565 USB Bulk display protocol
// Shared by Komplete Kontrol S49/S61/S88 MK2 (EP 0x03) and Maschine MK3 (EP 0x04).
struct NiDisplayRect {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    bool isEmpty() const noexcept { return w <= 0 || h <= 0; }
};

class NiDisplayProtocol {
public:
    static constexpr int kWidth = 480;
    static constexpr int kHeight = 272;
    static constexpr int kHeaderSize = 20;
    static constexpr int kFooterSize = 8;

    static constexpr uint16_t colourToRgb565(uint8_t r, uint8_t g, uint8_t b) noexcept {
        return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
    }

    static void imageToRgb565(const juce::Image& image, std::vector<uint16_t>& outPixels);
    static NiDisplayRect computeDirtyRect(const std::vector<uint16_t>& previous,
                                          const std::vector<uint16_t>& current);
    static size_t frameByteSize(int w, int h) noexcept;
    static bool encodeFrame(int screenIndex, NiDisplayRect rect,
                            const std::vector<uint16_t>& fullFrame,
                            std::vector<uint8_t>& outPacket);
};

} // namespace minidaw
