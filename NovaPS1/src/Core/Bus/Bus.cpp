#include "Bus.hpp"
#include <cstring>

namespace nova::ps1 {

Bus::Bus() : _biosLoaded(false), _isolateCache(false) {
    Reset();
}

void Bus::Reset() {
    _ram.fill(0);
    _scratchpad.fill(0);
    _bios.fill(0);
    _biosLoaded = false;
    _isolateCache = false;
    _fastRam = true;
    _fastBios = true;
    _devices.clear();
}

uint32_t Bus::ResolveAddress(uint32_t address) const {
    if (address >= 0x80000000 && address < 0xC0000000) {
        return address & 0x1FFFFFFF;
    }
    if (address >= 0xA0000000 && address < 0xC0000000) {
        return address & 0x1FFFFFFF;
    }
    return address;
}

bool Bus::IsRam(uint32_t addr) const {
    return addr < 0x00800000;
}

bool Bus::IsScratchpad(uint32_t addr) const {
    return addr >= 0x1F800000 && addr < 0x1F800400;
}

bool Bus::IsBios(uint32_t addr) const {
    return addr >= 0x1FC00000 && addr < 0x1FC80000;
}

IBusDevice* Bus::FindDevice(uint32_t address, uint32_t& offset) {
    for (auto& dev : _devices) {
        if (address >= dev.base && address < dev.base + dev.size) {
            offset = address - dev.base;
            return dev.device;
        }
    }
    return nullptr;
}

uint8_t Bus::Read8(uint32_t address) {
    uint32_t phys = ResolveAddress(address);

    uint32_t offset = 0;
    IBusDevice* dev = FindDevice(phys, offset);
    if (dev) {
        return static_cast<uint8_t>(dev->Read(offset, 1) & 0xFF);
    }

    if (IsBios(phys)) {
        return _bios[phys - 0x1FC00000];
    }
    if (IsRam(phys)) {
        return _ram[phys & 0x1FFFFF];
    }
    if (IsScratchpad(phys)) {
        return _scratchpad[phys - 0x1F800000];
    }

    return 0xFF;
}

uint16_t Bus::Read16(uint32_t address) {
    uint32_t phys = ResolveAddress(address);
    if (_fastRam && phys < 0x00800000 && (phys & 0x1FFFFF) <= 0x1FFFFE) {
        uint32_t offset = phys & 0x1FFFFF;
        return static_cast<uint16_t>(_ram[offset] | (_ram[offset + 1] << 8));
    }
    if (_fastBios && phys >= 0x1FC00000 && phys <= 0x1FC7FFFE) {
        uint32_t offset = phys - 0x1FC00000;
        return static_cast<uint16_t>(_bios[offset] | (_bios[offset + 1] << 8));
    }

    uint32_t offset = 0;
    IBusDevice* dev = FindDevice(phys, offset);
    if (dev) {
        return static_cast<uint16_t>(dev->Read(offset, 2) & 0xFFFF);
    }

    uint16_t lo = Read8(phys);
    uint16_t hi = Read8(phys + 1);
    return static_cast<uint16_t>(lo | (hi << 8));
}

uint32_t Bus::Read32(uint32_t address) {
    uint32_t phys = ResolveAddress(address);
    const uint8_t* data = nullptr;
    if (_fastRam && phys < 0x00800000 && (phys & 0x1FFFFF) <= 0x1FFFFC)
        data = _ram.data() + (phys & 0x1FFFFF);
    else if (_fastBios && phys >= 0x1FC00000 && phys <= 0x1FC7FFFC)
        data = _bios.data() + (phys - 0x1FC00000);
    if (data)
        return static_cast<uint32_t>(data[0]) | (static_cast<uint32_t>(data[1]) << 8) |
            (static_cast<uint32_t>(data[2]) << 16) | (static_cast<uint32_t>(data[3]) << 24);

    uint32_t offset = 0;
    IBusDevice* dev = FindDevice(phys, offset);
    if (dev) {
        return dev->Read(offset, 4);
    }

    uint32_t b0 = Read8(phys);
    uint32_t b1 = Read8(phys + 1);
    uint32_t b2 = Read8(phys + 2);
    uint32_t b3 = Read8(phys + 3);
    return b0 | (b1 << 8) | (b2 << 16) | (b3 << 24);
}

void Bus::Write8(uint32_t address, uint8_t value) {
    uint32_t phys = ResolveAddress(address);

    uint32_t offset = 0;
    IBusDevice* dev = FindDevice(phys, offset);
    if (dev) {
        dev->Write(offset, value, 1);
        return;
    }

    if (IsRam(phys)) {
        if (_isolateCache) {
            return;
        }
        _ram[phys & 0x1FFFFF] = value;
        return;
    }
    if (IsScratchpad(phys)) {
        _scratchpad[phys - 0x1F800000] = value;
        return;
    }
}

void Bus::Write16(uint32_t address, uint16_t value) {
    uint32_t phys = ResolveAddress(address);
    if (_fastRam && phys < 0x00800000 && (phys & 0x1FFFFF) <= 0x1FFFFE) {
        if (!_isolateCache) {
            uint32_t offset = phys & 0x1FFFFF;
            _ram[offset] = static_cast<uint8_t>(value);
            _ram[offset + 1] = static_cast<uint8_t>(value >> 8);
        }
        return;
    }

    uint32_t offset = 0;
    IBusDevice* dev = FindDevice(phys, offset);
    if (dev) {
        dev->Write(offset, value, 2);
        return;
    }

    if (IsRam(phys) && _isolateCache) {
        return;
    }

    Write8(phys, static_cast<uint8_t>(value & 0xFF));
    Write8(phys + 1, static_cast<uint8_t>((value >> 8) & 0xFF));
}

void Bus::Write32(uint32_t address, uint32_t value) {
    uint32_t phys = ResolveAddress(address);
    if (_fastRam && phys < 0x00800000 && (phys & 0x1FFFFF) <= 0x1FFFFC) {
        if (!_isolateCache) {
            uint32_t offset = phys & 0x1FFFFF;
            for (unsigned i = 0; i < 4; ++i)
                _ram[offset + i] = static_cast<uint8_t>(value >> (i * 8));
        }
        return;
    }

    uint32_t offset = 0;
    IBusDevice* dev = FindDevice(phys, offset);
    if (dev) {
        dev->Write(offset, value, 4);
        return;
    }

    if (IsRam(phys) && _isolateCache) {
        return;
    }

    Write8(phys, static_cast<uint8_t>(value & 0xFF));
    Write8(phys + 1, static_cast<uint8_t>((value >> 8) & 0xFF));
    Write8(phys + 2, static_cast<uint8_t>((value >> 16) & 0xFF));
    Write8(phys + 3, static_cast<uint8_t>((value >> 24) & 0xFF));
}

void Bus::LoadBios(const std::vector<uint8_t>& data) {
    size_t size = std::min(data.size(), _bios.size());
    std::memcpy(_bios.data(), data.data(), size);
    _biosLoaded = true;
}

void Bus::AttachDevice(uint32_t base, uint32_t size, IBusDevice* device) {
    RegisterDevice(base, size, device, false);
}

void Bus::AttachMMIO(uint32_t base, uint32_t size, IBusDevice* device) {
    RegisterDevice(base, size, device, true);
}

void Bus::RegisterDevice(uint32_t base, uint32_t size, IBusDevice* device, bool isMmio) {
    uint64_t end = static_cast<uint64_t>(base) + size;
    if (base < 0x00800000 && end > 0) _fastRam = false;
    if (base < 0x1FC80000 && end > 0x1FC00000) _fastBios = false;
    _devices.push_back({ base, size, device, isMmio });
}

}
