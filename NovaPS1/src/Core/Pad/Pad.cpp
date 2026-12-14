#include "Pad.hpp"
#include "../CPU/Interrupts/Interrupts.hpp"
#include <algorithm>
#include <iostream>

namespace nova::ps1 {

Pad::Pad() : _interrupts(nullptr) {
    Reset();
}

void Pad::Reset() {
    for (auto& port : _ports) port.Reset();
    ResetSerial();
}

void Pad::ResetSerial() {
    _controlRegister = 0;
    _modeRegister = 0;
    _baudRegister = 0;
    _receiveHead = _receiveCount = 0;
    _responseByte = 0xFF;
    _responseAck = false;
    _irq = false;
    _ackActive = false;
    _transferCounter = _ackDelay = _ackDuration = 0;
    _protocolState = ProtocolState::Address;
}

void Pad::PressButton(uint32_t port, Button button) {
    if (port < PORT_COUNT) _ports[port].buttons &= ~static_cast<uint16_t>(button);
}

void Pad::ReleaseButton(uint32_t port, Button button) {
    if (port < PORT_COUNT) _ports[port].buttons |= static_cast<uint16_t>(button);
}

void Pad::SetButtonState(uint32_t port, uint16_t state) {
    if (port < PORT_COUNT) _ports[port].buttons = state;
}

uint16_t Pad::GetButtonState(uint32_t port) const {
    return port < PORT_COUNT ? _ports[port].buttons : 0xFFFF;
}

void Pad::StartTransfer(uint8_t value) {
    if (!(_controlRegister & 1)) return;
    if (_transferCounter) {
        std::cerr << "[Pad] Serial transmit FIFO is busy" << std::endl;
        return;
    }

    _responseByte = 0xFF;
    _responseAck = false;
    if (_controlRegister & 2) {
        auto& port = _ports[(_controlRegister >> 13) & 1];
        switch (_protocolState) {
        case ProtocolState::Address:
            if (value == 0x01 && port.connected) {
                _protocolState = ProtocolState::Command;
                _responseAck = true;
            } else {
                _protocolState = ProtocolState::Inactive;
            }
            break;
        case ProtocolState::Command:
            if (value == 0x42) {
                _responseByte = 0x41;
                _responseAck = true;
                _protocolState = ProtocolState::IdHigh;
            } else {
                _protocolState = ProtocolState::Inactive;
            }
            break;
        case ProtocolState::IdHigh:
            _responseByte = 0x5A;
            _responseAck = true;
            _protocolState = ProtocolState::ButtonsLow;
            break;
        case ProtocolState::ButtonsLow:
            _responseByte = static_cast<uint8_t>(port.buttons);
            _responseAck = true;
            _protocolState = ProtocolState::ButtonsHigh;
            break;
        case ProtocolState::ButtonsHigh:
            _responseByte = static_cast<uint8_t>(port.buttons >> 8);
            _protocolState = ProtocolState::Inactive;
            break;
        case ProtocolState::Inactive:
            break;
        }
    }
    static constexpr uint32_t factors[] = {1, 1, 16, 64};
    uint32_t bitCycles = (_baudRegister * factors[_modeRegister & 3]) & ~1u;
    _transferCounter = std::max(1u, bitCycles) * 8;
}

void Pad::FinishTransfer() {
    if (_controlRegister & 6) {
        if (_receiveCount < _receiveFifo.size()) {
            _receiveFifo[(_receiveHead + _receiveCount) % _receiveFifo.size()] = _responseByte;
            ++_receiveCount;
        } else {
            _receiveFifo[(_receiveHead + _receiveCount - 1) % _receiveFifo.size()] = _responseByte;
        }
        _controlRegister &= ~4u;
    }
    if (_responseAck && (_controlRegister & 2)) _ackDelay = 200;
}

uint32_t Pad::ReadRegister(uint32_t address) {
    switch (address) {
    case 0x1F801040:
        if (_receiveCount) {
            uint8_t value = _receiveFifo[_receiveHead];
            _receiveHead = (_receiveHead + 1) % _receiveFifo.size();
            --_receiveCount;
            return value;
        }
        return 0xFF;
    case 0x1F801044:
        return (_transferCounter ? 0u : 5u) | (_receiveCount ? 2u : 0u) |
            (_ackActive ? 0x80u : 0u) | (_irq ? 0x200u : 0u);
    case 0x1F801048: return _modeRegister;
    case 0x1F80104A: return _controlRegister;
    case 0x1F80104E: return _baudRegister;
    default: return 0;
    }
}

void Pad::WriteRegister(uint32_t address, uint32_t value) {
    switch (address) {
    case 0x1F801040:
        StartTransfer(static_cast<uint8_t>(value));
        break;
    case 0x1F801048:
        _modeRegister = value & 0x13F;
        break;
    case 0x1F80104A:
        if (value & 0x40) {
            ResetSerial();
            break;
        }
        if ((value & 2) == 0 || ((value ^ _controlRegister) & 0x2000)) {
            _protocolState = ProtocolState::Address;
            _ackDelay = _ackDuration = 0;
            _ackActive = false;
        }
        if (value & 0x10) _irq = false;
        _controlRegister = value & 0x3F0F;
        break;
    case 0x1F80104E:
        _baudRegister = value & 0xFFFF;
        break;
    }
}

void Pad::Step(uint32_t cycles) {
    while (cycles && (_ackDuration || _ackDelay || _transferCounter)) {
        uint32_t elapsed = cycles;
        if (_ackDuration) elapsed = std::min(elapsed, _ackDuration);
        if (_ackDelay) elapsed = std::min(elapsed, _ackDelay);
        if (_transferCounter) elapsed = std::min(elapsed, _transferCounter);
        cycles -= elapsed;
        if (_ackDuration) {
            _ackDuration -= elapsed;
            if (!_ackDuration) _ackActive = false;
        }
        if (_ackDelay) {
            _ackDelay -= elapsed;
            if (!_ackDelay) {
                _ackActive = true;
                _ackDuration = 100;
                if (_controlRegister & 0x1000) {
                    _irq = true;
                    if (_interrupts) _interrupts->Request(Interrupts::IRQ_CONTROLLER);
                }
            }
        }
        if (_transferCounter) {
            _transferCounter -= elapsed;
            if (!_transferCounter) FinishTransfer();
        }
    }
}

}
