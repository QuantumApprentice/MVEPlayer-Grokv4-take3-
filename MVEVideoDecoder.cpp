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
    if (width == 0 || height == 0) {
        std::cerr << "handleOpcodeSetDecodingMap: Invalid dimensions (width=" << width << ", height=" << height << ")" << std::endl;
        return false;
    }
    if (data.size() < expectedMapSize) {
        std::cerr << "handleOpcodeSetDecodingMap: Expected at least " << expectedMapSize << " bytes, got " << data.size() << std::endl;
        return false;
    }
    if (data.size() != expectedMapSize) {
        std::cerr << "handleOpcodeSetDecodingMap: Warning: Expected " << expectedMapSize << " bytes, got " << data.size() << ", truncating to expected size" << std::endl;
    }
    decodingMap.assign(data.begin(), data.begin() + expectedMapSize);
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
    size_t frameCount = 0;

    while (dataOffset < data.size()) {
        std::cout << "Decoding frame " << frameCount << std::endl;
        size_t frameStartOffset = dataOffset;
        bool frameComplete = true;

        for (uint16_t row = 0; row < height / 8; ++row) {
            for (uint16_t col = 0; col < width / 8; ++col) {
                if (dataOffset >= data.size()) {
                    frameComplete = false;
                    break;
                }
                size_t blockIdx = row * (width / 8) + col;
                uint8_t code = (blockIdx % 2 == 0) ? (decodingMap[blockIdx / 2] >> 4) : (decodingMap[blockIdx / 2] & 0x0F);
                uint16_t x = col * 8;
                uint16_t y = row * 8;

                std::cout << "Decoding block (" << col << "," << row << "), code=0x" << std::hex << static_cast<int>(code) << std::dec;
                size_t blockStartOffset = dataOffset;

                switch (code) {
                    case 0x00: {
                        for (uint16_t j = 0; j < 8; ++j) {
                            for (uint16_t i = 0; i < 8; ++i) {
                                block[j * 8 + i] = prevVideoBuffer[(y + j) * width + (x + i)];
                            }
                        }
                        copyBlockToBuffer(x, y, block);
                        std::cout << " (copy prev, used 0 bytes)" << std::endl;
                        break;
                    }
                    case 0x01: {
                        std::cout << " (skip, used 0 bytes)" << std::endl;
                        break;
                    }
                    case 0x02: {
                        if (dataOffset + 1 > data.size()) {
                            frameComplete = false;
                            std::cout << " (motion new, insufficient data)" << std::endl;
                            break;
                        }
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
                        std::cout << " (motion new, offset=" << x_offset << "," << y_offset << ", used 1 bytes)" << std::endl;
                        break;
                    }
                    case 0x03: {
                        if (dataOffset + 1 > data.size()) {
                            frameComplete = false;
                            std::cout << " (motion new neg, insufficient data)" << std::endl;
                            break;
                        }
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
                        std::cout << " (motion new neg, offset=" << x_offset << "," << y_offset << ", used 1 bytes)" << std::endl;
                        break;
                    }
                    case 0x04: {
                        if (dataOffset + 1 > data.size()) {
                            frameComplete = false;
                            std::cout << " (motion prev, insufficient data)" << std::endl;
                            break;
                        }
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
                        std::cout << " (motion prev, offset=" << x_offset << "," << y_offset << ", used 1 bytes)" << std::endl;
                        break;
                    }
                    case 0x05: {
                        if (dataOffset + 2 > data.size()) {
                            frameComplete = false;
                            std::cout << " (motion prev large, insufficient data)" << std::endl;
                            break;
                        }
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
                        break;
                    }
                    case 0x06: {
                        col += 2; // Skip next block in row
                        if (col >= width / 8) {
                            col = 0;
                            ++row; // Move to next row if at end
                        }
                        std::cout << " (skip two blocks, used 0 bytes)" << std::endl;
                        continue;
                    }
                    case 0x07: {
                        if (dataOffset + 2 > data.size()) {
                            frameComplete = false;
                            std::cout << " (pattern 2 pixels, insufficient data)" << std::endl;
                            break;
                        }
                        uint8_t p0 = data[dataOffset++];
                        uint8_t p1 = data[dataOffset++];
                        if (p0 <= p1) {
                            if (dataOffset + 8 > data.size()) {
                                frameComplete = false;
                                std::cout << " (pattern 2 pixels, insufficient data for bits)" << std::endl;
                                break;
                            }
                            for (int j = 0; j < 8; ++j) {
                                uint8_t bits = data[dataOffset++];
                                for (int i = 0; i < 8; ++i) {
                                    block[j * 8 + i] = (bits & (1 << (7 - i))) ? p1 : p0;
                                }
                            }
                        } else {
                            if (dataOffset + 2 > data.size()) {
                                frameComplete = false;
                                std::cout << " (pattern 2 pixels, insufficient data for bits)" << std::endl;
                                break;
                            }
                            uint8_t b0 = data[dataOffset++];
                            uint8_t b1 = data[dataOffset++];
                            for (int j = 0; j < 8; j += 2) {
                                for (int i = 0; i < 8; i += 2) {
                                    int bit_idx = (j / 2) * 4 + (i / 2);
                                    uint8_t bits = (bit_idx < 4) ? b0 : b1;
                                    uint8_t bit = (bits >> (3 - (bit_idx % 4))) & 1;
                                    block[(j + 0) * 8 + i + 0] = bit ? p1 : p0;
                                    block[(j + 0) * 8 + i + 1] = bit ? p1 : p0;
                                    block[(j + 1) * 8 + i + 0] = bit ? p1 : p0;
                                    block[(j + 1) * 8 + i + 1] = bit ? p1 : p0;
                                }
                            }
                        }
                        copyBlockToBuffer(x, y, block);
                        std::cout << " (pattern 2 pixels, used " << (dataOffset - blockStartOffset) << " bytes)" << std::endl;
                        break;
                    }
                    case 0x08: {
                        if (dataOffset + 2 > data.size()) {
                            frameComplete = false;
                            std::cout << " (pattern 2x2 quad, insufficient data)" << std::endl;
                            break;
                        }
                        uint8_t p0 = data[dataOffset++];
                        uint8_t p1 = data[dataOffset++];
                        if (p0 <= p1) {
                            if (dataOffset + 14 > data.size()) {
                                frameComplete = false;
                                std::cout << " (pattern 2x2 quad, insufficient data for quads)" << std::endl;
                                break;
                            }
                            // Top-left: P0 P1, B0 B1
                            uint8_t b0 = data[dataOffset++];
                            uint8_t b1 = data[dataOffset++];
                            uint16_t bits_tl = (b0 << 8) | b1;
                            for (int j = 0; j < 4; ++j) {
                                for (int i = 0; i < 4; ++i) {
                                    int bit_idx = j * 4 + i;
                                    uint8_t val = (bits_tl & (1 << (15 - bit_idx))) ? p1 : p0;
                                    block[j * 8 + i] = val;
                                }
                            }
                            // Bottom-left: P2 P3, B2 B3
                            uint8_t p2 = data[dataOffset++];
                            uint8_t p3 = data[dataOffset++];
                            uint8_t b2 = data[dataOffset++];
                            uint8_t b3 = data[dataOffset++];
                            uint16_t bits_bl = (b2 << 8) | b3;
                            for (int j = 0; j < 4; ++j) {
                                for (int i = 0; i < 4; ++i) {
                                    int bit_idx = j * 4 + i;
                                    uint8_t val = (bits_bl & (1 << (15 - bit_idx))) ? p3 : p2;
                                    block[(j + 4) * 8 + i] = val;
                                }
                            }
                            // Top-right: P4 P5, B4 B5
                            uint8_t p4 = data[dataOffset++];
                            uint8_t p5 = data[dataOffset++];
                            uint8_t b4 = data[dataOffset++];
                            uint8_t b5 = data[dataOffset++];
                            uint16_t bits_tr = (b4 << 8) | b5;
                            for (int j = 0; j < 4; ++j) {
                                for (int i = 0; i < 4; ++i) {
                                    int bit_idx = j * 4 + i;
                                    uint8_t val = (bits_tr & (1 << (15 - bit_idx))) ? p5 : p4;
                                    block[j * 8 + (i + 4)] = val;
                                }
                            }
                            // Bottom-right: P6 P7, B6 B7
                            uint8_t p6 = data[dataOffset++];
                            uint8_t p7 = data[dataOffset++];
                            uint8_t b6 = data[dataOffset++];
                            uint8_t b7 = data[dataOffset++];
                            uint16_t bits_br = (b6 << 8) | b7;
                            for (int j = 0; j < 4; ++j) {
                                for (int i = 0; i < 4; ++i) {
                                    int bit_idx = j * 4 + i;
                                    uint8_t val = (bits_br & (1 << (15 - bit_idx))) ? p7 : p6;
                                    block[(j + 4) * 8 + (i + 4)] = val;
                                }
                            }
                        } else {
                            if (dataOffset + 10 > data.size()) {
                                frameComplete = false;
                                std::cout << " (pattern 2x2 quad, insufficient data for split)" << std::endl;
                                break;
                            }
                            uint8_t bits_left[4];
                            for (int i = 0; i < 4; ++i) bits_left[i] = data[dataOffset++];
                            uint8_t p2 = data[dataOffset++];
                            uint8_t p3 = data[dataOffset++];
                            uint8_t bits_right[4];
                            for (int i = 0; i < 4; ++i) bits_right[i] = data[dataOffset++];
                            if (p2 <= p3) { // Left/right split
                                for (int j = 0; j < 8; ++j) {
                                    for (int i = 0; i < 4; ++i) {
                                        int bit_idx = j * 4 + i;
                                        int byte_idx = bit_idx / 8;
                                        int bit_bit = 7 - (bit_idx % 8);
                                        uint8_t val = (bits_left[byte_idx] & (1 << bit_bit)) ? p1 : p0;
                                        block[j * 8 + i] = val;
                                        uint8_t val_right = (bits_right[byte_idx] & (1 << bit_bit)) ? p3 : p2;
                                        block[j * 8 + (i + 4)] = val_right;
                                    }
                                }
                            } else { // Top/bottom split
                                for (int j = 0; j < 4; ++j) {
                                    for (int i = 0; i < 8; ++i) {
                                        int bit_idx = j * 8 + i;
                                        int byte_idx = bit_idx / 8;
                                        int bit_bit = 7 - (bit_idx % 8);
                                        uint8_t val = (bits_left[byte_idx] & (1 << bit_bit)) ? p1 : p0;
                                        block[j * 8 + i] = val;
                                        uint8_t val_bottom = (bits_right[byte_idx] & (1 << bit_bit)) ? p3 : p2;
                                        block[(j + 4) * 8 + i] = val_bottom;
                                    }
                                }
                            }
                        }
                        copyBlockToBuffer(x, y, block);
                        std::cout << " (pattern 2x2 quad, used " << (dataOffset - blockStartOffset) << " bytes)" << std::endl;
                        break;
                    }
                    case 0x09: {
                        if (dataOffset + 4 > data.size()) {
                            frameComplete = false;
                            std::cout << " (pattern 4 pixels, insufficient data)" << std::endl;
                            break;
                        }
                        uint8_t pixels[4];
                        for (int i = 0; i < 4; ++i) pixels[i] = data[dataOffset++];
                        if (pixels[0] <= pixels[1] && pixels[2] <= pixels[3]) {
                            if (dataOffset + 16 > data.size()) {
                                frameComplete = false;
                                std::cout << " (pattern 4 pixels, insufficient data for bits)" << std::endl;
                                break;
                            }
                            for (int j = 0; j < 8; ++j) {
                                for (int i = 0; i < 8; ++i) {
                                    int byte_idx = (j * 8 + i) / 4;
                                    int bit_idx = (j * 8 + i) % 4;
                                    uint8_t bits = data[dataOffset + byte_idx];
                                    uint8_t val = (bits >> (6 - bit_idx * 2)) & 0x03;
                                    block[j * 8 + i] = pixels[val];
                                }
                            }
                            dataOffset += 16;
                        } else if (pixels[0] <= pixels[1]) {
                            if (dataOffset + 4 > data.size()) {
                                frameComplete = false;
                                std::cout << " (pattern 4 pixels, insufficient data for bits)" << std::endl;
                                break;
                            }
                            for (int j = 0; j < 8; j += 2) {
                                for (int i = 0; i < 8; i += 2) {
                                    int byte_idx = (j / 2) * 2 + (i / 4);
                                    int bit_idx = (i / 2) % 2;
                                    uint8_t bits = data[dataOffset + byte_idx];
                                    uint8_t val = (bits >> (6 - bit_idx * 2)) & 0x03;
                                    block[(j + 0) * 8 + i + 0] = pixels[val];
                                    block[(j + 0) * 8 + i + 1] = pixels[val];
                                    block[(j + 1) * 8 + i + 0] = pixels[val];
                                    block[(j + 1) * 8 + i + 1] = pixels[val];
                                }
                            }
                            dataOffset += 4;
                        } else if (pixels[2] <= pixels[3]) {
                            if (dataOffset + 8 > data.size()) {
                                frameComplete = false;
                                std::cout << " (pattern 4 pixels, insufficient data for bits)" << std::endl;
                                break;
                            }
                            for (int j = 0; j < 8; ++j) {
                                for (int i = 0; i < 4; ++i) {
                                    int byte_idx = j * 2 + (i / 2);
                                    int bit_idx = i % 2;
                                    uint8_t bits = data[dataOffset + byte_idx];
                                    uint8_t val = (bits >> (6 - bit_idx * 2)) & 0x03;
                                    block[j * 8 + (i * 2 + 0)] = pixels[val];
                                    block[j * 8 + (i * 2 + 1)] = pixels[val];
                                }
                            }
                            dataOffset += 8;
                        } else {
                            if (dataOffset + 8 > data.size()) {
                                frameComplete = false;
                                std::cout << " (pattern 4 pixels, insufficient data for bits)" << std::endl;
                                break;
                            }
                            for (int j = 0; j < 4; ++j) {
                                for (int i = 0; i < 8; ++i) {
                                    int byte_idx = j * 2 + (i / 4);
                                    int bit_idx = (i / 2) % 2;
                                    uint8_t bits = data[dataOffset + byte_idx];
                                    uint8_t val = (bits >> (6 - bit_idx * 2)) & 0x03;
                                    block[(j * 2 + 0) * 8 + i] = pixels[val];
                                    block[(j * 2 + 1) * 8 + i] = pixels[val];
                                }
                            }
                            dataOffset += 8;
                        }
                        copyBlockToBuffer(x, y, block);
                        std::cout << " (pattern 4 pixels, used " << (dataOffset - blockStartOffset) << " bytes)" << std::endl;
                        break;
                    }
                    case 0x0A: {
                        if (dataOffset + 4 > data.size()) {
                            frameComplete = false;
                            std::cout << " (pattern 4x4 quad, insufficient data)" << std::endl;
                            break;
                        }
                        uint8_t pixels[4];
                        for (int i = 0; i < 4; ++i) pixels[i] = data[dataOffset++];
                        if (pixels[0] <= pixels[1]) {
                            if (dataOffset + 16 > data.size()) {
                                frameComplete = false;
                                std::cout << " (pattern 4x4 quad, insufficient data for quads)" << std::endl;
                                break;
                            }
                            for (int quad = 0; quad < 4; ++quad) {
                                uint8_t quad_pixels[4];
                                for (int i = 0; i < 4; ++i) quad_pixels[i] = data[dataOffset++];
                                uint16_t bits = *reinterpret_cast<const uint16_t*>(&data[dataOffset]);
                                dataOffset += 2;
                                for (int j = 0; j < 4; ++j) {
                                    for (int i = 0; i < 4; ++i) {
                                        int bit_idx = j * 4 + i;
                                        uint8_t val = (bits >> (14 - bit_idx * 2)) & 0x03;
                                        int dest_x = (quad % 2) * 4 + i;
                                        int dest_y = (quad / 2) * 4 + j;
                                        block[dest_y * 8 + dest_x] = quad_pixels[val];
                                    }
                                }
                            }
                        } else {
                            if (dataOffset + 12 > data.size()) {
                                frameComplete = false;
                                std::cout << " (pattern 4x4 quad, insufficient data for split)" << std::endl;
                                break;
                            }
                            uint16_t bits_left[4];
                            for (int i = 0; i < 4; ++i) bits_left[i] = *reinterpret_cast<const uint16_t*>(&data[dataOffset + i * 2]);
                            dataOffset += 8;
                            uint8_t p2 = data[dataOffset++];
                            uint8_t p3 = data[dataOffset++];
                            uint16_t bits_right[2];
                            for (int i = 0; i < 2; ++i) bits_right[i] = *reinterpret_cast<const uint16_t*>(&data[dataOffset + i * 2]);
                            dataOffset += 4;
                            if (p2 <= p3) { // Left/right split
                                for (int j = 0; j < 8; ++j) {
                                    for (int i = 0; i < 4; ++i) {
                                        int bit_idx = j * 4 + i;
                                        uint8_t val_left = (bits_left[bit_idx / 8] >> (14 - (bit_idx % 8) * 2)) & 0x03;
                                        block[j * 8 + i] = pixels[val_left];
                                        uint8_t val_right = (bits_right[bit_idx / 16] >> (14 - (bit_idx % 16) * 2)) & 0x03;
                                        block[j * 8 + (i + 4)] = (val_right == 0) ? p2 : (val_right == 1) ? p3 : pixels[val_right];
                                    }
                                }
                            } else { // Top/bottom split
                                for (int j = 0; j < 4; ++j) {
                                    for (int i = 0; i < 8; ++i) {
                                        int bit_idx = j * 8 + i;
                                        uint8_t val_top = (bits_left[bit_idx / 8] >> (14 - (bit_idx % 8) * 2)) & 0x03;
                                        block[j * 8 + i] = pixels[val_top];
                                        uint8_t val_bottom = (bits_right[bit_idx / 16] >> (14 - (bit_idx % 16) * 2)) & 0x03;
                                        block[(j + 4) * 8 + i] = (val_bottom == 0) ? p2 : (val_bottom == 1) ? p3 : pixels[val_bottom];
                                    }
                                }
                            }
                        }
                        copyBlockToBuffer(x, y, block);
                        std::cout << " (pattern 4x4 quad, used " << (dataOffset - blockStartOffset) << " bytes)" << std::endl;
                        break;
                    }
                    case 0x0B: {
                        if (dataOffset + 64 > data.size()) {
                            frameComplete = false;
                            std::cout << " (raw 64, insufficient data)" << std::endl;
                            break;
                        }
                        std::copy(data.data() + dataOffset, data.data() + dataOffset + 64, block);
                        dataOffset += 64;
                        copyBlockToBuffer(x, y, block);
                        std::cout << " (raw 64, used " << (dataOffset - blockStartOffset) << " bytes)" << std::endl;
                        break;
                    }
                    case 0x0C: {
                        if (dataOffset + 16 > data.size()) {
                            frameComplete = false;
                            std::cout << " (raw 16, insufficient data)" << std::endl;
                            break;
                        }
                        for (int j = 0; j < 8; j += 2) {
                            for (int i = 0; i < 8; i += 2) {
                                uint8_t pixel = data[dataOffset++];
                                block[(j + 0) * 8 + i + 0] = pixel;
                                block[(j + 0) * 8 + i + 1] = pixel;
                                block[(j + 1) * 8 + i + 0] = pixel;
                                block[(j + 1) * 8 + i + 1] = pixel;
                            }
                        }
                        copyBlockToBuffer(x, y, block);
                        std::cout << " (raw 16, used " << (dataOffset - blockStartOffset) << " bytes)" << std::endl;
                        break;
                    }
                    case 0x0D: {
                        if (dataOffset + 4 > data.size()) {
                            frameComplete = false;
                            std::cout << " (raw 4, insufficient data)" << std::endl;
                            break;
                        }
                        for (int j = 0; j < 8; j += 4) {
                            for (int i = 0; i < 8; i += 4) {
                                uint8_t pixel = data[dataOffset++];
                                for (int dy = 0; dy < 4; ++dy) {
                                    for (int dx = 0; dx < 4; ++dx) {
                                        block[(j + dy) * 8 + (i + dx)] = pixel;
                                    }
                                }
                            }
                        }
                        copyBlockToBuffer(x, y, block);
                        std::cout << " (raw 4, used " << (dataOffset - blockStartOffset) << " bytes)" << std::endl;
                        break;
                    }
                    case 0x0E: {
                        if (dataOffset + 1 > data.size()) {
                            frameComplete = false;
                            std::cout << " (solid, used 0 bytes)" << std::endl;
                            break;
                        }
                        uint8_t pixel = data[dataOffset++];
                        std::fill_n(block, 64, pixel);
                        copyBlockToBuffer(x, y, block);
                        std::cout << " (solid, used " << (dataOffset - blockStartOffset) << " bytes)" << std::endl;
                        break;
                    }
                    case 0x0F: {
                        if (dataOffset + 2 > data.size()) {
                            frameComplete = false;
                            std::cout << " (checkerboard, used 0 bytes)" << std::endl;
                            break;
                        }
                        uint8_t p0 = data[dataOffset++];
                        uint8_t p1 = data[dataOffset++];
                        for (int j = 0; j < 8; ++j) {
                            for (int i = 0; i < 8; ++i) {
                                block[j * 8 + i] = ((j + i) % 2) ? p1 : p0;
                            }
                        }
                        copyBlockToBuffer(x, y, block);
                        std::cout << " (checkerboard, used " << (dataOffset - blockStartOffset) << " bytes)" << std::endl;
                        break;
                    }
                    default: {
                        frameComplete = false;
                        std::cout << " (unknown encoding, used 0 bytes)" << std::endl;
                        break;
                    }
                }
                if (!frameComplete) break;
            }
            if (!frameComplete) break;
        }
        if (frameComplete) {
            std::cout << "Frame " << frameCount << " decoded, used " << (dataOffset - frameStartOffset) << " bytes" << std::endl;
            std::swap(videoBuffer, prevVideoBuffer);
            ++frameCount;
        } else {
            std::cout << "Incomplete frame " << frameCount << ", stopping" << std::endl;
            break;
        }
    }
    if (dataOffset < data.size()) {
        std::cerr << "handleOpcodeVideoData: Warning: Remaining data " << (data.size() - dataOffset) << " bytes not used (padding?)" << std::endl;
    }
    std::cout << "Video frames decoded: " << frameCount << std::endl;
    return true;
}