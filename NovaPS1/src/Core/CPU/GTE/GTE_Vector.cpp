#include "GTE_Vector.hpp"
#include "GTE.hpp"
#include <limits>

namespace nova::ps1::gte {

static inline int64_t FixMul(int32_t a, int32_t b) {
    return static_cast<int64_t>(a) * static_cast<int64_t>(b);
}

void NCLIP(GTE& gte, uint32_t opcode) {
    uint32_t xy0 = gte.ReadData(12), xy1 = gte.ReadData(13), xy2 = gte.ReadData(14);
    int32_t sx0 = static_cast<int16_t>(xy0), sy0 = static_cast<int16_t>(xy0 >> 16);
    int32_t sx1 = static_cast<int16_t>(xy1), sy1 = static_cast<int16_t>(xy1 >> 16);
    int32_t sx2 = static_cast<int16_t>(xy2), sy2 = static_cast<int16_t>(xy2 >> 16);

    int64_t mac0 = FixMul(sx0, sy1) + FixMul(sx1, sy2) + FixMul(sx2, sy0)
                 - FixMul(sx0, sy2) - FixMul(sx1, sy0) - FixMul(sx2, sy1);

    uint32_t flags = 0;
    if (mac0 > std::numeric_limits<int32_t>::max()) flags |= (1u << 16);
    if (mac0 < std::numeric_limits<int32_t>::min()) flags |= (1u << 15);
    if (flags) flags |= (1u << 31);
    gte.WriteData(24, static_cast<uint32_t>(mac0));
    gte.WriteControl(31, flags);
}

void MVMVA(GTE& gte, uint32_t opcode) {
    const uint32_t mx = (opcode >> 17) & 3;
    const uint32_t vx = (opcode >> 15) & 3;
    const uint32_t cv = (opcode >> 13) & 3;
    const unsigned shift = (opcode & (1u << 19)) ? 12 : 0;
    const int32_t lower = (opcode & (1u << 10)) ? 0 : -32768;
    int32_t matrix[9];
    if (mx < 3) {
        for (unsigned i = 0; i < 9; ++i)
            matrix[i] = static_cast<int16_t>(gte.ReadControl(mx * 8 + i / 2) >> ((i % 2) * 16));
    } else {
        int32_t red = static_cast<int32_t>(gte.ReadData(6) & 0xFF) * 16;
        int32_t rt13 = static_cast<int16_t>(gte.ReadControl(1));
        int32_t rt22 = static_cast<int16_t>(gte.ReadControl(2));
        int32_t reserved[] = {-red, red, static_cast<int16_t>(gte.ReadData(8)),
                              rt13, rt13, rt13, rt22, rt22, rt22};
        for (unsigned i = 0; i < 9; ++i) matrix[i] = reserved[i];
    }

    int32_t vector[3];
    if (vx < 3) {
        uint32_t xy = gte.ReadData(vx * 2);
        vector[0] = static_cast<int16_t>(xy);
        vector[1] = static_cast<int16_t>(xy >> 16);
        vector[2] = static_cast<int16_t>(gte.ReadData(vx * 2 + 1));
    } else {
        for (unsigned i = 0; i < 3; ++i)
            vector[i] = static_cast<int16_t>(gte.ReadData(9 + i));
    }

    uint32_t flags = 0;
    for (unsigned row = 0; row < 3; ++row) {
        auto wrap44 = [&](int64_t value) {
            if (value > ((int64_t{1} << 43) - 1)) flags |= 1u << (30 - row);
            if (value < -(int64_t{1} << 43)) flags |= 1u << (27 - row);
            uint64_t bits = static_cast<uint64_t>(value) & ((uint64_t{1} << 44) - 1);
            return (bits & (uint64_t{1} << 43))
                ? static_cast<int64_t>(bits) - (int64_t{1} << 44)
                : static_cast<int64_t>(bits);
        };
        int64_t raw = cv == 3 ? 0 : static_cast<int64_t>(
            static_cast<int32_t>(gte.ReadControl(5 + cv * 8 + row))) * 4096;
        raw = wrap44(raw + FixMul(matrix[row * 3], vector[0]));
        if (cv == 2) {
            int64_t discarded = raw >> shift;
            if (discarded < -32768 || discarded > 32767) flags |= 1u << (24 - row);
            raw = 0;
        }
        raw = wrap44(raw + FixMul(matrix[row * 3 + 1], vector[1]));
        raw = wrap44(raw + FixMul(matrix[row * 3 + 2], vector[2]));
        int32_t mac = static_cast<int32_t>(static_cast<uint32_t>(raw >> shift));
        gte.WriteData(25 + row, static_cast<uint32_t>(mac));
        int32_t ir = mac;
        if (ir < lower) { ir = lower; flags |= 1u << (24 - row); }
        if (ir > 32767) { ir = 32767; flags |= 1u << (24 - row); }
        gte.WriteData(9 + row, static_cast<uint16_t>(ir));
    }
    if (flags & 0x7F87E000u) flags |= 1u << 31;
    gte.WriteControl(31, flags);
}

void OP(GTE& gte, uint32_t opcode) {
    int32_t ir[] = {static_cast<int16_t>(gte.ReadData(9)),
                    static_cast<int16_t>(gte.ReadData(10)),
                    static_cast<int16_t>(gte.ReadData(11))};
    int32_t diagonal[] = {static_cast<int16_t>(gte.ReadControl(0)),
                          static_cast<int16_t>(gte.ReadControl(2)),
                          static_cast<int16_t>(gte.ReadControl(4))};
    int64_t result[] = {
        FixMul(ir[2], diagonal[1]) - FixMul(ir[1], diagonal[2]),
        FixMul(ir[0], diagonal[2]) - FixMul(ir[2], diagonal[0]),
        FixMul(ir[1], diagonal[0]) - FixMul(ir[0], diagonal[1])
    };
    const unsigned shift = (opcode & (1u << 19)) ? 12 : 0;
    const int32_t lower = (opcode & (1u << 10)) ? 0 : -32768;
    uint32_t flags = 0;
    for (unsigned i = 0; i < 3; ++i) {
        int32_t mac = static_cast<int32_t>(result[i] >> shift);
        gte.WriteData(25 + i, static_cast<uint32_t>(mac));
        if (mac < lower) { ir[i] = lower; flags |= 1u << (24 - i); }
        else if (mac > 32767) { ir[i] = 32767; flags |= 1u << (24 - i); }
        else ir[i] = mac;
        gte.WriteData(9 + i, static_cast<uint16_t>(ir[i]));
    }
    if (flags & 0x7F87E000u) flags |= 1u << 31;
    gte.WriteControl(31, flags);
}

void SQR(GTE& gte, uint32_t opcode) {
    unsigned shift = (opcode & (1u << 19)) ? 12 : 0;
    uint32_t flags = 0;
    for (unsigned i = 0; i < 3; ++i) {
        int32_t value = static_cast<int16_t>(gte.ReadData(9 + i));
        int32_t mac = static_cast<int32_t>(FixMul(value, value) >> shift);
        gte.WriteData(25 + i, static_cast<uint32_t>(mac));
        if (mac > 32767) { flags |= 1u << (24 - i); mac = 32767; }
        gte.WriteData(9 + i, static_cast<uint16_t>(mac));
    }
    if (flags & 0x7F87E000u) flags |= 1u << 31;
    gte.WriteControl(31, flags);
}

static void InterpolateVector(GTE& gte, uint32_t opcode, bool accumulate) {
    const unsigned shift = (opcode & (1u << 19)) ? 12 : 0;
    const int32_t lower = (opcode & (1u << 10)) ? 0 : -32768;
    const int32_t ir0 = static_cast<int16_t>(gte.ReadData(8));
    uint32_t flags = 0;
    uint32_t color = gte.ReadData(6) & 0xFF000000u;
    for (unsigned i = 0; i < 3; ++i) {
        int32_t ir = static_cast<int16_t>(gte.ReadData(9 + i));
        int64_t raw = FixMul(ir, ir0);
        if (accumulate)
            raw += static_cast<int64_t>(static_cast<int32_t>(gte.ReadData(25 + i))) * (int64_t{1} << shift);
        if (raw > ((int64_t{1} << 43) - 1)) flags |= 1u << (30 - i);
        if (raw < -(int64_t{1} << 43)) flags |= 1u << (27 - i);
        uint64_t bits = static_cast<uint64_t>(raw) & ((uint64_t{1} << 44) - 1);
        raw = (bits & (uint64_t{1} << 43))
            ? static_cast<int64_t>(bits) - (int64_t{1} << 44)
            : static_cast<int64_t>(bits);
        int32_t mac = static_cast<int32_t>(static_cast<uint32_t>(raw >> shift));
        gte.WriteData(25 + i, static_cast<uint32_t>(mac));
        ir = mac;
        if (ir < lower) { ir = lower; flags |= 1u << (24 - i); }
        if (ir > 32767) { ir = 32767; flags |= 1u << (24 - i); }
        gte.WriteData(9 + i, static_cast<uint16_t>(ir));
        int32_t channel = mac >> 4;
        if (channel < 0) { channel = 0; flags |= 1u << (21 - i); }
        if (channel > 255) { channel = 255; flags |= 1u << (21 - i); }
        color |= static_cast<uint32_t>(channel) << (i * 8);
    }
    gte.WriteData(20, gte.ReadData(21));
    gte.WriteData(21, gte.ReadData(22));
    gte.WriteData(22, color);
    if (flags & 0x7F87E000u) flags |= 1u << 31;
    gte.WriteControl(31, flags);
}

void GPF(GTE& gte, uint32_t opcode) {
    InterpolateVector(gte, opcode, false);
}

void GPL(GTE& gte, uint32_t opcode) {
    InterpolateVector(gte, opcode, true);
}

}