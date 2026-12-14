#include "GP0.hpp"
#include "GPU.hpp"
#include <iostream>

namespace nova::ps1::gpu {

void ExecuteGP0(GPU& gpu, uint32_t value) {
    uint32_t command = (value >> 24) & 0xFF;
    static bool reported[256]{};
    if (!reported[command] && command != 0x00 && command != 0x01) {
        std::cerr << "[GPU] Unsupported GP0 command: 0x" << std::hex << command << std::dec << std::endl;
        reported[command] = true;
    }
    (void)gpu;
}

}