#pragma once
#include <cstdint>
#include <vector>
#include <string>

namespace nova::ps1 {

class Bus;

class ExeLoader {
public:
    struct Info {
        uint32_t pc;
        uint32_t gp;
        uint32_t loadAddress;
        uint32_t loadSize;
        uint32_t stackBase;
        uint32_t stackOffset;
    };

    ExeLoader() = default;
    ~ExeLoader() = default;

    bool Load(const std::vector<uint8_t>& data, Bus& bus, Info* info = nullptr);
    bool LoadFromFile(const std::string& path, Bus& bus, Info* info = nullptr);
};

}