#include "PadMapper.hpp"

namespace nova::ps1 {

PadMapper::PadMapper() {
    Reset();
}

void PadMapper::Reset() {
    _keyMap.clear();
    _pressed.clear();

    MapKey(0x26, Pad::Up);
    MapKey(0x28, Pad::Down);
    MapKey(0x25, Pad::Left);
    MapKey(0x27, Pad::Right);

    MapKey(0x58, Pad::Cross);
    MapKey(0x43, Pad::Circle);
    MapKey(0x56, Pad::Square);
    MapKey(0x54, Pad::Triangle);

    MapKey(0x51, Pad::L1);
    MapKey(0x57, Pad::R1);
    MapKey(0x41, Pad::L2);
    MapKey(0x53, Pad::R2);

    MapKey(0x0D, Pad::Start);
    MapKey(0x10, Pad::Select);

    MapKey(0x4C, Pad::L3);
    MapKey(0x4E, Pad::R3);
    MapKey(0x01, Pad::Cross);
    MapKey(0x02, Pad::Circle);
    MapKey(0x100, Pad::Left);
    MapKey(0x101, Pad::Right);
}

bool PadMapper::SetKeyboardBindings(const std::array<uint32_t, 16>& keys) {
    static constexpr Pad::Button buttons[] = {
        Pad::Up, Pad::Down, Pad::Left, Pad::Right,
        Pad::Cross, Pad::Circle, Pad::Square, Pad::Triangle,
        Pad::L1, Pad::R1, Pad::L2, Pad::R2, Pad::Start, Pad::Select, Pad::L3, Pad::R3
    };
    std::unordered_set<uint32_t> unique;
    for (uint32_t key : keys) {
        const bool valid = key == 0x08 || key == 0x09 || key == 0x0D || key == 0x10 || key == 0x11 ||
            (key >= 0x20 && key <= 0x28) || key == 0x2D || key == 0x2E ||
            (key >= 0x30 && key <= 0x5A) || (key >= 0x60 && key <= 0x6F) ||
            (key >= 0x70 && key <= 0x7B && key != 0x77 && key != 0x79) ||
            (key >= 0xBA && key <= 0xC0) || (key >= 0xDB && key <= 0xDE);
        if (!valid || !unique.insert(key).second)
            return false;
    }
    for (auto it = _keyMap.begin(); it != _keyMap.end();) {
        if (it->first >= 3 && it->first <= 255) it = _keyMap.erase(it);
        else ++it;
    }
    _pressed.clear();
    for (size_t i = 0; i < keys.size(); ++i) MapKey(keys[i], buttons[i]);
    return true;
}

void PadMapper::MapKey(uint32_t keyCode, Pad::Button button) {
    _keyMap[keyCode] = button;
}

void PadMapper::UnmapKey(uint32_t keyCode) {
    _keyMap.erase(keyCode);
}

bool PadMapper::IsMapped(uint32_t keyCode) const {
    return _keyMap.find(keyCode) != _keyMap.end();
}

Pad::Button PadMapper::GetButton(uint32_t keyCode) const {
    auto it = _keyMap.find(keyCode);
    if (it == _keyMap.end()) return static_cast<Pad::Button>(0);
    return it->second;
}

void PadMapper::PressKey(Pad& pad, uint32_t port, uint32_t keyCode) {
    if (!IsMapped(keyCode)) return;
    _pressed.insert(keyCode);
    pad.PressButton(port, GetButton(keyCode));
}

void PadMapper::ReleaseKey(Pad& pad, uint32_t port, uint32_t keyCode) {
    if (!IsMapped(keyCode)) return;
    _pressed.erase(keyCode);
    auto button = GetButton(keyCode);
    for (auto key : _pressed)
        if (GetButton(key) == button) return;
    pad.ReleaseButton(port, button);
}

void PadMapper::ReleaseAll(Pad& pad, uint32_t port) {
    for (auto key : _pressed) pad.ReleaseButton(port, GetButton(key));
    _pressed.clear();
}

}