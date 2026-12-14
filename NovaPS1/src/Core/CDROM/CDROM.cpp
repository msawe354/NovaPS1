#include "CDROM.hpp"
#include "CDROMLoader.hpp"
#include "../CPU/Interrupts/Interrupts.hpp"
#include <fstream>
#include <cstring>
#include <iostream>
#include <algorithm>
#include <cctype>

namespace nova::ps1 {

namespace {
char DetectDiscRegion(const std::vector<uint8_t>& disk) {
    std::string text;
    for (size_t sector = 4; sector < 12; ++sector) {
        size_t start = sector * CDROM::SECTOR_SIZE + 24;
        if (start + CDROM::USER_SECTOR_SIZE > disk.size()) break;
        for (size_t i = start; i < start + CDROM::USER_SECTOR_SIZE; ++i) {
            unsigned char ch = disk[i];
            if (std::isalnum(ch)) text.push_back(static_cast<char>(std::tolower(ch)));
        }
    }
    const std::string marker = "licensedbysonycomputerentertainment";
    size_t pos = text.find(marker);
    if (pos == std::string::npos) return 0;
    pos += marker.size();
    if (text.compare(pos, 6, "europe") == 0) return 'E';
    if (text.compare(pos, 7, "america") == 0) return 'A';
    if (text.compare(pos, 3, "inc") == 0) return 'I';
    return 0;
}
}

CDROM::CDROM()
    : _hasDisk(false),
      _hasBios(false),
      _shellOpened(false),
      _status(0),
      _index(0),
      _command(0),
      _stat(0x02),
      _error(0),
      _irqEnable(0x1F),
      _irqFlag(0),
      _seekTarget(0),
      _currentSector(0),
      _readPosition(0),
      _dataFifoPosition(0),
      _parameterCount(0),
      _parameterReadPos(0),
      _responseCount(0),
      _responseReadPos(0),
      _dataBufferSize(0),
      _dataBufferPos(0),
      _cycleCounter(0),
      _pendingCycles(0),
      _pendingResponse(PendingResponse::None),
      _state(State::Idle) {
    std::memset(_parameterFifo, 0, sizeof(_parameterFifo));
    std::memset(_responseFifo, 0, sizeof(_responseFifo));
    std::memset(_dataBuffer, 0, sizeof(_dataBuffer));
}

void CDROM::Reset() {
    _status = 0;
    _index = 0;
    _command = 0;
    _stat = 0x02;
    _error = 0;
    _irqEnable = 0x1F;
    _irqFlag = 0;
    _seekTarget = 0;
    _currentSector = 0;
    _readPosition = 0;
    _dataFifoPosition = 0;
    _parameterCount = 0;
    _parameterReadPos = 0;
    _commandParameterCount = 0;
    _commandPending = false;
    _commandCycles = 0;
    _mode = 0;
    _muted = false;
    _responseCount = 0;
    _responseReadPos = 0;
    _dataBufferSize = 0;
    _dataBufferPos = 0;
    _sectorBufferSize = 0;
    _sectorReady = false;
    _dataFifoLoaded = false;
    _sectorOverrunReported = false;
    _cycleCounter = 0;
    _pendingCycles = 0;
    _pendingResponse = PendingResponse::None;
    _state = State::Idle;
    _shellOpened = false;
}

bool CDROM::LoadDisk(const std::string& path) {
    size_t dot = path.find_last_of('.');
    size_t slash = path.find_last_of("/\\");
    std::string extension = dot == std::string::npos || (slash != std::string::npos && dot < slash)
        ? "" : path.substr(dot);
    std::transform(extension.begin(), extension.end(), extension.begin(),
        [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    CDROMLoader loader;
    std::vector<uint8_t> disk;
    std::vector<CDROMLoader::Track> tracks;
    uint32_t leadOut = 0;
    bool loaded = false;
    if (extension == ".cue") loaded = loader.LoadCUE(path, disk, tracks, leadOut);
    else if (extension == ".bin") {
        loaded = loader.LoadBIN(path, disk);
        if (loaded) {
            tracks.push_back({0, false});
            leadOut = static_cast<uint32_t>(disk.size() / SECTOR_SIZE);
        }
    }
    else {
        std::cerr << "[CDROM] Unsupported disk format (use raw BIN or single-file MODE2/2352 CUE): " << path << std::endl;
        return false;
    }
    if (!loaded) return false;
    _discRegion = DetectDiscRegion(disk);
    _diskData = std::move(disk);
    _tracks = std::move(tracks);
    _leadOut = leadOut;
    _hasDisk = true;
    _shellOpened = true;
    UpdateStatus();
    std::cout << "[CDROM] Disk loaded: " << path << " (" << _diskData.size() << " bytes)" << std::endl;
    if (_discRegion)
        std::cout << "[CDROM] Disc region inferred from system-area text: SCE" << _discRegion
                  << " (physical lead-in is not available in BIN images)" << std::endl;
    return true;
}

bool CDROM::LoadBios(const std::string& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        std::cerr << "[CDROM] Cannot open BIOS: " << path << std::endl;
        return false;
    }

    std::streamsize size = file.tellg();
    file.seekg(0, std::ios::beg);

    _biosData.resize(static_cast<size_t>(size));
    file.read(reinterpret_cast<char*>(_biosData.data()), size);
    file.close();

    _hasBios = true;
    std::cout << "[CDROM] BIOS loaded: " << path << " (" << size << " bytes)" << std::endl;
    return true;
}

uint32_t CDROM::GetSectorOffset(uint32_t sector) const {
    return sector * SECTOR_SIZE;
}

bool CDROM::ReadSector(uint32_t sector) {
    if (!_hasDisk) return false;

    for (const auto& track : _tracks) {
        if (track.pregap && sector >= track.startSector - track.pregap) {
            std::cerr << "[CDROM] Reading past an artificial CUE pregap is not supported" << std::endl;
            _error = 0x80;
            return false;
        }
    }
    size_t offset = static_cast<size_t>(sector) * SECTOR_SIZE;
    if (offset > _diskData.size() || _diskData.size() - offset < SECTOR_SIZE) {
        _error = 0x80;
        return false;
    }

    bool wholeSector = (_mode & 0x20) != 0;
    size_t dataOffset = offset + (wholeSector ? 12 : 24);
    _sectorBufferSize = wholeSector ? 2340 : USER_SECTOR_SIZE;
    if (_sectorReady && !_sectorOverrunReported) {
        std::cerr << "[CDROM] Unrequested sector overwritten" << std::endl;
        _sectorOverrunReported = true;
    }
    std::memcpy(_sectorBuffer.data(), &_diskData[dataOffset], _sectorBufferSize);
    _sectorReady = true;
    return true;
}

void CDROM::PushResponse(uint8_t value) {
    if (_responseCount < 16) {
        _responseFifo[_responseCount++] = value;
    }
}

void CDROM::PushResponseWord(uint16_t value) {
    PushResponse(static_cast<uint8_t>(value & 0xFF));
    PushResponse(static_cast<uint8_t>((value >> 8) & 0xFF));
}

void CDROM::PushResponseDword(uint32_t value) {
    PushResponse(static_cast<uint8_t>(value & 0xFF));
    PushResponse(static_cast<uint8_t>((value >> 8) & 0xFF));
    PushResponse(static_cast<uint8_t>((value >> 16) & 0xFF));
    PushResponse(static_cast<uint8_t>((value >> 24) & 0xFF));
}

void CDROM::ClearResponse() {
    _responseCount = 0;
    _responseReadPos = 0;
}

void CDROM::ClearParameters() {
    _parameterCount = 0;
    _parameterReadPos = 0;
}

void CDROM::TriggerIRQ(uint8_t flag) {
    _irqFlag = flag;

    if (_interrupts && (_irqEnable & flag)) {
        _interrupts->Request(Interrupts::IRQ_CDROM);
    }
}

void CDROM::UpdateStatus() {
    _stat = 0x02 | (_shellOpened ? 0x10 : 0);

    if (_state == State::Reading) {
        _stat |= 0x20;
    } else if (_state == State::Seeking) {
        _stat |= 0x40;
    }
}

void CDROM::CommandGetStat() {
    ClearResponse();
    PushResponse(_stat);
    _shellOpened = false;
    UpdateStatus();
    TriggerIRQ(0x03);
}

void CDROM::CommandGetID() {
    ClearResponse();
    if (!_hasDisk) {
        PushResponse(_stat | 1);
        PushResponse(0x80);
        TriggerIRQ(0x05);
        return;
    }
    PushResponse(_stat);
    TriggerIRQ(0x03);
    _pendingResponse = PendingResponse::Identify;
    _pendingCycles = 20000;
}

void CDROM::CommandReadTOC() {
    ClearResponse();
    if (!_hasDisk) {
        PushResponse(_stat | 1);
        PushResponse(0x80);
        TriggerIRQ(0x05);
        return;
    }
    PushResponse(_stat);
    TriggerIRQ(0x03);
    ScheduleCompletion();
}

void CDROM::CommandGetTN() {
    ClearResponse();
    if (!_hasDisk || _tracks.empty()) {
        PushResponse(_stat | 1);
        PushResponse(0x80);
        TriggerIRQ(0x05);
        return;
    }
    auto bcd = [](unsigned value) { return static_cast<uint8_t>((value / 10) * 16 + value % 10); };
    PushResponse(_stat);
    PushResponse(1);
    PushResponse(bcd(static_cast<unsigned>(_tracks.size())));
    TriggerIRQ(0x03);
}

void CDROM::CommandGetTD() {
    ClearResponse();
    if (!_hasDisk || _commandParameterCount != 1) {
        PushResponse(_stat | 1);
        PushResponse(_hasDisk ? 0x20 : 0x80);
        TriggerIRQ(0x05);
        return;
    }
    uint8_t parameter = _commandParameters[0];
    unsigned track = (parameter >> 4) * 10 + (parameter & 15);
    if ((parameter & 15) > 9 || (parameter >> 4) > 9 || track > _tracks.size()) {
        PushResponse(_stat | 1);
        PushResponse(0x10);
        TriggerIRQ(0x05);
        return;
    }
    uint32_t absoluteSector = (track == 0 ? _leadOut : _tracks[track - 1].startSector) + 150;
    auto bcd = [](unsigned value) { return static_cast<uint8_t>((value / 10) * 16 + value % 10); };
    PushResponse(_stat);
    PushResponse(bcd(absoluteSector / (60 * 75)));
    PushResponse(bcd((absoluteSector / 75) % 60));
    TriggerIRQ(0x03);
}

void CDROM::CommandMute(bool mute) {
    ClearResponse();
    if (_commandParameterCount != 0) {
        PushResponse(_stat | 1);
        PushResponse(0x20);
        TriggerIRQ(0x05);
        return;
    }
    _muted = mute;
    PushResponse(_stat);
    TriggerIRQ(0x03);
}

void CDROM::CommandSetLoc() {
    ClearResponse();
    if (_commandParameterCount < 3) {
        std::cerr << "[CDROM] Setloc requires three BCD parameters" << std::endl;
        PushResponse(_stat | 1);
        PushResponse(0x20);
        TriggerIRQ(0x05);
        return;
    }
    auto bcd = [](uint8_t value) { return (value >> 4) * 10 + (value & 15); };
    bool valid = true;
    for (unsigned i = 0; i < 3; ++i)
        valid = valid && (_commandParameters[i] & 15) <= 9 && (_commandParameters[i] >> 4) <= 9;
    int minutes = bcd(_commandParameters[0]);
    int seconds = bcd(_commandParameters[1]);
    int frames = bcd(_commandParameters[2]);
    int sector = (minutes * 60 + seconds) * 75 + frames - 150;
    if (!valid || seconds >= 60 || frames >= 75 || sector < 0) {
        std::cerr << "[CDROM] Invalid Setloc position" << std::endl;
        PushResponse(_stat | 1);
        PushResponse(0x10);
        TriggerIRQ(0x05);
        return;
    }
    _seekTarget = static_cast<uint32_t>(sector);
    PushResponse(_stat);
    TriggerIRQ(0x03);
}

void CDROM::CommandSeek() {
    if (!_hasDisk || static_cast<size_t>(_seekTarget) * SECTOR_SIZE >= _diskData.size()) {
        std::cerr << "[CDROM] Cannot seek to the requested sector" << std::endl;
        ClearResponse();
        PushResponse(_stat | 1);
        PushResponse(0x80);
        TriggerIRQ(0x05);
        return;
    }
    _currentSector = _seekTarget;
    _state = State::Seeking;
    _cycleCounter = 0;
    UpdateStatus();
    ClearResponse();
    PushResponse(_stat);
    TriggerIRQ(0x03);
}

void CDROM::CommandReadN() {
    if (!_hasDisk) {
        std::cerr << "[CDROM] Cannot read without a disc" << std::endl;
        ClearResponse();
        PushResponse(_stat | 1);
        PushResponse(0x80);
        TriggerIRQ(0x05);
        return;
    }
    _currentSector = _seekTarget;
    _cycleCounter = 0;
    _state = State::Reading;
    UpdateStatus();
    ClearResponse();
    PushResponse(_stat);
    TriggerIRQ(0x03);
}

void CDROM::CommandReadS() {
    CommandReadN();
}

void CDROM::CommandPause() {
    uint8_t previousStatus = _stat;
    _state = State::Paused;
    UpdateStatus();
    ClearResponse();
    PushResponse(previousStatus);
    TriggerIRQ(0x03);
    ScheduleCompletion();
}

void CDROM::CommandInit() {
    uint8_t previousStatus = _stat;
    _state = State::Idle;
    UpdateStatus();
    _currentSector = 0;
    ClearResponse();
    PushResponse(previousStatus);
    TriggerIRQ(0x03);
    ScheduleCompletion();
}

void CDROM::ScheduleCompletion() {
    _pendingResponse = PendingResponse::Complete;
    _pendingCycles = 20000;
}

void CDROM::CommandGetlocL() {
    ClearResponse();
    PushResponse(_stat);
    PushResponse(0x00);
    PushResponse(0x00);
    PushResponse(0x00);
    PushResponse(0x00);
    PushResponse(0x00);
    PushResponse(0x00);
    PushResponse(0x00);
    TriggerIRQ(0x03);
}

void CDROM::CommandGetlocP() {
    ClearResponse();
    PushResponse(_stat);
    PushResponse(0x00);
    PushResponse(0x00);
    PushResponse(0x00);
    PushResponse(0x00);
    TriggerIRQ(0x03);
}

void CDROM::CommandSetmode() {
    ClearResponse();
    if (_commandParameterCount != 1) {
        PushResponse(_stat | 1);
        PushResponse(0x20);
        TriggerIRQ(0x05);
        return;
    }
    _mode = _commandParameters[0];
    PushResponse(_stat);
    TriggerIRQ(0x03);
}

void CDROM::CommandGetmode() {
    ClearResponse();
    PushResponse(_stat);
    PushResponse(0x00);
    TriggerIRQ(0x03);
}

void CDROM::CommandGetparam() {
    ClearResponse();
    PushResponse(_stat);
    PushResponse(0x00);
    PushResponse(0x00);
    TriggerIRQ(0x03);
}

void CDROM::CommandSetfilter() {
    ClearResponse();
    PushResponse(_stat);
    TriggerIRQ(0x03);
}

void CDROM::CommandSetSession() {
    ClearResponse();
    PushResponse(_stat);
    TriggerIRQ(0x03);
}

void CDROM::CommandTest() {
    ClearResponse();
    if (_commandParameterCount == 1 && _commandParameters[0] == 0x20) {
        PushResponse(0x95);
        PushResponse(0x07);
        PushResponse(0x24);
        PushResponse(0xC1);
        TriggerIRQ(0x03);
    } else {
        std::cerr << "[CDROM] Unsupported Test subcommand" << std::endl;
        PushResponse(_stat | 1);
        PushResponse(_commandParameterCount == 1 ? 0x10 : 0x20);
        TriggerIRQ(0x05);
    }
}

void CDROM::ProcessCommand(uint8_t cmd) {
    switch (cmd) {
        case 0x01: CommandGetStat(); break;
        case 0x02: CommandSetLoc(); break;
        case 0x06: CommandReadN(); break;
        case 0x09: CommandPause(); break;
        case 0x0A: CommandInit(); break;
        case 0x0B: CommandMute(true); break;
        case 0x0C: CommandMute(false); break;
        case 0x0E: CommandSetmode(); break;
        case 0x0F: CommandGetmode(); break;
        case 0x13: CommandGetTN(); break;
        case 0x14: CommandGetTD(); break;
        case 0x15: CommandSeek(); break;
        case 0x16: CommandSeek(); break;
        case 0x19: CommandTest(); break;
        case 0x1A: CommandGetID(); break;
        case 0x1B: CommandReadS(); break;
        case 0x1E: CommandReadTOC(); break;
        default:
            std::cerr << "[CDROM] Unsupported command: 0x" << std::hex
                      << static_cast<unsigned>(cmd) << std::dec << std::endl;
            ClearResponse();
            PushResponse(_stat | 1);
            PushResponse(0x40);
            TriggerIRQ(0x05);
            break;
    }
}

uint32_t CDROM::ReadRegister(uint32_t address) {
    switch (address) {
        case 0x1F801800:
            return _index | (_parameterCount == 0 ? 0x08 : 0) |
                (_parameterCount < 16 ? 0x10 : 0) |
                (_responseReadPos < _responseCount ? 0x20 : 0) |
                (_dataFifoLoaded && _dataBufferPos < _dataBufferSize ? 0x40 : 0) |
                (_commandPending ? 0x80 : 0);

        case 0x1F801801:
            if (_responseReadPos < _responseCount) {
                return _responseFifo[_responseReadPos++];
            }
            return 0;

        case 0x1F801802:
            if (_dataFifoLoaded && _dataBufferPos < _dataBufferSize) {
                return _dataBuffer[_dataBufferPos++];
            }
            return 0;

        case 0x1F801803:
            return 0xE0 | ((_index & 1) ? _irqFlag : _irqEnable);

        default:
            return 0;
    }
}

void CDROM::WriteRegister(uint32_t address, uint32_t value) {
    switch (address) {
        case 0x1F801800:
            _index = static_cast<uint8_t>(value & 0x3);
            break;

        case 0x1F801801:
            if (_index == 0) {
                if (_commandPending) {
                    std::cerr << "[CDROM] Command received while drive is busy" << std::endl;
                    break;
                }
                _command = static_cast<uint8_t>(value & 0xFF);
                _commandParameterCount = _parameterCount;
                std::copy_n(_parameterFifo, _parameterCount, _commandParameters.begin());
                ClearParameters();
                _commandPending = true;
                _commandCycles = 20000;
            }
            break;

        case 0x1F801802:
            if (_index == 0 && _parameterCount < 16) {
                _parameterFifo[_parameterCount++] = static_cast<uint8_t>(value & 0xFF);
            } else if (_index == 1) {
                _irqEnable = static_cast<uint8_t>(value & 0x1F);
                if (_interrupts && (_irqEnable & _irqFlag))
                    _interrupts->Request(Interrupts::IRQ_CDROM);
            }
            break;

        case 0x1F801803:
            if (_index == 1) {
                _irqFlag &= ~static_cast<uint8_t>(value & 0x1F);
                if (value & 0x40) ClearParameters();
            } else if (_index == 0) {
                if (!(value & 0x80)) {
                    if (_dataFifoLoaded) _dataBufferPos = _dataBufferSize;
                    _dataFifoLoaded = false;
                } else if (!_dataFifoLoaded && _sectorReady) {
                    std::copy_n(_sectorBuffer.begin(), _sectorBufferSize, _dataBuffer);
                    _dataBufferSize = _sectorBufferSize;
                    _dataBufferPos = 0;
                    _dataFifoLoaded = true;
                    _sectorReady = false;
                    _sectorOverrunReported = false;
                }
            }
            break;

        default:
            break;
    }
}

void CDROM::Step(uint32_t cycles) {
    if (!cycles) return;
    if (_commandPending) {
        uint32_t elapsed = std::min(cycles, _commandCycles);
        StepDrive(elapsed);
        _commandCycles -= elapsed;
        cycles -= elapsed;
        if (_commandCycles == 0 && _irqFlag == 0) {
            _commandPending = false;
            ProcessCommand(_command);
        }
    }
    StepDrive(cycles);
}

void CDROM::StepDrive(uint32_t cycles) {
    if (!cycles) return;
    if (_pendingResponse != PendingResponse::None) {
        _pendingCycles -= std::min(cycles, _pendingCycles);
        if (_pendingCycles == 0 && _irqFlag == 0) {
            PendingResponse response = _pendingResponse;
            _pendingResponse = PendingResponse::None;
            ClearResponse();
            if (response == PendingResponse::Identify) {
                if (!_discRegion) {
                    std::cerr << "[CDROM] Cannot infer disc region from system-area text" << std::endl;
                    PushResponse(_stat | 0x08);
                    PushResponse(0x80);
                    PushResponse(0x20);
                    for (int i = 0; i < 5; ++i) PushResponse(0);
                    TriggerIRQ(0x05);
                } else {
                    PushResponse(_stat);
                    PushResponse(0);
                    PushResponse(0x20);
                    PushResponse(0);
                    PushResponse('S');
                    PushResponse('C');
                    PushResponse('E');
                    PushResponse(static_cast<uint8_t>(_discRegion));
                    TriggerIRQ(0x02);
                }
            } else {
                PushResponse(_stat);
                TriggerIRQ(0x02);
            }
        }
    }
    if (_state == State::Seeking) {
        constexpr uint32_t seekCycles = 20000;
        _cycleCounter += std::min(cycles, seekCycles - _cycleCounter);
        if (_cycleCounter == seekCycles && _irqFlag == 0) {
            _state = State::Idle;
            UpdateStatus();
            ClearResponse();
            PushResponse(_stat);
            TriggerIRQ(0x02);
        }
        return;
    }
    const uint32_t sectorCycles = (_mode & 0x80) ? 225792 : 451584;
    if (_state != State::Reading) return;
    if (_cycleCounter < sectorCycles)
        _cycleCounter += std::min(cycles, sectorCycles - _cycleCounter);
    if (_cycleCounter >= sectorCycles && _state == State::Reading &&
        _hasDisk && _irqFlag == 0) {
        _cycleCounter = 0;
        ClearResponse();
        if (ReadSector(_currentSector)) {
            ++_currentSector;
            PushResponse(_stat);
            TriggerIRQ(0x01);
        } else {
            _state = State::Idle;
            UpdateStatus();
            PushResponse(_stat | 1);
            PushResponse(_error);
            TriggerIRQ(0x05);
        }
    }
}

}