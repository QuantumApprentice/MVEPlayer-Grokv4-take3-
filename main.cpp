#include <iostream>
#include "MVEParser.h"

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "Usage: " << argv[0] << " <mve_file>" << std::endl;
        return 1;
    }

    MVEParser parser(argv[1]);
    if (!parser.isOpen() || !parser.parseHeader()) {
        std::cerr << "Failed to open or parse header of " << argv[1] << std::endl;
        return 1;
    }

    parser.parseChunks();

    return 0;
}