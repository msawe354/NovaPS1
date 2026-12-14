#include "Timers.hpp"
#include "../CPU/Interrupts/Interrupts.hpp"

namespace nova::ps1 {

Timers::Timers() : _interrupts(nullptr) {
    Reset();
}

void Timers::Reset() {
    _timers = {};
    _frameCycle = 0;
    _hblank = false;
    _vblank = false;
}

void Timers::TriggerIRQ(uint32_t index) {
    Timer& timer = _timers[index];
    if (timer.irqFired && !(timer.mode & 0x40)) return;
    timer.irqFired = true;
    if (timer.mode & 0x80) {
        timer.mode ^= 0x400;
        if (timer.mode & 0x400) return;
    }
    if (_interrupts) _interrupts->Request(Interrupts::IRQ_TIMER0 + index);
}

void Timers::Tick(uint32_t index) {
    Timer& timer = _timers[index];
    if ((timer.mode & 0x08) && timer.counter == timer.target)
        timer.counter = 0;
    else
        ++timer.counter;
    bool reachedTarget = timer.counter == timer.target;
    bool overflowed = timer.counter == 0xFFFF;
    if (reachedTarget) timer.mode |= 0x800;
    if (overflowed) timer.mode |= 0x1000;
    if ((reachedTarget && (timer.mode & 0x10)) ||
        (overflowed && (timer.mode & 0x20))) TriggerIRQ(index);
}

void Timers::Step(uint32_t cycles) {
    while (cycles--) {
        ++_frameCycle;
        if (_frameCycle == 564480) _frameCycle = 0;
        bool hblank = (_frameCycle % 2146) >= 1946;
        bool vblank = _frameCycle >= 515000;
        bool hblankStart = hblank && !_hblank;
        bool vblankStart = vblank && !_vblank;
        _hblank = hblank;
        _vblank = vblank;

        for (uint32_t i = 0; i < TIMER_COUNT; ++i) {
            Timer& timer = _timers[i];
            bool blank = i == TIMER0 ? hblank : vblank;
            bool blankStart = i == TIMER0 ? hblankStart : vblankStart;
            if (timer.mode & 1) {
                uint32_t syncMode = (timer.mode >> 1) & 3;
                if (i == TIMER2) {
                    if (syncMode == 0 || syncMode == 3) continue;
                } else {
                    if (blankStart && (syncMode == 1 || syncMode == 2)) timer.counter = 0;
                    if (blankStart && syncMode == 3) timer.syncReleased = true;
                    if ((syncMode == 0 && blank) || (syncMode == 2 && !blank) ||
                        (syncMode == 3 && !timer.syncReleased)) continue;
                }
            }

            if (i == TIMER1 && (timer.mode & 0x100)) {
                if (hblankStart) Tick(i);
                continue;
            }
            uint32_t divisor = 1;
            if (i == TIMER0 && (timer.mode & 0x100)) divisor = 6;
            if (i == TIMER2 && (timer.mode & 0x200)) divisor = 8;
            if (++timer.prescalerCounter >= divisor) {
                timer.prescalerCounter = 0;
                Tick(i);
            }
        }
    }
}

uint32_t Timers::ReadRegister(uint32_t address) {
    if (address < 0x1F801100 || address >= 0x1F801130) return 0;
    uint32_t index = (address - 0x1F801100) / 0x10;
    uint32_t reg = ((address - 0x1F801100) % 0x10) / 4;
    Timer& timer = _timers[index];
    switch (reg) {
    case 0: return timer.counter;
    case 1: {
        uint16_t mode = timer.mode;
        timer.mode &= ~0x1800;
        return mode;
    }
    case 2: return timer.target;
    default: return 0;
    }
}

void Timers::WriteRegister(uint32_t address, uint32_t value) {
    if (address < 0x1F801100 || address >= 0x1F801130) return;
    uint32_t index = (address - 0x1F801100) / 0x10;
    uint32_t reg = ((address - 0x1F801100) % 0x10) / 4;
    Timer& timer = _timers[index];
    switch (reg) {
    case 0:
        timer.counter = static_cast<uint16_t>(value);
        break;
    case 1:
        timer.mode = static_cast<uint16_t>((value & 0x3FF) | 0x400);
        timer.counter = 0;
        timer.prescalerCounter = 0;
        timer.irqFired = false;
        timer.syncReleased = false;
        break;
    case 2:
        timer.target = static_cast<uint16_t>(value);
        break;
    }
}

}
