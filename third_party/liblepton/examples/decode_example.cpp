#include "liblepton.h"

#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>

static std::vector<uint8_t> read_file(const char* path) {
    std::ifstream file(path, std::ios::binary);
    return std::vector<uint8_t>(
        std::istreambuf_iterator<char>(file),
        std::istreambuf_iterator<char>());
}

static bool write_file(const char* path, const uint8_t* data, int size) {
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(data), size);
    return file.good();
}

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: decode_example input.lep output.jpg\n";
        return 1;
    }

    std::vector<uint8_t> lep = read_file(argv[1]);
    if (lep.empty()) {
        std::cerr << "failed to read input file\n";
        return 1;
    }

    uint8_t* jpeg_data = nullptr;
    int jpeg_size = 0;

    bool ok = decode_lepton(
        lep.data(),
        lep.size(),
        &jpeg_data,
        &jpeg_size);

    if (!ok) {
        std::cerr << "decode failed\n";
        return 1;
    }

    bool written = write_file(argv[2], jpeg_data, jpeg_size);
    free_lepton_buffer(jpeg_data, jpeg_size);

    if (!written) {
        std::cerr << "failed to write output file\n";
        return 1;
    }

    return 0;
}
