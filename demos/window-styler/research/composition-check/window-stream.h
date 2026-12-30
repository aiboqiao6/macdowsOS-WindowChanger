#pragma once
#include <windows.h>
#include <functional>
#include <memory>
#include <cstdint>

// Test-only: one caller-owned HWND. The texture is mapped only during the callback.
class WindowStream {
  public:
    using Consumer = std::function<void(const uint32_t*, int, int, int, int64_t)>;
    // Prepare D3D and the WGC pool before an owned window is realized.
    // start() still validates both HWNDs and is required before drain().
    // If requested, copy only the top rows to the CPU staging texture.
    WindowStream(HWND target, std::function<void()> notify, int topRows = 0);
    void start(HWND owned);
    WindowStream(HWND target, HWND owned, std::function<void()> notify);
    ~WindowStream();
    void drain(const Consumer& consume);
  private:
    struct Capture;
    std::unique_ptr<Capture> capture;
};
