#ifndef MVE_PARSER_H
#define MVE_PARSER_H

#include <fstream>
#include <vector>
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <sstream>
#include <iomanip>
#include <SDL2/SDL.h>

class MVEVideoDecoder;

class MVEParser {
private:
    std::ifstream file;
    std::vector<uint8_t> videoBuffer;
    std::vector<uint8_t> prevVideoBuffer;
    std::vector<uint8_t> decodingMap;
    std::array<uint8_t, 256 * 3> palette;
    std::vector<uint8_t> audioBuffer;
    uint16_t width = 0;
    uint16_t height = 0;
    uint16_t audioSampleRate = 0;
    bool audioStereo = false;
    bool audio16Bit = false;
    bool audioCompressed = false;
    uint32_t timerRate = 0;
    uint32_t frameDelayMs = 66; // Default ~15 fps
    size_t frameNumber = 0;

    std::unique_ptr<MVEVideoDecoder> videoDecoder;

    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    SDL_Texture* texture = nullptr;
    SDL_Palette* sdlPalette = nullptr;
    SDL_Color sdlColors[256];

    bool processChunkData(const std::vector<uint8_t>& chunkData);
    bool processOpcode(uint16_t opcodeLength, uint8_t opcodeType, uint8_t version, const std::vector<uint8_t>& opcodeData);

    // Opcode handlers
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
    bool handleOpcodeUnknown10(uint8_t version, const std::vector<uint8_t>& data);
    bool handleOpcodeUnknown13(uint8_t version, const std::vector<uint8_t>& data);
    bool handleOpcodeUnknown15(uint8_t version, const std::vector<uint8_t>& data);

    // Chunk processors
    bool processChunkInitializeAudio(const std::vector<uint8_t>& data);
    bool processChunkAudioOnly(const std::vector<uint8_t>& data);
    bool processChunkInitializeVideo(const std::vector<uint8_t>& data);
    bool processChunkVideo(const std::vector<uint8_t>& data);
    bool processChunkShutdown(const std::vector<uint8_t>& data);
    bool processChunkEnd(const std::vector<uint8_t>& data);

public:
    MVEParser(const std::string& filename);
    ~MVEParser();

    bool isOpen() const;
    bool parseHeader();
    void parseChunks();

    const std::vector<uint8_t>& getVideoBuffer() const;
    const std::vector<uint8_t>& getAudioBuffer() const;
    const std::array<uint8_t, 256 * 3>& getPalette() const;
};

#endif // MVE_PARSER_H