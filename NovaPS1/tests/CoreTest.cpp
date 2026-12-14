#include "Core/Emulator.hpp"
#include "Core/CDROM/CDROM.hpp"
#include "Core/Loader/ExeLoader.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>

struct TestMappedDevice : nova::ps1::IBusDevice {
    uint32_t written = 0;
    uint32_t Read(uint32_t, unsigned) override { return 0x12345678; }
    void Write(uint32_t, uint32_t value, unsigned) override { written = value; }
};

int main() {
    nova::ps1::Timers timers;
    nova::ps1::Interrupts timerInterrupts;
    timers.SetInterrupts(&timerInterrupts);
    timers.WriteRegister(0x1F801108, 3);
    timers.WriteRegister(0x1F801104, 0x18);
    timers.Step(3);
    if (timers.ReadRegister(0x1F801100) != 3 ||
        timers.ReadRegister(0x1F801108) != 3 ||
        !timerInterrupts.IsPending(nova::ps1::Interrupts::IRQ_TIMER0) ||
        !(timers.ReadRegister(0x1F801104) & 0x800) ||
        (timers.ReadRegister(0x1F801104) & 0x800)) {
        std::cerr << "Timer target, registers or status failed\n";
        return 1;
    }
    timerInterrupts.Clear(nova::ps1::Interrupts::IRQ_TIMER0);
    timers.Step(4);
    if (timers.ReadRegister(0x1F801100) != 3 ||
        timerInterrupts.IsPending(nova::ps1::Interrupts::IRQ_TIMER0)) {
        std::cerr << "Timer one-shot interrupt failed\n";
        return 1;
    }
    timers.WriteRegister(0x1F801104, 0x58);
    timers.Step(3);
    timerInterrupts.Clear(nova::ps1::Interrupts::IRQ_TIMER0);
    timers.Step(4);
    if (!timerInterrupts.IsPending(nova::ps1::Interrupts::IRQ_TIMER0)) {
        std::cerr << "Timer repeated interrupt failed\n";
        return 1;
    }
    timers.WriteRegister(0x1F801124, 0x200);
    timers.Step(15);
    if (timers.ReadRegister(0x1F801120) != 1) {
        std::cerr << "Timer 2 divider failed\n";
        return 1;
    }
    timers.Step(1);
    if (timers.ReadRegister(0x1F801120) != 2) {
        std::cerr << "Timer 2 divider boundary failed\n";
        return 1;
    }
    timers.WriteRegister(0x1F801124, 0x01);
    timers.Step(16);
    if (timers.ReadRegister(0x1F801120) != 0) {
        std::cerr << "Timer 2 synchronization stop failed\n";
        return 1;
    }
    timers.WriteRegister(0x1F801114, 0x20);
    timers.WriteRegister(0x1F801110, 0xFFFE);
    timers.Step(1);
    if (!timerInterrupts.IsPending(nova::ps1::Interrupts::IRQ_TIMER1) ||
        !(timers.ReadRegister(0x1F801114) & 0x1000)) {
        std::cerr << "Timer overflow interrupt failed\n";
        return 1;
    }

    auto emu = std::make_unique<nova::ps1::Emulator>();
    if (!emu->Initialize()) {
        std::cerr << "Emulator initialization failed\n";
        return 1;
    }
    emu->Reset();
    emu->OnKeyDown(0x58);
    emu->OnKeyDown(0x01);
    emu->OnKeyUp(0x01);
    if (emu->GetPad().GetButtonState(0) & nova::ps1::Pad::Cross) {
        std::cerr << "Mouse release cleared a held keyboard button\n";
        return 1;
    }
    emu->OnKeyDown(0x100);
    emu->OnKeyDown(0x02);
    if ((emu->GetPad().GetButtonState(0) & (nova::ps1::Pad::Left | nova::ps1::Pad::Circle)) != 0) {
        std::cerr << "Mouse input mapping failed\n";
        return 1;
    }
    emu->ReleaseInput();
    if (emu->GetPad().GetButtonState(0) != 0xFFFF) {
        std::cerr << "Input release failed\n";
        return 1;
    }
    std::array<uint32_t, 16> bindings = {0x26, 0x28, 0x25, 0x27, 0x5A, 0x43, 0x56, 0x54,
                                         0x51, 0x57, 0x41, 0x53, 0x0D, 0x10, 0x4C, 0x4E};
    if (!emu->SetKeyboardBindings(bindings)) {
        std::cerr << "Custom keyboard bindings rejected\n";
        return 1;
    }
    emu->OnKeyDown(0x58);
    if ((emu->GetPad().GetButtonState(0) & nova::ps1::Pad::Cross) == 0) {
        std::cerr << "Old keyboard binding still active\n";
        return 1;
    }
    emu->OnKeyDown(0x5A);
    emu->OnKeyDown(0x01);
    emu->OnKeyUp(0x5A);
    if (emu->GetPad().GetButtonState(0) & nova::ps1::Pad::Cross) {
        std::cerr << "Mouse binding lost after remapping\n";
        return 1;
    }
    emu->OnKeyUp(0x01);
    emu->OnKeyDown(0x100);
    if (emu->GetPad().GetButtonState(0) & nova::ps1::Pad::Left) {
        std::cerr << "Mouse steering lost after remapping\n";
        return 1;
    }
    emu->ReleaseInput();
    bindings[4] = bindings[5];
    if (emu->SetKeyboardBindings(bindings)) {
        std::cerr << "Duplicate keyboard bindings accepted\n";
        return 1;
    }
    emu->OnKeyDown(0x5A);
    if (emu->GetPad().GetButtonState(0) & nova::ps1::Pad::Cross) {
        std::cerr << "Invalid binding changed the mapping\n";
        return 1;
    }
    emu->ReleaseInput();
    auto& bus = emu->GetBus();
    bus.Write32(0x1FFFFE, 0x44332211);
    if (bus.Read32(0x1FFFFE) != 0x44332211 || bus.Read16(0x200000) != 0x4433) {
        std::cerr << "RAM mirror boundary failed\n";
        return 1;
    }
    bus.Write32(0x300, 0x12345678);
    bus.SetIsolateCache(true);
    bus.Write32(0x300, 0xFFFFFFFF);
    bus.SetIsolateCache(false);
    if (bus.Read32(0x300) != 0x12345678) {
        std::cerr << "RAM cache isolation failed\n";
        return 1;
    }
    auto mappedBus = std::make_unique<nova::ps1::Bus>();
    TestMappedDevice mappedDevice;
    mappedBus->AttachDevice(0x400, 4, &mappedDevice);
    mappedBus->Write32(0x400, 0xCAFEBABE);
    if (mappedDevice.written != 0xCAFEBABE || mappedBus->Read32(0x400) != 0x12345678) {
        std::cerr << "RAM device overlay failed\n";
        return 1;
    }

    nova::ps1::Pad serialPad;
    nova::ps1::Interrupts padInterrupts;
    serialPad.SetInterrupts(&padInterrupts);
    serialPad.PressButton(0, nova::ps1::Pad::Cross);
    serialPad.WriteRegister(0x1F801048, 0x0C);
    serialPad.WriteRegister(0x1F80104E, 2);
    serialPad.WriteRegister(0x1F80104A, 0x1003);
    serialPad.WriteRegister(0x1F801040, 0x01);
    serialPad.Step(16);
    if ((serialPad.ReadRegister(0x1F801044) & 2) == 0 ||
        serialPad.ReadRegister(0x1F801040) != 0xFF ||
        padInterrupts.IsPending(nova::ps1::Interrupts::IRQ_CONTROLLER)) {
        std::cerr << "Pad serial transfer or early ACK failed\n";
        return 1;
    }
    serialPad.Step(200);
    if (!padInterrupts.IsPending(nova::ps1::Interrupts::IRQ_CONTROLLER)) {
        std::cerr << "Pad delayed ACK interrupt failed\n";
        return 1;
    }
    auto transfer = [&](uint8_t value) {
        serialPad.WriteRegister(0x1F80104A, 0x1013);
        serialPad.WriteRegister(0x1F801040, value);
        serialPad.Step(316);
        return serialPad.ReadRegister(0x1F801040);
    };
    if (transfer(0x42) != 0x41 || transfer(0) != 0x5A ||
        transfer(0) != 0xFF || transfer(0) != 0xBF) {
        std::cerr << "Digital pad response failed\n";
        return 1;
    }
    serialPad.WriteRegister(0x1F80104A, 0x40);
    if (serialPad.GetButtonState(0) != 0xBFFF) {
        std::cerr << "Pad serial reset changed button state\n";
        return 1;
    }
    padInterrupts.Reset();
    serialPad.WriteRegister(0x1F80104E, 2);
    serialPad.WriteRegister(0x1F80104A, 0x1003);
    serialPad.WriteRegister(0x1F801040, 0x81);
    serialPad.Step(400);
    if (serialPad.ReadRegister(0x1F801040) != 0xFF ||
        padInterrupts.IsPending(nova::ps1::Interrupts::IRQ_CONTROLLER)) {
        std::cerr << "Absent memory card responded to serial transfer\n";
        return 1;
    }

    bus.Write32(0x1F8010F0, 0x12345678);
    if (bus.Read32(0x1F8010F0) != 0x12345678) {
        std::cerr << "DMA register mapping failed\n";
        return 1;
    }
    bus.Write32(0x1F8010E0, 0x10C);
    bus.Write32(0x1F8010E4, 4);
    bus.Write32(0x1F8010A4, 7);
    bus.Write32(0x1F8010E8, 0x01000002);
    emu->Step();
    if ((bus.Read32(0x1F8010E8) & 0x01000000) == 0) {
        std::cerr << "DMA manual transfer started without trigger\n";
        return 1;
    }
    bus.Write32(0x10C, 0x12345678);
    bus.Write32(0x1F8010E8, 0x11000002);
    bus.Write32(0x1F8010E8, 0);
    emu->Step();
    if (bus.Read32(0x10C) != 0x12345678) {
        std::cerr << "Cancelled DMA transfer still executed\n";
        return 1;
    }
    bus.Write16(0x1F8010F6, 0x00C0);
    bus.Write32(0x1F8010E8, 0x11000002);
    emu->Step();
    if (bus.Read32(0x10C) != 0x108 || bus.Read32(0x108) != 0x104 ||
        bus.Read32(0x104) != 0x100 || bus.Read32(0x100) != 0x00FFFFFF ||
        (bus.Read32(0x1F8010E8) & 0x11000000) != 0) {
        std::cerr << "DMA ordering table transfer failed\n";
        return 1;
    }
    if ((bus.Read32(0x1F8010F4) & 0xC0C00000u) != 0xC0C00000u ||
        (bus.Read32(0x1F801070) & (1u << nova::ps1::Interrupts::IRQ_DMA)) == 0) {
        std::cerr << "DMA completion interrupt failed\n";
        return 1;
    }
    bus.Write16(0x1F8010F6, 0x40C0);
    if ((bus.Read32(0x1F8010F4) & 0xC0000000u) != 0 ||
        (bus.Read32(0x1F801070) & (1u << nova::ps1::Interrupts::IRQ_DMA)) == 0) {
        std::cerr << "DMA interrupt acknowledge failed\n";
        return 1;
    }
    bus.Write32(0x1F801070, ~(1u << nova::ps1::Interrupts::IRQ_DMA));
    bus.Write16(0x1F801D80, 0x1234);
    bus.Write16(0x1F801D82, 0x5678);
    if (bus.Read32(0x1F801D80) != 0x56781234) {
        std::cerr << "SPU register mapping failed\n";
        return 1;
    }
    bus.Write16(0x1F801DAA, 0x0020);
    bus.Write16(0x1F801DA6, 0xFFFF);
    bus.Write16(0x1F801DA8, 0x4321);
    bus.Write16(0x1F801DA8, 0x8765);
    bus.Write32(0x600, 0x12345678);
    bus.Write32(0x604, 0xABCDEF90);
    bus.Write32(0x1F8010C0, 0x600);
    bus.Write32(0x1F8010C4, 2);
    bus.Write32(0x1F8010C8, 0x11000001);
    emu->Step();
    if (bus.Read16(0x1F801DAA) != 0x0020) {
        std::cerr << "SPU DMA unexpectedly changed the control register\n";
        return 1;
    }
    bus.Write16(0x1F801DA6, 0xFFFF);
    bus.Write16(0x1F801DAA, 0x0030);
    bus.Write32(0x1F8010C0, 0x610);
    bus.Write32(0x1F8010C4, 3);
    bus.Write32(0x1F8010C8, 0x11000000);
    emu->Step();
    if (bus.Read32(0x610) != 0x87654321 || bus.Read32(0x614) != 0x12345678 ||
        bus.Read32(0x618) != 0xABCDEF90 ||
        (bus.Read32(0x1F8010C8) & 0x01000000) != 0) {
        std::cerr << "SPU manual and DMA transfer or RAM wrapping failed\n";
        return 1;
    }
    if (bus.Read32(0x1F801814) != 0x14802000) {
        std::cerr << "GPU status mapping failed\n";
        return 1;
    }

    auto& gpu = emu->GetGPU();
    gpu.WriteGP0(0x020000FF);
    gpu.WriteGP0((5u << 16) | 1020u);
    gpu.WriteGP0((1u << 16) | 17u);
    if (gpu.GetVRAM().Read16(1008, 5) != 0x001F ||
        gpu.GetVRAM().Read16(15, 5) != 0x001F ||
        gpu.GetVRAM().Read16(16, 5) != 0) {
        std::cerr << "GPU fill rectangle alignment or wrapping failed\n";
        return 1;
    }

    gpu.WriteGP0(0xA0000000);
    gpu.WriteGP0((511u << 16) | 1023u);
    gpu.WriteGP0((2u << 16) | 3u);
    gpu.WriteGP1(0x04000002);
    if ((gpu.ReadStatus() & 0x16000000u) != 0x12000000u) {
        std::cerr << "GPU upload DMA-ready status failed\n";
        return 1;
    }
    gpu.WriteGP0(0x22221111);
    gpu.WriteGP0(0x44443333);
    gpu.WriteGP0(0x66665555);
    if (gpu.GetVRAM().Read16(1023, 511) != 0x1111 ||
        gpu.GetVRAM().Read16(0, 511) != 0x2222 ||
        gpu.GetVRAM().Read16(1, 0) != 0x6666) {
        std::cerr << "GPU upload or wrapping failed\n";
        return 1;
    }
    gpu.WriteGP0(0xC0000000);
    gpu.WriteGP0((511u << 16) | 1023u);
    gpu.WriteGP0((2u << 16) | 3u);
    gpu.WriteGP1(0x04000003);
    if ((gpu.ReadStatus() & 0x0E000000u) != 0x0A000000u) {
        std::cerr << "GPU readback ready status failed\n";
        return 1;
    }
    if (gpu.ReadData() != 0x22221111 || gpu.ReadData() != 0x44443333 ||
        gpu.ReadData() != 0x66665555) {
        std::cerr << "GPU readback failed\n";
        return 1;
    }
    if ((gpu.ReadStatus() & 0x0A000000u) != 0) {
        std::cerr << "GPU readback status did not clear\n";
        return 1;
    }
    gpu.WriteGP0(0xA0000000);
    gpu.WriteGP0(0);
    gpu.WriteGP0((1u << 16) | 1u);
    gpu.WriteGP0(0xABCD1234);
    gpu.WriteGP0(0xC0000000);
    gpu.WriteGP0(0);
    gpu.WriteGP0((1u << 16) | 1u);
    if (gpu.ReadData() != 0x1234) {
        std::cerr << "GPU odd-pixel transfer failed\n";
        return 1;
    }
    gpu.WriteGP0(0xE3000000 | (10u << 10) | 10u);
    gpu.WriteGP0(0xE4000000 | (30u << 10) | 30u);
    gpu.WriteGP0(0xE5000000 | 2u | (3u << 11));
    gpu.WriteGP0(0x6000FF00);
    gpu.WriteGP0((7u << 16) | 7u);
    gpu.WriteGP0((4u << 16) | 4u);
    if (gpu.GetVRAM().Read16(9, 10) != 0 || gpu.GetVRAM().Read16(10, 10) != 0x03E0 ||
        gpu.GetVRAM().Read16(12, 13) != 0x03E0 || gpu.GetVRAM().Read16(13, 13) != 0) {
        std::cerr << "GPU rectangle clipping or offset failed\n";
        return 1;
    }
    gpu.WriteGP0(0x200000FF);
    gpu.WriteGP0((12u << 16) | 12u);
    gpu.WriteGP0((12u << 16) | 20u);
    gpu.WriteGP0((20u << 16) | 12u);
    if (gpu.GetVRAM().Read16(15, 16) != 0x001F || gpu.GetVRAM().Read16(25, 25) != 0) {
        std::cerr << "GPU flat triangle failed\n";
        return 1;
    }
    auto spriteGpuStorage = std::make_unique<nova::ps1::GPU>();
    auto& spriteGpu = *spriteGpuStorage;
    auto& spriteVram = spriteGpu.GetVRAM();
    spriteGpu.WriteGP0(0xE3000000);
    spriteGpu.WriteGP0(0xE4000000 | (511u << 10) | 1023u);
    spriteGpu.WriteGP0(0xE1000012);
    spriteVram.Write16(128, 256, 0x0321);
    spriteVram.Write16(17, 300, 0x001F);
    spriteVram.Write16(18, 300, 0x03E0);
    spriteVram.Write16(12, 10, 0x7C00);
    spriteGpu.WriteGP0(0x65000000);
    spriteGpu.WriteGP0((10u << 16) | 10u);
    spriteGpu.WriteGP0((300u << 22) | (1u << 16));
    spriteGpu.WriteGP0((1u << 16) | 3u);
    if (spriteVram.Read16(10, 10) != 0x001F || spriteVram.Read16(11, 10) != 0x03E0 ||
        spriteVram.Read16(12, 10) != 0x7C00) {
        std::cerr << "GPU indexed textured rectangle failed\n";
        return 1;
    }
    spriteGpu.WriteGP0(0x80000000);
    spriteGpu.WriteGP0((10u << 16) | 10u);
    spriteGpu.WriteGP0((20u << 16) | 1023u);
    spriteGpu.WriteGP0((1u << 16) | 2u);
    if (spriteVram.Read16(1023, 20) != 0x001F || spriteVram.Read16(0, 20) != 0x03E0) {
        std::cerr << "GPU VRAM copy or wrapping failed\n";
        return 1;
    }
    spriteGpu.WriteGP0(0x500000FF);
    spriteGpu.WriteGP0((30u << 16) | 30u);
    spriteGpu.WriteGP0(0x00FF0000);
    spriteGpu.WriteGP0((30u << 16) | 34u);
    if (spriteVram.Read16(30, 30) != 0x001F || spriteVram.Read16(32, 30) != 0x3C10 ||
        spriteVram.Read16(34, 30) != 0x7C00) {
        std::cerr << "GPU Gouraud line failed\n";
        return 1;
    }
    spriteGpu.WriteGP0(0x4800FF00);
    spriteGpu.WriteGP0((40u << 16) | 40u);
    spriteGpu.WriteGP0((40u << 16) | 42u);
    spriteGpu.WriteGP0((42u << 16) | 42u);
    spriteGpu.WriteGP0(0x50005000);
    spriteGpu.WriteGP0(0x680000FF);
    spriteGpu.WriteGP0((44u << 16) | 44u);
    if (spriteVram.Read16(41, 40) != 0x03E0 || spriteVram.Read16(42, 41) != 0x03E0 ||
        spriteVram.Read16(44, 44) != 0x001F) {
        std::cerr << "GPU polyline or command termination failed\n";
        return 1;
    }
    spriteVram.Write16(128, 256, 0x03E0);
    spriteGpu.WriteGP0(0x25000000);
    spriteGpu.WriteGP0((60u << 16) | 60u);
    spriteGpu.WriteGP0(0);
    spriteGpu.WriteGP0((60u << 16) | 64u);
    spriteGpu.WriteGP0(0x01120000);
    spriteGpu.WriteGP0((64u << 16) | 60u);
    spriteGpu.WriteGP0(0);
    if (spriteVram.Read16(60, 60) != 0x03E0 || spriteVram.Read16(62, 62) != 0) {
        std::cerr << "GPU textured polygon failed\n";
        return 1;
    }
    spriteGpu.WriteGP0(0x34808080);
    spriteGpu.WriteGP0((70u << 16) | 70u);
    spriteGpu.WriteGP0(0);
    spriteGpu.WriteGP0(0x00808080);
    spriteGpu.WriteGP0((70u << 16) | 74u);
    spriteGpu.WriteGP0(0x01120000);
    spriteGpu.WriteGP0(0x00808080);
    spriteGpu.WriteGP0((74u << 16) | 70u);
    spriteGpu.WriteGP0(0);
    if (spriteVram.Read16(70, 70) != 0x03E0) {
        std::cerr << "GPU shaded textured polygon failed\n";
        return 1;
    }
    spriteGpu.WriteGP0(0x300000FF);
    spriteGpu.WriteGP0((80u << 16) | 80u);
    spriteGpu.WriteGP0(0x0000FF00);
    spriteGpu.WriteGP0((80u << 16) | 84u);
    spriteGpu.WriteGP0(0x00FF0000);
    spriteGpu.WriteGP0((84u << 16) | 80u);
    if (spriteVram.Read16(80, 80) != 0x0C77 || spriteVram.Read16(83, 83) != 0) {
        std::cerr << "GPU Gouraud polygon interpolation failed\n";
        return 1;
    }
    const uint16_t blendExpected[] = {
        static_cast<uint16_t>(13 | (14 << 5) | (17 << 10)),
        static_cast<uint16_t>(26 | (28 << 5) | (31 << 10)),
        static_cast<uint16_t>(0 | (12 << 5) | (26 << 10)),
        static_cast<uint16_t>(14 | (22 << 5) | (31 << 10))
    };
    for (unsigned mode = 0; mode < 4; ++mode) {
        spriteVram.Write16(90, 90, 10 | (20 << 5) | (30 << 10));
        spriteGpu.WriteGP0(0xE1000000 | (mode << 5));
        spriteGpu.WriteGP0(0x22204080);
        spriteGpu.WriteGP0((90u << 16) | 90u);
        spriteGpu.WriteGP0((90u << 16) | 94u);
        spriteGpu.WriteGP0((94u << 16) | 90u);
        if (spriteVram.Read16(90, 90) != blendExpected[mode]) {
            std::cerr << "GPU semi-transparent polygon blending failed\n";
            return 1;
        }
    }
    spriteVram.Write16(100, 100, 0x801F);
    spriteGpu.WriteGP0(0xE6000002);
    spriteGpu.WriteGP0(0x32204080);
    spriteGpu.WriteGP0((100u << 16) | 100u);
    spriteGpu.WriteGP0(0x00204080);
    spriteGpu.WriteGP0((100u << 16) | 104u);
    spriteGpu.WriteGP0(0x00204080);
    spriteGpu.WriteGP0((104u << 16) | 100u);
    if (spriteVram.Read16(100, 100) != 0x801F || spriteVram.Read16(101, 100) == 0) {
        std::cerr << "GPU semi-transparent Gouraud polygon or mask failed\n";
        return 1;
    }
    spriteGpu.WriteGP0(0xE6000000);
    auto geometryGpuStorage = std::make_unique<nova::ps1::GPU>();
    auto& geometryGpu = *geometryGpuStorage;
    auto& geometryVram = geometryGpu.GetVRAM();
    geometryGpu.WriteGP0(0xE4000000 | (511u << 10) | 1023u);
    auto point = [](int x, int y) {
        return (static_cast<uint32_t>(static_cast<uint16_t>(y)) << 16) |
            static_cast<uint16_t>(x);
    };
    for (unsigned reverse = 0; reverse < 2; ++reverse) {
        unsigned x = 20 + reverse * 20;
        geometryGpu.WriteGP0(0x200000FF);
        geometryGpu.WriteGP0(point(x, 20));
        geometryGpu.WriteGP0(point(x + (reverse ? 0 : 8), 20 + (reverse ? 8 : 0)));
        geometryGpu.WriteGP0(point(x + (reverse ? 8 : 0), 20 + (reverse ? 0 : 8)));
        if (geometryVram.Read16(x + 2, 22) != 0x001F) {
            std::cerr << "GPU flat triangle winding failed\n";
            return 1;
        }
    }
    geometryGpu.WriteGP0(0x2900FF00);
    geometryGpu.WriteGP0(point(60, 20));
    geometryGpu.WriteGP0(point(68, 20));
    geometryGpu.WriteGP0(point(60, 28));
    geometryGpu.WriteGP0(point(68, 28));
    if (geometryVram.Read16(61, 21) != 0x03E0 || geometryVram.Read16(66, 26) != 0x03E0) {
        std::cerr << "GPU flat quad halves failed\n";
        return 1;
    }
    geometryGpu.WriteGP0(0x380000FF);
    geometryGpu.WriteGP0(point(80, 20));
    geometryGpu.WriteGP0(0x000000FF);
    geometryGpu.WriteGP0(point(88, 20));
    geometryGpu.WriteGP0(0x000000FF);
    geometryGpu.WriteGP0(point(80, 28));
    geometryGpu.WriteGP0(0x000000FF);
    geometryGpu.WriteGP0(point(88, 28));
    if (geometryVram.Read16(81, 21) != 0x001F || geometryVram.Read16(86, 26) != 0x001F) {
        std::cerr << "GPU Gouraud quad halves failed\n";
        return 1;
    }
    for (unsigned shaded = 0; shaded < 2; ++shaded) {
        geometryGpu.WriteGP0(shaded ? 0x300000FF : 0x200000FF);
        geometryGpu.WriteGP0(point(-1, 50));
        if (shaded) geometryGpu.WriteGP0(0x000000FF);
        geometryGpu.WriteGP0(point(1023, 50));
        if (shaded) geometryGpu.WriteGP0(0x000000FF);
        geometryGpu.WriteGP0(point(0, 60));
        geometryGpu.WriteGP0(shaded ? 0x300000FF : 0x200000FF);
        geometryGpu.WriteGP0(point(40, -1));
        if (shaded) geometryGpu.WriteGP0(0x000000FF);
        geometryGpu.WriteGP0(point(50, 0));
        if (shaded) geometryGpu.WriteGP0(0x000000FF);
        geometryGpu.WriteGP0(point(40, 511));
    }
    if (geometryVram.Read16(0, 51) != 0 || geometryVram.Read16(41, 1) != 0) {
        std::cerr << "GPU oversized polygon rejection failed\n";
        return 1;
    }
    for (unsigned depth = 0; depth < 3; ++depth) {
        for (unsigned shape = 0; shape < 6; ++shape) {
            for (uint16_t texel : {uint16_t{0}, uint16_t{0x8000}, uint16_t{0x001F}}) {
                geometryGpu.Reset();
                geometryGpu.WriteGP0(0xE4000000 | (511u << 10) | 1023u);
                uint32_t page = 0x12 | (depth << 7);
                geometryGpu.WriteGP0(0xE1000000 | page);
                for (unsigned y = 0; y < 8; ++y)
                    for (unsigned x = 0; x < 8; ++x)
                        geometryVram.Write16(128 + x, 256 + y, depth == 2 ? texel : 0);
                geometryVram.Write16(16, 300, texel);
                geometryVram.Write16(11, 11, 0x03E0);
                geometryVram.Write16(16, 16, 0x03E0);
                uint32_t clut = (300u << 22) | (1u << 16);
                bool shaded = shape == 3 || shape == 4;
                bool quad = shape == 1 || shape == 4;
                geometryGpu.WriteGP0(shape == 0 ? 0x25000000 :
                                     shape == 1 ? 0x2D000000 :
                                     shape == 2 ? 0x65000000 :
                                     shape == 3 ? 0x35000000 :
                                     shape == 4 ? 0x3D000000 : 0x25000000);
                geometryGpu.WriteGP0(point(10, 10));
                geometryGpu.WriteGP0(clut);
                if (shape == 2) {
                    geometryGpu.WriteGP0((8u << 16) | 8u);
                } else {
                    if (shaded) geometryGpu.WriteGP0(0x00808080);
                    geometryGpu.WriteGP0(shape == 5 ? point(10, 18) : point(18, 10));
                    geometryGpu.WriteGP0(page << 16);
                    if (shaded) geometryGpu.WriteGP0(0x00808080);
                    geometryGpu.WriteGP0(shape == 5 ? point(18, 10) : point(10, 18));
                    geometryGpu.WriteGP0(0);
                    if (quad) {
                        if (shaded) geometryGpu.WriteGP0(0x00808080);
                        geometryGpu.WriteGP0(point(18, 18));
                        geometryGpu.WriteGP0(0);
                    }
                }
                uint16_t expected = texel ? texel : 0x03E0;
                if (geometryVram.Read16(11, 11) != expected ||
                    ((quad || shape == 2) && geometryVram.Read16(16, 16) != expected)) {
                    std::cerr << "GPU texture color key, CLUT, page, or quad failed: depth="
                              << depth << " shape=" << shape << " texel=" << std::hex << texel
                              << " first=" << geometryVram.Read16(11, 11)
                              << " second=" << geometryVram.Read16(16, 16) << std::dec << "\n";
                    return 1;
                }
            }
        }
    }
    gpu.WriteGP1(0x03000000);
    gpu.WriteGP1(0x04000002);
    if ((gpu.ReadStatus() & 0x00800000u) != 0 ||
        (gpu.ReadStatus() & 0x60000000u) != 0x40000000u) {
        std::cerr << "GPU display or DMA status failed\n";
        return 1;
    }
    gpu.WriteGP1(0x08000009);
    gpu.WriteGP1(0x07000000 | 35u | (291u << 10));
    if (gpu.GetDisplayWidth() != 320 || gpu.GetDisplayHeight() != 256 ||
        !(gpu.ReadStatus() & (1u << 20))) {
        std::cerr << "GPU PAL display range or status failed\n";
        return 1;
    }
    gpu.WriteGP1(0x08000001);
    if (gpu.GetDisplayHeight() != 240 || (gpu.ReadStatus() & (1u << 20))) {
        std::cerr << "GPU NTSC display height or status failed\n";
        return 1;
    }
    gpu.WriteGP1(0x0800002D);
    gpu.WriteGP1(0x07000000 | 35u | (275u << 10));
    if (gpu.GetDisplayHeight() != 480) {
        std::cerr << "GPU interlaced display height failed\n";
        return 1;
    }
    gpu.SetVideoCycle(0);
    if (gpu.ReadStatus() & 0x80000000u) {
        std::cerr << "GPU even field status failed\n";
        return 1;
    }
    gpu.SetVideoCycle(564480);
    if (!(gpu.ReadStatus() & 0x80000000u)) {
        std::cerr << "GPU odd field status failed\n";
        return 1;
    }
    gpu.SetVideoCycle(564480 + 515000);
    if (gpu.ReadStatus() & 0x80000000u) {
        std::cerr << "GPU vertical blank field status failed\n";
        return 1;
    }
    gpu.WriteGP1(0x08000001);
    gpu.SetVideoCycle(2146);
    if (!(gpu.ReadStatus() & 0x80000000u)) {
        std::cerr << "GPU scanline status failed\n";
        return 1;
    }
    gpu.WriteGP1(0x07000000 | 50u | (50u << 10));
    if (gpu.GetDisplayHeight() != 0) {
        std::cerr << "GPU empty display range failed\n";
        return 1;
    }
    gpu.WriteGP1(0);
    if (gpu.GetDisplayHeight() != 240 || (gpu.ReadStatus() & (1u << 20))) {
        std::cerr << "GPU display reset failed\n";
        return 1;
    }

    auto directory = std::filesystem::temp_directory_path() /
        ("nova-cdrom-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directory(directory);
    auto bin = directory / "game.bin";
    auto cue = directory / "game.cue";
    auto exe = directory / "program.exe";
    auto regionBin = directory / "region.bin";
    auto trackCue = directory / "tracks.cue";
    std::vector<uint8_t> program(0x804, 0);
    const char magic[] = "PS-X EXE";
    for (unsigned i = 0; i < 8; ++i) program[i] = static_cast<uint8_t>(magic[i]);
    auto writeWord = [&program](size_t offset, uint32_t value) {
        for (unsigned i = 0; i < 4; ++i) program[offset + i] = static_cast<uint8_t>(value >> (i * 8));
    };
    writeWord(0x10, 0x80010000);
    writeWord(0x14, 0x80012340);
    writeWord(0x18, 0x80010000);
    writeWord(0x1C, 4);
    writeWord(0x30, 0x801F0000);
    writeWord(0x34, 0x100);
    writeWord(0x800, 0x2408002A);
    {
        std::ofstream file(exe, std::ios::binary);
        file.write(reinterpret_cast<const char*>(program.data()), program.size());
    }
    auto exeEmu = std::make_unique<nova::ps1::Emulator>();
    exeEmu->Initialize();
    exeEmu->Reset();
    bool exeLoaded = exeEmu->LoadExe(exe.string());
    auto& exeRegs = exeEmu->GetCPU().GetRegisters();
    bool exeRegisters = exeLoaded && exeRegs.GetPC() == 0x80010000 &&
        exeRegs.GetGPR(28) == 0x80012340 && exeRegs.GetGPR(29) == 0x801F0100 &&
        exeRegs.GetGPR(30) == 0x801F0100;
    exeEmu->Step();
    bool exeExecuted = exeRegs.GetGPR(8) == 42 && exeRegs.GetPC() == 0x80010004;
    nova::ps1::ExeLoader exeLoader;
    writeWord(0x1C, 8);
    bool truncatedExeRejected = !exeLoader.Load(program, exeEmu->GetBus());
    writeWord(0x1C, 4);
    writeWord(0x18, 0x1F801810);
    bool invalidExeAddressRejected = !exeLoader.Load(program, exeEmu->GetBus());
    writeWord(0x18, 0x801FFFFF);
    bool crossingRamRejected = !exeLoader.Load(program, exeEmu->GetBus());
    program[7] = '!';
    bool invalidSignatureRejected = !exeLoader.Load(program, exeEmu->GetBus());
    std::filesystem::remove(exe);
    if (!exeRegisters || !exeExecuted || !truncatedExeRejected || !invalidExeAddressRejected ||
        !crossingRamRejected || !invalidSignatureRejected ||
        exeEmu->GetBus().Read32(0x80010000) != 0x2408002A) {
        std::cerr << "PS-X EXE loading or execution failed\n";
        return 1;
    }
    exeEmu->Reset();
    auto& gteCpu = exeEmu->GetCPU();
    auto& gteRegs = gteCpu.GetRegisters();
    auto& gteBus = exeEmu->GetBus();
    gteRegs.SetCOP2Control(0, 0x1000);
    gteRegs.SetCOP2Control(2, 0x1000);
    gteRegs.SetCOP2Control(4, 0x1000);
    gteRegs.SetCOP2Control(26, 100);
    for (unsigned i = 0; i < 3; ++i) {
        gteRegs.SetCOP2(i * 2, ((20 + i * 10) << 16) | (10 + i * 10));
        gteRegs.SetCOP2(i * 2 + 1, 100);
    }
    gteBus.Write32(0x80010000, 0x4A280030);
    gteRegs.SetPC(0x80010000);
    gteRegs.SetNextPC(0x80010004);
    exeEmu->Step();
    bool tripleProjection = gteRegs.GetPC() == 0x80010004 &&
        gteRegs.GetCOP2(12) == ((20u << 16) | 10u) &&
        gteRegs.GetCOP2(13) == ((30u << 16) | 20u) &&
        gteRegs.GetCOP2(14) == ((40u << 16) | 30u) &&
        gteRegs.GetCOP2(17) == 100 && gteRegs.GetCOP2(18) == 100 &&
        gteRegs.GetCOP2(19) == 100;
    gteRegs.SetCOP2Control(29, 0x0800);
    gteBus.Write32(0x80010004, 0x4A00002D);
    gteBus.Write32(0x80010008, 0x48083800);
    gteBus.Write32(0x8001000C, 0);
    gteBus.Write32(0x80010010, 0);
    exeEmu->Step();
    exeEmu->Step();
    exeEmu->Step();
    bool averagedDepth = gteRegs.GetGPR(8) == 150 && gteRegs.GetCOP2(7) == 150;
    if (!tripleProjection || !averagedDepth) {
        std::cerr << "GTE command dispatch, registers, or projection failed\n";
        return 1;
    }
    nova::ps1::Registers projectionRegisters;
    nova::ps1::GTE projection(projectionRegisters);
    projection.WriteControl(0, 0x1000);
    projection.WriteControl(2, 0x1000);
    projection.WriteControl(4, 0x1000);
    projection.WriteControl(26, 100);
    projection.WriteControl(27, 1);
    for (uint32_t depth : {0u, 50u, 51u}) {
        projection.WriteData(0, (static_cast<uint32_t>(static_cast<uint16_t>(-30000)) << 16) | 30000);
        projection.WriteData(1, depth);
        projection.Execute(0x00080001);
        uint32_t flags = projection.ReadControl(31);
        bool saturated = depth <= 50;
        if (projection.ReadData(19) != depth ||
            projection.ReadData(14) != 0xFC0003FF ||
            (flags & ((1u << 14) | (1u << 13))) != ((1u << 14) | (1u << 13)) ||
            ((flags & (1u << 17)) != 0) != saturated ||
            (saturated ? projection.ReadData(24) != 0x1FFFF :
                (projection.ReadData(24) == 0 || projection.ReadData(24) >= 0x1FFFF))) {
            std::cerr << "GTE RTPS divide saturation or screen clamping failed\n";
            return 1;
        }
    }
    for (unsigned i = 0; i < 3; ++i) {
        projection.WriteData(i * 2, (static_cast<uint32_t>(static_cast<uint16_t>(-30000)) << 16) | 30000);
        projection.WriteData(i * 2 + 1, i == 0 ? 0 : i == 1 ? 50 : 51);
    }
    projection.Execute(0x00080030);
    if (projection.ReadData(17) != 0 || projection.ReadData(18) != 50 ||
        projection.ReadData(19) != 51 ||
        (projection.ReadControl(31) & ((1u << 31) | (1u << 17))) != ((1u << 31) | (1u << 17)) ||
        projection.ReadData(12) != 0xFC0003FF || projection.ReadData(13) != 0xFC0003FF ||
        projection.ReadData(14) != 0xFC0003FF) {
        std::cerr << "GTE RTPT divide flags or FIFO failed\n";
        return 1;
    }
    projection.WriteData(12, point(1, 2));
    projection.WriteData(13, point(4, 2));
    projection.WriteData(14, point(1, 6));
    projection.WriteData(16, 0x7FFF);
    projection.WriteData(17, 0xFFFF);
    projection.Execute(0x06);
    if (projection.ReadData(24) != 12 || projection.ReadControl(31) != 0) {
        std::cerr << "GTE NCLIP counterclockwise area failed\n";
        return 1;
    }
    projection.WriteData(13, point(1, 6));
    projection.WriteData(14, point(4, 2));
    projection.Execute(0x06);
    if (projection.ReadData(24) != static_cast<uint32_t>(-12) || projection.ReadControl(31) != 0) {
        std::cerr << "GTE NCLIP clockwise area failed\n";
        return 1;
    }
    projection.WriteData(12, point(-32768, -32768));
    projection.WriteData(13, point(32767, -32768));
    projection.WriteData(14, point(-32768, 32767));
    projection.Execute(0x06);
    if (projection.ReadData(24) != static_cast<uint32_t>(int64_t{65535} * 65535) ||
        projection.ReadControl(31) != 0x80010000) {
        std::cerr << "GTE NCLIP overflow or MAC0 failed\n";
        return 1;
    }
    projection.WriteData(16, 100);
    projection.WriteData(17, 200);
    projection.WriteData(18, 300);
    projection.WriteData(19, 400);
    projection.WriteControl(29, 0x1000);
    projection.WriteControl(30, 0x0800);
    projection.Execute(0x2D);
    if (projection.ReadData(24) != 900u * 0x1000 || projection.ReadData(7) != 900 ||
        projection.ReadControl(31) != 0) {
        std::cerr << "GTE AVSZ3 coefficient or depth failed\n";
        return 1;
    }
    projection.Execute(0x2E);
    if (projection.ReadData(24) != 1000u * 0x0800 || projection.ReadData(7) != 500 ||
        projection.ReadControl(31) != 0) {
        std::cerr << "GTE AVSZ4 coefficient or depth failed\n";
        return 1;
    }
    projection.WriteControl(29, 0xFFFF);
    projection.Execute(0x2D);
    if (projection.ReadData(24) != static_cast<uint32_t>(-900) ||
        projection.ReadData(7) != 0 || projection.ReadControl(31) != 0x80040000) {
        std::cerr << "GTE negative depth coefficient or saturation failed\n";
        return 1;
    }
    for (unsigned i = 16; i <= 19; ++i) projection.WriteData(i, 0xFFFF);
    projection.WriteControl(30, 0x7FFF);
    projection.Execute(0x2E);
    int64_t largeDepth = int64_t{4} * 0xFFFF * 0x7FFF;
    if (projection.ReadData(24) != static_cast<uint32_t>(largeDepth) ||
        projection.ReadData(7) != 0xFFFF || projection.ReadControl(31) != 0x80050000) {
        std::cerr << "GTE depth overflow or saturation failed\n";
        return 1;
    }
    nova::ps1::Registers vectorRegisters;
    nova::ps1::GTE vectorGte(vectorRegisters);
    vectorGte.WriteControl(0, 0x1000);
    vectorGte.WriteControl(2, 0x1000);
    vectorGte.WriteControl(4, 0x1000);
    const int vectors[3][3] = {{3, -4, 5}, {-6, 7, 8}, {9, 10, -11}};
    for (unsigned v = 0; v < 3; ++v) {
        vectorGte.WriteData(v * 2, point(vectors[v][0], vectors[v][1]));
        vectorGte.WriteData(v * 2 + 1, static_cast<uint16_t>(vectors[v][2]));
    }
    for (unsigned v = 0; v < 4; ++v) {
        if (v == 3) {
            vectorGte.WriteData(9, 12);
            vectorGte.WriteData(10, static_cast<uint16_t>(-13));
            vectorGte.WriteData(11, 14);
        }
        vectorGte.Execute(0x80012 | (v << 15) | (3u << 13));
        const int expected[3] = {v == 3 ? 12 : vectors[v][0],
                                 v == 3 ? -13 : vectors[v][1],
                                 v == 3 ? 14 : vectors[v][2]};
        for (unsigned i = 0; i < 3; ++i) {
            if (vectorGte.ReadData(25 + i) != static_cast<uint32_t>(expected[i]) ||
                static_cast<int16_t>(vectorGte.ReadData(9 + i)) != expected[i] ||
                vectorGte.ReadControl(31) != 0) {
                std::cerr << "GTE MVMVA vector selection or shift failed\n";
                return 1;
            }
        }
    }
    vectorGte.WriteControl(5, 2);
    vectorGte.WriteControl(6, static_cast<uint32_t>(-3));
    vectorGte.WriteControl(7, 4);
    vectorGte.Execute(0x80012);
    if (vectorGte.ReadData(25) != 5 || vectorGte.ReadData(26) != static_cast<uint32_t>(-7) ||
        vectorGte.ReadData(27) != 9) {
        std::cerr << "GTE MVMVA translation failed\n";
        return 1;
    }
    vectorGte.WriteControl(13, 40000);
    vectorGte.Execute(0x80012 | (1u << 13) | (1u << 10));
    if (vectorGte.ReadData(25) != 40003 || vectorGte.ReadData(9) != 32767 ||
        vectorGte.ReadData(10) != 0 ||
        (vectorGte.ReadControl(31) & 0x81800000u) != 0x81800000u) {
        std::cerr << "GTE MVMVA background or saturation flags failed\n";
        return 1;
    }
    vectorGte.Execute(0x12 | (3u << 13));
    if (vectorGte.ReadData(25) != 3 * 4096 ||
        vectorGte.ReadData(26) != static_cast<uint32_t>(-4 * 4096)) {
        std::cerr << "GTE MVMVA unshifted MAC failed\n";
        return 1;
    }
    vectorGte.Execute(0x80012 | (2u << 13));
    if (vectorGte.ReadData(25) != 0 || vectorGte.ReadData(26) != static_cast<uint32_t>(-4) ||
        vectorGte.ReadData(27) != 5) {
        std::cerr << "GTE MVMVA far-color behavior failed\n";
        return 1;
    }
    vectorGte.WriteControl(8, 0x1000);
    vectorGte.WriteControl(10, 0x1000);
    vectorGte.WriteControl(12, 0x1000);
    vectorGte.Execute(0x80012 | (1u << 17) | (3u << 13));
    if (vectorGte.ReadData(25) != 3 || vectorGte.ReadData(26) != static_cast<uint32_t>(-4) ||
        vectorGte.ReadData(27) != 5) {
        std::cerr << "GTE MVMVA matrix selection failed\n";
        return 1;
    }
    vectorGte.WriteControl(0, 2);
    vectorGte.WriteControl(2, 3);
    vectorGte.WriteControl(4, 4);
    vectorGte.WriteData(9, 5);
    vectorGte.WriteData(10, 6);
    vectorGte.WriteData(11, 7);
    vectorGte.Execute(0x0C);
    if (vectorGte.ReadData(25) != static_cast<uint32_t>(-3) ||
        vectorGte.ReadData(26) != 6 || vectorGte.ReadData(27) != static_cast<uint32_t>(-3) ||
        vectorGte.ReadControl(31) != 0) {
        std::cerr << "GTE OP cross product failed\n";
        return 1;
    }
    vectorGte.WriteData(9, 300);
    vectorGte.WriteData(10, static_cast<uint16_t>(-400));
    vectorGte.WriteData(11, 2);
    vectorGte.Execute(0x28);
    if (vectorGte.ReadData(25) != 90000 || vectorGte.ReadData(26) != 160000 ||
        vectorGte.ReadData(27) != 4 || vectorGte.ReadData(9) != 32767 ||
        vectorGte.ReadData(10) != 32767 || vectorGte.ReadControl(31) != 0x81800000) {
        std::cerr << "GTE SQR unshifted result or flags failed\n";
        return 1;
    }
    vectorGte.WriteData(9, 300);
    vectorGte.WriteData(10, static_cast<uint16_t>(-400));
    vectorGte.WriteData(11, 2);
    vectorGte.Execute(0x80028);
    if (vectorGte.ReadData(25) != 21 || vectorGte.ReadData(26) != 39 ||
        vectorGte.ReadData(27) != 0 || vectorGte.ReadControl(31) != 0) {
        std::cerr << "GTE SQR shifted result failed\n";
        return 1;
    }
    vectorGte.WriteData(6, 0xA5000000);
    vectorGte.WriteData(8, 2048);
    vectorGte.WriteData(9, 32);
    vectorGte.WriteData(10, static_cast<uint16_t>(-64));
    vectorGte.WriteData(11, 96);
    vectorGte.WriteData(20, 0x12345678);
    vectorGte.WriteData(21, 0x23456789);
    vectorGte.WriteData(22, 0x3456789A);
    vectorGte.WriteData(24, 0xABCDEF12);
    vectorGte.Execute(0x8003D);
    if (vectorGte.ReadData(25) != 16 || vectorGte.ReadData(26) != static_cast<uint32_t>(-32) ||
        vectorGte.ReadData(27) != 48 || vectorGte.ReadData(9) != 16 ||
        vectorGte.ReadData(10) != static_cast<uint32_t>(-32) || vectorGte.ReadData(11) != 48 ||
        vectorGte.ReadData(20) != 0x23456789 || vectorGte.ReadData(21) != 0x3456789A ||
        vectorGte.ReadData(22) != 0xA5030001 || vectorGte.ReadData(24) != 0xABCDEF12 ||
        vectorGte.ReadControl(31) != 0x00100000) {
        std::cerr << "GTE GPF interpolation or color FIFO failed\n";
        return 1;
    }
    vectorGte.Execute(0x8003E);
    if (vectorGte.ReadData(25) != 24 || vectorGte.ReadData(26) != static_cast<uint32_t>(-48) ||
        vectorGte.ReadData(27) != 72 || vectorGte.ReadData(22) != 0xA5040001 ||
        vectorGte.ReadControl(31) != 0x00100000) {
        std::cerr << "GTE GPL accumulation failed\n";
        return 1;
    }
    vectorGte.WriteData(8, 3);
    vectorGte.WriteData(9, 32767);
    vectorGte.WriteData(10, 1);
    vectorGte.WriteData(11, static_cast<uint16_t>(-1));
    vectorGte.Execute(0x43D);
    if (vectorGte.ReadData(25) != 98301 || vectorGte.ReadData(26) != 3 ||
        vectorGte.ReadData(27) != static_cast<uint32_t>(-3) ||
        vectorGte.ReadData(9) != 32767 || vectorGte.ReadData(10) != 3 ||
        vectorGte.ReadData(11) != 0 || vectorGte.ReadData(22) != 0xA50000FF ||
        vectorGte.ReadControl(31) != 0x81680000) {
        std::cerr << "GTE GPF unshifted saturation failed\n";
        return 1;
    }
    vectorGte.WriteData(12, 1);
    vectorGte.WriteData(13, 2);
    vectorGte.WriteData(14, 3);
    vectorGte.WriteData(15, 4);
    if (vectorGte.ReadData(12) != 2 || vectorGte.ReadData(13) != 3 ||
        vectorGte.ReadData(14) != 4 || vectorGte.ReadData(15) != 4) {
        std::cerr << "GTE screen FIFO push or mirror failed\n";
        return 1;
    }
    gteCpu.Reset();
    gteRegs.SetPC(0x80010000);
    gteRegs.SetGPR(4, 0x1234FFFD);
    gteBus.Write32(0x80010000, 0x48844800); // MTC2 r4, IR1
    gteBus.Write32(0x80010004, 0x48024800); // MFC2 r2, IR1
    gteBus.Write32(0x80010008, 0);
    gteBus.Write32(0x8001000C, 0x48C4D000); // CTC2 r4, H
    gteBus.Write32(0x80010010, 0x4843D000); // CFC2 r3, H
    gteBus.Write32(0x80010014, 0);
    for (unsigned i = 0; i < 6; ++i) gteCpu.Step();
    if (gteRegs.GetGPR(2) != 0xFFFFFFFD || gteRegs.GetGPR(3) != 0xFFFFFFFD) {
        std::cerr << "GTE signed register reads via MFC2/CFC2 failed\n";
        return 1;
    }
    struct LeadingBitsCase { uint32_t input, expected; };
    const LeadingBitsCase leadingBits[] = {
        {0x04003230, 5}, {0, 32}, {0xFFFFFFFF, 32},
        {0x80000000, 1}, {0x7FFFFFFF, 1}
    };
    for (const auto& test : leadingBits) {
        gteCpu.Reset();
        gteRegs.SetPC(0x80010000);
        gteRegs.SetGPR(4, test.input);
        gteBus.Write32(0x80010000, 0x4884F000);
        gteBus.Write32(0x80010004, 0x4802F800);
        gteBus.Write32(0x80010008, 0);
        gteCpu.Step();
        gteCpu.Step();
        gteCpu.Step();
        if (gteRegs.GetGPR(2) != test.expected || gteRegs.GetCOP2(30) != test.input) {
            std::cerr << "GTE leading sign-bit count via MTC2/MFC2 failed\n";
            return 1;
        }
    }
    gteCpu.Reset();
    gteRegs.SetPC(0x80010000);
    gteRegs.SetGPR(4, 0x80011000);
    gteBus.Write32(0x80011100, 0x04003230);
    gteBus.Write32(0x80010000, 0xC89E0100);
    gteBus.Write32(0x80010004, 0x4884F800);
    gteBus.Write32(0x80010008, 0x4802F800);
    gteBus.Write32(0x8001000C, 0);
    for (unsigned i = 0; i < 4; ++i) gteCpu.Step();
    if (gteRegs.GetGPR(2) != 5) {
        std::cerr << "GTE leading sign-bit count via LWC2 or read-only result failed\n";
        return 1;
    }
    gteBus.Write32(0x1F801824, 0x60000000);
    gteBus.Write32(0x1F801820, 0x40000001);
    for (unsigned i = 0; i < 32; ++i) gteBus.Write32(0x1F801820, 0x01010101);
    gteBus.Write32(0x1F801820, 0x60000000);
    for (unsigned i = 0; i < 32; ++i)
        gteBus.Write32(0x1F801820, i < 4 ? 0x40004000 : 0);
    gteBus.Write32(0x1F801820, 0x38000006);
    for (unsigned i = 0; i < 6; ++i)
        gteBus.Write32(0x1000 + i * 4, i < 2 ? 0xFE000400 : 0xFE000500);
    gteBus.Write32(0x1F801090, 0x2000);
    gteBus.Write32(0x1F801094, 128);
    gteBus.Write32(0x1F801098, 0x11000000);
    exeEmu->Step();
    bool mdecWaited = (gteBus.Read32(0x1F801098) & 0x01000000) != 0;
    gteBus.Write32(0x1F801080, 0x1000);
    gteBus.Write32(0x1F801084, 6);
    gteBus.Write32(0x1F801088, 0x11000001);
    exeEmu->Step();
    bool mdecDecoded = (gteBus.Read32(0x1F801098) & 0x01000000) == 0 &&
        gteBus.Read32(0x2000) == 0x4A524A52 && gteBus.Read32(0x21FC) == 0x4A524A52;
    if (!mdecWaited || !mdecDecoded) {
        std::cerr << "MDEC decode or DMA failed\n";
        return 1;
    }
    gteBus.Write32(0x3000, 0x00003000);
    gteBus.Write32(0x1F8010A0, 0x3000);
    gteBus.Write32(0x1F8010A8, 0x01000401);
    exeEmu->Step();
    if ((gteBus.Read32(0x1F8010A8) & 0x01000000) == 0) {
        std::cerr << "Cyclic DMA linked list was reported complete\n";
        return 1;
    }
    constexpr uint32_t expectedSwl[] = {0xAABBCC11, 0xAABB1122, 0xAA112233, 0x11223344};
    constexpr uint32_t expectedSwr[] = {0x11223344, 0x223344DD, 0x3344CCDD, 0x44BBCCDD};
    gteRegs.SetGPR(8, 0x4000);
    gteRegs.SetGPR(9, 0x11223344);
    for (unsigned offset = 0; offset < 4; ++offset) {
        for (unsigned right = 0; right < 2; ++right) {
            gteBus.Write32(0x4000, 0xAABBCCDD);
            gteBus.Write32(0x5000, (right ? 0xB9090000 : 0xA9090000) | offset);
            gteRegs.SetPC(0x5000);
            gteRegs.SetNextPC(0x5004);
            exeEmu->Step();
            if (gteBus.Read32(0x4000) != (right ? expectedSwr[offset] : expectedSwl[offset])) {
                std::cerr << "Unaligned MIPS store failed\n";
                return 1;
            }
        }
    }
    {
        std::ofstream file(bin, std::ios::binary);
        std::vector<char> sector(2352, 0x42);
        file.write(sector.data(), sector.size());
        sector[24] = 0x11;
        sector[25] = 0x22;
        sector[26] = 0x33;
        sector[27] = 0x44;
        file.write(sector.data(), sector.size());
        std::ofstream sheet(cue);
        sheet << "FILE \"game.bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n";
    }
    {
        std::vector<char> image(12 * 2352, 0);
        image[12] = 0x23;
        image[23] = 0x45;
        image[24] = 0x56;
        const std::string license = "Licensed  by Sony Computer Entertainment Euro pe";
        for (size_t i = 0; i < license.size(); ++i) image[4 * 2352 + 24 + i] = license[i];
        std::ofstream file(regionBin, std::ios::binary);
        file.write(image.data(), image.size());
    }
    nova::ps1::CDROM identifiedDrive;
    bool regionLoaded = identifiedDrive.LoadDisk(regionBin.string());
    identifiedDrive.WriteRegister(0x1F801801, 0x1A);
    identifiedDrive.Step(20000);
    identifiedDrive.WriteRegister(0x1F801800, 1);
    bool idFirst = (identifiedDrive.ReadRegister(0x1F801803) & 7) == 3;
    identifiedDrive.Step(20000);
    bool idWaitsForAck = (identifiedDrive.ReadRegister(0x1F801803) & 7) == 3;
    identifiedDrive.WriteRegister(0x1F801803, 0x1F);
    identifiedDrive.Step(1);
    bool idComplete = (identifiedDrive.ReadRegister(0x1F801803) & 7) == 2;
    bool idResult = (identifiedDrive.ReadRegister(0x1F801801) & 2) != 0 &&
        identifiedDrive.ReadRegister(0x1F801801) == 0 &&
        identifiedDrive.ReadRegister(0x1F801801) == 0x20 &&
        identifiedDrive.ReadRegister(0x1F801801) == 0 &&
        identifiedDrive.ReadRegister(0x1F801801) == 'S' &&
        identifiedDrive.ReadRegister(0x1F801801) == 'C' &&
        identifiedDrive.ReadRegister(0x1F801801) == 'E' &&
        identifiedDrive.ReadRegister(0x1F801801) == 'E';
    {
        std::ofstream file(trackCue);
        file << "FILE \"region.bin\" BINARY\n"
                " TRACK 01 MODE2/2352\n  INDEX 01 00:00:00\n"
                " TRACK 02 AUDIO\n  PREGAP 00:02:00\n  INDEX 01 00:00:02\n";
    }
    nova::ps1::CDROM tracksDrive;
    bool tracksLoaded = tracksDrive.LoadDisk(trackCue.string());
    tracksDrive.WriteRegister(0x1F801801, 0x1E);
    tracksDrive.Step(20000);
    tracksDrive.WriteRegister(0x1F801800, 1);
    bool tocFirst = (tracksDrive.ReadRegister(0x1F801803) & 7) == 3;
    tracksDrive.Step(20000);
    bool tocWaits = (tracksDrive.ReadRegister(0x1F801803) & 7) == 3;
    tracksDrive.WriteRegister(0x1F801803, 0x1F);
    tracksDrive.Step(1);
    bool tocComplete = (tracksDrive.ReadRegister(0x1F801803) & 7) == 2;
    tracksDrive.WriteRegister(0x1F801803, 0x1F);
    tracksDrive.WriteRegister(0x1F801800, 0);
    tracksDrive.WriteRegister(0x1F801801, 0x13);
    tracksDrive.Step(20000);
    bool trackNumbers = (tracksDrive.ReadRegister(0x1F801801) & 2) != 0 &&
        tracksDrive.ReadRegister(0x1F801801) == 1 && tracksDrive.ReadRegister(0x1F801801) == 2;
    tracksDrive.WriteRegister(0x1F801800, 1);
    tracksDrive.WriteRegister(0x1F801803, 0x1F);
    tracksDrive.WriteRegister(0x1F801800, 0);
    tracksDrive.WriteRegister(0x1F801802, 2);
    tracksDrive.WriteRegister(0x1F801801, 0x14);
    tracksDrive.Step(20000);
    bool trackTime = (tracksDrive.ReadRegister(0x1F801801) & 2) != 0 &&
        tracksDrive.ReadRegister(0x1F801801) == 0 && tracksDrive.ReadRegister(0x1F801801) == 4;
    tracksDrive.WriteRegister(0x1F801800, 1);
    tracksDrive.WriteRegister(0x1F801803, 0x1F);
    tracksDrive.WriteRegister(0x1F801800, 0);
    tracksDrive.WriteRegister(0x1F801802, 3);
    tracksDrive.WriteRegister(0x1F801801, 0x14);
    tracksDrive.Step(20000);
    tracksDrive.WriteRegister(0x1F801800, 1);
    bool invalidTrack = (tracksDrive.ReadRegister(0x1F801803) & 7) == 5;
    tracksDrive.WriteRegister(0x1F801803, 0x1F);
    tracksDrive.WriteRegister(0x1F801800, 0);
    tracksDrive.WriteRegister(0x1F801801, 0x0C);
    tracksDrive.Step(20000);
    tracksDrive.WriteRegister(0x1F801800, 1);
    bool demuteAcknowledged = (tracksDrive.ReadRegister(0x1F801803) & 7) == 3;
    tracksDrive.WriteRegister(0x1F801803, 0x1F);
    tracksDrive.WriteRegister(0x1F801800, 0);
    tracksDrive.WriteRegister(0x1F801801, 0x0B);
    tracksDrive.Step(20000);
    tracksDrive.WriteRegister(0x1F801800, 1);
    bool muteAcknowledged = (tracksDrive.ReadRegister(0x1F801803) & 7) == 3;
    nova::ps1::CDROM pregapDrive;
    bool pregapLoaded = pregapDrive.LoadDisk(trackCue.string());
    pregapDrive.WriteRegister(0x1F801802, 0);
    pregapDrive.WriteRegister(0x1F801802, 2);
    pregapDrive.WriteRegister(0x1F801802, 2);
    pregapDrive.WriteRegister(0x1F801801, 0x02);
    pregapDrive.Step(20000);
    pregapDrive.WriteRegister(0x1F801800, 1);
    pregapDrive.WriteRegister(0x1F801803, 0x1F);
    pregapDrive.WriteRegister(0x1F801800, 0);
    pregapDrive.WriteRegister(0x1F801801, 0x06);
    pregapDrive.Step(20000);
    pregapDrive.WriteRegister(0x1F801800, 1);
    pregapDrive.WriteRegister(0x1F801803, 0x1F);
    pregapDrive.Step(451584);
    bool pregapRejected = pregapLoaded && (pregapDrive.ReadRegister(0x1F801803) & 7) == 5;
    if (!pregapRejected) {
        std::cerr << "Unsupported CUE pregap read was not rejected\n";
        return 1;
    }
    nova::ps1::CDROM fastDrive;
    bool fastLoaded = fastDrive.LoadDisk(regionBin.string());
    fastDrive.WriteRegister(0x1F801802, 0xA0);
    fastDrive.WriteRegister(0x1F801801, 0x0E);
    fastDrive.Step(20000);
    fastDrive.WriteRegister(0x1F801800, 1);
    fastDrive.WriteRegister(0x1F801803, 0x1F);
    fastDrive.WriteRegister(0x1F801800, 0);
    fastDrive.WriteRegister(0x1F801801, 0x06);
    fastDrive.Step(20000);
    fastDrive.WriteRegister(0x1F801800, 1);
    fastDrive.WriteRegister(0x1F801803, 0x1F);
    fastDrive.Step(225791);
    bool fastNotEarly = (fastDrive.ReadRegister(0x1F801803) & 7) == 0;
    fastDrive.Step(1);
    bool fastSectorReady = (fastDrive.ReadRegister(0x1F801803) & 7) == 1;
    bool dataNotRequested = (fastDrive.ReadRegister(0x1F801800) & 0x40) == 0;
    fastDrive.WriteRegister(0x1F801800, 0);
    fastDrive.WriteRegister(0x1F801803, 0x80);
    bool rawSectorCorrect = fastDrive.ReadRegister(0x1F801802) == 0x23;
    for (unsigned i = 1; i < 11; ++i) fastDrive.ReadRegister(0x1F801802);
    rawSectorCorrect = rawSectorCorrect && fastDrive.ReadRegister(0x1F801802) == 0x45 &&
        fastDrive.ReadRegister(0x1F801802) == 0x56;
    for (unsigned i = 13; i < 2340; ++i) fastDrive.ReadRegister(0x1F801802);
    rawSectorCorrect = rawSectorCorrect && (fastDrive.ReadRegister(0x1F801800) & 0x40) == 0;
    fastDrive.WriteRegister(0x1F801800, 1);
    fastDrive.WriteRegister(0x1F801803, 0x1F);
    fastDrive.Step(225792);
    fastDrive.WriteRegister(0x1F801800, 0);
    fastDrive.WriteRegister(0x1F801803, 0x80);
    fastDrive.ReadRegister(0x1F801802);
    fastDrive.WriteRegister(0x1F801803, 0);
    fastDrive.WriteRegister(0x1F801800, 1);
    fastDrive.WriteRegister(0x1F801803, 0x1F);
    fastDrive.Step(225792);
    bool discardedFifoUnblocks = (fastDrive.ReadRegister(0x1F801803) & 7) == 1;
    std::filesystem::remove(trackCue);
    std::filesystem::remove(regionBin);
    nova::ps1::CDROM drive;
    bool loaded = drive.LoadDisk(cue.string());
    bool imageCorrect = loaded && drive.GetDiskSize() == 4704;
    drive.WriteRegister(0x1F801800, 0);
    drive.WriteRegister(0x1F801801, 0x01);
    bool commandBusy = (drive.ReadRegister(0x1F801800) & 0x80) != 0;
    drive.WriteRegister(0x1F801800, 1);
    drive.Step(19999);
    bool commandNotEarly = (drive.ReadRegister(0x1F801803) & 7) == 0;
    drive.Step(1);
    bool commandReady = (drive.ReadRegister(0x1F801803) & 7) == 3 &&
        (drive.ReadRegister(0x1F801800) & 0x80) == 0;
    drive.WriteRegister(0x1F801800, 0);
    bool discChangeReported = (drive.ReadRegister(0x1F801801) & 0x10) != 0;
    drive.WriteRegister(0x1F801801, 0x01);
    drive.Step(20000);
    drive.WriteRegister(0x1F801800, 1);
    bool queuedUntilAck = (drive.ReadRegister(0x1F801803) & 7) == 3 &&
        (drive.ReadRegister(0x1F801800) & 0x80) != 0;
    drive.WriteRegister(0x1F801803, 0x1F);
    drive.Step(1);
    bool queuedCommandReady = (drive.ReadRegister(0x1F801803) & 7) == 3;
    drive.WriteRegister(0x1F801803, 0x1F);
    drive.WriteRegister(0x1F801800, 0);
    drive.WriteRegister(0x1F801801, 0x0A);
    drive.Step(20000);
    drive.WriteRegister(0x1F801800, 1);
    bool initFirst = (drive.ReadRegister(0x1F801803) & 7) == 3;
    drive.Step(20000);
    bool initWaitsForAck = (drive.ReadRegister(0x1F801803) & 7) == 3;
    drive.WriteRegister(0x1F801803, 0x1F);
    drive.Step(1);
    bool initComplete = (drive.ReadRegister(0x1F801803) & 7) == 2;
    drive.WriteRegister(0x1F801803, 0x1F);
    drive.WriteRegister(0x1F801800, 0);
    drive.WriteRegister(0x1F801801, 0x09);
    drive.Step(20000);
    drive.WriteRegister(0x1F801800, 1);
    bool pauseFirst = (drive.ReadRegister(0x1F801803) & 7) == 3;
    drive.WriteRegister(0x1F801803, 0x1F);
    drive.Step(19999);
    bool pauseNotEarly = (drive.ReadRegister(0x1F801803) & 7) == 0;
    drive.Step(1);
    bool pauseComplete = (drive.ReadRegister(0x1F801803) & 7) == 2;
    drive.WriteRegister(0x1F801803, 0x1F);
    drive.WriteRegister(0x1F801800, 0);
    drive.WriteRegister(0x1F801801, 0x1A);
    drive.Step(20000);
    drive.WriteRegister(0x1F801800, 1);
    bool unknownIdFirst = (drive.ReadRegister(0x1F801803) & 7) == 3;
    drive.WriteRegister(0x1F801803, 0x1F);
    drive.Step(20000);
    bool unsupportedIdReported = (drive.ReadRegister(0x1F801803) & 7) == 5;
    drive.WriteRegister(0x1F801803, 0x1F);
    drive.WriteRegister(0x1F801800, 0);
    drive.WriteRegister(0x1F801801, 0x01);
    drive.Step(20000);
    discChangeReported = discChangeReported && (drive.ReadRegister(0x1F801801) & 0x10) == 0;
    drive.WriteRegister(0x1F801800, 1);
    drive.WriteRegister(0x1F801803, 0x1F);
    drive.WriteRegister(0x1F801800, 0);
    drive.WriteRegister(0x1F801802, 0x20);
    drive.WriteRegister(0x1F801801, 0x19);
    drive.WriteRegister(0x1F801802, 0x99);
    drive.Step(20000);
    bool versionCorrect = drive.ReadRegister(0x1F801801) == 0x95 &&
        drive.ReadRegister(0x1F801801) == 0x07 &&
        drive.ReadRegister(0x1F801801) == 0x24 &&
        drive.ReadRegister(0x1F801801) == 0xC1 &&
        (drive.ReadRegister(0x1F801800) & 0x20) == 0;
    drive.WriteRegister(0x1F801800, 1);
    drive.WriteRegister(0x1F801803, 0x5F);
    drive.WriteRegister(0x1F801800, 0);
    drive.WriteRegister(0x1F801802, 0x00);
    drive.WriteRegister(0x1F801802, 0x02);
    drive.WriteRegister(0x1F801802, 0x00);
    drive.WriteRegister(0x1F801801, 0x02);
    drive.Step(20000);
    drive.WriteRegister(0x1F801800, 1);
    bool setlocAccepted = (drive.ReadRegister(0x1F801803) & 7) == 3;
    drive.WriteRegister(0x1F801803, 0x1F);
    drive.WriteRegister(0x1F801800, 0);
    drive.WriteRegister(0x1F801801, 0x06);
    drive.Step(20000);
    drive.WriteRegister(0x1F801800, 1);
    drive.WriteRegister(0x1F801803, 0x1F);
    drive.Step(451583);
    bool notEarly = (drive.ReadRegister(0x1F801803) & 7) == 0;
    drive.Step(1);
    bool sectorReady = (drive.ReadRegister(0x1F801803) & 7) == 1;
    drive.WriteRegister(0x1F801800, 0);
    drive.WriteRegister(0x1F801803, 0x80);
    sectorReady = sectorReady && drive.ReadRegister(0x1F801802) == 0x42;
    drive.WriteRegister(0x1F801800, 1);
    drive.WriteRegister(0x1F801803, 0x1F);
    drive.Step(451584);
    bool unreadPreserved = (drive.ReadRegister(0x1F801803) & 7) == 1 &&
        drive.ReadRegister(0x1F801802) == 0x42;
    drive.WriteRegister(0x1F801803, 0x1F);
    drive.WriteRegister(0x1F801800, 0);
    drive.WriteRegister(0x1F801802, 0x00);
    drive.WriteRegister(0x1F801802, 0x62);
    drive.WriteRegister(0x1F801802, 0x00);
    drive.WriteRegister(0x1F801801, 0x02);
    drive.Step(20000);
    drive.WriteRegister(0x1F801800, 1);
    bool invalidRejected = (drive.ReadRegister(0x1F801803) & 7) == 5;
    drive.WriteRegister(0x1F801803, 0x1F);
    drive.WriteRegister(0x1F801800, 0);
    drive.WriteRegister(0x1F801802, 0x00);
    drive.WriteRegister(0x1F801802, 0x02);
    drive.WriteRegister(0x1F801802, 0x01);
    drive.WriteRegister(0x1F801801, 0x02);
    drive.Step(20000);
    drive.WriteRegister(0x1F801800, 1);
    drive.WriteRegister(0x1F801803, 0x1F);
    drive.WriteRegister(0x1F801800, 0);
    drive.WriteRegister(0x1F801801, 0x15);
    drive.Step(20000);
    drive.WriteRegister(0x1F801800, 1);
    bool seekAck = (drive.ReadRegister(0x1F801803) & 7) == 3;
    drive.Step(20000);
    bool waitsForAck = (drive.ReadRegister(0x1F801803) & 7) == 3;
    drive.WriteRegister(0x1F801803, 0x1F);
    drive.Step(1);
    bool seekComplete = (drive.ReadRegister(0x1F801803) & 7) == 2;

    bool dmaLoaded = emu->LoadDisk(cue.string());
    bus.Write8(0x1F801800, 0);
    bus.Write8(0x1F801802, 0x00);
    bus.Write8(0x1F801802, 0x02);
    bus.Write8(0x1F801802, 0x01);
    bus.Write8(0x1F801801, 0x02);
    for (unsigned i = 0; i < 20000; ++i) emu->Step();
    bus.Write8(0x1F801800, 1);
    bus.Write8(0x1F801803, 0x1F);
    bus.Write8(0x1F801800, 0);
    bus.Write8(0x1F801801, 0x06);
    for (unsigned i = 0; i < 20000; ++i) emu->Step();
    bus.Write8(0x1F801800, 1);
    bus.Write8(0x1F801803, 0x1F);
    for (unsigned i = 0; i < 451584; ++i) emu->Step();
    bus.Write8(0x1F801800, 0);
    bus.Write8(0x1F801803, 0x80);
    bus.Write32(0x1F8010B0, 0x200);
    bus.Write32(0x1F8010B4, 1);
    bus.Write32(0x1F8010B8, 0x11000000);
    emu->Step();
    bool dmaCorrect = dmaLoaded && bus.Read32(0x200) == 0x44332211;
    {
        std::ofstream sheet(cue, std::ios::trunc);
        sheet << "FILE \"game.bin\" BINARY\n TRACK 01 MODE2/2352\n FILE \"other.bin\" BINARY\n";
    }
    bool multiFileRejected = !drive.LoadDisk(cue.string());
    bool retainedOnFailure = drive.HasDisk() && drive.GetDiskSize() == 4704;
    std::filesystem::remove(cue);
    std::filesystem::remove(bin);
    std::filesystem::remove(directory);
    if (!imageCorrect || !discChangeReported || !versionCorrect ||
        !regionLoaded || !idFirst || !idWaitsForAck || !idComplete || !idResult || !unknownIdFirst ||
        !tracksLoaded || !tocFirst || !tocWaits || !tocComplete || !trackNumbers || !trackTime || !invalidTrack ||
        !muteAcknowledged || !demuteAcknowledged || !fastLoaded || !fastNotEarly || !fastSectorReady ||
        !dataNotRequested || !rawSectorCorrect || !discardedFifoUnblocks ||
        !commandBusy || !commandNotEarly || !commandReady || !queuedUntilAck || !queuedCommandReady ||
        !initFirst || !initWaitsForAck || !initComplete || !pauseFirst ||
        !pauseNotEarly || !pauseComplete || !unsupportedIdReported || !multiFileRejected || !retainedOnFailure ||
        !setlocAccepted || !notEarly || !sectorReady || !unreadPreserved ||
        !invalidRejected || !seekAck || !waitsForAck || !seekComplete || !dmaCorrect) {
        std::cerr << "CD-ROM loading, reading, or DMA failed\n";
        return 1;
    }

    bus.Write32(0, 0x2408002A);
    emu->GetCPU().GetRegisters().SetPC(0x80000000);
    emu->Step();
    if (emu->GetCPU().GetRegisters().GetGPR(8) != 42) {
        std::cerr << "CPU instruction dispatch failed\n";
        return 1;
    }

    auto& cpu = emu->GetCPU();
    auto& regs = cpu.GetRegisters();
    struct ArithmeticCase {
        uint32_t op, a, b, result;
        bool overflow;
    };
    const ArithmeticCase arithmeticCases[] = {
        {0x01095020, 0x7FFFFFFF, 1, 0, true},
        {0x01095020, 0x80000000, 0xFFFFFFFF, 0, true},
        {0x01095020, 0xFFFFFFFF, 1, 0, false},
        {0x210A0001, 0x7FFFFFFF, 0, 0, true},
        {0x210AFFFF, 0x80000000, 0, 0, true},
        {0x210AFFFF, 0, 0, 0xFFFFFFFF, false},
        {0x01095022, 0x80000000, 1, 0, true},
        {0x01095022, 0x7FFFFFFF, 0xFFFFFFFF, 0, true},
        {0x01095022, 0, 1, 0xFFFFFFFF, false}
    };
    for (const auto& test : arithmeticCases) {
        cpu.Reset();
        regs.SetPC(0x80000000);
        regs.SetGPR(8, test.a);
        regs.SetGPR(9, test.b);
        regs.SetGPR(10, 0x12345678);
        bus.Write32(0, test.op);
        cpu.Step();
        if (test.overflow ?
            ((regs.GetCOP0(13) & 0x7C) != 0x30 || regs.GetCOP0(14) != 0x80000000 ||
             regs.GetGPR(10) != 0x12345678) :
            (regs.GetPC() != 0x80000004 || regs.GetGPR(10) != test.result)) {
            std::cerr << "CPU arithmetic overflow handling failed\n";
            return 1;
        }
    }
    cpu.Reset();
    bus.Write32(0, 0x0000000C);
    regs.SetPC(0x80000000);
    cpu.Step();
    if (regs.GetPC() != 0xBFC00180 || regs.GetCOP0(14) != 0x80000000 ||
        (regs.GetCOP0(13) & 0x7C) != 0x20) {
        std::cerr << "CPU BIOS exception vector failed\n";
        return 1;
    }

    cpu.Reset();
    regs.SetCOP0(12, 0x3);
    bus.Write32(0, 0x10000001);
    bus.Write32(4, 0x0000000C);
    regs.SetPC(0x80000000);
    cpu.Step();
    cpu.Step();
    if (regs.GetPC() != 0x80000080 || regs.GetCOP0(14) != 0x80000000 ||
        (regs.GetCOP0(13) & 0x8000007C) != 0x80000020 ||
        (regs.GetCOP0(12) & 0x3F) != 0x0C) {
        std::cerr << "CPU exception in branch delay slot failed\n";
        return 1;
    }

    cpu.Reset();
    regs.SetCOP0(12, 0);
    regs.SetPC(0x80000000);
    regs.SetGPR(8, 0x80000000);
    bus.Write32(0, 0x10000001);
    bus.Write32(4, 0x00085022);
    cpu.Step();
    cpu.Step();
    if (regs.GetPC() != 0x80000080 || regs.GetCOP0(14) != 0x80000000 ||
        (regs.GetCOP0(13) & 0x8000007C) != 0x80000030) {
        std::cerr << "CPU overflow in branch delay slot failed\n";
        return 1;
    }

    cpu.Reset();
    bus.Write32(0, 0x01000008);
    bus.Write32(4, 0x2409002A);
    regs.SetPC(0x80000000);
    regs.SetGPR(8, 0);
    cpu.Step();
    cpu.Step();
    if (regs.GetPC() != 0 || regs.GetGPR(9) != 42) {
        std::cerr << "CPU jump to address zero failed\n";
        return 1;
    }

    cpu.Reset();
    bus.Write32(0, 0x24090001);
    regs.SetPC(0x80000000);
    cpu.GetInterrupts().WriteMask(1);
    cpu.GetInterrupts().Request(0);
    cpu.Step();
    if (regs.GetPC() != 0x80000004 || regs.GetGPR(9) != 1) {
        std::cerr << "CPU must not take disabled interrupts\n";
        return 1;
    }
    regs.SetCOP0(12, 0x00400401);
    cpu.Step();
    if (regs.GetPC() != 0xBFC00180 || regs.GetCOP0(14) != 0x80000004 ||
        (regs.GetCOP0(13) & 0x400) == 0) {
        std::cerr << "CPU enabled interrupt handling failed\n";
        return 1;
    }

    cpu.Reset();
    regs.SetPC(0x80000000);
    regs.SetGPR(8, 7);
    bus.Write32(0, 0x8C080100);
    bus.Write32(4, 0x01004821);
    bus.Write32(8, 0x01005021);
    bus.Write32(0x100, 42);
    cpu.Step();
    cpu.Step();
    cpu.Step();
    if (regs.GetGPR(9) != 7 || regs.GetGPR(10) != 42) {
        std::cerr << "CPU load delay failed\n";
        return 1;
    }

    cpu.Reset();
    regs.SetPC(0x80000000);
    bus.Write32(0, 0x8C080100);
    bus.Write32(4, 0x24080063);
    cpu.Step();
    cpu.Step();
    if (regs.GetGPR(8) != 99) {
        std::cerr << "CPU instruction must override delayed load\n";
        return 1;
    }

    cpu.Reset();
    regs.SetPC(0x80000000);
    bus.Write32(0, 0x88080104);
    bus.Write32(4, 0x98080101);
    bus.Write32(8, 0);
    bus.Write32(0x100, 0x44332211);
    bus.Write32(0x104, 0x88776655);
    cpu.Step();
    cpu.Step();
    cpu.Step();
    if (regs.GetGPR(8) != 0x55443322) {
        std::cerr << "CPU unaligned load pair forwarding failed\n";
        return 1;
    }

    cpu.Reset();
    regs.SetPC(0x80000000);
    bus.Write32(0, 0x14000001);
    bus.Write32(4, 0x0000000C);
    cpu.Step();
    cpu.Step();
    if (regs.GetCOP0(14) != 0x80000000 || (regs.GetCOP0(13) & 0x80000000) == 0) {
        std::cerr << "CPU untaken branch delay exception failed\n";
        return 1;
    }

    emu->Reset();
    regs.SetPC(0);
    bus.Write32(0, 0x08000000);
    bus.Write32(4, 0);
    bus.Write16(0x1F801074, 1);
    for (unsigned i = 0; i < 564479; ++i) emu->Step();
    if (bus.Read16(0x1F801070) != 0) {
        std::cerr << "VBlank interrupt occurred too early\n";
        return 1;
    }
    emu->Step();
    if (bus.Read16(0x1F801070) != 1 || bus.Read16(0x1F801074) != 1 ||
        !cpu.GetInterrupts().HasPending()) {
        std::cerr << "VBlank interrupt or register mapping failed\n";
        return 1;
    }
    bus.Write16(0x1F801070, 0);
    if (bus.Read16(0x1F801070) != 0 || cpu.GetInterrupts().HasPending()) {
        std::cerr << "Interrupt acknowledgement failed\n";
        return 1;
    }
    return 0;
}
