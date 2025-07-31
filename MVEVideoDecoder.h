#ifndef MVE_VIDEO_DECODER_H
#define MVE_VIDEO_DECODER_H

#include <vector>
#include <cstdint>

class MVEVideoDecoder {
private:
    std::vector<uint8_t>& videoBuffer;  // Reference to parser's video buffer
    std::vector<uint8_t>& prevVideoBuffer;  // Reference to parser's previous video buffer
    std::vector<uint8_t>& decodingMap;  // Reference to parser's decoding map
    uint16_t width;  // Video width
    uint16_t height;  // Video height

    // Helper to copy 8x8 block to videoBuffer at (x, y)
    void copyBlockToBuffer(uint16_t x, uint16_t y, const uint8_t* blockData);

public:
    MVEVideoDecoder(std::vector<uint8_t>& videoBuffer, std::vector<uint8_t>& prevVideoBuffer,
                    std::vector<uint8_t>& decodingMap, uint16_t width, uint16_t height);
    bool handleOpcodeSetDecodingMap(uint8_t version, const std::vector<uint8_t>& data);
    bool handleOpcodeVideoData(uint8_t version, const std::vector<uint8_t>& data);
};

#endif // MVE_VIDEO_DECODER_H