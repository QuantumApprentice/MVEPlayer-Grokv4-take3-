#include "MVEParser.h"

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "Usage: " << argv[0] << " <mve_file>" << std::endl;
        return 1;
    }
    MVEParser parser(argv[1]);
    if (!parser.parseHeader()) {
        std::cerr << "Invalid header" << std::endl;
        return 1;
    }
    parser.parseChunks();
    // For testing: Check buffers, etc.
    return 0;
}