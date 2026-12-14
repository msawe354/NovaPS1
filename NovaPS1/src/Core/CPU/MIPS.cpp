#include "MIPS.hpp"
#include "Arithmetic/Arithmetic.hpp"
#include "Logical/Logical.hpp"
#include "Branch/Branch.hpp"
#include "Shift/Shift.hpp"
#include "LoadStore/LoadStore.hpp"
#include "Special/Special.hpp"
#include "FPU/FPU.hpp"
#include "GTE/GTE.hpp"
#include "GTE/GTE_Transform.hpp"
#include "GTE/GTE_Light.hpp"
#include "GTE/GTE_Vector.hpp"
#include "GTE/GTE_Color.hpp"
#include "GTE/GTE_Depth.hpp"
#include "GTE/GTE_Memory.hpp"
#include <iostream>

namespace nova::ps1 {

MIPS::MIPS(Bus& bus)
    : _bus(bus), _regs(), _tlb(), _icache(), _dcache(), _interrupts(), _gte(_regs),
      _delaySlotTarget(0), _inDelaySlot(false), _executingDelaySlot(false), _exceptionRaised(false), _cycleCount(0),
      _loadDelayValid(false), _loadDelayReg(0), _loadDelayValue(0) {
    InitTables();
}

void MIPS::Reset() {
    _regs.Reset();
    _tlb.Reset();
    _icache.Reset();
    _dcache.Reset();
    _interrupts.Reset();
    _gte.Reset();
    _delaySlotTarget = 0;
    _inDelaySlot = false;
    _executingDelaySlot = false;
    _exceptionRaised = false;
    _cycleCount = 0;
    _loadDelayValid = false;
    _loadDelayReg = 0;
    _loadDelayValue = 0;
    _mergeLoadValid = false;
    _bus.SetIsolateCache(false);
}

void MIPS::InitTables() {
    const auto unknown = +[](MIPS& cpu, uint32_t opcode) { cpu.op_unknown(opcode); };
    _primaryTable.fill(unknown);
    _specialTable.fill(unknown);
    _regimmTable.fill(unknown);
    _cop0Table.fill(unknown);
    _cop1Table.fill(unknown);
    _cop1SFuncTable.fill(unknown);
    _cop2Table.fill(unknown);

    _primaryTable[0x00] = [](MIPS& cpu, uint32_t opcode) { cpu.op_special(opcode); };
    _primaryTable[0x01] = [](MIPS& cpu, uint32_t opcode) { cpu.op_regimm(opcode); };
    _primaryTable[0x02] = &branch::J;
    _primaryTable[0x03] = &branch::JAL;
    _primaryTable[0x04] = &branch::BEQ;
    _primaryTable[0x05] = &branch::BNE;
    _primaryTable[0x06] = &branch::BLEZ;
    _primaryTable[0x07] = &branch::BGTZ;
    _primaryTable[0x08] = &arithmetic::ADDI;
    _primaryTable[0x09] = &arithmetic::ADDIU;
    _primaryTable[0x0A] = &arithmetic::SLTI;
    _primaryTable[0x0B] = &arithmetic::SLTIU;
    _primaryTable[0x0C] = &logical::ANDI;
    _primaryTable[0x0D] = &logical::ORI;
    _primaryTable[0x0E] = &logical::XORI;
    _primaryTable[0x0F] = &logical::LUI;
    _primaryTable[0x10] = [](MIPS& cpu, uint32_t opcode) { cpu.op_cop0(opcode); };
    _primaryTable[0x11] = [](MIPS& cpu, uint32_t opcode) { cpu.op_cop1(opcode); };
    _primaryTable[0x12] = [](MIPS& cpu, uint32_t opcode) { cpu.op_cop2(opcode); };
    _primaryTable[0x20] = &loadstore::LB;
    _primaryTable[0x21] = &loadstore::LH;
    _primaryTable[0x22] = &loadstore::LWL;
    _primaryTable[0x23] = &loadstore::LW;
    _primaryTable[0x24] = &loadstore::LBU;
    _primaryTable[0x25] = &loadstore::LHU;
    _primaryTable[0x26] = &loadstore::LWR;
    _primaryTable[0x28] = &loadstore::SB;
    _primaryTable[0x29] = &loadstore::SH;
    _primaryTable[0x2A] = &loadstore::SWL;
    _primaryTable[0x2B] = &loadstore::SW;
    _primaryTable[0x2E] = &loadstore::SWR;
    _primaryTable[0x31] = [](MIPS& cpu, uint32_t opcode) { cpu.op_lwc1(opcode); };
    _primaryTable[0x32] = [](MIPS& cpu, uint32_t opcode) { cpu.op_lwc2(opcode); };
    _primaryTable[0x39] = [](MIPS& cpu, uint32_t opcode) { cpu.op_swc1(opcode); };
    _primaryTable[0x3A] = [](MIPS& cpu, uint32_t opcode) { cpu.op_swc2(opcode); };

    _specialTable[0x00] = &shift::SLL;
    _specialTable[0x02] = &shift::SRL;
    _specialTable[0x03] = &shift::SRA;
    _specialTable[0x04] = &shift::SLLV;
    _specialTable[0x06] = &shift::SRLV;
    _specialTable[0x07] = &shift::SRAV;
    _specialTable[0x08] = &branch::JR;
    _specialTable[0x09] = &branch::JALR;
    _specialTable[0x0C] = &special::SYSCALL;
    _specialTable[0x0D] = &special::BREAK;
    _specialTable[0x10] = &arithmetic::MFHI;
    _specialTable[0x11] = &arithmetic::MTHI;
    _specialTable[0x12] = &arithmetic::MFLO;
    _specialTable[0x13] = &arithmetic::MTLO;
    _specialTable[0x18] = &arithmetic::MULT;
    _specialTable[0x19] = &arithmetic::MULTU;
    _specialTable[0x1A] = &arithmetic::DIV;
    _specialTable[0x1B] = &arithmetic::DIVU;
    _specialTable[0x20] = &arithmetic::ADD;
    _specialTable[0x21] = &arithmetic::ADDU;
    _specialTable[0x22] = &arithmetic::SUB;
    _specialTable[0x23] = &arithmetic::SUBU;
    _specialTable[0x24] = &logical::AND;
    _specialTable[0x25] = &logical::OR;
    _specialTable[0x26] = &logical::XOR;
    _specialTable[0x27] = &logical::NOR;
    _specialTable[0x2A] = &arithmetic::SLT;
    _specialTable[0x2B] = &arithmetic::SLTU;

    _regimmTable[0x00] = &branch::BLTZ;
    _regimmTable[0x01] = &branch::BGEZ;
    _regimmTable[0x10] = &branch::BLTZAL;
    _regimmTable[0x11] = &branch::BGEZAL;

    _cop1SFuncTable[0x00] = &fpu::ADD_S;
    _cop1SFuncTable[0x01] = &fpu::SUB_S;
    _cop1SFuncTable[0x02] = &fpu::MUL_S;
    _cop1SFuncTable[0x03] = &fpu::DIV_S;
    _cop1SFuncTable[0x04] = &fpu::SQRT_S;
    _cop1SFuncTable[0x05] = &fpu::ABS_S;
    _cop1SFuncTable[0x06] = &fpu::MOV_S;
    _cop1SFuncTable[0x07] = &fpu::NEG_S;
    _cop1SFuncTable[0x20] = &fpu::CVT_W_S;
    _cop1SFuncTable[0x21] = &fpu::CVT_W_S;
    _cop1SFuncTable[0x24] = &fpu::CVT_W_S;
    _cop1SFuncTable[0x30] = &fpu::C_EQ_S;
    _cop1SFuncTable[0x31] = &fpu::C_EQ_S;
    _cop1SFuncTable[0x32] = &fpu::C_EQ_S;
    _cop1SFuncTable[0x34] = &fpu::C_LT_S;
    _cop1SFuncTable[0x35] = &fpu::C_LT_S;
    _cop1SFuncTable[0x36] = &fpu::C_LT_S;
    _cop1SFuncTable[0x38] = &fpu::C_LE_S;
    _cop1SFuncTable[0x39] = &fpu::C_LE_S;
    _cop1SFuncTable[0x3A] = &fpu::C_LE_S;
}

void MIPS::QueueLoadWrite(uint32_t reg, uint32_t value) {
    _loadDelayReg = reg;
    _loadDelayValue = value;
    _loadDelayValid = true;
}

uint32_t MIPS::ReadLoadMergeValue(uint32_t reg) const {
    return _mergeLoadValid && _mergeLoadReg == reg ? _mergeLoadValue : _regs.GetGPR(reg);
}

void MIPS::Step() {
    uint32_t currentPc = _regs.GetPC();
    _executingDelaySlot = _inDelaySlot;
    _exceptionRaised = false;
    bool previousLoadValid = _loadDelayValid;
    uint32_t previousLoadReg = _loadDelayReg;
    uint32_t previousLoadValue = _loadDelayValue;
    _mergeLoadValid = previousLoadValid;
    _mergeLoadReg = previousLoadReg;
    _mergeLoadValue = previousLoadValue;
    _loadDelayValid = false;
    _regs.ClearWrittenGPRs();

    uint32_t cause = _regs.GetCOP0(13);
    cause = _interrupts.HasPending() ? cause | (1u << 10) : cause & ~(1u << 10);
    _regs.SetCOP0(13, cause);
    uint32_t status = _regs.GetCOP0(12);
    if ((status & 1u) && (status & cause & 0xFF00u)) {
        HandleException(0);
        if (previousLoadValid) _regs.SetGPR(previousLoadReg, previousLoadValue);
        _cycleCount++;
        return;
    }

    uint32_t opcode = _bus.Read32(currentPc);
    _regs.SetNextPC(currentPc + 4);

    bool wasDelaySlot = _inDelaySlot;
    _inDelaySlot = false;

    Execute(opcode);

    if (previousLoadValid && !_regs.WasGPRWritten(previousLoadReg))
        _regs.SetGPR(previousLoadReg, previousLoadValue);

    if (_exceptionRaised) {
        _cycleCount++;
        return;
    }

    if (wasDelaySlot) {
        _regs.SetPC(_delaySlotTarget);
        _regs.SetNextPC(_delaySlotTarget + 4);
        _delaySlotTarget = 0;
        _inDelaySlot = false;
    } else if (_inDelaySlot) {
        _regs.SetPC(_regs.GetNextPC());
        _regs.SetNextPC(_delaySlotTarget);
    } else {
        _regs.SetPC(_regs.GetNextPC());
        _regs.SetNextPC(_regs.GetPC() + 4);
    }

    _cycleCount++;
}

void MIPS::Execute(uint32_t opcode) {
    uint32_t primary = (opcode >> 26) & 0x3F;
    if (primary < _primaryTable.size()) {
        _primaryTable[primary](*this, opcode);
    } else {
        op_unknown(opcode);
    }
}

void MIPS::SetBranchTarget(uint32_t target) {
    _delaySlotTarget = target;
    _inDelaySlot = true;
}

void MIPS::HandleException(uint32_t cause) {
    uint32_t status = _regs.GetCOP0(12);
    uint32_t epc = _regs.GetPC();
    uint32_t bd = 0;

    if (_executingDelaySlot) {
        epc = _regs.GetPC() - 4;
        bd = 0x80000000u;
    }

    _regs.SetCOP0(13, (_regs.GetCOP0(13) & 0x0000FF00u) | bd | (cause << 2));
    _regs.SetCOP0(14, epc);
    _regs.SetCOP0(12, (status & ~0x3Fu) | ((status << 2) & 0x3Fu));

    uint32_t vector = (status & 0x00400000u) ? 0xBFC00180u : 0x80000080u;
    _regs.SetPC(vector);
    _regs.SetNextPC(vector + 4);
    _inDelaySlot = false;
    _exceptionRaised = true;
    _loadDelayValid = false;
}

void MIPS::op_unknown(uint32_t opcode) {
    std::cerr << "[MIPS] Unknown opcode: 0x" << std::hex << opcode
              << " at PC: 0x" << _regs.GetPC() << std::dec << std::endl;
    HandleException(10);
}

void MIPS::op_special(uint32_t opcode) {
    uint32_t func = Func(opcode);
    _specialTable[func](*this, opcode);
}

void MIPS::op_regimm(uint32_t opcode) {
    uint32_t rt = Rt(opcode);
    _regimmTable[rt](*this, opcode);
}

void MIPS::op_cop0(uint32_t opcode) {
    uint32_t rs = Rs(opcode);
    uint32_t rt = Rt(opcode);
    uint32_t rd = Rd(opcode);
    uint32_t func = Func(opcode);

    switch (rs) {
        case 0x00:
            QueueLoadWrite(rt, _regs.GetCOP0(rd));
            break;
        case 0x04:
            _regs.SetCOP0(rd, _regs.GetGPR(rt));
            if (rd == 12) {
                _bus.SetIsolateCache((_regs.GetCOP0(12) & (1u << 16)) != 0);
            }
            break;
        case 0x10:
            if (func == 0x10) {
                uint32_t sr = _regs.GetCOP0(12);
                _regs.SetCOP0(12, (sr & ~0x0Fu) | ((sr >> 2) & 0x0Fu));
                _bus.SetIsolateCache((_regs.GetCOP0(12) & (1u << 16)) != 0);
            } else {
                op_unknown(opcode);
            }
            break;
        default:
            op_unknown(opcode);
            break;
    }
}

void MIPS::op_cop1(uint32_t opcode) {
    (void)opcode;
    HandleException(0x0B);
}

void MIPS::op_cop2(uint32_t opcode) {
    uint32_t rs = Rs(opcode);
    uint32_t rt = Rt(opcode);
    uint32_t rd = Rd(opcode);

    if (rs & 0x10) {
        _gte.Execute(opcode);
        return;
    }
    switch (rs) {
        case 0x00:
            QueueLoadWrite(rt, _gte.ReadData(rd));
            break;
        case 0x02:
            QueueLoadWrite(rt, _gte.ReadControl(rd));
            break;
        case 0x04:
            _gte.WriteData(rd, _regs.GetGPR(rt));
            break;
        case 0x06:
            _gte.WriteControl(rd, _regs.GetGPR(rt));
            break;
        default:
            op_unknown(opcode);
            break;
    }
}

void MIPS::op_lwc2(uint32_t opcode) {
    uint32_t rs = Rs(opcode);
    uint32_t rt = Rt(opcode);
    uint32_t addr = _regs.GetGPR(rs) + static_cast<uint32_t>(Simm16(opcode));
    _gte.WriteData(rt, _bus.Read32(addr));
}

void MIPS::op_swc2(uint32_t opcode) {
    uint32_t rs = Rs(opcode);
    uint32_t rt = Rt(opcode);
    uint32_t addr = _regs.GetGPR(rs) + static_cast<uint32_t>(Simm16(opcode));
    _bus.Write32(addr, _gte.ReadData(rt));
}

void MIPS::op_lwc1(uint32_t opcode) {
    (void)opcode;
    HandleException(0x0B);
}

void MIPS::op_swc1(uint32_t opcode) {
    (void)opcode;
    HandleException(0x0B);
}

}
