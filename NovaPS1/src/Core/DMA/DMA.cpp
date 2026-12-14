#include "DMA.hpp"
#include "../Bus/Bus.hpp"
#include "../CPU/Interrupts/Interrupts.hpp"
#include "../MDEC/MDEC.hpp"
#include "../SPU/SPU.hpp"
#include <bitset>
#include <iostream>

namespace nova::ps1 {

DMA::DMA()
    : _bus(nullptr),
      _controlRegister(0),
      _interruptRegister(0),
      _blockSize(0),
      _blockCount(0) {
    Reset();
}

void DMA::Reset() {
    for (auto& ch : _channels) {
        ch.Reset();
    }
    _triggeredMask = 0;
    _controlRegister = 0;
    _interruptRegister = 0;
    _blockSize = 0;
    _blockCount = 0;
}

uint32_t DMA::ReadRegister(uint32_t address, unsigned size) {
    unsigned shift = (address & 3u) * 8;
    address &= ~3u;
    uint32_t result = 0;
    if (address >= 0x1F801080 && address <= 0x1F8010EF) {
        uint32_t channel = (address - 0x1F801080) / 0x10;
        uint32_t reg = ((address - 0x1F801080) % 0x10) / 4;

        if (channel >= CHANNEL_COUNT) return 0;

        switch (reg) {
            case 0: result = _channels[channel].baseAddress; break;
            case 1: result = _channels[channel].blockControl; break;
            case 2: result = _channels[channel].channelControl; break;
        }
    } else {
        switch (address) {
            case 0x1F8010F0: result = _controlRegister; break;
            case 0x1F8010F4: result = _interruptRegister; break;
        }
    }
    return (result >> shift) & (size == 1 ? 0xFFu : size == 2 ? 0xFFFFu : 0xFFFFFFFFu);
}

void DMA::WriteRegister(uint32_t address, uint32_t value, unsigned size) {
    unsigned shift = (address & 3u) * 8;
    uint32_t mask = (size == 1 ? 0xFFu : size == 2 ? 0xFFFFu : 0xFFFFFFFFu) << shift;
    value = (value << shift) & mask;
    address &= ~3u;
    if (address >= 0x1F801080 && address <= 0x1F8010EF) {
        uint32_t channel = (address - 0x1F801080) / 0x10;
        uint32_t reg = ((address - 0x1F801080) % 0x10) / 4;

        if (channel >= CHANNEL_COUNT) return;

        switch (reg) {
            case 0:
                _channels[channel].baseAddress =
                    ((_channels[channel].baseAddress & ~mask) | value) & 0x00FFFFFF;
                break;
            case 1:
                _channels[channel].blockControl = (_channels[channel].blockControl & ~mask) | value;
                break;
            case 2:
                _channels[channel].channelControl = (_channels[channel].channelControl & ~mask) | value;
                value = _channels[channel].channelControl;
                _channels[channel].enabled = (value & 0x01000000) != 0;
                if (_channels[channel].enabled &&
                    (((value >> 9) & 3) != 0 || (value & 0x10000000) != 0))
                    _triggeredMask |= 1u << channel;
                else
                    _triggeredMask &= ~(1u << channel);
                break;
            default:
                break;
        }
        return;
    }

    switch (address) {
        case 0x1F8010F0:
            _controlRegister = (_controlRegister & ~mask) | value;
            break;
        case 0x1F8010F4: {
            uint32_t writable = mask & 0x00FFFFFFu;
            _interruptRegister = (_interruptRegister & ~writable) | (value & writable);
            _interruptRegister &= ~(value & 0x7F000000);
            UpdateInterrupt();
            break;
        }
        default:
            break;
    }
}

void DMA::TransferChannel(uint32_t channel) {
    if (channel >= CHANNEL_COUNT) return;

    ChannelState& ch = _channels[channel];
    if (!(_triggeredMask & (1u << channel))) return;

    if (channel == SPU && !_spu) {
        std::cerr << "[DMA] Cannot transfer SPU data without an SPU" << std::endl;
        _triggeredMask &= ~(1u << channel);
        return;
    }

    uint32_t syncMode = (ch.channelControl >> 9) & 0x3;
    if (channel == MDEC_OUT && _mdec) {
        uint32_t size = ch.blockControl & 0xFFFF;
        uint32_t count = syncMode == 0 ? 1 : ch.blockControl >> 16;
        if (!size) size = 0x10000;
        if (!count) count = 0x10000;
        if (!_mdec->CanReadWords(static_cast<uint64_t>(size) * count)) return;
    }

    switch (syncMode) {
        case 0:
            TransferBlock(channel);
            break;
        case 1:
            TransferBlock(channel);
            break;
        case 2:
            if (!TransferLinkedList(channel)) {
                _triggeredMask &= ~(1u << channel);
                return;
            }
            break;
        default:
            break;
    }

    _triggeredMask &= ~(1u << channel);
    ch.enabled = false;
    ch.channelControl &= ~0x11000000u;
    if ((_interruptRegister & 0x00800000u) &&
        (_interruptRegister & (1u << (16 + channel))))
        _interruptRegister |= 1u << (24 + channel);
    UpdateInterrupt();
}

void DMA::TransferBlock(uint32_t channel) {
    if (!_bus) return;

    ChannelState& ch = _channels[channel];

    bool fromRam = (ch.channelControl & 1) != 0;
    uint32_t step = (ch.channelControl & 2) ? 0xFFFFFFFCu : 4;
    uint32_t blockSize = ch.blockControl & 0xFFFF;
    if (blockSize == 0) blockSize = 0x10000;
    uint32_t blockCount = (ch.channelControl & 0x600) == 0 ? 1 : ch.blockControl >> 16;
    if (blockCount == 0) blockCount = 0x10000;
    uint64_t wordCount = static_cast<uint64_t>(blockSize) * blockCount;
    uint32_t address = ch.baseAddress & 0x1FFFFC;

    for (uint64_t i = 0; i < wordCount; ++i) {
        if (channel == OTC && !fromRam) {
            uint32_t next = i + 1 == wordCount ? 0x00FFFFFF : (address - 4) & 0x1FFFFF;
            _bus->Write32(address, next);
        } else if (channel == GPU) {
            if (fromRam) _bus->Write32(0x1F801810, _bus->Read32(address));
            else _bus->Write32(address, _bus->Read32(0x1F801810));
        } else if (channel == SPU && _spu) {
            if (fromRam) _spu->WriteDMA(_bus->Read32(address));
            else _bus->Write32(address, _spu->ReadDMA());
        } else if (channel == CDROM && !fromRam) {
            uint32_t value = 0;
            for (unsigned byte = 0; byte < 4; ++byte)
                value |= static_cast<uint32_t>(_bus->Read8(0x1F801802)) << (byte * 8);
            _bus->Write32(address, value);
        } else if (channel == MDEC_IN && fromRam) {
            _bus->Write32(0x1F801820, _bus->Read32(address));
        } else if (channel == MDEC_OUT && !fromRam) {
            _bus->Write32(address, _bus->Read32(0x1F801820));
        }
        address = (address + step) & 0x1FFFFC;
    }
    ch.baseAddress = address;
}

bool DMA::TransferLinkedList(uint32_t channel) {
    if (!_bus) {
        std::cerr << "[DMA] Cannot transfer linked list without a bus" << std::endl;
        return false;
    }

    ChannelState& ch = _channels[channel];
    uint32_t address = ch.baseAddress & 0x1FFFFC;
    std::bitset<0x200000 / 4> visited;

    while (true) {
        if (visited.test(address / 4)) {
            std::cerr << "[DMA] Cyclic linked list at 0x" << std::hex << address << std::dec << std::endl;
            return false;
        }
        visited.set(address / 4);
        uint32_t header = _bus->Read32(address);

        uint32_t wordCount = header >> 24;
        uint32_t nextAddress = header & 0x00FFFFFF;

        uint32_t dataAddress = address + 4;

        for (uint32_t i = 0; i < wordCount; i++) {
            uint32_t value = _bus->Read32(dataAddress);

            if (channel == GPU) {
                uint32_t gpuAddress = 0x1F801810;
                _bus->Write32(gpuAddress, value);
            }

            dataAddress = (dataAddress + 4) & 0x1FFFFC;
        }

        if (nextAddress & 0x00800000) {
            break;
        }

        address = nextAddress & 0x1FFFFC;
    }
    return true;
}

void DMA::UpdateInterrupt() {
    bool wasSet = (_interruptRegister & 0x80000000u) != 0;
    bool active = (_interruptRegister & 0x00008000u) ||
        ((_interruptRegister & 0x00800000u) && (_interruptRegister & 0x7F000000u));
    if (active) _interruptRegister |= 0x80000000u;
    else _interruptRegister &= ~0x80000000u;
    if (active && !wasSet && _interrupts) _interrupts->Request(Interrupts::IRQ_DMA);
}

void DMA::Step() {
    if (!_triggeredMask) return;
    for (uint32_t i = 0; i < CHANNEL_COUNT; i++) {
        if (_triggeredMask & (1u << i)) {
            TransferChannel(i);
        }
    }
}

}