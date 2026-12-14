#pragma once
#include "Bus/Bus.hpp"
#include "CPU/MIPS.hpp"
#include "GPU/GPU.hpp"
#include "SPU/SPU.hpp"
#include "DMA/DMA.hpp"
#include "Timers/Timers.hpp"
#include "CDROM/CDROM.hpp"
#include "BIOS/BIOS.hpp"
#include "Pad/Pad.hpp"
#include "Pad/PadMapper.hpp"
#include "MDEC/MDEC.hpp"
#include <cstdint>
#include <string>
#include <type_traits>

namespace nova::ps1 {

class Emulator {
public:
    Emulator();
    ~Emulator();

    bool Initialize();
    bool LoadBios(const std::string& path);
    bool LoadDisk(const std::string& path);
    bool LoadExe(const std::string& path);

    void Reset();
    void Run();
    void Stop();

    void Step();

    uint32_t GetFramebufferWidth() const { return 1024; }
    uint32_t GetFramebufferHeight() const { return 512; }
    const uint8_t* GetFramebuffer() const;

    uint64_t GetCycleCount() const { return _cycleCount; }
    bool IsRunning() const { return _running; }

    Bus& GetBus() { return _bus; }
    MIPS& GetCPU() { return _cpu; }
    GPU& GetGPU() { return _gpu; }
    SPU& GetSPU() { return _spu; }
    Pad& GetPad() { return _pad; }

    void OnKeyDown(uint32_t keyCode);
    void OnKeyUp(uint32_t keyCode);
    void ReleaseInput();
    bool SetKeyboardBindings(const std::array<uint32_t, 16>& keys) {
        ReleaseInput();
        return _padMapper.SetKeyboardBindings(keys);
    }

private:
    template <typename Device, uint32_t Base>
    class RegisterAdapter : public IBusDevice {
    public:
        explicit RegisterAdapter(Device& device) : _device(device) {}

        uint32_t Read(uint32_t offset, unsigned size) override {
            uint32_t result;
            if constexpr (std::is_same_v<Device, DMA>) result = _device.ReadRegister(Base + offset, size);
            else result = _device.ReadRegister(Base + offset);
            if constexpr (std::is_same_v<Device, SPU>) {
                if (size == 4) {
                    result |= static_cast<uint32_t>(_device.ReadRegister(Base + offset + 2)) << 16;
                }
            }
            return result;
        }

        void Write(uint32_t offset, uint32_t value, unsigned size) override {
            if constexpr (std::is_same_v<Device, SPU>) {
                _device.WriteRegister(Base + offset, static_cast<uint16_t>(value));
                if (size == 4) {
                    _device.WriteRegister(Base + offset + 2, static_cast<uint16_t>(value >> 16));
                }
            } else if constexpr (std::is_same_v<Device, DMA>) {
                _device.WriteRegister(Base + offset, value, size);
            } else {
                _device.WriteRegister(Base + offset, value);
            }
        }

    private:
        Device& _device;
    };

    Bus _bus;
    MIPS _cpu;
    GPU _gpu;
    SPU _spu;
    DMA _dma;
    Timers _timers;
    CDROM _cdrom;
    MDEC _mdec;
    BIOS _bios;
    Pad _pad;
    PadMapper _padMapper;

    RegisterAdapter<DMA, 0x1F801080> _dmaDevice{_dma};
    RegisterAdapter<Timers, 0x1F801100> _timersDevice{_timers};
    RegisterAdapter<CDROM, 0x1F801800> _cdromDevice{_cdrom};
    RegisterAdapter<SPU, 0x1F801C00> _spuDevice{_spu};
    RegisterAdapter<Pad, 0x1F801040> _padDevice{_pad};

    uint64_t _cycleCount;
    bool _running;

    void InitializeDevices();
    void SyncComponents();
    void HandleFramebuffer();
};

}