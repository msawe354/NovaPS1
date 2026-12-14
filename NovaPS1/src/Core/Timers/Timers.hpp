#pragma once
#include <cstdint>
#include <array>

namespace nova::ps1 {

class Interrupts;

class Timers {
public:
    Timers();
    void Reset();
    void SetInterrupts(Interrupts* interrupts) { _interrupts = interrupts; }
    void Step(uint32_t cycles);
    uint32_t ReadRegister(uint32_t address);
    void WriteRegister(uint32_t address, uint32_t value);

    static constexpr uint32_t TIMER_COUNT = 3;
    enum TimerIndex : uint32_t { TIMER0 = 0, TIMER1 = 1, TIMER2 = 2 };

private:
    struct Timer {
        uint16_t counter = 0;
        uint16_t target = 0;
        uint16_t mode = 0;
        uint32_t prescalerCounter = 0;
        bool irqFired = false;
        bool syncReleased = false;
    };

    std::array<Timer, TIMER_COUNT> _timers;
    Interrupts* _interrupts;
    uint32_t _frameCycle;
    bool _hblank;
    bool _vblank;

    void Tick(uint32_t index);
    void TriggerIRQ(uint32_t index);
};

}
