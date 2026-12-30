#include <windows.h>
#include <appmodel.h>
#include <unknwn.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Microsoft.UI.Windowing.h>
#include <cstdio>
#include <thread>

namespace ui = winrt::Microsoft::UI;
namespace w = ui::Windowing;

// Read only. Never call a window mutator, even if a foreign presenter is returned.
bool Inspect(HWND hwnd) {
    DWORD pid{};
    const auto thread = GetWindowThreadProcessId(hwnd, &pid);
    if (!thread)
        return false;
    const auto id = ui::WindowId{reinterpret_cast<uint64_t>(hwnd)};
    std::printf("hwnd=%llu pid=%lu local=%d sameThread=%d ", id.Value, pid, pid == GetCurrentProcessId(),
                thread == GetCurrentThreadId());
    const char *step = "GetFromWindowId";
    try {
        auto window = w::AppWindow::GetFromWindowId(id);
        if (!window) {
            std::puts("window=null");
            return false;
        }
        step = "Id";
        if (window.Id().Value != id.Value) {
            std::puts("identity changed");
            return false;
        }
        step = "TitleBar";
        auto bar = window.TitleBar();
        std::printf("title=%d ", !!bar);
        step = "Presenter";
        auto active = window.Presenter();
        auto presenter = active ? active.try_as<w::OverlappedPresenter>() : nullptr;
        std::printf("overlapped=%d ", !!presenter);
        if (presenter) {
            step = "HasTitleBar";
            std::printf("hasTitleBar=%d ", presenter.HasTitleBar());
        }
        if (bar) {
            step = "ExtendsContentIntoTitleBar";
            std::printf("extends=%d ", bar.ExtendsContentIntoTitleBar());
        }
        std::puts("done");
        return !!bar;
    } catch (winrt::hresult_error const &e) {
        std::printf("%s HRESULT=0x%08x\n", step, unsigned(e.code()));
        return false;
    }
}

int wmain(int argc, wchar_t **argv) {
    try {
        const auto kernel = GetModuleHandleW(L"kernelbase.dll");
#pragma warning(push)
#pragma warning(disable : 4191)
        const auto create = reinterpret_cast<decltype(&TryCreatePackageDependency)>(
            GetProcAddress(kernel, "TryCreatePackageDependency"));
        const auto add = reinterpret_cast<decltype(&AddPackageDependency)>(
            GetProcAddress(kernel, "AddPackageDependency"));
#pragma warning(pop)
        if (!create || !add) {
            std::puts("Dynamic dependencies unavailable");
            return 1;
        }
        PWSTR dependency{};
        PACKAGEDEPENDENCY_CONTEXT context{};
        winrt::check_hresult(create(nullptr, L"Microsoft.WindowsAppRuntime.1.8_8wekyb3d8bbwe", {},
            PackageDependencyProcessorArchitectures_None, PackageDependencyLifetimeKind_Process, nullptr,
            CreatePackageDependencyOptions_None, &dependency));
        const auto result = add(dependency, 0, AddPackageDependencyOptions_None, &context, nullptr);
        HeapFree(GetProcessHeap(), 0, dependency);
        winrt::check_hresult(result);
        winrt::init_apartment(winrt::apartment_type::single_threaded);
        auto own = CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPEDWINDOW, 0, 0, 400, 300,
                                   nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        const bool ready = own && Inspect(own);
        if (ready && argc == 1) {
            // Keep the owning STA responsive while the second STA looks up
            // an existing AppWindow. Do not create an extra visible window.
            std::thread reader([own] {
                const auto hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
                if (SUCCEEDED(hr)) {
                    Inspect(own);
                    CoUninitialize();
                } else {
                    std::printf("COM initialization failed: 0x%08x\n", unsigned(hr));
                }
            });
            HANDLE handle = reader.native_handle();
            DWORD index{};
            const auto wait = CoWaitForMultipleHandles(COWAIT_DISPATCH_WINDOW_MESSAGES | COWAIT_DISPATCH_CALLS,
                                                       10000, 1, &handle, &index);
            if (FAILED(wait)) {
                std::printf("STA wait failed: 0x%08x\n", unsigned(wait));
                std::fflush(stdout);
                ExitProcess(5);
            }
            reader.join();
        }
        if (own)
            DestroyWindow(own);
        if (!ready)
            return 2;
        for (int i = 1; i < argc; ++i) {
            wchar_t *end{};
            const auto value = wcstoull(argv[i], &end, 0);
            if (!value || *end || !IsWindow(reinterpret_cast<HWND>(value)))
                return 3;
            Inspect(reinterpret_cast<HWND>(value));
        }
        return 0;
    } catch (winrt::hresult_error const &e) {
        std::printf("setup HRESULT=0x%08x\n", unsigned(e.code()));
        return 1;
    }
}
