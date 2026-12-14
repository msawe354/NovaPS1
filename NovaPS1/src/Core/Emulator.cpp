#include "Emulator.hpp"
#include "Bus/Bus.hpp"
#include "Pad/PadMapper.hpp"
#include "Loader/ExeLoader.hpp"
#include <iostream>

namespace nova::ps1 {

Emulator::Emulator()
    : _bus(),
      _cpu(_bus),
      _gpu(),
      _spu(),
      _dma(),
      _timers(),
      _cdrom(),
      _bios(),
      _pad(),
      _cycleCount(0),
      _running(false) {
}

Emulator::~Emulator() {
    Stop();
}

bool Emulator::Initialize() {
    InitializeDevices();
    return true;
}

void Emulator::InitializeDevices() {
    _dma.SetBus(&_bus);
    _dma.SetInterrupts(&_cpu.GetInterrupts());
    _dma.SetMDEC(&_mdec);
    _dma.SetSPU(&_spu);
    _dma.Reset();

    _timers.Reset();
    _timers.SetInterrupts(&_cpu.GetInterrupts());

    _cdrom.Reset();
    _cdrom.SetInterrupts(&_cpu.GetInterrupts());

    _pad.Reset();
    _padMapper.Reset();
    _pad.SetInterrupts(&_cpu.GetInterrupts());

    _bios.AttachBus(&_bus);
    _bios.AttachCPU(&_cpu);

    _bus.AttachDevice(0x1F801810, 0x08, &_gpu);
    _bus.AttachDevice(0x1F801820, 0x08, &_mdec);
    _bus.AttachDevice(0x1F801070, 0x08, &_cpu.GetInterrupts());
    _bus.AttachDevice(0x1F801080, 0x80, &_dmaDevice);
    _bus.AttachDevice(0x1F801100, 0x30, &_timersDevice);
    _bus.AttachDevice(0x1F801800, 0x04, &_cdromDevice);
    _bus.AttachDevice(0x1F801C00, 0x400, &_spuDevice);
    _bus.AttachDevice(0x1F801040, 0x20, &_padDevice);
}

bool Emulator::LoadBios(const std::string& path) {
    if (!_bios.Load(path)) {
        std::cerr << "[Emulator] Failed to load BIOS" << std::endl;
        return false;
    }

    std::vector<uint8_t> biosData;
    for (uint32_t i = 0; i < BIOS::BIOS_SIZE; i++) {
        biosData.push_back(_bios.Read8(i));
    }

    _bus.LoadBios(biosData);
    return true;
}

bool Emulator::LoadDisk(const std::string& path) {
    return _cdrom.LoadDisk(path);
}

bool Emulator::LoadExe(const std::string& path) {
    ExeLoader loader;
    ExeLoader::Info info{};
    if (!loader.LoadFromFile(path, _bus, &info)) return false;
    auto& regs = _cpu.GetRegisters();
    regs.SetPC(info.pc);
    regs.SetNextPC(info.pc + 4);
    regs.SetGPR(28, info.gp);
    if (info.stackBase != 0) {
        regs.SetGPR(29, info.stackBase + info.stackOffset);
        regs.SetGPR(30, info.stackBase + info.stackOffset);
    }
    std::cout << "[Emulator] PS-X EXE loaded: PC=0x" << std::hex << info.pc
              << " Load=0x" << info.loadAddress << " Size=0x" << info.loadSize << std::dec << std::endl;
    return true;
}

void Emulator::Reset() {
    _cpu.Reset();
    _gpu.Reset();
    _spu.Reset();
    _dma.Reset();
    _timers.Reset();
    _cdrom.Reset();
    _mdec.Reset();
    _pad.Reset();
    _padMapper.Reset();

    _cycleCount = 0;
    _running = false;
}

void Emulator::Stop() {
    _running = false;
}

void Emulator::SyncComponents() {
    _spu.Step(1);
    _dma.Step();
    _timers.Step(1);
    _cdrom.Step(1);
    _pad.Step(1);
}

void Emulator::Step() {
    _cpu.Step();
    SyncComponents();
    _cycleCount++;
    _gpu.SetVideoCycle(_cycleCount);
    if (_cycleCount % 564480 == 0) {
        _cpu.GetInterrupts().Request(Interrupts::IRQ_VBLANK);
    }
}

void Emulator::Run() {
    _running = true;

    while (_running) {
        Step();

        if (_cycleCount % 1000000 == 0) {
            HandleFramebuffer();
        }
    }
}

void Emulator::HandleFramebuffer() {
}

const uint8_t* Emulator::GetFramebuffer() const {
    return _gpu.GetVRAM().GetRawData();
}

void Emulator::OnKeyDown(uint32_t keyCode) {
    if (keyCode == 0x1B) {
        Stop();
        return;
    }

    _padMapper.PressKey(_pad, 0, keyCode);
}

void Emulator::OnKeyUp(uint32_t keyCode) {
    _padMapper.ReleaseKey(_pad, 0, keyCode);
}

void Emulator::ReleaseInput() {
    _padMapper.ReleaseAll(_pad, 0);
}

}