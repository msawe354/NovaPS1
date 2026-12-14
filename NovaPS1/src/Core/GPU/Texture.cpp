#include "Texture.hpp"
#include "VRAM.hpp"

namespace nova::ps1 {

Texture::Texture()
    : _vram(nullptr),
      _texturePageX(0),
      _texturePageY(0),
      _textureDepth(0),
      _clutX(0),
      _clutY(0) {
}

void Texture::Reset() {
    _texturePageX = 0;
    _texturePageY = 0;
    _textureDepth = 0;
    _clutX = 0;
    _clutY = 0;
}

uint16_t Texture::ReadCLUT(uint32_t index) const {
    if (!_vram) return 0;
    uint32_t x = (_clutX + index) % VRAM::WIDTH;
    uint32_t y = _clutY % VRAM::HEIGHT;
    return _vram->Read16(x, y);
}

uint16_t Texture::Sample4Bit(uint32_t u, uint32_t v) const {
    if (!_vram) return 0;

    uint32_t vramX = (_texturePageX + u / 4) % VRAM::WIDTH;
    uint32_t vramY = (_texturePageY + v) % VRAM::HEIGHT;

    uint16_t data = _vram->Read16(vramX, vramY);
    uint32_t shift = (u & 0x3) * 4;
    uint32_t index = (data >> shift) & 0xF;

    return ReadCLUT(index);
}

uint16_t Texture::Sample8Bit(uint32_t u, uint32_t v) const {
    if (!_vram) return 0;

    uint32_t vramX = (_texturePageX + u / 2) % VRAM::WIDTH;
    uint32_t vramY = (_texturePageY + v) % VRAM::HEIGHT;

    uint16_t data = _vram->Read16(vramX, vramY);
    uint32_t shift = (u & 0x1) * 8;
    uint32_t index = (data >> shift) & 0xFF;

    return ReadCLUT(index);
}

uint16_t Texture::Sample15Bit(uint32_t u, uint32_t v) const {
    if (!_vram) return 0;

    uint32_t vramX = (_texturePageX + u) % VRAM::WIDTH;
    uint32_t vramY = (_texturePageY + v) % VRAM::HEIGHT;

    return _vram->Read16(vramX, vramY);
}

uint16_t Texture::Sample(uint32_t u, uint32_t v) const {
    switch (_textureDepth) {
        case 0: return Sample4Bit(u, v);
        case 1: return Sample8Bit(u, v);
        case 2: return Sample15Bit(u, v);
        default: return 0;
    }
}

}