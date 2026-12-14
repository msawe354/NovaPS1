#include "Interrupts.hpp"

namespace nova::ps1 {

Interrupts::Interrupts() : _status(0), _mask(0), _pending(0) {
}

void Interrupts::Reset() {
    _status = 0;
    _mask = 0;
    _pending = 0;
}

uint32_t Interrupts::Read(uint32_t offset, unsigned size) {
    uint32_t aligned = offset & ~3u;
    uint32_t value = aligned == 0 ? _status : aligned == 4 ? _mask : 0;
    unsigned shift = (offset & 3u) * 8;
    if (size == 1) return (value >> shift) & 0xFF;
    if (size == 2) return (value >> shift) & 0xFFFF;
    return value;
}

void Interrupts::Write(uint32_t offset, uint32_t value, unsigned size) {
    uint32_t aligned = offset & ~3u;
    if (aligned != 0 && aligned != 4) return;
    unsigned shift = (offset & 3u) * 8;
    uint32_t mask = size == 1 ? 0xFFu << shift : size == 2 ? 0xFFFFu << shift : 0xFFFFFFFFu;
    uint32_t written = (value << shift) & mask;
    if (aligned == 0) WriteStatus(written | ~mask);
    else WriteMask((_mask & ~mask) | written);
}

void Interrupts::Request(uint32_t line) {
    if (line >= 32) return;
    _pending |= (1u << line);
    _status |= (1u << line);
}

void Interrupts::Clear(uint32_t line) {
    if (line >= 32) return;
    _pending &= ~(1u << line);
    _status &= ~(1u << line);
}

bool Interrupts::IsPending(uint32_t line) const {
    if (line >= 32) return false;
    return (_pending & (1u << line)) != 0;
}

bool Interrupts::HasPending() const {
    return (_pending & _mask) != 0;
}

void Interrupts::WriteStatus(uint32_t value) {
    _status &= value & 0x7FF;
    _pending = _status;
}

void Interrupts::WriteMask(uint32_t value) {
    _mask = value & 0x7FF;
}

}