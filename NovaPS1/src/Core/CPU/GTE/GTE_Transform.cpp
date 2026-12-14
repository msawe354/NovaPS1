#include "GTE_Transform.hpp"
#include "GTE.hpp"
#include <algorithm>
#include <cstdint>
#include <limits>

namespace nova::ps1::gte {

namespace {
int64_t Clamp(int64_t value, int64_t low, int64_t high, uint32_t bit, uint32_t& flags) {
    if (value < low) {
        flags |= 1u << bit;
        return low;
    }
    if (value > high) {
        flags |= 1u << bit;
        return high;
    }
    return value;
}

uint32_t TransformVertex(GTE& gte, unsigned vertex, uint32_t opcode, uint32_t& flags) {
    int32_t matrix[9];
    for (unsigned i = 0; i < 9; ++i) {
        uint32_t value = gte.ReadControl(i / 2);
        matrix[i] = static_cast<int16_t>(value >> ((i % 2) * 16));
    }
    uint32_t xy = gte.ReadData(vertex * 2);
    int32_t vector[3] = {static_cast<int16_t>(xy), static_cast<int16_t>(xy >> 16),
                         static_cast<int16_t>(gte.ReadData(vertex * 2 + 1))};
    int32_t ir[3];
    int64_t rawZ = 0;
    for (unsigned row = 0; row < 3; ++row) {
        int64_t raw = static_cast<int64_t>(static_cast<int32_t>(gte.ReadControl(5 + row))) * 4096;
        for (unsigned col = 0; col < 3; ++col)
            raw += static_cast<int64_t>(matrix[row * 3 + col]) * vector[col];
        if (raw > ((int64_t{1} << 43) - 1)) flags |= 1u << (30 - row);
        if (raw < -(int64_t{1} << 43)) flags |= 1u << (27 - row);
        uint64_t wrapped = static_cast<uint64_t>(raw) & ((uint64_t{1} << 44) - 1);
        raw = (wrapped & (uint64_t{1} << 43)) ?
            static_cast<int64_t>(wrapped) - (int64_t{1} << 44) : static_cast<int64_t>(wrapped);
        if (row == 2) rawZ = raw;
        int64_t mac = raw >> ((opcode & (1u << 19)) ? 12 : 0);
        gte.WriteData(25 + row, static_cast<uint32_t>(mac));
        ir[row] = static_cast<int32_t>(Clamp(mac, (opcode & (1u << 10)) ? 0 : -32768,
                                              32767, 24 - row, flags));
        gte.WriteData(9 + row, static_cast<uint32_t>(ir[row]));
    }

    uint32_t z = static_cast<uint32_t>(Clamp(rawZ >> 12, 0, 65535, 18, flags));
    gte.WriteData(16, gte.ReadData(17));
    gte.WriteData(17, gte.ReadData(18));
    gte.WriteData(18, gte.ReadData(19));
    gte.WriteData(19, z);
    uint32_t h = gte.ReadControl(26) & 0xFFFF;
    uint32_t factor;
    if (z == 0 || h >= z * 2) {
        factor = 0x1FFFF;
        flags |= 1u << 17;
    } else {
        factor = std::min<uint32_t>(0x1FFFF, ((h << 16) + z / 2) / z);
    }

    int64_t x = static_cast<int32_t>(gte.ReadControl(24)) + static_cast<int64_t>(factor) * ir[0];
    int64_t y = static_cast<int32_t>(gte.ReadControl(25)) + static_cast<int64_t>(factor) * ir[1];
    int32_t sx = static_cast<int32_t>(Clamp(x >> 16, -1024, 1023, 14, flags));
    int32_t sy = static_cast<int32_t>(Clamp(y >> 16, -1024, 1023, 13, flags));
    uint32_t packed = static_cast<uint16_t>(sx) | (static_cast<uint32_t>(static_cast<uint16_t>(sy)) << 16);
    gte.WriteData(15, packed);
    return factor;
}

void Transform(GTE& gte, uint32_t opcode, unsigned count) {
    uint32_t flags = 0;
    uint32_t factor = 0;
    for (unsigned vertex = 0; vertex < count; ++vertex)
        factor = TransformVertex(gte, vertex, opcode, flags);
    int64_t mac0 = static_cast<int64_t>(factor) * static_cast<int16_t>(gte.ReadControl(27)) +
                   static_cast<int32_t>(gte.ReadControl(28));
    if (mac0 > std::numeric_limits<int32_t>::max()) flags |= 1u << 16;
    if (mac0 < std::numeric_limits<int32_t>::min()) flags |= 1u << 15;
    gte.WriteData(24, static_cast<uint32_t>(mac0));
    gte.WriteData(8, static_cast<uint32_t>(Clamp(mac0 >> 12, 0, 4096, 12, flags)));
    if (flags & 0x7F87E000u) flags |= 0x80000000u;
    gte.WriteControl(31, flags);
}
}

void RTPS(GTE& gte, uint32_t opcode) {
    Transform(gte, opcode, 1);
}

void RTPT(GTE& gte, uint32_t opcode) {
    Transform(gte, opcode, 3);
}

}
