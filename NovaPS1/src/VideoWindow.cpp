#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "VideoWindow.hpp"
#include "Core/Emulator.hpp"
#include <chrono>
#include <iostream>
#include <vector>

namespace {

struct WindowState {
    nova::ps1::Emulator* emu;
    std::vector<uint32_t> pixels;
    uint32_t width = 0;
    uint32_t height = 0;
    bool mouseSteering = false;
    bool leftMouse = false;
    bool rightMouse = false;
    std::chrono::steady_clock::time_point steeringUntil{};
};

void SetMouseSteering(HWND window, WindowState& state, bool enabled) {
    state.mouseSteering = enabled;
    state.steeringUntil = std::chrono::steady_clock::time_point::max();
    state.emu->OnKeyUp(0x100);
    state.emu->OnKeyUp(0x101);
    if (enabled) {
        SetCapture(window);
        RECT area;
        GetClientRect(window, &area);
        POINT center{(area.left + area.right) / 2, (area.top + area.bottom) / 2};
        ClientToScreen(window, &center);
        SetCursorPos(center.x, center.y);
    } else if (!state.leftMouse && !state.rightMouse && GetCapture() == window) {
        ReleaseCapture();
    }
    SetWindowTextW(window, enabled
        ? L"NovaPS1 - Mouse steering ON (F8 to release)"
        : L"NovaPS1 - Experimental video (F8: mouse steering)");
}

LRESULT CALLBACK WindowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    auto* state = reinterpret_cast<WindowState*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
        state = static_cast<WindowState*>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
    }
    switch (message) {
    case WM_KEYDOWN:
        if (wParam == VK_F8 && state && !(lParam & (1u << 30)))
            SetMouseSteering(window, *state, !state->mouseSteering);
        else if (wParam == VK_ESCAPE && state && state->mouseSteering)
            SetMouseSteering(window, *state, false);
        else if (wParam == VK_ESCAPE) DestroyWindow(window);
        else if (state) state->emu->OnKeyDown(static_cast<uint32_t>(wParam));
        return 0;
    case WM_KEYUP:
        if (state) state->emu->OnKeyUp(static_cast<uint32_t>(wParam));
        return 0;
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
        if (state) {
            if (message == WM_LBUTTONDOWN) state->leftMouse = true;
            else state->rightMouse = true;
            SetCapture(window);
            state->emu->OnKeyDown(message == WM_LBUTTONDOWN ? 0x01 : 0x02);
        }
        return 0;
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
        if (state) {
            if (message == WM_LBUTTONUP) state->leftMouse = false;
            else state->rightMouse = false;
            state->emu->OnKeyUp(message == WM_LBUTTONUP ? 0x01 : 0x02);
            if (!state->mouseSteering && !state->leftMouse && !state->rightMouse && GetCapture() == window)
                ReleaseCapture();
        }
        return 0;
    case WM_MOUSEMOVE:
        if (state && state->mouseSteering) {
            RECT area;
            GetClientRect(window, &area);
            POINT center{(area.left + area.right) / 2, (area.top + area.bottom) / 2};
            ClientToScreen(window, &center);
            POINT cursor;
            GetCursorPos(&cursor);
            int delta = cursor.x - center.x;
            if (delta != 0) {
                state->emu->OnKeyUp(delta < 0 ? 0x101 : 0x100);
                state->emu->OnKeyDown(delta < 0 ? 0x100 : 0x101);
                state->steeringUntil = std::chrono::steady_clock::now() + std::chrono::milliseconds(150);
                SetCursorPos(center.x, center.y);
            }
        }
        return 0;
    case WM_SETCURSOR:
        if (state && state->mouseSteering && LOWORD(lParam) == HTCLIENT) {
            SetCursor(nullptr);
            return TRUE;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    case WM_CAPTURECHANGED:
        if (state && reinterpret_cast<HWND>(lParam) != window) {
            if (state->mouseSteering) SetMouseSteering(window, *state, false);
            state->leftMouse = state->rightMouse = false;
            state->emu->OnKeyUp(0x01);
            state->emu->OnKeyUp(0x02);
        }
        return 0;
    case WM_KILLFOCUS:
        if (state) {
            if (state->mouseSteering) SetMouseSteering(window, *state, false);
            state->leftMouse = state->rightMouse = false;
            if (GetCapture() == window) ReleaseCapture();
            state->emu->ReleaseInput();
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(window, &paint);
        RECT area;
        GetClientRect(window, &area);
        FillRect(dc, &area, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        if (state) {
            const auto& gpu = state->emu->GetGPU();
            if (gpu.IsDisplayEnabled() && !gpu.IsDisplay24Bit() && !state->pixels.empty()) {
                BITMAPINFO info{};
                info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                info.bmiHeader.biWidth = static_cast<LONG>(state->width);
                info.bmiHeader.biHeight = -static_cast<LONG>(state->height);
                info.bmiHeader.biPlanes = 1;
                info.bmiHeader.biBitCount = 32;
                info.bmiHeader.biCompression = BI_RGB;
                SetStretchBltMode(dc, COLORONCOLOR);
                StretchDIBits(dc, 0, 0, area.right, area.bottom, 0, 0,
                    info.bmiHeader.biWidth, -info.bmiHeader.biHeight, state->pixels.data(),
                    &info, DIB_RGB_COLORS, SRCCOPY);
            } else if (gpu.IsDisplay24Bit()) {
                SetTextColor(dc, RGB(255, 255, 255));
                SetBkMode(dc, TRANSPARENT);
                DrawTextW(dc, L"Experimental: 24-bit video is not implemented.", -1,
                          &area, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }
        }
        EndPaint(window, &paint);
        return 0;
    }
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(window, message, wParam, lParam);
    }
}

void CaptureFrame(WindowState& state) {
    auto& gpu = state.emu->GetGPU();
    const uint32_t width = gpu.GetDisplayWidth();
    const uint32_t height = gpu.GetDisplayHeight();
    state.pixels.resize(width * height);
    state.width = width;
    state.height = height;
    const auto& vram = gpu.GetVRAM();
    for (uint32_t y = 0; y < height; ++y) {
        for (uint32_t x = 0; x < width; ++x) {
            uint16_t pixel = vram.Read16((gpu.GetDisplayX() + x) % nova::ps1::VRAM::WIDTH,
                                         (gpu.GetDisplayY() + y) % nova::ps1::VRAM::HEIGHT);
            uint32_t r = (pixel & 31) * 255 / 31;
            uint32_t g = ((pixel >> 5) & 31) * 255 / 31;
            uint32_t b = ((pixel >> 10) & 31) * 255 / 31;
            state.pixels[y * width + x] = (r << 16) | (g << 8) | b;
        }
    }
}
}

bool RunVideoWindow(nova::ps1::Emulator& emu) {
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW cls{};
    cls.lpfnWndProc = WindowProcedure;
    cls.hInstance = instance;
    cls.lpszClassName = L"NovaPS1ExperimentalVideo";
    cls.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    if (!RegisterClassW(&cls)) {
        std::cerr << "[video] Failed to register window class: " << GetLastError() << std::endl;
        return false;
    }
    WindowState state{&emu, {}, 0, 0};
    HWND window = CreateWindowExW(0, cls.lpszClassName, L"NovaPS1 - Experimental video (F8: mouse steering)",
        WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 960, 720,
        nullptr, nullptr, instance, &state);
    if (!window) {
        std::cerr << "[video] Failed to create window: " << GetLastError() << std::endl;
        UnregisterClassW(cls.lpszClassName, instance);
        return false;
    }
    ShowWindow(window, SW_SHOW);
    auto nextFrame = std::chrono::steady_clock::now();
    uint32_t frameCycles = 0;
    bool quit = false;
    while (!quit) {
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            if (message.message == WM_QUIT) { quit = true; break; }
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        if (quit) break;
        if (state.mouseSteering && std::chrono::steady_clock::now() >= state.steeringUntil) {
            emu.OnKeyUp(0x100);
            emu.OnKeyUp(0x101);
            state.steeringUntil = std::chrono::steady_clock::time_point::max();
        }
        for (unsigned i = 0; i < 8192 && frameCycles < 564480; ++i, ++frameCycles)
            emu.Step();
        if (frameCycles == 564480) {
            auto now = std::chrono::steady_clock::now();
            if (now < nextFrame) {
                Sleep(1);
                continue;
            }
            CaptureFrame(state);
            InvalidateRect(window, nullptr, FALSE);
            frameCycles = 0;
            nextFrame = now + std::chrono::microseconds(16667);
        }
    }
    UnregisterClassW(cls.lpszClassName, instance);
    return true;
}
