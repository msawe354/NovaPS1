#include "MDEC.hpp"
#include <algorithm>
#include <iostream>

namespace nova::ps1 {

void MDEC::Reset() {
    _luma.fill(0);
    _chroma.fill(0);
    _scale.fill(0);
    _input.clear();
    _output.clear();
    _outputPosition = 0;
    _command = _remaining = _control = 0;
    _hasLuma = _hasChroma = _hasScale = false;
}

bool MDEC::CanReadWords(uint64_t count) const {
    return count <= (_output.size() - _outputPosition) / 4;
}

uint32_t MDEC::Read(uint32_t offset, unsigned size) {
    if (size != 4) {
        std::cerr << "[MDEC] Unsupported register read size" << std::endl;
        return 0;
    }
    if ((offset & 4) != 0) {
        uint32_t status = ((_command >> 25) & 15) << 23;
        if (!CanReadWords(1)) status |= 0x80000000u;
        if (_remaining) status |= 0x20000000u;
        if ((_control & 0x40000000u) && _remaining) status |= 0x10000000u;
        if ((_control & 0x20000000u) && CanReadWords(1)) status |= 0x08000000u;
        status |= 4u << 16;
        status |= _remaining ? (_remaining - 1) & 0xFFFF : 0xFFFF;
        return status;
    }
    if (!CanReadWords(1)) {
        std::cerr << "[MDEC] Output FIFO is empty" << std::endl;
        return 0;
    }
    uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i)
        value |= static_cast<uint32_t>(_output[_outputPosition++]) << (8 * i);
    return value;
}

void MDEC::Write(uint32_t offset, uint32_t value, unsigned size) {
    if (size != 4) {
        std::cerr << "[MDEC] Unsupported register write size" << std::endl;
        return;
    }
    if ((offset & 4) == 0) {
        WriteData(value);
        return;
    }
    if (value & 0x80000000u) {
        _input.clear();
        _output.clear();
        _outputPosition = 0;
        _command = _remaining = 0;
    }
    _control = value & 0x60000000u;
}

void MDEC::WriteData(uint32_t value) {
    if (_remaining) {
        _input.push_back(value);
        if (--_remaining == 0) CompleteCommand();
        return;
    }
    _command = value;
    _input.clear();
    switch (value >> 29) {
        case 1:
            _remaining = value & 0xFFFF;
            _output.clear();
            _outputPosition = 0;
            if (!_remaining) std::cerr << "[MDEC] Empty decode command" << std::endl;
            break;
        case 2:
            _remaining = (value & 1) ? 32 : 16;
            break;
        case 3:
            _remaining = 32;
            break;
        default:
            std::cerr << "[MDEC] Unsupported command: 0x" << std::hex << value << std::dec << std::endl;
            break;
    }
}

void MDEC::CompleteCommand() {
    switch (_command >> 29) {
        case 1:
            Decode();
            break;
        case 2:
            for (size_t i = 0; i < 64; ++i)
                _luma[i] = static_cast<uint8_t>(_input[i / 4] >> ((i % 4) * 8));
            _hasLuma = true;
            if (_command & 1) {
                for (size_t i = 0; i < 64; ++i)
                    _chroma[i] = static_cast<uint8_t>(_input[16 + i / 4] >> ((i % 4) * 8));
                _hasChroma = true;
            }
            break;
        case 3:
            for (size_t i = 0; i < 64; ++i)
                _scale[i] = static_cast<int16_t>(_input[i / 2] >> ((i % 2) * 16));
            _hasScale = true;
            break;
    }
    _input.clear();
}

void MDEC::Decode() {
    const unsigned depth = (_command >> 27) & 3;
    if (!_hasLuma || !_hasScale || (depth >= 2 && !_hasChroma)) {
        std::cerr << "[MDEC] Decode requires quantization and scale tables" << std::endl;
        return;
    }
    static constexpr unsigned zigzag[64] = {
        0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,
        12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,
        35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,
        58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63
    };
    auto signed10 = [](uint16_t value) {
        int32_t n = value & 0x3FF;
        return n & 0x200 ? n - 0x400 : n;
    };
    size_t cursor = 0;
    const size_t total = _input.size() * 2;
    auto next = [&]() {
        uint16_t value = static_cast<uint16_t>(_input[cursor / 2] >> ((cursor % 2) * 16));
        ++cursor;
        return value;
    };
    auto block = [&](std::array<int32_t, 64>& result, const std::array<uint8_t, 64>& quant) {
        std::array<int32_t, 64> coeff{};
        uint16_t code = 0xFE00;
        while (cursor < total && code == 0xFE00) code = next();
        if (code == 0xFE00) return false;
        unsigned scale = code >> 10;
        unsigned index = 0;
        int32_t value = scale ? signed10(code) * quant[0] : signed10(code) * 2;
        coeff[0] = std::clamp(value, -1024, 1023);
        while (cursor < total) {
            code = next();
            index += (code >> 10) + 1;
            if (index >= 64) break;
            value = scale ? (signed10(code) * quant[index] * static_cast<int>(scale) + 4) / 8
                          : signed10(code) * 2;
            coeff[scale ? zigzag[index] : index] = std::clamp(value, -1024, 1023);
        }
        std::array<int32_t, 64> scratch{};
        for (unsigned pass = 0; pass < 2; ++pass) {
            for (unsigned y = 0; y < 8; ++y) {
                for (unsigned x = 0; x < 8; ++x) {
                    int64_t sum = 0;
                    for (unsigned z = 0; z < 8; ++z)
                        sum += static_cast<int64_t>(coeff[y + z * 8]) * (_scale[x + z * 8] >> 3);
                    scratch[x + y * 8] = static_cast<int32_t>((sum + 0xFFF) >> 13);
                }
            }
            coeff.swap(scratch);
        }
        result = coeff;
        return true;
    };
    auto channel = [this](int value) {
        value = std::clamp(value, -128, 127);
        return static_cast<uint8_t>(value + ((_command & (1u << 26)) ? 0 : 128));
    };
    while (cursor < total) {
        std::array<std::array<int32_t, 64>, 6> blocks{};
        unsigned count = depth >= 2 ? 6 : 1;
        bool complete = true;
        for (unsigned i = 0; i < count; ++i) {
            if (!block(blocks[i], depth >= 2 && i < 2 ? _chroma : _luma)) {
                complete = false;
                break;
            }
        }
        if (!complete) break;
        if (depth < 2) {
            for (unsigned i = 0; i < 64; ++i) {
                uint8_t y = channel(blocks[0][i]);
                if (depth == 1) _output.push_back(y);
                else if (i & 1) _output.back() |= y & 0xF0;
                else _output.push_back(y >> 4);
            }
            continue;
        }
        for (unsigned y = 0; y < 16; ++y) {
            for (unsigned x = 0; x < 16; ++x) {
                unsigned chroma = (y / 2) * 8 + x / 2;
                int cr = blocks[0][chroma];
                int cb = blocks[1][chroma];
                int luma = blocks[2 + (y / 8) * 2 + x / 8][(y % 8) * 8 + x % 8];
                uint8_t r = channel(luma + ((359 * cr) >> 8));
                uint8_t g = channel(luma - ((88 * cb + 183 * cr) >> 8));
                uint8_t b = channel(luma + ((454 * cb) >> 8));
                if (depth == 2) {
                    _output.push_back(r);
                    _output.push_back(g);
                    _output.push_back(b);
                } else {
                    uint16_t pixel = (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10) |
                                     ((_command & (1u << 25)) ? 0x8000 : 0);
                    _output.push_back(static_cast<uint8_t>(pixel));
                    _output.push_back(static_cast<uint8_t>(pixel >> 8));
                }
            }
        }
    }
}

}
