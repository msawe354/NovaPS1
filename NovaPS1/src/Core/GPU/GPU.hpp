#pragma once
#include "VRAM.hpp"
#include "Rasterizer.hpp"
#include "Texture.hpp"
#include "TextureWindow.hpp"
#include "../Bus/IBusDevice.hpp"
#include <cstdint>
#include <cstddef>
#include <vector>

namespace nova::ps1 {

class GPU : public IBusDevice {
public:
    GPU();
    ~GPU() override = default;

    void Reset();

    uint32_t Read(uint32_t offset, unsigned size) override;
    void Write(uint32_t offset, uint32_t value, unsigned size) override;

    void ResetCommandBuffer();
    void AcknowledgeIRQ();
    void SetDisplayEnable(bool enable);
    void SetDMADirection(uint32_t direction);
    void SetDisplayVRAMStart(uint32_t address);
    void SetHorizontalRange(uint32_t start, uint32_t end);
    void SetVerticalRange(uint32_t start, uint32_t end);
    void SetDisplayMode(uint32_t mode);
    void SetGPUType(uint32_t type);
    void SetVideoCycle(uint64_t cycle) { _videoCycle = cycle; }

    VRAM& GetVRAM() { return _vram; }
    const VRAM& GetVRAM() const { return _vram; }
    Rasterizer& GetRasterizer() { return _rasterizer; }

    uint32_t ReadStatus() const;
    uint32_t GetDisplayX() const { return _displayVRAMStart & 0x3FF; }
    uint32_t GetDisplayY() const { return (_displayVRAMStart >> 10) & 0x1FF; }
    uint32_t GetDisplayWidth() const;
    uint32_t GetDisplayHeight() const;
    bool IsDisplayEnabled() const { return _displayEnabled; }
    bool IsDisplay24Bit() const { return (_displayMode & 0x10) != 0; }
    uint32_t ReadData();
    void WriteGP0(uint32_t value);
    void WriteGP1(uint32_t value);

    void PushCommand(uint32_t value);
    void FlushCommand();

private:
    struct TexturedVertex {
        int x, y;
        uint32_t u, v, color;
    };
    void DrawTexturePixel(int x, int y, uint32_t u, uint32_t v, uint32_t color, uint32_t command);
    void DrawInterpolatedTriangle(TexturedVertex a, TexturedVertex b, TexturedVertex c, uint32_t command);

    VRAM _vram;
    Rasterizer _rasterizer;
    Texture _texture;
    TextureWindow _textureWindow;
    uint32_t _drawMode = 0;
    uint32_t _maskMode = 0;

    std::vector<uint32_t> _commandBuffer;
    std::vector<uint32_t> _readBuffer;
    std::size_t _readPosition = 0;
    uint32_t _transferX = 0;
    uint32_t _transferY = 0;
    uint32_t _transferWidth = 0;
    uint32_t _transferHeight = 0;
    uint32_t _transferPixel = 0;
    uint16_t _drawLeft = 0, _drawTop = 0, _drawRight = 0, _drawBottom = 0;
    int16_t _drawOffsetX = 0, _drawOffsetY = 0;

    uint32_t _status;
    uint8_t _displayMode;
    bool _displayEnabled;
    uint32_t _displayVRAMStart;
    uint32_t _horizontalStart;
    uint32_t _horizontalEnd;
    uint32_t _verticalStart;
    uint32_t _verticalEnd;
    uint64_t _videoCycle = 0;
};

}