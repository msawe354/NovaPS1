#include "ExeLoader.hpp"
#include "../Bus/Bus.hpp"
#include <algorithm>
#include <array>
#include <fstream>
#include <iostream>

namespace nova::ps1 {

bool ExeLoader::Load(const std::vector<uint8_t>& data, Bus& bus, Info* info) {
    static constexpr std::array<uint8_t, 8> magic = {'P', 'S', '-', 'X', ' ', 'E', 'X', 'E'};
    if (data.size() < 0x800 || !std::equal(magic.begin(), magic.end(), data.begin())) {
        std::cerr << "[ExeLoader] Invalid or truncated PS-X EXE header" << std::endl;
        return false;
    }

    auto read32 = [&data](size_t offset) {
        return static_cast<uint32_t>(data[offset]) |
            (static_cast<uint32_t>(data[offset + 1]) << 8) |
            (static_cast<uint32_t>(data[offset + 2]) << 16) |
            (static_cast<uint32_t>(data[offset + 3]) << 24);
    };
    Info executable{read32(0x10), read32(0x14), read32(0x18), read32(0x1C),
                    read32(0x30), read32(0x34)};
    uint32_t physical = bus.ResolveAddress(executable.loadAddress);
    if (executable.loadSize > data.size() - 0x800 || physical >= 0x00800000 ||
        executable.loadSize > 0x200000u - (physical & 0x1FFFFF) || bus.IsCacheIsolated()) {
        std::cerr << "[ExeLoader] Invalid payload size, RAM destination, or isolated cache" << std::endl;
        return false;
    }
    for (uint32_t i = 0; i < executable.loadSize; ++i)
        bus.Write8(executable.loadAddress + i, data[0x800 + i]);
    if (info) *info = executable;
    return true;
}

bool ExeLoader::LoadFromFile(const std::string& path, Bus& bus, Info* info) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        std::cerr << "[ExeLoader] Cannot open: " << path << std::endl;
        return false;
    }
    std::streamsize size = file.tellg();
    if (size < 0) {
        std::cerr << "[ExeLoader] Cannot determine file size: " << path << std::endl;
        return false;
    }
    file.seekg(0, std::ios::beg);
    std::vector<uint8_t> data(static_cast<size_t>(size));
    if (!file.read(reinterpret_cast<char*>(data.data()), size)) {
        std::cerr << "[ExeLoader] Cannot read: " << path << std::endl;
        return false;
    }
    return Load(data, bus, info);
}

}
