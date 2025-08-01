#include "MVEParser.h"
#include "MVEVideoDecoder.h"
#include <iostream>
#include <iomanip>
#include <cstring>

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

MVEParser::MVEParser(const std::string& filename) : file(filename, std::ios::binary), frameDelayMs(66), frameNumber(0) {
    file.seekg(0, std::ios::beg);
    if (SDL_Init(SDL_INIT_VIDEO) < 0) {
        std::cerr << "SDL_Init failed: " << SDL_GetError() << std::endl;
        // Continue without display
    }
    for (int i = 0; i < 256; ++i) {
        sdlColors[i].r = sdlColors[i].g = sdlColors[i].b = 0;
        sdlColors[i].a = 255;
    }
}

MVEParser::~MVEParser() {
    if (texture) SDL_DestroyTexture(texture);
    if (renderer) SDL_DestroyRenderer(renderer);
    if (window) SDL_DestroyWindow(window);
    SDL_Quit();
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
    while (file.good() && !file.eof()) {
        std::streampos chunkStartPos = file.tellg();
        auto optChunkLen = readU16(file);
        if (!optChunkLen) {
            if (file.eof()) {
                std::cout << "parseChunks: Reached end of file at position " << chunkStartPos << std::endl;
            } else {
                std::cerr << "parseChunks: Failed to read chunk length at position " << chunkStartPos << std::endl;
            }
            break;
        }
        uint16_t chunkLen = *optChunkLen;

        auto optChunkType = readU16(file);
        if (!optChunkType) {
            std::cerr << "parseChunks: Failed to read chunk type at position " << file.tellg() << std::endl;
            break;
        }
        uint16_t chunkType = *optChunkType;

        std::cout << "Processing chunk type 0x" << std::hex << chunkType << ", length " << std::dec << chunkLen << " at position " << chunkStartPos << std::endl;

        auto optChunkData = readBytes(file, chunkLen);
        if (!optChunkData) {
            std::cerr << "parseChunks: Incomplete chunk data, expected " << chunkLen << " bytes at position " << file.tellg() << std::endl;
            break;
        }
        std::vector<uint8_t> chunkData = std::move(*optChunkData);
        if (chunkData.size() != chunkLen) {
            std::cerr << "parseChunks: Chunk data size mismatch, expected " << chunkLen << ", got " << chunkData.size() << std::endl;
            break;
        }

        bool success = false;
        switch (chunkType) {
            case 0x0000: success = processChunkInitializeAudio(chunkData); break;
            case 0x0001: success = processChunkAudioOnly(chunkData); break;
            case 0x0002: success = processChunkInitializeVideo(chunkData); break;
            case 0x0003: success = processChunkVideo(chunkData); break;
            case 0x0004: success = processChunkShutdown(chunkData); break;
            case 0x0005:
                success = processChunkEnd(chunkData);
                if (success) {
                    std::cout << "parseChunks: End chunk encountered, stopping parsing" << std::endl;
                    return; // Explicitly stop after end chunk
                }
                break;
            default:
                std::cerr << "Unknown chunk type: 0x" << std::hex << chunkType << " at position " << chunkStartPos << ", skipping" << std::endl;
                continue; // Skip unknown chunks
        }
        if (!success) {
            std::cerr << "Failed processing chunk 0x" << std::hex << chunkType << " at position " << chunkStartPos << ", continuing to next chunk" << std::endl;
            continue; // Continue to next chunk on failure
        }
        std::cout << "Chunk 0x" << std::hex << chunkType << " processed successfully at position " << chunkStartPos << std::endl;
    }
    if (file.eof()) {
        std::cout << "parseChunks: Parsing completed, reached end of file" << std::endl;
    } else if (!file.good()) {
        std::cerr << "parseChunks: File stream error at position " << file.tellg() << std::endl;
    }
}

bool MVEParser::processChunkData(const std::vector<uint8_t>& chunkData) {
    size_t offset = 0;
    size_t totalConsumed = 0;
    while (offset < chunkData.size()) {
        if (offset + 4 > chunkData.size()) {
            std::cerr << "processChunkData: Insufficient data for opcode header at offset " << offset << ", chunk size " << chunkData.size() << std::endl;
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
        std::cout << "Processing opcode 0x" << std::hex << static_cast<int>(opType) << ", version " << static_cast<int>(opVer) << ", data length " << std::dec << dataLen << ", offset " << offset << std::endl;
        if (!processOpcode(dataLen + 4, opType, opVer, opData)) {
            std::cerr << "processChunkData: Failed to process opcode 0x" << std::hex << static_cast<int>(opType) << " at offset " << offset << std::endl;
            return false;
        }
        offset += 4 + dataLen;
        totalConsumed += 4 + dataLen;
    }
    if (offset != chunkData.size()) {
        std::cerr << "processChunkData: Chunk data size mismatch, consumed " << totalConsumed << " bytes, expected " << chunkData.size() << std::endl;
        return false;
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
        case 0x0F: return videoDecoder ? videoDecoder->handleOpcodeSetDecodingMap(version, opcodeData) : false;
        case 0x10: return handleOpcodeUnknown10(version, opcodeData);
        case 0x11: return videoDecoder ? videoDecoder->handleOpcodeVideoData(version, opcodeData) : false;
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
    uint32_t timerRate = *reinterpret_cast<const uint32_t*>(data.data());
    uint16_t timerSubdiv = *reinterpret_cast<const uint16_t*>(data.data() + 4);
    frameDelayMs = (timerRate * timerSubdiv) / 1000; // us to ms
    std::cout << "Timer created: rate=" << timerRate << ", subdiv=" << timerSubdiv << ", delay_ms=" << frameDelayMs << std::endl;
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
        uint32_t bufLen = *reinterpret_cast<const uint32_t*>(data.data() + 6);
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
    uint16_t count = 1;
    bool true_color = false;
    if (version == 0) {
        if (data.size() != 4) return false;
        width = *reinterpret_cast<const uint16_t*>(data.data());
        height = *reinterpret_cast<const uint16_t*>(data.data() + 2);
    } else if (version == 1) {
        if (data.size() != 6) return false;
        width = *reinterpret_cast<const uint16_t*>(data.data());
        height = *reinterpret_cast<const uint16_t*>(data.data() + 2);
        count = *reinterpret_cast<const uint16_t*>(data.data() + 4);
    } else if (version == 2) {
        if (data.size() != 8) return false;
        width = *reinterpret_cast<const uint16_t*>(data.data());
        height = *reinterpret_cast<const uint16_t*>(data.data() + 2);
        count = *reinterpret_cast<const uint16_t*>(data.data() + 4);
        true_color = *reinterpret_cast<const uint16_t*>(data.data() + 6) != 0;
    } else {
        return false;
    }
    width  *= 8;
    height *= 8;
    std::cout << "Raw video init: width=" << width << ", height=" << height << ", count=" << count << ", true-color=" << true_color << std::endl;
    videoBuffer.resize(width * height * count);
    prevVideoBuffer.resize(width * height * count);
    std::fill(videoBuffer.begin(), videoBuffer.end(), 0);
    std::fill(prevVideoBuffer.begin(), prevVideoBuffer.end(), 0);
    videoDecoder = std::make_unique<MVEVideoDecoder>(videoBuffer, prevVideoBuffer, decodingMap, width, height);
    std::cout << "Video buffers init: " << width << "x" << height << ", count=" << count << ", true-color=" << true_color << std::endl;

    if (!window) {
        window = SDL_CreateWindow("MVE Player", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, width, height, SDL_WINDOW_RESIZABLE);
        if (!window) {
            std::cerr << "SDL_CreateWindow failed: " << SDL_GetError() << std::endl;
            return true;
        }
        renderer = SDL_CreateRenderer(window, -1, 0);
        if (!renderer) {
            std::cerr << "SDL_CreateRenderer failed: " << SDL_GetError() << std::endl;
            return true;
        }
        SDL_RenderSetLogicalSize(renderer, width, height);
        texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_STREAMING, width, height);
        if (!texture) {
            std::cerr << "SDL_CreateTexture failed: " << SDL_GetError() << std::endl;
            return true;
        }
    }

    return true;
}

bool MVEParser::handleOpcodeUnknown06(uint8_t version, const std::vector<uint8_t>& data) {
    std::cout << "Unknown opcode 0x06, data size: " << data.size() << std::endl;
    return true;
}

bool MVEParser::handleOpcodeSendBufferToDisplay(uint8_t version, const std::vector<uint8_t>& data) {
    uint16_t palStart, palCount;
    uint16_t unknown = 0;
    if (version == 0) {
        if (data.size() != 4) return false;
        palStart = *reinterpret_cast<const uint16_t*>(data.data());
        palCount = *reinterpret_cast<const uint16_t*>(data.data() + 2);
    } else if (version == 1) {
        if (data.size() != 6) return false;
        palStart = *reinterpret_cast<const uint16_t*>(data.data());
        palCount = *reinterpret_cast<const uint16_t*>(data.data() + 2);
        unknown = *reinterpret_cast<const uint16_t*>(data.data() + 4);
    } else {
        return false;
    }

    std::swap(videoBuffer, prevVideoBuffer);
    std::cout << "Send to display: palette " << palStart << "--" << (palStart + palCount - 1) << std::endl;

    // Debug: Check if buffer is all zero
    bool allZero = true;
    for (auto pixel : prevVideoBuffer) {
        if (pixel != 0) {
            allZero = false;
            break;
        }
    }
    if (allZero) {
        std::cout << "Warning: Display buffer is all index 0" << std::endl;
    }

    if (texture && renderer && window) {
        // Lock texture
        void* pixels;
        int pitch;
        if (SDL_LockTexture(texture, nullptr, &pixels, &pitch) == 0) {
            for (uint16_t y = 0; y < height; ++y) {
                uint32_t* rowPixels = static_cast<uint32_t*>(static_cast<void*>(static_cast<char*>(pixels) + y * pitch));
                for (uint16_t x = 0; x < width; ++x) {
                    uint8_t index = prevVideoBuffer[y * width + x];
                    SDL_Color color = sdlColors[index];
                    rowPixels[x] = (color.r << 24) | (color.g << 16) | (color.b << 8) | color.a;
                }
            }
            SDL_UnlockTexture(texture);
        } else {
            std::cerr << "SDL_LockTexture failed: " << SDL_GetError() << std::endl;
        }

        // Render
        SDL_RenderClear(renderer);
        SDL_RenderCopy(renderer, texture, nullptr, nullptr);
        SDL_RenderPresent(renderer);

        // Delay for frame rate
        SDL_Delay(frameDelayMs);

        // Handle events (quit)
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT || (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE)) {
                std::cout << "User quit requested" << std::endl;
                // Could set a flag to stop parsing, but for now, continue
            }
        }

        std::cout << "Displayed frame " << frameNumber++ << std::endl;
    }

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
    uint16_t flags = *reinterpret_cast<const uint16_t*>(data.data() + 4);
    std::cout << "Video mode: " << xRes << "x" << yRes << ", flags=0x" << std::hex << flags << std::dec << std::endl;
    return true;
}

bool MVEParser::handleOpcodeCreateGradient(uint8_t version, const std::vector<uint8_t>& data) {
    if (data.size() != 6) return false;
    uint8_t baseRB = data[0], numR_RB = data[1], numB_RB = data[2];
    uint8_t baseRG = data[3], numR_RG = data[4], numG_RG = data[5];
    if (numR_RB * numB_RB > 0) {
        int idx = baseRB;
        for (int r = 0; r < numR_RB; ++r) {
            uint8_t red = (63 * r) / (numR_RB - 1);
            for (int b = 0; b < numB_RB; ++b) {
                uint8_t blue = (39 * b) / (numB_RB - 1);
                palette[idx * 3 + 0] = red;
                palette[idx * 3 + 1] = 0;
                palette[idx * 3 + 2] = blue;
                sdlColors[idx].r = red * 4;
                sdlColors[idx].g = 0;
                sdlColors[idx].b = blue * 4;
                sdlColors[idx].a = 255;
                ++idx;
            }
        }
    }
    if (numR_RG * numG_RG > 0) {
        int idx = baseRG;
        for (int r = 0; r < numR_RG; ++r) {
            uint8_t red = (63 * r) / (numR_RG - 1);
            for (int g = 0; g < numG_RG; ++g) {
                uint8_t green = (39 * g) / (numG_RG - 1);
                palette[idx * 3 + 0] = red;
                palette[idx * 3 + 1] = green;
                palette[idx * 3 + 2] = 0;
                sdlColors[idx].r = red * 4;
                sdlColors[idx].g = green * 4;
                sdlColors[idx].b = 0;
                sdlColors[idx].a = 255;
                ++idx;
            }
        }
    }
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
    for (uint16_t i = 0; i < palCount; ++i) {
        size_t idx = palStart + i;
        sdlColors[idx].r = palette[idx * 3 + 0] * 4;
        sdlColors[idx].g = palette[idx * 3 + 1] * 4;
        sdlColors[idx].b = palette[idx * 3 + 2] * 4;
        sdlColors[idx].a = 255;
    }
    std::cout << "Palette set: start=" << palStart << ", count=" << palCount;
    if (palCount > 0) {
        std::cout << ", example entry " << palStart << ": R=" << static_cast<int>(palette[palStart * 3]) << " G=" << static_cast<int>(palette[palStart * 3 + 1]) << " B=" << static_cast<int>(palette[palStart * 3 + 2]);
    }
    std::cout << std::endl;
    return true;
}

bool MVEParser::handleOpcodeSetPaletteCompressed(uint8_t version, const std::vector<uint8_t>& data) {
    size_t offset = 0;
    bool updated = false;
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
                sdlColors[idx].r = palette[idx * 3 + 0] * 4;
                sdlColors[idx].g = palette[idx * 3 + 1] * 4;
                sdlColors[idx].b = palette[idx * 3 + 2] * 4;
                sdlColors[idx].a = 255;
                updated = true;
            }
        }
    }
    std::cout << "Compressed palette set";
    if (updated) {
        std::cout << ", example entry 0: R=" << static_cast<int>(palette[0]) << " G=" << static_cast<int>(palette[1]) << " B=" << static_cast<int>(palette[2]);
    }
    std::cout << std::endl;
    return true;
}

bool MVEParser::handleOpcodeUnknown0E(uint8_t version, const std::vector<uint8_t>& data) {
    std::cout << "Unknown opcode 0x0E, data size: " << data.size() << std::endl;
    return true;
}

bool MVEParser::handleOpcodeUnknown10(uint8_t version, const std::vector<uint8_t>& data) {
    std::cout << "Unknown opcode 0x10 (alt video), size: " << data.size() << std::endl;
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