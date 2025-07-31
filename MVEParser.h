#ifndef MVE_PARSER_H
#define MVE_PARSER_H

#include <cstdint>
#include <fstream>
#include <vector>
#include <iostream>
#include <iomanip>
#include <optional>
#include <array>
#include <string>

// Helper function declarations
std::optional<uint16_t> readU16(std::ifstream& file);
std::optional<uint8_t> readU8(std::ifstream& file);
std::optional<uint32_t> readU32(std::ifstream& file);
std::optional<std::vector<uint8_t>> readBytes(std::ifstream& file, size_t count);

class MVEParser {
private:
    std::ifstream file;
    std::vector<uint8_t> videoBuffer;  // Current video frame buffer (paletted pixels)
    std::vector<uint8_t> prevVideoBuffer;  // Previous frame for delta coding
    std::vector<uint8_t> audioBuffer;  // Decompressed audio samples
    std::array<uint8_t, 256 * 3> palette;  // RGB palette (3 bytes per entry)
    std::vector<uint8_t> decodingMap;  // Decoding map for video blocks (packed nibbles)
    uint16_t width = 0, height = 0;  // Video dimensions
    uint32_t audioSampleRate = 0;  // Audio params
    bool audioStereo = false, audio16Bit = false, audioCompressed = false;
    uint32_t timerRate = 0;  // Timer for FPS

    // Helper to copy 8x8 block to videoBuffer at (x, y)
    void copyBlockToBuffer(uint16_t x, uint16_t y, const uint8_t* blockData);

    bool processOpcode(uint16_t opcodeLength, uint8_t opcodeType, uint8_t version, const std::vector<uint8_t>& opcodeData);
    bool handleOpcodeEndOfStream(uint8_t version, const std::vector<uint8_t>& data);
    bool handleOpcodeEndOfChunk(uint8_t version, const std::vector<uint8_t>& data);
    bool handleOpcodeCreateTimer(uint8_t version, const std::vector<uint8_t>& data);
    bool handleOpcodeInitAudioBuffers(uint8_t version, const std::vector<uint8_t>& data);
    bool handleOpcodeStartStopAudio(uint8_t version, const std::vector<uint8_t>& data);
    bool handleOpcodeInitVideoBuffers(uint8_t version, const std::vector<uint8_t>& data);
    bool handleOpcodeUnknown06(uint8_t version, const std::vector<uint8_t>& data);
    bool handleOpcodeSendBufferToDisplay(uint8_t version, const std::vector<uint8_t>& data);
    bool handleOpcodeAudioFrameData(uint8_t version, const std::vector<uint8_t>& data);
    bool handleOpcodeAudioFrameSilence(uint8_t version, const std::vector<uint8_t>& data);
    bool handleOpcodeInitVideoMode(uint8_t version, const std::vector<uint8_t>& data);
    bool handleOpcodeCreateGradient(uint8_t version, const std::vector<uint8_t>& data);
    bool handleOpcodeSetPalette(uint8_t version, const std::vector<uint8_t>& data);
    bool handleOpcodeSetPaletteCompressed(uint8_t version, const std::vector<uint8_t>& data);
    bool handleOpcodeUnknown0E(uint8_t version, const std::vector<uint8_t>& data);
    bool handleOpcodeSetDecodingMap(uint8_t version, const std::vector<uint8_t>& data);
    bool handleOpcodeUnknown10(uint8_t version, const std::vector<uint8_t>& data);
    bool handleOpcodeVideoData(uint8_t version, const std::vector<uint8_t>& data);
    bool handleOpcodeUnknown13(uint8_t version, const std::vector<uint8_t>& data);
    bool handleOpcodeUnknown15(uint8_t version, const std::vector<uint8_t>& data);
    bool processChunkData(const std::vector<uint8_t>& chunkData);

public:
    MVEParser(const std::string& filename);
    bool isOpen() const;
    bool parseHeader();
    void parseChunks();
    bool processChunkInitializeAudio(const std::vector<uint8_t>& data);
    bool processChunkAudioOnly(const std::vector<uint8_t>& data);
    bool processChunkInitializeVideo(const std::vector<uint8_t>& data);
    bool processChunkVideo(const std::vector<uint8_t>& data);
    bool processChunkShutdown(const std::vector<uint8_t>& data);
    bool processChunkEnd(const std::vector<uint8_t>& data);
    const std::vector<uint8_t>& getVideoBuffer() const;
    const std::vector<uint8_t>& getAudioBuffer() const;
    const std::array<uint8_t, 256 * 3>& getPalette() const;
};

#endif // MVE_PARSER_H