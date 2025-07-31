#include "MVEParser.h"

// Helper function definitions
std::optional<uint16_t> readU16(std::ifstream& file) {
    uint16_t val;
    file.read(reinterpret_cast<char*>(&val), sizeof(val));
    if (file.gcount() != sizeof(val)) {
        std::cerr << "readU16: Failed to read 2 bytes, got " << file.gcount() << std::endl;
        return std::nullopt;
    }
    return val;
}

std::optional<uint8_t> readU8(std::ifstream& file) {
    uint8_t val;
    file.read(reinterpret_cast<char*>(&val), sizeof(val));
    if (file.gcount() != sizeof(val)) {
        std::cerr << "readU8: Failed to read 1 byte, got " << file.gcount() << std::endl;
        return std::nullopt;
    }
    return val;
}

std::optional<uint32_t> readU32(std::ifstream& file) {
    uint32_t val;
    file.read(reinterpret_cast<char*>(&val), sizeof(val));
    if (file.gcount() != sizeof(val)) {
        std::cerr << "readU32: Failed to read 4 bytes, got " << file.gcount() << std::endl;
        return std::nullopt;
    }
    return val;
}

std::optional<std::vector<uint8_t>> readBytes(std::ifstream& file, size_t count) {
    std::vector<uint8_t> data(count);
    file.read(reinterpret_cast<char*>(data.data()), count);
    if (file.gcount() != static_cast<std::streamsize>(count)) {
        std::cerr << "readBytes: Failed to read " << count << " bytes, got " << file.gcount() << " at position " << file.tellg() << std::endl;
        return std::nullopt;
    }
    return data;
}

// Helper to copy 8x8 block to videoBuffer at (x, y)
void MVEParser::copyBlockToBuffer(uint16_t x, uint16_t y, const uint8_t* blockData) {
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

MVEParser::MVEParser(const std::string& filename) : file(filename, std::ios::binary) {
    file.seekg(0, std::ios::beg);
}

bool MVEParser::isOpen() const {
    return file.is_open();
}

bool MVEParser::parseHeader() {
    if (!file.is_open()) {
        std::cerr << "parseHeader: File not open" << std::endl;
        return false;
    }

    auto magicBytes = readBytes(file, 20);
    if (!magicBytes || magicBytes->size() != 20) {
        std::cerr << "parseHeader: Failed to read magic string, got " << (magicBytes ? magicBytes->size() : 0) << " bytes" << std::endl;
        return false;
    }

    const std::vector<uint8_t> expectedMagic = {
        'I', 'n', 't', 'e', 'r', 'p', 'l', 'a', 'y', ' ',
        'M', 'V', 'E', ' ', 'F', 'i', 'l', 'e', 0x1A, 0x00
    };
    if (*magicBytes != expectedMagic) {
        std::cerr << "parseHeader: Magic string mismatch. Got: ";
        for (auto b : *magicBytes) {
            std::cerr << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(b) << " ";
        }
        std::cerr << std::dec << std::endl;
        return false;
    }

    auto ver1 = readU16(file);
    if (!ver1 || *ver1 != 0x001A) {
        std::cerr << "parseHeader: Invalid ver1, got " << (ver1 ? *ver1 : 0) << std::endl;
        return false;
    }
    auto ver2 = readU16(file);
    if (!ver2 || *ver2 != 0x0100) {
        std::cerr << "parseHeader: Invalid ver2, got " << (ver2 ? *ver2 : 0) << std::endl;
        return false;
    }
    auto ver3 = readU16(file);
    if (!ver3 || *ver3 != 0x1133) {
        std::cerr << "parseHeader: Invalid ver3, got " << (ver3 ? *ver3 : 0) << std::endl;
        return false;
    }

    std::cout << "Header valid" << std::endl;
    return true;
}

void MVEParser::parseChunks() {
    while (true) {
        auto optChunkLen = readU16(file);
        if (!optChunkLen) {
            std::cerr << "parseChunks: Failed to read chunk length" << std::endl;
            break;
        }
        uint16_t chunkLen = *optChunkLen;

        auto optChunkType = readU16(file);
        if (!optChunkType) {
            std::cerr << "parseChunks: Failed to read chunk type" << std::endl;
            return;
        }
        uint16_t chunkType = *optChunkType;

        auto optChunkData = readBytes(file, chunkLen);
        if (!optChunkData) {
            std::cerr << "parseChunks: Incomplete chunk data, expected " << chunkLen << " bytes" << std::endl;
            return;
        }
        std::vector<uint8_t> chunkData = std::move(*optChunkData);
        if (chunkData.size() != chunkLen) {
            std::cerr << "parseChunks: Chunk data size mismatch, expected " << chunkLen << ", got " << chunkData.size() << std::endl;
            return;
        }

        bool success = false;
        switch (chunkType) {
            case 0x0000: success = processChunkInitializeAudio(chunkData); break;
            case 0x0001: success = processChunkAudioOnly(chunkData); break;
            case 0x0002: success = processChunkInitializeVideo(chunkData); break;
            case 0x0003: success = processChunkVideo(chunkData); break;
            case 0x0004: success = processChunkShutdown(chunkData); break;
            case 0x0005: success = processChunkEnd(chunkData); break;
            default:
                std::cerr << "Unknown chunk type: 0x" << std::hex << chunkType << std::endl;
                continue;
        }
        if (!success) {
            std::cerr << "Failed processing chunk 0x" << std::hex << chunkType << std::endl;
            return;
        }
    }
}

bool MVEParser::processChunkData(const std::vector<uint8_t>& chunkData) {
    size_t offset = 0;
    while (offset < chunkData.size()) {
        if (offset + 4 > chunkData.size()) {
            std::cerr << "processChunkData: Insufficient data for opcode header at offset " << offset << std::endl;
            return false;
        }
        uint16_t dataLen = *reinterpret_cast<const uint16_t*>(chunkData.data() + offset);
        if (offset + 4 + dataLen > chunkData.size()) {
            std::cerr << "processChunkData: Opcode data length " << dataLen << " exceeds chunk size at offset " << offset << std::endl;
            return false;
        }
        uint8_t opType = chunkData[offset + 2];
        uint8_t opVer = chunkData[offset + 3];
        std::vector<uint8_t> opData(chunkData.begin() + offset + 4, chunkData.begin() + offset + 4 + dataLen);
        std::cout << "Processing opcode 0x" << std::hex << static_cast<int>(opType) << ", version " << static_cast<int>(opVer) << ", data length " << std::dec << dataLen << ", data size " << opData.size() << std::endl;
        if (!processOpcode(dataLen + 4, opType, opVer, opData)) {
            std::cerr << "processChunkData: Failed to process opcode 0x" << std::hex << static_cast<int>(opType) << " at offset " << offset << std::endl;
            return false;
        }
        offset += 4 + dataLen;
    }
    return true;
}

bool MVEParser::processOpcode(uint16_t opcodeLength, uint8_t opcodeType, uint8_t version, const std::vector<uint8_t>& opcodeData) {
    switch (opcodeType) {
        case 0x00: return handleOpcodeEndOfStream(version, opcodeData);
        case 0x01: return handleOpcodeEndOfChunk(version, opcodeData);
        case 0x02: return handleOpcodeCreateTimer(version, opcodeData);
        case 0x03: return handleOpcodeInitAudioBuffers(version, opcodeData);
        case 0x04: return handleOpcodeStartStopAudio(version, opcodeData);
        case 0x05: return handleOpcodeInitVideoBuffers(version, opcodeData);
        case 0x06: return handleOpcodeUnknown06(version, opcodeData);
        case 0x07: return handleOpcodeSendBufferToDisplay(version, opcodeData);
        case 0x08: return handleOpcodeAudioFrameData(version, opcodeData);
        case 0x09: return handleOpcodeAudioFrameSilence(version, opcodeData);
        case 0x0A: return handleOpcodeInitVideoMode(version, opcodeData);
        case 0x0B: return handleOpcodeCreateGradient(version, opcodeData);
        case 0x0C: return handleOpcodeSetPalette(version, opcodeData);
        case 0x0D: return handleOpcodeSetPaletteCompressed(version, opcodeData);
        case 0x0E: return handleOpcodeUnknown0E(version, opcodeData);
        case 0x0F: return handleOpcodeSetDecodingMap(version, opcodeData);
        case 0x10: return handleOpcodeUnknown10(version, opcodeData);
        case 0x11: return handleOpcodeVideoData(version, opcodeData);
        case 0x13: return handleOpcodeUnknown13(version, opcodeData);
        case 0x15: return handleOpcodeUnknown15(version, opcodeData);
        default:
            std::cerr << "Unknown opcode: 0x" << std::hex << static_cast<int>(opcodeType) << std::endl;
            return false;
    }
}

bool MVEParser::handleOpcodeEndOfStream(uint8_t version, const std::vector<uint8_t>& data) {
    if (!data.empty()) return false;
    std::cout << "End of stream" << std::endl;
    return true;
}

bool MVEParser::handleOpcodeEndOfChunk(uint8_t version, const std::vector<uint8_t>& data) {
    if (!data.empty()) return false;
    return true;
}

bool MVEParser::handleOpcodeCreateTimer(uint8_t version, const std::vector<uint8_t>& data) {
    if (data.size() != 6) return false;
    timerRate = *reinterpret_cast<const uint32_t*>(data.data());
    uint16_t subdiv = *reinterpret_cast<const uint16_t*>(data.data() + 4);
    std::cout << "Timer created: rate=" << timerRate << ", subdiv=" << subdiv << std::endl;
    return true;
}

bool MVEParser::handleOpcodeInitAudioBuffers(uint8_t version, const std::vector<uint8_t>& data) {
    if (version == 0) {
        if (data.size() != 8) return false;
        uint16_t flags = *reinterpret_cast<const uint16_t*>(data.data() + 2);
        audioSampleRate = *reinterpret_cast<const uint16_t*>(data.data() + 4);
        uint16_t bufLen = *reinterpret_cast<const uint16_t*>(data.data() + 6);
        audioStereo = flags & 1;
        audio16Bit = flags & 2;
        audioCompressed = false;
    } else if (version == 1) {
        if (data.size() != 10) return false;
        uint16_t flags = *reinterpret_cast<const uint16_t*>(data.data() + 2);
        audioSampleRate = *reinterpret_cast<const uint16_t*>(data.data() + 4);
        uint32_t bufLen = *reinterpret_cast<const uint16_t*>(data.data() + 6);
        audioStereo = flags & 1;
        audio16Bit = flags & 2;
        audioCompressed = flags & 4;
    } else {
        return false;
    }
    std::cout << "Audio init: rate=" << audioSampleRate << ", stereo=" << audioStereo << ", 16bit=" << audio16Bit << ", compressed=" << audioCompressed << std::endl;
    audioBuffer.resize(0);
    return true;
}

bool MVEParser::handleOpcodeStartStopAudio(uint8_t version, const std::vector<uint8_t>& data) {
    if (!data.empty()) return false;
    std::cout << "Audio start/stop" << std::endl;
    return true;
}

bool MVEParser::handleOpcodeInitVideoBuffers(uint8_t version, const std::vector<uint8_t>& data) {
    if (version == 0) {
        if (data.size() != 4) return false;
        width = *reinterpret_cast<const uint16_t*>(data.data());
        height = *reinterpret_cast<const uint16_t*>(data.data() + 2);
    } else if (version == 1) {
        if (data.size() != 6) return false;
        width = *reinterpret_cast<const uint16_t*>(data.data());
        height = *reinterpret_cast<const uint16_t*>(data.data() + 2);
    } else if (version == 2) {
        if (data.size() != 8) return false;
        width = *reinterpret_cast<const uint16_t*>(data.data());
        height = *reinterpret_cast<const uint16_t*>(data.data() + 2);
    } else {
        return false;
    }
    videoBuffer.resize(width * height);
    prevVideoBuffer.resize(width * height);
    std::cout << "Video buffers init: " << width << "x" << height << std::endl;
    return true;
}

bool MVEParser::handleOpcodeUnknown06(uint8_t version, const std::vector<uint8_t>& data) {
    std::cout << "Unknown opcode 0x06, data size: " << data.size() << std::endl;
    return true;
}

bool MVEParser::handleOpcodeSendBufferToDisplay(uint8_t version, const std::vector<uint8_t>& data) {
    uint16_t palStart, palCount;
    if (version == 0) {
        if (data.size() != 4) return false;
        palStart = *reinterpret_cast<const uint16_t*>(data.data());
        palCount = *reinterpret_cast<const uint16_t*>(data.data() + 2);
    } else if (version == 1) {
        if (data.size() != 6) return false;
        palStart = *reinterpret_cast<const uint16_t*>(data.data());
        palCount = *reinterpret_cast<const uint16_t*>(data.data() + 2);
    } else {
        return false;
    }
    std::swap(videoBuffer, prevVideoBuffer);
    std::cout << "Send to display: palette " << palStart << "-" << (palStart + palCount - 1) << std::endl;
    return true;
}

bool MVEParser::handleOpcodeAudioFrameData(uint8_t version, const std::vector<uint8_t>& data) {
    if (data.size() < 6) return false;
    uint16_t seqIndex = *reinterpret_cast<const uint16_t*>(data.data());
    uint16_t streamMask = *reinterpret_cast<const uint16_t*>(data.data() + 2);
    uint16_t streamLen = *reinterpret_cast<const uint16_t*>(data.data() + 4);
    const uint8_t* audioData = data.data() + 6;
    size_t audioSize = data.size() - 6;
    if (!audioCompressed) {
        audioBuffer.insert(audioBuffer.end(), audioData, audioData + audioSize);
    } else {
        std::cout << "Compressed audio decompression stubbed, size: " << audioSize << std::endl;
    }
    std::cout << "Audio data: seq=" << seqIndex << ", mask=0x" << std::hex << streamMask << ", len=" << streamLen << std::endl;
    return true;
}

bool MVEParser::handleOpcodeAudioFrameSilence(uint8_t version, const std::vector<uint8_t>& data) {
    if (data.size() != 6) return false;
    uint16_t seqIndex = *reinterpret_cast<const uint16_t*>(data.data());
    uint16_t streamMask = *reinterpret_cast<const uint16_t*>(data.data() + 2);
    uint16_t streamLen = *reinterpret_cast<const uint16_t*>(data.data() + 4);
    size_t sampleSize = (audio16Bit ? 2 : 1) * (audioStereo ? 2 : 1);
    audioBuffer.insert(audioBuffer.end(), streamLen * sampleSize, 0);
    std::cout << "Audio silence: seq=" << seqIndex << ", mask=0x" << std::hex << streamMask << ", len=" << streamLen << std::endl;
    return true;
}

bool MVEParser::handleOpcodeInitVideoMode(uint8_t version, const std::vector<uint8_t>& data) {
    if (data.size() != 6) {
        std::cerr << "handleOpcodeInitVideoMode: Expected 6 bytes, got " << data.size() << std::endl;
        return false;
    }
    uint16_t xRes = *reinterpret_cast<const uint16_t*>(data.data());
    uint16_t yRes = *reinterpret_cast<const uint16_t*>(data.data() + 2);
    std::cout << "Video mode: " << xRes << "x" << yRes << std::endl;
    return true;
}

bool MVEParser::handleOpcodeCreateGradient(uint8_t version, const std::vector<uint8_t>& data) {
    if (data.size() != 6) return false;
    uint8_t baseRB = data[0], numR_RB = data[1], numB_RB = data[2];
    uint8_t baseRG = data[3], numR_RG = data[4], numG_RG = data[5];
    std::cout << "Gradient create: RB base=" << static_cast<int>(baseRB) << ", RG base=" << static_cast<int>(baseRG) << std::endl;
    return true;
}

bool MVEParser::handleOpcodeSetPalette(uint8_t version, const std::vector<uint8_t>& data) {
    if (data.size() < 4 || (data.size() - 4) % 3 != 0) return false;
    uint16_t palStart = *reinterpret_cast<const uint16_t*>(data.data());
    uint16_t palCount = *reinterpret_cast<const uint16_t*>(data.data() + 2);
    const uint8_t* palData = data.data() + 4;
    if (palStart + palCount > 256 || (data.size() - 4) != palCount * 3) return false;
    std::copy(palData, palData + palCount * 3, palette.begin() + palStart * 3);
    std::cout << "Palette set: start=" << palStart << ", count=" << palCount << std::endl;
    return true;
}

bool MVEParser::handleOpcodeSetPaletteCompressed(uint8_t version, const std::vector<uint8_t>& data) {
    size_t offset = 0;
    for (int group = 0; group < 32; ++group) {
        if (offset >= data.size()) return false;
        uint8_t mask = data[offset++];
        for (int i = 0; i < 8; ++i) {
            if (mask & (1 << i)) {
                if (offset + 3 > data.size()) return false;
                uint16_t idx = group * 8 + i;
                if (idx >= 256) return false;
                palette[idx * 3 + 0] = data[offset++];
                palette[idx * 3 + 1] = data[offset++];
                palette[idx * 3 + 2] = data[offset++];
            }
        }
    }
    std::cout << "Compressed palette set" << std::endl;
    return true;
}

bool MVEParser::handleOpcodeUnknown0E(uint8_t version, const std::vector<uint8_t>& data) {
    std::cout << "Unknown opcode 0x0E, data size: " << data.size() << std::endl;
    return true;
}

bool MVEParser::handleOpcodeSetDecodingMap(uint8_t version, const std::vector<uint8_t>& data) {
    size_t expectedMapSize = (width / 8) * (height / 8) / 2;
    if (data.size() < expectedMapSize) {
        std::cerr << "handleOpcodeSetDecodingMap: Expected at least " << expectedMapSize << " bytes, got " << data.size() << std::endl;
        return false;
    }
    if (data.size() != expectedMapSize) {
        std::cerr << "handleOpcodeSetDecodingMap: Warning: Expected " << expectedMapSize << " bytes, got " << data.size() << ", truncating to expected size" << std::endl;
    }
    decodingMap.assign(data.begin(), data.begin() + std::min(data.size(), expectedMapSize));
    std::cout << "Decoding map set, size: " << decodingMap.size() << ", first bytes: ";
    for (size_t i = 0; i < std::min(decodingMap.size(), size_t(8)); ++i) {
        std::cout << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(decodingMap[i]) << " ";
    }
    std::cout << std::dec << std::endl;
    return true;
}

bool MVEParser::handleOpcodeUnknown10(uint8_t version, const std::vector<uint8_t>& data) {
    std::cout << "Unknown opcode 0x10 (alt video), size: " << data.size() << std::endl;
    return true;
}

bool MVEParser::handleOpcodeVideoData(uint8_t version, const std::vector<uint8_t>& data) {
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

        for (uint16_t row = 0; row < height / 8 && dataOffset < data.size(); ++row) {
            for (uint16_t col = 0; col < width / 8 && dataOffset < data.size(); ++col) {
                size_t blockIdx = row * (width / 8) + col;
                uint8_t code = (blockIdx % 2 == 0) ? (decodingMap[blockIdx / 2] >> 4) : (decodingMap[blockIdx / 2] & 0x0F);
                uint16_t x = col * 8;
                uint16_t y = row * 8;

                std::cout << "Decoding block (" << col << "," << row << "), code=0x" << std::hex << static_cast<int>(code) << std::dec;
                size_t blockStartOffset = dataOffset;

                switch (code) {
                    case 0x00: { // Copy from previous frame
                        for (uint16_t j = 0; j < 8; ++j) {
                            for (uint16_t i = 0; i < 8; ++i) {
                                block[j * 8 + i] = prevVideoBuffer[(y + j) * width + (x + i)];
                            }
                        }
                        copyBlockToBuffer(x, y, block);
                        std::cout << " (copy prev)" << std::endl;
                        break;
                    }
                    case 0x01: { // Skip (no-op)
                        std::cout << " (skip)" << std::endl;
                        break;
                    }
                    case 0x02: { // Copy from new frame, offset
                        if (dataOffset + 1 > data.size()) {
                            std::cerr << " (motion new, insufficient data)" << std::endl;
                            return false;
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
                        std::cout << " (motion new, offset=" << x_offset << "," << y_offset << ")" << std::endl;
                        break;
                    }
                    case 0x03: { // Copy from new frame, negated offset
                        if (dataOffset + 1 > data.size()) {
                            std::cerr << " (motion new neg, insufficient data)" << std::endl;
                            return false;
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
                        std::cout << " (motion new neg, offset=" << x_offset << "," << y_offset << ")" << std::endl;
                        break;
                    }
                    case 0x04: { // Copy from prev frame, symmetric offset
                        if (dataOffset + 1 > data.size()) {
                            std::cerr << " (motion prev, insufficient data)" << std::endl;
                            return false;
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
                        std::cout << " (motion prev, offset=" << x_offset << "," << y_offset << ")" << std::endl;
                        break;
                    }
                    case 0x05: { // Copy from prev frame, 2-byte offset
                        if (dataOffset + 2 > data.size()) {
                            std::cerr << " (motion prev large, insufficient data)" << std::endl;
                            return false;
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
                        std::cout << " (motion prev large, offset=" << static_cast<int>(x_offset) << "," << static_cast<int>(y_offset) << ")" << std::endl;
                        break;
                    }
                    case 0x06: { // Skip two blocks
                        col += 2; // Skip next block in row
                        if (col >= width / 8) {
                            col = 0;
                            ++row; // Move to next row if at end
                        }
                        std::cout << " (skip two blocks)" << std::endl;
                        continue; // Skip block copy
                    }
                    case 0x07: { // Pattern with 2 pixels
                        if (dataOffset + 2 > data.size()) {
                            std::cerr << " (pattern 2 pixels, insufficient data)" << std::endl;
                            return false;
                        }
                        uint8_t p0 = data[dataOffset++];
                        uint8_t p1 = data[dataOffset++];
                        if (p0 <= p1) {
                            if (dataOffset + 8 > data.size()) {
                                std::cerr << " (pattern 2 pixels, insufficient data for bits)" << std::endl;
                                return false;
                            }
                            for (int j = 0; j < 8; ++j) {
                                uint8_t bits = data[dataOffset++];
                                for (int i = 0; i < 8; ++i) {
                                    block[j * 8 + i] = (bits & (1 << (7 - i))) ? p1 : p0;
                                }
                            }
                        } else {
                            if (dataOffset + 2 > data.size()) {
                                std::cerr << " (pattern 2 pixels, insufficient data for bits)" << std::endl;
                                return false;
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
                    case 0x08: { // Pattern with 2 pixels per quadrant
                        if (dataOffset + 2 > data.size()) {
                            std::cerr << " (pattern 2x2 quad, insufficient data)" << std::endl;
                            return false;
                        }
                        uint8_t p0 = data[dataOffset++];
                        uint8_t p1 = data[dataOffset++];
                        if (p0 <= p1) {
                            if (dataOffset + 6 > data.size()) {
                                std::cerr << " (pattern 2x2 quad, insufficient data for quads)" << std::endl;
                                return false;
                            }
                            for (int quad = 0; quad < 4; ++quad) {
                                uint8_t p2 = data[dataOffset++];
                                uint8_t p3 = data[dataOffset++];
                                uint16_t bits = *reinterpret_cast<const uint16_t*>(&data[dataOffset]);
                                dataOffset += 2;
                                for (int j = 0; j < 4; ++j) {
                                    for (int i = 0; i < 4; ++i) {
                                        int bit_idx = j * 4 + i;
                                        uint8_t val = (bits & (1 << (15 - bit_idx))) ? p3 : p2;
                                        int dest_x = (quad % 2) * 4 + i;
                                        int dest_y = (quad / 2) * 4 + j;
                                        block[dest_y * 8 + dest_x] = val;
                                    }
                                }
                            }
                        } else {
                            if (dataOffset + 10 > data.size()) {
                                std::cerr << " (pattern 2x2 quad, insufficient data for split)" << std::endl;
                                return false;
                            }
                            uint16_t bits_left[3];
                            for (int i = 0; i < 3; ++i) bits_left[i] = *reinterpret_cast<const uint16_t*>(&data[dataOffset + i * 2]);
                            dataOffset += 6;
                            uint8_t p2 = data[dataOffset++];
                            uint8_t p3 = data[dataOffset++];
                            uint16_t bits_right[2];
                            for (int i = 0; i < 2; ++i) bits_right[i] = *reinterpret_cast<const uint16_t*>(&data[dataOffset + i * 2]);
                            dataOffset += 4;
                            if (p2 <= p3) { // Left/right split
                                for (int j = 0; j < 8; ++j) {
                                    for (int i = 0; i < 4; ++i) {
                                        int bit_idx = j * 4 + i;
                                        block[j * 8 + i] = (bits_left[bit_idx / 16] & (1 << (15 - (bit_idx % 16)))) ? p1 : p0;
                                        block[j * 8 + (i + 4)] = (bits_right[bit_idx / 16] & (1 << (15 - (bit_idx % 16)))) ? p3 : p2;
                                    }
                                }
                            } else { // Top/bottom split
                                for (int j = 0; j < 4; ++j) {
                                    for (int i = 0; i < 8; ++i) {
                                        int bit_idx = j * 8 + i;
                                        block[j * 8 + i] = (bits_left[bit_idx / 16] & (1 << (15 - (bit_idx % 16)))) ? p1 : p0;
                                        block[(j + 4) * 8 + i] = (bits_right[bit_idx / 16] & (1 << (15 - (bit_idx % 16)))) ? p3 : p2;
                                    }
                                }
                            }
                        }
                        copyBlockToBuffer(x, y, block);
                        std::cout << " (pattern 2x2 quad, used " << (dataOffset - blockStartOffset) << " bytes)" << std::endl;
                        break;
                    }
                    case 0x09: { // Pattern with 4 pixels
                        if (dataOffset + 4 > data.size()) {
                            std::cerr << " (pattern 4 pixels, insufficient data)" << std::endl;
                            return false;
                        }
                        uint8_t pixels[4];
                        for (int i = 0; i < 4; ++i) pixels[i] = data[dataOffset++];
                        if (pixels[0] <= pixels[1] && pixels[2] <= pixels[3]) {
                            if (dataOffset + 16 > data.size()) {
                                std::cerr << " (pattern 4 pixels, insufficient data for bits)" << std::endl;
                                return false;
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
                                std::cerr << " (pattern 4 pixels, insufficient data for bits)" << std::endl;
                                return false;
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
                                std::cerr << " (pattern 4 pixels, insufficient data for bits)" << std::endl;
                                return false;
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
                                std::cerr << " (pattern 4 pixels, insufficient data for bits)" << std::endl;
                                return false;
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
                    case 0x0A: { // Pattern with 4 pixels per quadrant
                        if (dataOffset + 4 > data.size()) {
                            std::cerr << " (pattern 4x4 quad, insufficient data)" << std::endl;
                            return false;
                        }
                        uint8_t pixels[4];
                        for (int i = 0; i < 4; ++i) pixels[i] = data[dataOffset++];
                        if (pixels[0] <= pixels[1]) {
                            if (dataOffset + 16 > data.size()) {
                                std::cerr << " (pattern 4x4 quad, insufficient data for quads)" << std::endl;
                                return false;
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
                                std::cerr << " (pattern 4x4 quad, insufficient data for split)" << std::endl;
                                return false;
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
                    case 0x0B: { // Raw 64 bytes
                        if (dataOffset + 64 > data.size()) {
                            std::cerr << " (raw 64, insufficient data)" << std::endl;
                            return false;
                        }
                        std::copy(data.data() + dataOffset, data.data() + dataOffset + 64, block);
                        dataOffset += 64;
                        copyBlockToBuffer(x, y, block);
                        std::cout << " (raw 64, used " << (dataOffset - blockStartOffset) << " bytes)" << std::endl;
                        break;
                    }
                    case 0x0C: { // Raw 16 bytes (2x2 blocks)
                        if (dataOffset + 16 > data.size()) {
                            std::cerr << " (raw 16, insufficient data)" << std::endl;
                            return false;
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
                    case 0x0D: { // Raw 4 bytes (4x4 blocks)
                        if (dataOffset + 4 > data.size()) {
                            std::cerr << " (raw 4, insufficient data)" << std::endl;
                            return false;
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
                    case 0x0E: { // Solid color
                        if (dataOffset + 1 > data.size()) {
                            std::cerr << " (solid, insufficient data)" << std::endl;
                            return false;
                        }
                        uint8_t pixel = data[dataOffset++];
                        std::fill_n(block, 64, pixel);
                        copyBlockToBuffer(x, y, block);
                        std::cout << " (solid, used " << (dataOffset - blockStartOffset) << " bytes)" << std::endl;
                        break;
                    }
                    case 0x0F: { // Checkerboard
                        if (dataOffset + 2 > data.size()) {
                            std::cerr << " (checkerboard, insufficient data)" << std::endl;
                            return false;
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
                    default:
                        std::cerr << " (unknown encoding)" << std::endl;
                        return false;
                }
            }
        }
        std::cout << "Frame " << frameCount << " decoded, used " << (dataOffset - frameStartOffset) << " bytes" << std::endl;
        ++frameCount;
        // Swap buffers for next frame
        std::swap(videoBuffer, prevVideoBuffer);
    }

    if (dataOffset != data.size()) {
        std::cerr << "handleOpcodeVideoData: Data stream mismatch, used " << dataOffset << " bytes, expected " << data.size() << std::endl;
        return false;
    }
    std::cout << "Video frames decoded: " << frameCount << std::endl;
    return true;
}

bool MVEParser::handleOpcodeUnknown13(uint8_t version, const std::vector<uint8_t>& data) {
    if (data.size() != 0x84) std::cerr << "Unexpected size for 0x13: " << data.size() << std::endl;
    return true;
}

bool MVEParser::handleOpcodeUnknown15(uint8_t version, const std::vector<uint8_t>& data) {
    if (data.size() != 4) std::cerr << "Unexpected size for 0x15: " << data.size() << std::endl;
    return true;
}

bool MVEParser::processChunkInitializeAudio(const std::vector<uint8_t>& data) {
    audioBuffer.clear();
    std::cout << "Processing audio init chunk" << std::endl;
    return processChunkData(data);
}

bool MVEParser::processChunkAudioOnly(const std::vector<uint8_t>& data) {
    std::cout << "Processing audio only chunk" << std::endl;
    return processChunkData(data);
}

bool MVEParser::processChunkInitializeVideo(const std::vector<uint8_t>& data) {
    videoBuffer.clear();
    prevVideoBuffer.clear();
    std::fill(palette.begin(), palette.end(), 0);
    std::cout << "Processing video init chunk" << std::endl;
    return processChunkData(data);
}

bool MVEParser::processChunkVideo(const std::vector<uint8_t>& data) {
    if (width == 0 || height == 0) return false;
    std::cout << "Processing video chunk" << std::endl;
    return processChunkData(data);
}

bool MVEParser::processChunkShutdown(const std::vector<uint8_t>& data) {
    std::cout << "Processing shutdown chunk" << std::endl;
    return processChunkData(data);
}

bool MVEParser::processChunkEnd(const std::vector<uint8_t>& data) {
    if (!data.empty()) return false;
    std::cout << "End chunk" << std::endl;
    return true;
}

const std::vector<uint8_t>& MVEParser::getVideoBuffer() const { return videoBuffer; }
const std::vector<uint8_t>& MVEParser::getAudioBuffer() const { return audioBuffer; }
const std::array<uint8_t, 256 * 3>& MVEParser::getPalette() const { return palette; }