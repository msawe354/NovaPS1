#pragma once
#include "../Bus/IBusDevice.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace nova::ps1 {

class MDEC : public IBusDevice {
public:
    void Reset();
    uint32_t Read(uint32_t offset, unsigned size) override;
    void Write(uint32_t offset, uint32_t value, unsigned size) override;
    bool CanReadWords(uint64_t count) const;

private:
    void WriteData(uint32_t value);
    void CompleteCommand();
    void Decode();

    std::array<uint8_t, 64> _luma{};
    std::array<uint8_t, 64> _chroma{};
    std::array<int16_t, 64> _scale{};
    std::vector<uint32_t> _input;
    std::vector<uint8_t> _output;
    size_t _outputPosition = 0;
    uint32_t _command = 0;
    uint32_t _remaining = 0;
    uint32_t _control = 0;
    bool _hasLuma = false;
    bool _hasChroma = false;
    bool _hasScale = false;
};

}
