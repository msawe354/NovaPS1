#include "GPU.hpp"
#include "GP0.hpp"
#include "GP1.hpp"
#include <algorithm>

namespace nova::ps1 {

namespace {
uint16_t RGB15(uint32_t color) {
    return static_cast<uint16_t>(((color & 0xFF) >> 3) |
        ((((color >> 8) & 0xFF) >> 3) << 5) |
        ((((color >> 16) & 0xFF) >> 3) << 10));
}

int16_t Signed11(uint32_t value) {
    value &= 0x7FF;
    return static_cast<int16_t>(value & 0x400 ? static_cast<int32_t>(value) - 0x800 : value);
}

int BlendChannel(int background, int foreground, unsigned mode) {
    switch (mode) {
        case 0: return background / 2 + foreground / 2;
        case 1: return std::min(31, background + foreground);
        case 2: return std::max(0, background - foreground);
        default: return std::min(31, background + foreground / 4);
    }
}
}

void GPU::DrawTexturePixel(int x, int y, uint32_t u, uint32_t v, uint32_t color, uint32_t command) {
    uint16_t texel = _texture.Sample(_textureWindow.ApplyX(u & 0xFF), _textureWindow.ApplyY(v & 0xFF));
    if (!texel) return;
    uint16_t background = _vram.Read16(x, y);
    if ((_maskMode & 2) && (background & 0x8000)) return;
    uint16_t result = texel & 0x8000;
    for (unsigned channel = 0; channel < 3; ++channel) {
        int foreground = (texel >> (channel * 5)) & 31;
        if (!(command & 1))
            foreground = std::min(31, foreground * static_cast<int>((color >> (channel * 8)) & 255) / 128);
        if ((command & 2) && (texel & 0x8000))
            foreground = BlendChannel((background >> (channel * 5)) & 31, foreground, (_drawMode >> 5) & 3);
        result |= static_cast<uint16_t>(foreground << (channel * 5));
    }
    _vram.Write16(x, y, result | ((_maskMode & 1) ? 0x8000 : 0));
}

void GPU::DrawInterpolatedTriangle(TexturedVertex a, TexturedVertex b, TexturedVertex c, uint32_t command) {
    auto edge = [](const TexturedVertex& p, const TexturedVertex& q, int x2, int y2) -> int64_t {
        return static_cast<int64_t>(q.x - p.x) * (y2 - p.y * 2) -
               static_cast<int64_t>(q.y - p.y) * (x2 - p.x * 2);
    };
    int64_t area = edge(a, b, c.x * 2, c.y * 2);
    if (!area) return;
    if (area < 0) { std::swap(b, c); area = -area; }
    int left = std::min({a.x, b.x, c.x}), right = std::max({a.x, b.x, c.x});
    int top = std::min({a.y, b.y, c.y}), bottom = std::max({a.y, b.y, c.y});
    if (right - left > 1023 || bottom - top > 511) return;
    left = std::max({left, static_cast<int>(_drawLeft), 0});
    right = std::min({right - 1, static_cast<int>(_drawRight), static_cast<int>(VRAM::WIDTH - 1)});
    top = std::max({top, static_cast<int>(_drawTop), 0});
    bottom = std::min({bottom - 1, static_cast<int>(_drawBottom), static_cast<int>(VRAM::HEIGHT - 1)});
    auto topLeft = [](const TexturedVertex& p, const TexturedVertex& q) {
        return q.y < p.y || (q.y == p.y && q.x > p.x);
    };
    for (int y = top; y <= bottom; ++y) {
        for (int x = left; x <= right; ++x) {
            int64_t w0 = edge(b, c, x * 2 + 1, y * 2 + 1);
            int64_t w1 = edge(c, a, x * 2 + 1, y * 2 + 1);
            int64_t w2 = edge(a, b, x * 2 + 1, y * 2 + 1);
            if (w0 < 0 || w1 < 0 || w2 < 0 ||
                (!w0 && !topLeft(b, c)) || (!w1 && !topLeft(c, a)) || (!w2 && !topLeft(a, b))) continue;
            uint32_t u = static_cast<uint32_t>((w0 * a.u + w1 * b.u + w2 * c.u) / area);
            uint32_t v = static_cast<uint32_t>((w0 * a.v + w1 * b.v + w2 * c.v) / area);
            uint32_t color = 0;
            for (unsigned channel = 0; channel < 3; ++channel) {
                int shift = channel * 8;
                uint32_t component = static_cast<uint32_t>((w0 * ((a.color >> shift) & 255) +
                    w1 * ((b.color >> shift) & 255) + w2 * ((c.color >> shift) & 255)) / area);
                color |= component << shift;
            }
            if (command & 4) {
                DrawTexturePixel(x, y, u, v, color, command);
            } else if (!(_maskMode & 2) || !(_vram.Read16(x, y) & 0x8000)) {
                uint16_t pixel = RGB15(color);
                if (command & 2) {
                    uint16_t background = _vram.Read16(x, y);
                    uint16_t blended = 0;
                    for (unsigned channel = 0; channel < 3; ++channel) {
                        unsigned shift = channel * 5;
                        blended |= static_cast<uint16_t>(BlendChannel((background >> shift) & 31,
                            (pixel >> shift) & 31, (_drawMode >> 5) & 3) << shift);
                    }
                    pixel = blended;
                }
                _vram.Write16(x, y, pixel | ((_maskMode & 1) ? 0x8000 : 0));
            }
        }
    }
}

GPU::GPU()
    : _status(0x14802000),
      _displayMode(0),
      _displayEnabled(false),
      _displayVRAMStart(0),
      _horizontalStart(0x200),
      _horizontalEnd(0xC00),
      _verticalStart(0x10),
      _verticalEnd(0x100) {
    _rasterizer.SetVRAM(&_vram);
    _texture.SetVRAM(&_vram);
    Reset();
}

void GPU::Reset() {
    _vram.Reset();
    _rasterizer.Reset();
    _texture.Reset();
    _textureWindow.Reset();
    _drawMode = _maskMode = 0;
    ResetCommandBuffer();
    _status = 0x14802000;
    _displayMode = 0;
    _displayEnabled = false;
    _videoCycle = 0;
    _displayVRAMStart = 0;
    _horizontalStart = 0x200;
    _horizontalEnd = 0xC00;
    _verticalStart = 0x10;
    _verticalEnd = 0x100;
    _drawLeft = _drawTop = _drawRight = _drawBottom = 0;
    _drawOffsetX = _drawOffsetY = 0;
}

uint32_t GPU::Read(uint32_t offset, unsigned size) {
    switch (offset & 0x1F) {
        case 0x00:
            return ReadData();
        case 0x04:
            return ReadStatus();
        default:
            return 0;
    }
}

void GPU::Write(uint32_t offset, uint32_t value, unsigned size) {
    switch (offset & 0x1F) {
        case 0x00:
            WriteGP0(value);
            break;
        case 0x04:
            WriteGP1(value);
            break;
        default:
            break;
    }
}

void GPU::WriteGP0(uint32_t value) {
    PushCommand(value);
}

void GPU::WriteGP1(uint32_t value) {
    gpu::ExecuteGP1(*this, value);
}

void GPU::PushCommand(uint32_t value) {
    if (_transferPixel < _transferWidth * _transferHeight) {
        for (unsigned shift = 0; shift < 32 && _transferPixel < _transferWidth * _transferHeight; shift += 16) {
            uint32_t x = (_transferX + _transferPixel % _transferWidth) % VRAM::WIDTH;
            uint32_t y = (_transferY + _transferPixel / _transferWidth) % VRAM::HEIGHT;
            _vram.Write16(x, y, static_cast<uint16_t>(value >> shift));
            ++_transferPixel;
        }
        return;
    }

    if (!_commandBuffer.empty()) {
        uint32_t command = _commandBuffer[0] >> 24;
        bool polyline = command >= 0x40 && command <= 0x5F && (command & 8);
        bool terminatorPosition = (command & 0x10)
            ? _commandBuffer.size() >= 4 && (_commandBuffer.size() % 2 == 0)
            : _commandBuffer.size() >= 3;
        if (polyline && terminatorPosition && (value & 0xF000F000u) == 0x50005000u) {
            FlushCommand();
            return;
        }
    }
    _commandBuffer.push_back(value);

    uint32_t firstWord = _commandBuffer[0];
    uint32_t command = (firstWord >> 24) & 0xFF;

    uint32_t requiredWords = 1;

    if (command == 0x02) {
        requiredWords = 3;
    } else if (command >= 0x20 && command <= 0x3F) {
        uint32_t vertices = (command & 0x08) ? 4 : 3;
        requiredWords = 1 + vertices * (1 + ((command & 0x04) ? 1 : 0)) +
                        ((command & 0x10) ? vertices - 1 : 0);
    } else if (command >= 0x60 && command <= 0x7F) {
        requiredWords = 2 + ((command & 0x04) ? 1 : 0) + ((command & 0x18) == 0 ? 1 : 0);
    } else if (command >= 0x80 && command <= 0x9F) {
        requiredWords = 4;
    } else if (command >= 0xA0 && command <= 0xBF) {
        requiredWords = 3;
    } else if (command >= 0xC0 && command <= 0xDF) {
        requiredWords = 3;
    } else if (command >= 0xE0 && command <= 0xFF) {
        requiredWords = 1;
    } else if (command >= 0x40 && command <= 0x5F) {
        requiredWords = (command & 8) ? 0xFFFFFFFFu : (command & 0x10) ? 4 : 3;
    }

    if (_commandBuffer.size() >= requiredWords) {
        FlushCommand();
    }
}

void GPU::FlushCommand() {
    if (_commandBuffer.empty()) return;

    uint32_t command = _commandBuffer[0] >> 24;
    if (command == 0x02) {
        uint16_t pixel = RGB15(_commandBuffer[0]);
        uint32_t x = _commandBuffer[1] & 0x3F0;
        uint32_t y = (_commandBuffer[1] >> 16) & 0x1FF;
        uint32_t width = ((_commandBuffer[2] & 0x3FF) + 15) & ~15u;
        uint32_t height = (_commandBuffer[2] >> 16) & 0x1FF;
        for (uint32_t row = 0; row < height; ++row)
            for (uint32_t col = 0; col < width; ++col)
                _vram.Write16((x + col) % VRAM::WIDTH, (y + row) % VRAM::HEIGHT, pixel);
    } else if (command >= 0x20 && command <= 0x3F && (command & 4)) {
        TexturedVertex vertices[4]{};
        unsigned count = (command & 8) ? 4 : 3;
        unsigned index = 1;
        uint32_t color = _commandBuffer[0], clut = 0, page = 0;
        for (unsigned i = 0; i < count; ++i) {
            if (i && (command & 0x10)) color = _commandBuffer[index++];
            uint32_t point = _commandBuffer[index++];
            uint32_t uv = _commandBuffer[index++];
            vertices[i] = {Signed11(point) + _drawOffsetX, Signed11(point >> 16) + _drawOffsetY,
                           uv & 0xFF, (uv >> 8) & 0xFF, color};
            if (i == 0) clut = uv >> 16;
            if (i == 1) page = uv >> 16;
        }
        _drawMode = (_drawMode & ~0x9FFu) | (page & 0x9FFu);
        _status = (_status & ~0x1FFu) | (_drawMode & 0x1FF);
        _texture.SetTexturePageX((_drawMode & 15) * 64);
        _texture.SetTexturePageY(((_drawMode >> 4) & 1) * 256);
        _texture.SetTextureDepth((_drawMode >> 7) & 3);
        _texture.SetCLUTX((clut & 0x3F) * 16);
        _texture.SetCLUTY((clut >> 6) & 0x1FF);
        DrawInterpolatedTriangle(vertices[0], vertices[1], vertices[2], command);
        if (count == 4) DrawInterpolatedTriangle(vertices[1], vertices[2], vertices[3], command);
    } else if (command >= 0x20 && command <= 0x3F && !(command & 4) &&
               ((command & 0x10) || (command & 2))) {
        TexturedVertex vertices[4]{};
        unsigned count = (command & 8) ? 4 : 3;
        unsigned index = 1;
        uint32_t color = _commandBuffer[0];
        for (unsigned i = 0; i < count; ++i) {
            if (i && (command & 0x10)) color = _commandBuffer[index++];
            uint32_t point = _commandBuffer[index++];
            vertices[i] = {Signed11(point) + _drawOffsetX, Signed11(point >> 16) + _drawOffsetY, 0, 0, color};
        }
        DrawInterpolatedTriangle(vertices[0], vertices[1], vertices[2], command);
        if (count == 4) DrawInterpolatedTriangle(vertices[1], vertices[2], vertices[3], command);
    } else if (command >= 0x20 && command <= 0x2F && !(command & 6)) {
        auto x = [this](uint32_t word) { return static_cast<int16_t>(Signed11(word) + _drawOffsetX); };
        auto y = [this](uint32_t word) { return static_cast<int16_t>(Signed11(word >> 16) + _drawOffsetY); };
        uint16_t color = RGB15(_commandBuffer[0]);
        _rasterizer.DrawTriangle(x(_commandBuffer[1]), y(_commandBuffer[1]),
            x(_commandBuffer[2]), y(_commandBuffer[2]), x(_commandBuffer[3]), y(_commandBuffer[3]), color);
        if (command & 8) {
            _rasterizer.DrawTriangle(x(_commandBuffer[2]), y(_commandBuffer[2]),
                x(_commandBuffer[3]), y(_commandBuffer[3]), x(_commandBuffer[4]), y(_commandBuffer[4]), color);
        }
    } else if (command == 0x60 || command == 0x68 || command == 0x70 || command == 0x78) {
        int16_t x = static_cast<int16_t>(Signed11(_commandBuffer[1]) + _drawOffsetX);
        int16_t y = static_cast<int16_t>(Signed11(_commandBuffer[1] >> 16) + _drawOffsetY);
        uint16_t width = command == 0x60 ? _commandBuffer[2] & 0x3FF : command == 0x68 ? 1 : command == 0x70 ? 8 : 16;
        uint16_t height = command == 0x60 ? (_commandBuffer[2] >> 16) & 0x1FF : width;
        _rasterizer.DrawRectangle(x, y, width, height, RGB15(_commandBuffer[0]));
    } else if (command >= 0x40 && command <= 0x5F && !(command & 2)) {
        auto x = [this](uint32_t word) { return static_cast<int16_t>(Signed11(word) + _drawOffsetX); };
        auto y = [this](uint32_t word) { return static_cast<int16_t>(Signed11(word >> 16) + _drawOffsetY); };
        bool shaded = (command & 0x10) != 0;
        uint32_t previousColor = _commandBuffer[0];
        uint32_t previousPoint = _commandBuffer[1];
        for (size_t i = 2; i < _commandBuffer.size();) {
            uint32_t color = shaded ? _commandBuffer[i++] : previousColor;
            uint32_t point = _commandBuffer[i++];
            if (shaded) _rasterizer.DrawGouraudLine(x(previousPoint), y(previousPoint), x(point), y(point), previousColor, color);
            else _rasterizer.DrawLine(x(previousPoint), y(previousPoint), x(point), y(point), RGB15(color));
            previousPoint = point;
            previousColor = color;
        }
    } else if (command >= 0x60 && command <= 0x7F && (command & 4)) {
        int x = Signed11(_commandBuffer[1]) + _drawOffsetX;
        int y = Signed11(_commandBuffer[1] >> 16) + _drawOffsetY;
        unsigned sizeMode = (command >> 3) & 3;
        unsigned width = sizeMode ? (sizeMode == 1 ? 1 : sizeMode == 2 ? 8 : 16) : _commandBuffer[3] & 0x3FF;
        unsigned height = sizeMode ? width : (_commandBuffer[3] >> 16) & 0x1FF;
        uint32_t uv = _commandBuffer[2];
        _texture.SetCLUTX(((uv >> 16) & 0x3F) * 16);
        _texture.SetCLUTY((uv >> 22) & 0x1FF);
        for (unsigned row = 0; row < height; ++row) {
            for (unsigned col = 0; col < width; ++col) {
                int px = x + static_cast<int>(col), py = y + static_cast<int>(row);
                if (px < _drawLeft || px > _drawRight || py < _drawTop || py > _drawBottom ||
                    px < 0 || px >= static_cast<int>(VRAM::WIDTH) ||
                    py < 0 || py >= static_cast<int>(VRAM::HEIGHT)) continue;
                unsigned u = (uv + ((_drawMode & 0x1000) ? -col : col)) & 0xFF;
                unsigned v = ((uv >> 8) + ((_drawMode & 0x2000) ? -row : row)) & 0xFF;
                DrawTexturePixel(px, py, u, v, _commandBuffer[0], command);
            }
        }
    } else if (command >= 0x80 && command <= 0x9F) {
        uint32_t sx = _commandBuffer[1] & 0x3FF, sy = (_commandBuffer[1] >> 16) & 0x1FF;
        uint32_t dx = _commandBuffer[2] & 0x3FF, dy = (_commandBuffer[2] >> 16) & 0x1FF;
        uint32_t width = ((_commandBuffer[3] - 1) & 0x3FF) + 1;
        uint32_t height = (((_commandBuffer[3] >> 16) - 1) & 0x1FF) + 1;
        for (uint32_t row = 0; row < height; ++row)
            for (uint32_t col = 0; col < width; ++col) {
                uint32_t tx = (dx + col) % VRAM::WIDTH, ty = (dy + row) % VRAM::HEIGHT;
                if ((_maskMode & 2) && (_vram.Read16(tx, ty) & 0x8000)) continue;
                uint16_t pixel = _vram.Read16((sx + col) % VRAM::WIDTH, (sy + row) % VRAM::HEIGHT);
                _vram.Write16(tx, ty, pixel | ((_maskMode & 1) ? 0x8000 : 0));
            }
    } else if (command == 0xE1) {
        _drawMode = _commandBuffer[0] & 0x3FFF;
        _texture.SetTexturePageX((_drawMode & 15) * 64);
        _texture.SetTexturePageY(((_drawMode >> 4) & 1) * 256);
        _texture.SetTextureDepth((_drawMode >> 7) & 3);
        _status = (_status & ~0x7FFu) | (_drawMode & 0x7FF);
    } else if (command == 0xE2) {
        _textureWindow.Set(_commandBuffer[0]);
    } else if (command == 0xE6) {
        _maskMode = _commandBuffer[0] & 3;
        _status = (_status & ~0x1800u) | (_maskMode << 11);
    } else if (command == 0xE3 || command == 0xE4) {
        uint16_t x = _commandBuffer[0] & 0x3FF;
        uint16_t y = (_commandBuffer[0] >> 10) & 0x1FF;
        if (command == 0xE3) { _drawLeft = x; _drawTop = y; }
        else { _drawRight = x; _drawBottom = y; }
        _rasterizer.SetDrawingArea(_drawLeft, _drawTop, _drawRight, _drawBottom);
    } else if (command == 0xE5) {
        _drawOffsetX = Signed11(_commandBuffer[0]);
        _drawOffsetY = Signed11(_commandBuffer[0] >> 11);
    } else if (command >= 0xA0 && command <= 0xDF) {
        uint32_t x = _commandBuffer[1] & 0x3FF;
        uint32_t y = (_commandBuffer[1] >> 16) & 0x1FF;
        uint32_t width = ((_commandBuffer[2] - 1) & 0x3FF) + 1;
        uint32_t height = (((_commandBuffer[2] >> 16) - 1) & 0x1FF) + 1;
        if (command < 0xC0) {
            _transferX = x;
            _transferY = y;
            _transferWidth = width;
            _transferHeight = height;
            _transferPixel = 0;
        } else {
            _readBuffer.clear();
            _readPosition = 0;
            uint32_t count = width * height;
            for (uint32_t i = 0; i < count; i += 2) {
                uint32_t pixel = _vram.Read16((x + i % width) % VRAM::WIDTH,
                                              (y + i / width) % VRAM::HEIGHT);
                if (i + 1 < count) {
                    uint32_t next = i + 1;
                    pixel |= static_cast<uint32_t>(_vram.Read16((x + next % width) % VRAM::WIDTH,
                                                               (y + next / width) % VRAM::HEIGHT)) << 16;
                }
                _readBuffer.push_back(pixel);
            }
        }
    } else {
        gpu::ExecuteGP0(*this, _commandBuffer[0]);
    }
    _commandBuffer.clear();
}

void GPU::ResetCommandBuffer() {
    _commandBuffer.clear();
    _readBuffer.clear();
    _readPosition = 0;
    _transferWidth = 0;
    _transferHeight = 0;
    _transferPixel = 0;
}

void GPU::AcknowledgeIRQ() {
    _status &= ~0x01000000;
}

void GPU::SetDisplayEnable(bool enable) {
    _displayEnabled = enable;
    if (enable) _status &= ~0x00800000u;
    else _status |= 0x00800000u;
}

void GPU::SetDMADirection(uint32_t direction) {
    _status = (_status & ~0x60000000u) | ((direction & 0x3) << 29);
}

void GPU::SetDisplayVRAMStart(uint32_t address) {
    _displayVRAMStart = address;
}

void GPU::SetHorizontalRange(uint32_t start, uint32_t end) {
    _horizontalStart = start;
    _horizontalEnd = end;
}

void GPU::SetVerticalRange(uint32_t start, uint32_t end) {
    _verticalStart = start;
    _verticalEnd = end;
}

void GPU::SetDisplayMode(uint32_t mode) {
    _displayMode = static_cast<uint8_t>(mode & 0xFF);
}

uint32_t GPU::GetDisplayWidth() const {
    if (_displayMode & 0x40) return 368;
    static constexpr uint32_t widths[] = {256, 320, 512, 640};
    return widths[_displayMode & 3];
}

uint32_t GPU::GetDisplayHeight() const {
    if (_verticalEnd <= _verticalStart) return 0;
    uint32_t height = std::min(_verticalEnd - _verticalStart,
                               (_displayMode & 0x08) ? 288u : 240u);
    if ((_displayMode & 0x24) == 0x24) height *= 2;
    return std::min(height, VRAM::HEIGHT);
}

void GPU::SetGPUType(uint32_t type) {
    _status = (_status & ~0x00FF0000) | ((type & 0xFF) << 16);
}

uint32_t GPU::ReadStatus() const {
    uint32_t status = _status & ~0x8EFF4000u;
    status |= (_displayMode & 0x40u) << 10;
    status |= (_displayMode & 0x3Fu) << 17;
    status |= (_displayMode & 0x80u) << 7;
    if (!_displayEnabled) status |= 0x00800000u;
    uint32_t frameCycle = static_cast<uint32_t>(_videoCycle % 564480);
    if (frameCycle < 515000) {
        bool odd = ((_displayMode & 0x24) == 0x24)
            ? ((_videoCycle / 564480) & 1) != 0
            : ((frameCycle / 2146) & 1) != 0;
        if (odd) status |= 0x80000000u;
    }
    const bool readReady = _readPosition < _readBuffer.size();
    if (readReady) status |= 0x08000000u;
    if (!readReady && _commandBuffer.empty() && _transferPixel >= _transferWidth * _transferHeight)
        status |= 0x04000000u;
    switch ((_status >> 29) & 3) {
        case 1: status |= 0x02000000u; break;
        case 2: if (status & 0x10000000u) status |= 0x02000000u; break;
        case 3: if (readReady) status |= 0x02000000u; break;
    }
    return status;
}

uint32_t GPU::ReadData() {
    if (_readPosition == _readBuffer.size()) return 0;
    return _readBuffer[_readPosition++];
}

}