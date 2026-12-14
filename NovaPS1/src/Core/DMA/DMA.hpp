#pragma once
#include <cstdint>
#include <array>

namespace nova::ps1 {

class Bus;
class Interrupts;
class MDEC;
class SPU;

class DMA {
public:
    DMA();
    ~DMA() = default;

    void Reset();
    void SetBus(Bus* bus) { _bus = bus; }
    void SetInterrupts(Interrupts* interrupts) { _interrupts = interrupts; }
    void SetMDEC(MDEC* mdec) { _mdec = mdec; }
    void SetSPU(class SPU* spu) { _spu = spu; }

    uint32_t ReadRegister(uint32_t address, unsigned size = 4);
    void WriteRegister(uint32_t address, uint32_t value, unsigned size = 4);

    void Step();

    static constexpr uint32_t CHANNEL_COUNT = 7;

    enum Channel : uint32_t {
        MDEC_IN = 0,
        MDEC_OUT = 1,
        GPU = 2,
        CDROM = 3,
        SPU = 4,
        PIO = 5,
        OTC = 6
    };

private:
    struct ChannelState {
        uint32_t baseAddress;
        uint32_t blockControl;
        uint32_t channelControl;
        bool enabled;
        uint32_t remainingWords;
        uint32_t currentAddress;

        ChannelState()
            : baseAddress(0), blockControl(0), channelControl(0),
              enabled(false),
              remainingWords(0), currentAddress(0) {}

        void Reset() {
            baseAddress = 0;
            blockControl = 0;
            channelControl = 0;
            enabled = false;
            remainingWords = 0;
            currentAddress = 0;
        }
    };

    std::array<ChannelState, CHANNEL_COUNT> _channels;
    uint32_t _triggeredMask = 0;

    Bus* _bus;
    Interrupts* _interrupts = nullptr;
    MDEC* _mdec = nullptr;
    class SPU* _spu = nullptr;

    uint32_t _controlRegister;
    uint32_t _interruptRegister;

    uint32_t _blockSize;
    uint32_t _blockCount;

    void TransferChannel(uint32_t channel);
    void TransferBlock(uint32_t channel);
    bool TransferLinkedList(uint32_t channel);
    void UpdateInterrupt();

    uint32_t GetBlockSize() const { return _blockSize; }
    uint32_t GetBlockCount() const { return _blockCount; }
};

}