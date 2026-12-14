#include "Core/Emulator.hpp"
#include <iostream>
#include <string>
#include <algorithm>
#include <cctype>
#include <memory>
#include <array>
#include <charconv>
#ifdef _WIN32
#include "VideoWindow.hpp"
#endif

static void PrintBanner() {
    std::cout << "╔══════════════════════════════════╗" << std::endl;
    std::cout << "║        Nova-PS1 Emulator         ║" << std::endl;
    std::cout << "║       PlayStation 1 (C++)        ║" << std::endl;
    std::cout << "╚══════════════════════════════════╝" << std::endl;
    std::cout << std::endl;
}

static void PrintUsage(const char* program) {
    std::cout << "Usage: " << program << " [--video] [--keys <16 comma-separated virtual key codes>] <bios.bin> [game.bin|game.cue|game.exe]" << std::endl;
    std::cout << std::endl;
    std::cout << "Examples:" << std::endl;
    std::cout << "  " << program << " scph1001.bin" << std::endl;
    std::cout << "  " << program << " scph1001.bin crash.exe" << std::endl;
    std::cout << "  " << program << " --video scph1001.bin game.cue" << std::endl;
}

static bool EndsWithCI(const std::string& str, const std::string& suffix) {
    if (str.size() < suffix.size()) return false;
    return std::equal(suffix.rbegin(), suffix.rend(), str.rbegin(),
        [](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); });
}

int main(int argc, char* argv[]) {
    PrintBanner();

    int firstArgument = 1;
    bool video = argc > 1 && std::string(argv[1]) == "--video";
    if (video) ++firstArgument;
    std::array<uint32_t, 16> keys{};
    bool customKeys = argc > firstArgument && std::string(argv[firstArgument]) == "--keys";
    if (customKeys) {
        if (++firstArgument >= argc) {
            std::cerr << "[main] Missing key bindings." << std::endl;
            return 1;
        }
        std::string value = argv[firstArgument++];
        const char* cursor = value.data();
        const char* end = cursor + value.size();
        for (size_t i = 0; i < keys.size(); ++i) {
            auto result = std::from_chars(cursor, end, keys[i]);
            if (result.ec != std::errc() || (i + 1 < keys.size() ? result.ptr == end || *result.ptr != ',' : result.ptr != end)) {
                std::cerr << "[main] Invalid key bindings: expected 16 comma-separated key codes." << std::endl;
                return 1;
            }
            cursor = result.ptr + (i + 1 < keys.size() ? 1 : 0);
        }
    }
    if (argc <= firstArgument || argc > firstArgument + 2) {
        PrintUsage(argv[0]);
        return 1;
    }
#ifndef _WIN32
    if (video) {
        std::cerr << "[main] The experimental video window is only available on Windows." << std::endl;
        return 1;
    }
#endif

    auto emu = std::make_unique<nova::ps1::Emulator>();

    if (!emu->Initialize()) {
        std::cerr << "[main] Failed to initialize emulator" << std::endl;
        return 1;
    }

    std::string biosPath = argv[firstArgument];
    emu->Reset();
    if (customKeys && !emu->SetKeyboardBindings(keys)) {
        std::cerr << "[main] Invalid or duplicate key bindings; Escape, F8, Alt and Windows keys are reserved." << std::endl;
        return 1;
    }
    if (!emu->LoadBios(biosPath)) {
        std::cerr << "[main] Failed to load BIOS: " << biosPath << std::endl;
        return 1;
    }

    std::cout << "[main] BIOS loaded: " << biosPath << std::endl;

    if (argc > firstArgument + 1) {
        std::string gamePath = argv[firstArgument + 1];

        if (EndsWithCI(gamePath, ".exe")) {
            if (!emu->LoadExe(gamePath)) {
                std::cerr << "[main] Failed to load EXE: " << gamePath << std::endl;
                return 1;
            }
            std::cout << "[main] EXE loaded: " << gamePath << std::endl;
        } else {
            if (!emu->LoadDisk(gamePath)) {
                std::cerr << "[main] Failed to load disk: " << gamePath << std::endl;
                return 1;
            }
            std::cout << "[main] Disk loaded: " << gamePath << std::endl;
        }
    }

    std::cout << std::endl;
    std::cout << "[main] Experimental core: audio and game compatibility are not ready." << std::endl;
    std::cout << "[main] Starting emulation. " << (video ? "Close the window to stop." : "Press Ctrl+C to stop.") << std::endl;
    std::cout << std::endl;

#ifdef _WIN32
    if (video) {
        if (!RunVideoWindow(*emu)) return 1;
    } else
#endif
    {
        emu->Run();
    }

    std::cout << std::endl;
    std::cout << "[main] Emulation stopped." << std::endl;
    std::cout << "[main] Total cycles: " << emu->GetCycleCount() << std::endl;

    return 0;
}