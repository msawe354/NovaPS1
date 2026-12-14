#include "GTE.hpp"
#include "GTE_Transform.hpp"
#include "GTE_Light.hpp"
#include "GTE_Vector.hpp"
#include "GTE_Color.hpp"
#include "GTE_Depth.hpp"
#include <bit>
#include <iostream>

namespace nova::ps1 {

GTE::GTE(Registers& registers) : _registers(registers), MAC1(0), MAC2(0), MAC3(0), IR1(0), IR2(0), IR3(0) {
    Reset();
}

void GTE::Reset() {
    for (unsigned i = 0; i < 32; ++i) {
        _registers.SetCOP2(i, 0);
        _registers.SetCOP2Control(i, 0);
    }
    MAC1 = MAC2 = MAC3 = 0;
    IR1 = IR2 = IR3 = 0;
}

uint32_t GTE::ReadData(uint32_t reg) const {
    if (reg >= 32) return 0;
    if (reg == 15) reg = 14;
    if (reg == 1 || reg == 3 || reg == 5 || (reg >= 8 && reg <= 11))
        return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(_registers.GetCOP2(reg))));
    if (reg == 7 || (reg >= 16 && reg <= 19))
        return _registers.GetCOP2(reg) & 0xFFFF;
    return _registers.GetCOP2(reg);
}

void GTE::WriteData(uint32_t reg, uint32_t value) {
    if (reg >= 32) return;
    if (reg == 31) return;
    if (reg == 15) {
        _registers.SetCOP2(12, _registers.GetCOP2(13));
        _registers.SetCOP2(13, _registers.GetCOP2(14));
        _registers.SetCOP2(14, value);
        return;
    }
    if (reg == 30) {
        uint32_t normalized = (value & 0x80000000u) ? ~value : value;
        _registers.SetCOP2(31, std::countl_zero(normalized));
    }
    _registers.SetCOP2(reg, value);
}

uint32_t GTE::ReadControl(uint32_t reg) const {
    if (reg >= 32) return 0;
    if (reg == 4 || reg == 12 || reg == 20 || reg == 26 ||
        reg == 27 || reg == 29 || reg == 30)
        return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(_registers.GetCOP2Control(reg))));
    return _registers.GetCOP2Control(reg);
}

void GTE::WriteControl(uint32_t reg, uint32_t value) {
    if (reg >= 32) return;
    _registers.SetCOP2Control(reg, value);
}

void GTE::SetMAC(int index, int32_t value) {
    if (index < 0 || index > 3) return;
    WriteData(24 + index, static_cast<uint32_t>(value));
    if (index == 1) MAC1 = value;
    if (index == 2) MAC2 = value;
    if (index == 3) MAC3 = value;
}

void GTE::SetMAC0(int32_t value) {
    WriteData(24, static_cast<uint32_t>(value));
}

int32_t GTE::SaturateMAC(int64_t value, uint32_t negativeBit, uint32_t positiveBit) {
    if (value > 0x7FFFFFFFFFFLL) {
        SetFlag(positiveBit);
        return static_cast<int32_t>(0x7FFFFFFFFFFLL);
    }
    if (value < -0x80000000000LL) {
        SetFlag(negativeBit);
        return static_cast<int32_t>(-0x80000000000LL);
    }
    return static_cast<int32_t>(value);
}

int16_t GTE::SaturateIR(int64_t value, uint32_t bit) {
    if (value > 0x7FFF) {
        SetFlag(bit);
        return 0x7FFF;
    }
    if (value < -0x8000) {
        SetFlag(bit);
        return static_cast<int16_t>(-0x8000);
    }
    return static_cast<int16_t>(value);
}

int16_t GTE::SaturateColor(int64_t value, uint32_t bit) {
    if (value > 0xFF) {
        SetFlag(bit);
        return 0xFF;
    }
    if (value < 0) {
        SetFlag(bit);
        return 0;
    }
    return static_cast<int16_t>(value);
}

void GTE::PushSaturationFlags(int64_t mac1, int64_t mac2, int64_t mac3) {
    if (mac1 > 0x7FFFFFFFFFFLL) SetFlag(30);
    if (mac1 < -0x80000000000LL) SetFlag(27);
    if (mac2 > 0x7FFFFFFFFFFLL) SetFlag(29);
    if (mac2 < -0x80000000000LL) SetFlag(26);
    if (mac3 > 0x7FFFFFFFFFFLL) SetFlag(28);
    if (mac3 < -0x80000000000LL) SetFlag(25);
}

void GTE::Execute(uint32_t opcode) {
    uint32_t func = opcode & 0x3F;
    switch (func) {
        case 0x01: gte::RTPS(*this, opcode); break;
        case 0x06: gte::NCLIP(*this, opcode); break;
        case 0x0C: gte::OP(*this, opcode); break;
        case 0x10: gte::DPCS(*this, opcode); break;
        case 0x11: gte::INTPL(*this, opcode); break;
        case 0x12: gte::MVMVA(*this, opcode); break;
        case 0x13: gte::NCDS(*this, opcode); break;
        case 0x14: gte::CDP(*this, opcode); break;
        case 0x16: gte::NCDT(*this, opcode); break;
        case 0x1B: gte::NCCS(*this, opcode); break;
        case 0x1C: gte::CC(*this, opcode); break;
        case 0x1E: gte::NCS(*this, opcode); break;
        case 0x20: gte::NCT(*this, opcode); break;
        case 0x28: gte::SQR(*this, opcode); break;
        case 0x29: gte::DCPL(*this, opcode); break;
        case 0x2A: gte::DPCT(*this, opcode); break;
        case 0x2D: gte::AVSZ3(*this, opcode); break;
        case 0x2E: gte::AVSZ4(*this, opcode); break;
        case 0x30: gte::RTPT(*this, opcode); break;
        case 0x3D: gte::GPF(*this, opcode); break;
        case 0x3E: gte::GPL(*this, opcode); break;
        case 0x3F: gte::NCCT(*this, opcode); break;
        default:
            std::cerr << "[GTE] Unsupported command: 0x" << std::hex << func << std::dec << std::endl;
            break;
    }
}

}
