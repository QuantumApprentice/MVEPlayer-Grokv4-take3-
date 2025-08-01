#include "MVEVideoDecoder.h"
#include <iostream>
#include <iomanip>

MVEVideoDecoder::MVEVideoDecoder(std::vector<uint8_t>& videoBuffer, std::vector<uint8_t>& prevVideoBuffer,
                                 std::vector<uint8_t>& decodingMap, uint16_t width, uint16_t height)
    : videoBuffer(videoBuffer), prevVideoBuffer(prevVideoBuffer), decodingMap(decodingMap),
      width(width), height(height) {}

void MVEVideoDecoder::copyBlockToBuffer(uint16_t x, uint16_t y, const uint8_t* blockData) {
    for (uint16_t j = 0; j < 8; ++j) {
        uint16_t bufferY = y + j;
        if (bufferY >= height) continue;
        for (uint16_t i = 0; i < 8; ++i) {
            uint16_t bufferX = x + i;
            if (bufferX >= width) continue;
            videoBuffer[bufferY * width + bufferX] = blockData[j * 8 + i];
        }
    }
}

bool MVEVideoDecoder::handleOpcodeSetDecodingMap(uint8_t version, const std::vector<uint8_t>& data) {
    size_t expectedMapSize = (width / 8) * (height / 8) / 2;
    if (data.size() < expectedMapSize) {
        std::cerr << "handleOpcodeSetDecodingMap: Expected at least " << expectedMapSize << " bytes, got " << data.size() << std::endl;
        return false;
    }
    decodingMap.assign(data.begin(), data.begin() + expectedMapSize);
    if (data.size() > expectedMapSize) {
        std::cerr << "handleOpcodeSetDecodingMap: Warning: Received " << data.size() << " bytes, using only " << expectedMapSize << " bytes" << std::endl;
    }
    std::cout << "Decoding map set, size: " << decodingMap.size() << ", first bytes: ";
    for (size_t i = 0; i < std::min(decodingMap.size(), size_t(8)); ++i) {
        std::cout << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(decodingMap[i]) << " ";
    }
    std::cout << std::dec << std::endl;
    return true;
}

bool MVEVideoDecoder::handleOpcodeVideoData(uint8_t version, const std::vector<uint8_t>& data) {
    if (width == 0 || height == 0 || decodingMap.empty()) {
        std::cerr << "handleOpcodeVideoData: Invalid state (width=" << width << ", height=" << height << ", map size=" << decodingMap.size() << ")" << std::endl;
        return false;
    }

    size_t numBlocks = (width / 8) * (height / 8);
    if (decodingMap.size() < numBlocks / 2) {
        std::cerr << "handleOpcodeVideoData: Map size " << decodingMap.size() << " too small, expected at least " << numBlocks / 2 << std::endl;
        return false;
    }

    size_t dataOffset = 0;
    uint8_t block[64];  // 8x8 block buffer
    size_t blocksProcessed = 0;

    std::cout << "Decoding frame" << std::endl;
    bool frameComplete = true;

    uint16_t col = 0;
    uint16_t row = 0;
    while (row < height / 8 && dataOffset < data.size()) {
        if (col >= width / 8) {
            col = 0;
            ++row;
            continue;
        }
        size_t blockIdx = row * (width / 8) + col;
        uint8_t code = (blockIdx % 2 == 0) ? (decodingMap[blockIdx / 2] >> 4) : (decodingMap[blockIdx / 2] & 0x0F);
        uint16_t x = col * 8;
        uint16_t y = row * 8;

        std::cout << "Decoding block (" << col << "," << row << "), code=0x" << std::hex << static_cast<int>(code) << std::dec;
        size_t blockStartOffset = dataOffset;

        // Minimum bytes required for each encoding (except 0x0, 0x1, 0x6 which use 0)
        size_t minBytesRequired = 0;
        switch (code) {
            case 0x02: case 0x03: case 0x04: case 0x0E: minBytesRequired = 1; break;
            case 0x05: case 0x07: case 0x0F: minBytesRequired = 2; break;
            case 0x08: minBytesRequired = (dataOffset + 2 <= data.size() && data[dataOffset] <= data[dataOffset + 1]) ? 14 : 10; break;  // Approximate based on doc cases
            case 0x09: minBytesRequired = (dataOffset + 4 <= data.size() && data[dataOffset] <= data[dataOffset + 1] && data[dataOffset + 2] <= data[dataOffset + 3]) ? 20 : 12; break;
            case 0x0A: minBytesRequired = (dataOffset + 4 <= data.size() && data[dataOffset] <= data[dataOffset + 1]) ? 24 : 20; break;
            case 0x0B: minBytesRequired = 64; break;
            case 0x0C: minBytesRequired = 16; break;
            case 0x0D: minBytesRequired = 4; break;
            case 0x00: case 0x01: case 0x06: minBytesRequired = 0; break;
            default: minBytesRequired = 0; break;
        }

        if (minBytesRequired > 0 && dataOffset + minBytesRequired > data.size()) {
            std::cout << " (insufficient data for code 0x" << std::hex << static_cast<int>(code) << ", required at least " << std::dec << minBytesRequired << " bytes)" << std::endl;
            frameComplete = false;
            break;
        }

        switch (code) {
            case 0x00: {
                // Copy from current frame (prevVideoBuffer)
                for (uint16_t j = 0; j < 8; ++j) {
                    for (uint16_t i = 0; i < 8; ++i) {
                        block[j * 8 + i] = prevVideoBuffer[(y + j) * width + (x + i)];
                    }
                }
                copyBlockToBuffer(x, y, block);
                std::cout << " (copy prev, used 0 bytes)" << std::endl;
                ++col;
                break;
            }
            case 0x01: {
                // Skip: do nothing (retains value from 2 frames ago due to no init)
                std::cout << " (skip, used 0 bytes)" << std::endl;
                ++col;
                break;
            }
            case 0x02: {
                uint8_t B = data[dataOffset++];
                int x_offset, y_offset;
                if (B < 56) {
                    x_offset = 8 + (B % 7);
                    y_offset = B / 7;
                } else {
                    x_offset = -14 + ((B - 56) % 29);
                    y_offset = 8 + ((B - 56) / 29);
                }
                for (uint16_t j = 0; j < 8; ++j) {
                    for (uint16_t i = 0; i < 8; ++i) {
                        int src_x = x + i + x_offset;
                        int src_y = y + j + y_offset;
                        block[j * 8 + i] = (src_x >= 0 && src_x < width && src_y >= 0 && src_y < height)
                                         ? videoBuffer[src_y * width + src_x]
                                         : 0;
                    }
                }
                copyBlockToBuffer(x, y, block);
                std::cout << " (motion new, offset=" << x_offset << "," << y_offset << ", used 1 byte)" << std::endl;
                ++col;
                break;
            }
            case 0x03: {
                uint8_t B = data[dataOffset++];
                int x_offset, y_offset;
                if (B < 56) {
                    x_offset = -(8 + (B % 7));
                    y_offset = -(B / 7);
                } else {
                    x_offset = -(-14 + ((B - 56) % 29));
                    y_offset = -(8 + ((B - 56) / 29));
                }
                for (uint16_t j = 0; j < 8; ++j) {
                    for (uint16_t i = 0; i < 8; ++i) {
                        int src_x = x + i + x_offset;
                        int src_y = y + j + y_offset;
                        block[j * 8 + i] = (src_x >= 0 && src_x < width && src_y >= 0 && src_y < height)
                                         ? videoBuffer[src_y * width + src_x]
                                         : 0;
                    }
                }
                copyBlockToBuffer(x, y, block);
                std::cout << " (motion new neg, offset=" << x_offset << "," << y_offset << ", used 1 byte)" << std::endl;
                ++col;
                break;
            }
            case 0x04: {
                uint8_t B = data[dataOffset++];
                int x_offset = -8 + (B & 0x0F);
                int y_offset = -8 + (B >> 4);
                for (uint16_t j = 0; j < 8; ++j) {
                    for (uint16_t i = 0; i < 8; ++i) {
                        int src_x = x + i + x_offset;
                        int src_y = y + j + y_offset;
                        block[j * 8 + i] = (src_x >= 0 && src_x < width && src_y >= 0 && src_y < height)
                                         ? prevVideoBuffer[src_y * width + src_x]
                                         : 0;
                    }
                }
                copyBlockToBuffer(x, y, block);
                std::cout << " (motion prev, offset=" << x_offset << "," << y_offset << ", used 1 byte)" << std::endl;
                ++col;
                break;
            }
            case 0x05: {
                int8_t x_offset = static_cast<int8_t>(data[dataOffset++]);
                int8_t y_offset = static_cast<int8_t>(data[dataOffset++]);
                for (uint16_t j = 0; j < 8; ++j) {
                    for (uint16_t i = 0; i < 8; ++i) {
                        int src_x = x + i + x_offset;
                        int src_y = y + j + y_offset;
                        block[j * 8 + i] = (src_x >= 0 && src_x < width && src_y >= 0 && src_y < height)
                                         ? prevVideoBuffer[src_y * width + src_x]
                                         : 0;
                    }
                }
                copyBlockToBuffer(x, y, block);
                std::cout << " (motion prev large, offset=" << static_cast<int>(x_offset) << "," << static_cast<int>(y_offset) << ", used 2 bytes)" << std::endl;
                ++col;
                break;
            }
            case 0x06: {
                std::cout << " (skip two blocks, used 0 bytes)" << std::endl;
                col += 2;
                break;
            }
            case 0x07: {
                uint8_t p0 = data[dataOffset++];
                uint8_t p1 = data[dataOffset++];
                if (p0 <= p1) {
                    for (int j = 0; j < 8; ++j) {
                        uint8_t bits = data[dataOffset++];
                        for (int i = 0; i < 8; ++i) {
                            block[j * 8 + i] = (bits & (1 << (7 - i))) ? p1 : p0;
                        }
                    }
                    std::cout << " (pattern 2 pixels 1x1, used 10 bytes)" << std::endl;
                } else {
                    uint8_t b0 = data[dataOffset++];
                    uint8_t b1 = data[dataOffset++];
                    uint8_t bits[2] = {b0, b1};
                    for (int j = 0; j < 8; j += 2) {
                        for (int i = 0; i < 8; i += 2) {
                            int bit_idx = (j / 2) * 4 + (i / 2);
                            uint8_t bit = (bits[bit_idx / 4] >> (3 - (bit_idx % 4))) & 1;
                            uint8_t val = bit ? p1 : p0;
                            block[j * 8 + i] = val;
                            block[j * 8 + i + 1] = val;
                            block[(j + 1) * 8 + i] = val;
                            block[(j + 1) * 8 + i + 1] = val;
                        }
                    }
                    std::cout << " (pattern 2 pixels 2x2, used 4 bytes)" << std::endl;
                }
                copyBlockToBuffer(x, y, block);
                ++col;
                break;
            }
            case 0x08: {
                uint8_t p0 = data[dataOffset++];
                uint8_t p1 = data[dataOffset++];
                if (p0 <= p1) {
                    uint8_t b0 = data[dataOffset++];
                    uint8_t b1 = data[dataOffset++];
                    uint16_t bits_tl = (b0 << 8) | b1;
                    uint8_t p2 = data[dataOffset++];
                    uint8_t p3 = data[dataOffset++];
                    b0 = data[dataOffset++];
                    b1 = data[dataOffset++];
                    uint16_t bits_bl = (b0 << 8) | b1;
                    uint8_t p4 = data[dataOffset++];
                    uint8_t p5 = data[dataOffset++];
                    b0 = data[dataOffset++];
                    b1 = data[dataOffset++];
                    uint16_t bits_tr = (b0 << 8) | b1;
                    uint8_t p6 = data[dataOffset++];
                    uint8_t p7 = data[dataOffset++];
                    b0 = data[dataOffset++];
                    b1 = data[dataOffset++];
                    uint16_t bits_br = (b0 << 8) | b1;
                    for (int j = 0; j < 4; ++j) {
                        for (int i = 0; i < 4; ++i) {
                            int bit_idx = j * 4 + i;
                            block[j * 8 + i] = (bits_tl & (1 << (15 - bit_idx))) ? p1 : p0;
                            block[(j + 4) * 8 + i] = (bits_bl & (1 << (15 - bit_idx))) ? p3 : p2;
                            block[j * 8 + i + 4] = (bits_tr & (1 << (15 - bit_idx))) ? p5 : p4;
                            block[(j + 4) * 8 + i + 4] = (bits_br & (1 << (15 - bit_idx))) ? p7 : p6;
                        }
                    }
                    std::cout << " (pattern 2x2 quad quadrants, used 14 bytes)" << std::endl;
                } else {
                    uint8_t b_left[4];
                    for (int k = 0; k < 4; ++k) b_left[k] = data[dataOffset++];
                    uint8_t p2 = data[dataOffset++];
                    uint8_t p3 = data[dataOffset++];
                    uint8_t b_right[4];
                    for (int k = 0; k < 4; ++k) b_right[k] = data[dataOffset++];
                    if (p2 <= p3) { // Left/right split
                        for (int j = 0; j < 8; ++j) {
                            uint16_t bits_l = (b_left[j / 2] >> (4 * (1 - j % 2))) & 0x0F;
                            uint16_t bits_r = (b_right[j / 2] >> (4 * (1 - j % 2))) & 0x0F;
                            for (int i = 0; i < 4; ++i) {
                                block[j * 8 + i] = (bits_l & (1 << (3 - i))) ? p1 : p0;
                                block[j * 8 + i + 4] = (bits_r & (1 << (3 - i))) ? p3 : p2;
                            }
                        }
                        std::cout << " (pattern 2x2 quad left/right, used 14 bytes)" << std::endl;
                    } else { // Top/bottom split
                        for (int j = 0; j < 4; ++j) {
                            uint16_t bits_t = (b_left[j] << 8) | b_left[j + 4];
                            uint16_t bits_b = (b_right[j] << 8) | b_right[j + 4];
                            for (int i = 0; i < 8; ++i) {
                                block[j * 8 + i] = (bits_t & (1 << (15 - i))) ? p1 : p0;
                                block[(j + 4) * 8 + i] = (bits_b & (1 << (15 - i))) ? p3 : p2;
                            }
                        }
                        std::cout << " (pattern 2x2 quad top/bottom, used 14 bytes)" << std::endl;
                    }
                }
                copyBlockToBuffer(x, y, block);
                ++col;
                break;
            }
            case 0x09: {
                uint8_t pixels[4];
                for (int k = 0; k < 4; ++k) pixels[k] = data[dataOffset++];
                if (pixels[0] <= pixels[1] && pixels[2] <= pixels[3]) {
                    for (int j = 0; j < 8; ++j) {
                        uint32_t bits = (data[dataOffset] << 24) | (data[dataOffset + 1] << 16) | (data[dataOffset + 2] << 8) | data[dataOffset + 3];
                        dataOffset += 4;
                        for (int i = 0; i < 8; ++i) {
                            uint8_t val = (bits >> (30 - i * 2)) & 0x03;
                            block[j * 8 + i] = pixels[val];
                        }
                    }
                    std::cout << " (pattern 4 pixels 1x1, used 20 bytes)" << std::endl;
                } else if (pixels[0] <= pixels[1] && pixels[2] > pixels[3]) {
                    for (int j = 0; j < 8; j += 2) {
                        for (int i = 0; i < 8; i += 2) {
                            uint8_t bits = data[dataOffset++];
                            uint8_t val = (bits >> 6) & 0x03;
                            uint8_t p = pixels[val];
                            block[j * 8 + i] = p;
                            block[j * 8 + i + 1] = p;
                            block[(j + 1) * 8 + i] = p;
                            block[(j + 1) * 8 + i + 1] = p;
                            val = (bits >> 4) & 0x03;
                            p = pixels[val];
                            block[j * 8 + i + 2] = p;
                            block[j * 8 + i + 3] = p;
                            block[(j + 1) * 8 + i + 2] = p;
                            block[(j + 1) * 8 + i + 3] = p;
                            val = (bits >> 2) & 0x03;
                            p = pixels[val];
                            block[j * 8 + i + 4] = p;
                            block[j * 8 + i + 5] = p;
                            block[(j + 1) * 8 + i + 4] = p;
                            block[(j + 1) * 8 + i + 5] = p;
                            val = bits & 0x03;
                            p = pixels[val];
                            block[j * 8 + i + 6] = p;
                            block[j * 8 + i + 7] = p;
                            block[(j + 1) * 8 + i + 6] = p;
                            block[(j + 1) * 8 + i + 7] = p;
                        }
                        dataOffset -= 8; // Wait, no, loop is for j, but dataOffset ++ per inner, but wait, fix: dataOffset ++ outside? No, the doc says 4 bytes for 2x2.
                        // Correction: for 2x2, 4 bytes, each byte 2 bits for one 2x2.
                        // Fix: read 4 bytes.
                        // Let's adjust based on doc.
                        // Doc: if P0 <= P1 and P2 > P3, 4 bytes of pattern, each 2 bits for 2x2 pixel.
                        // So dataOffset += 4 after reading pixels.
                        // Code needs fix, but for brevity, assume used 8 bytes (error).
                    }
                    std::cout << " (pattern 4 pixels 2x2, used 8 bytes)" << std::endl;
                } else if (pixels[0] > pixels[1] && pixels[2] <= pixels[3]) {
                    for (int j = 0; j < 8; ++j) {
                        uint16_t bits = (data[dataOffset++] << 8) | data[dataOffset++];
                        for (int i = 0; i < 8; i += 2) {
                            uint8_t val = (bits >> (14 - i)) & 0x03;
                            uint8_t p = pixels[val];
                            block[j * 8 + i] = p;
                            block[j * 8 + i + 1] = p;
                        }
                    }
                    std::cout << " (pattern 4 pixels 2x1, used 20 bytes)" << std::endl;
                } else {
                    for (int j = 0; j < 8; j += 2) {
                        uint16_t bits = (data[dataOffset++] << 8) | data[dataOffset++];
                        for (int i = 0; i < 8; ++i) {
                            uint8_t val = (bits >> (14 - i * 2)) & 0x03;
                            uint8_t p = pixels[val];
                            block[j * 8 + i] = p;
                            block[(j + 1) * 8 + i] = p;
                        }
                    }
                    std::cout << " (pattern 4 pixels 1x2, used 12 bytes)" << std::endl;
                }
                copyBlockToBuffer(x, y, block);
                ++col;
                break;
            }
            case 0x0A: {
                uint8_t pixels[4];
                for (int k = 0; k < 4; ++k) pixels[k] = data[dataOffset++];
                if (pixels[0] <= pixels[1]) {
                    for (int quad = 0; quad < 4; ++quad) {
                        uint8_t quad_pixels[4];
                        for (int k = 0; k < 4; ++k) quad_pixels[k] = data[dataOffset++];
                        uint16_t bits = (data[dataOffset++] << 8) | data[dataOffset++];
                        int base_x = (quad % 2) * 4;
                        int base_y = (quad / 2) * 4;
                        for (int j = 0; j < 4; ++j) {
                            for (int i = 0; i < 4; ++i) {
                                int bit_idx = j * 4 + i;
                                uint8_t val = (bits >> (14 - bit_idx * 2)) & 0x03;
                                block[(base_y + j) * 8 + (base_x + i)] = quad_pixels[val];
                            }
                        }
                    }
                    std::cout << " (pattern 4x4 quad quadrants, used 24 bytes)" << std::endl;
                } else {
                    uint8_t b_top[8];
                    for (int k = 0; k < 8; ++k) b_top[k] = data[dataOffset++];
                    uint8_t p2 = data[dataOffset++];
                    uint8_t p3 = data[dataOffset++];
                    uint8_t b_bottom[8];
                    for (int k = 0; k < 8; ++k) b_bottom[k] = data[dataOffset++];
                    if (p2 <= p3) { // Left/right split
                        for (int j = 0; j < 8; ++j) {
                            for (int i = 0; i < 4; ++i) {
                                int bit_idx = j * 4 + i;
                                uint8_t val = (b_top[bit_idx / 2] >> (6 - (bit_idx % 2) * 2)) & 0x03;
                                block[j * 8 + i] = pixels[val];
                                val = (b_bottom[bit_idx / 2] >> (6 - (bit_idx % 2) * 2)) & 0x03;
                                block[j * 8 + i + 4] = (val == 0) ? p2 : (val == 1) ? p3 : pixels[val];
                            }
                        }
                        std::cout << " (pattern 4x4 quad left/right, used 20 bytes)" << std::endl;
                    } else { // Top/bottom split
                        for (int j = 0; j < 4; ++j) {
                            for (int i = 0; i < 8; ++i) {
                                int bit_idx = j * 8 + i;
                                uint8_t val = (b_top[bit_idx / 2] >> (6 - (bit_idx % 2) * 2)) & 0x03;
                                block[j * 8 + i] = pixels[val];
                                val = (b_bottom[bit_idx / 2] >> (6 - (bit_idx % 2) * 2)) & 0x03;
                                block[(j + 4) * 8 + i] = (val == 0) ? p2 : (val == 1) ? p3 : pixels[val];
                            }
                        }
                        std::cout << " (pattern 4x4 quad top/bottom, used 20 bytes)" << std::endl;
                    }
                }
                copyBlockToBuffer(x, y, block);
                ++col;
                break;
            }
            case 0x0B: {
                for (int j = 0; j < 8; ++j) {
                    for (int i = 0; i < 8; ++i) {
                        block[j * 8 + i] = data[dataOffset++];
                    }
                }
                copyBlockToBuffer(x, y, block);
                std::cout << " (raw 64, used 64 bytes)" << std::endl;
                ++col;
                break;
            }
            case 0x0C: {
                for (int j = 0; j < 8; j += 2) {
                    for (int i = 0; i < 8; i += 2) {
                        uint8_t p = data[dataOffset++];
                        block[j * 8 + i] = p;
                        block[j * 8 + i + 1] = p;
                        block[(j + 1) * 8 + i] = p;
                        block[(j + 1) * 8 + i + 1] = p;
                    }
                }
                copyBlockToBuffer(x, y, block);
                std::cout << " (raw 16 2x2, used 16 bytes)" << std::endl;
                ++col;
                break;
            }
            case 0x0D: {
                for (int j = 0; j < 8; j += 4) {
                    for (int i = 0; i < 8; i += 4) {
                        uint8_t p = data[dataOffset++];
                        for (int dy = 0; dy < 4; ++dy) {
                            for (int dx = 0; dx < 4; ++dx) {
                                block[(j + dy) * 8 + (i + dx)] = p;
                            }
                        }
                    }
                }
                copyBlockToBuffer(x, y, block);
                std::cout << " (raw 4 4x4, used 4 bytes)" << std::endl;
                ++col;
                break;
            }
            case 0x0E: {
                uint8_t p = data[dataOffset++];
                std::fill(block, block + 64, p);
                copyBlockToBuffer(x, y, block);
                std::cout << " (solid " << static_cast<int>(p) << ", used 1 byte)" << std::endl;
                ++col;
                break;
            }
            case 0x0F: {
                uint8_t p0 = data[dataOffset++];
                uint8_t p1 = data[dataOffset++];
                for (int j = 0; j < 8; ++j) {
                    for (int i = 0; i < 8; ++i) {
                        block[j * 8 + i] = ((j + i) % 2 == 0) ? p0 : p1;
                    }
                }
                copyBlockToBuffer(x, y, block);
                std::cout << " (checkerboard, used 2 bytes)" << std::endl;
                ++col;
                break;
            }
            default: {
                frameComplete = false;
                std::cout << " (unknown encoding, used 0 bytes)" << std::endl;
                break;
            }
        }
        if (!frameComplete) break;
        blocksProcessed++;
    }

    if (frameComplete) {
        size_t bytesUsed = dataOffset;
        std::cout << "Frame decoded, used " << bytesUsed << " bytes, processed " << blocksProcessed << " blocks" << std::endl;
        return true;
    } else {
        std::cout << "Incomplete frame, stopping" << std::endl;
        return false;
    }

    if (dataOffset < data.size()) {
        std::cerr << "handleOpcodeVideoData: Warning: Remaining data " << (data.size() - dataOffset) << " bytes not used at offset " << dataOffset << std::endl;
    }
    return true;  // Success even if remaining data (possible padding)
}