#include "framework.h"
namespace styler {
FrameworkInfo DetectFramework(HWND window) {
    wchar_t name[256]{};
    GetClassNameW(window, name, 256);
    std::wstring cls(name);
    struct Children {
        bool netui{}, island{}, winui3{}, bcg{};
    } children;
    EnumChildWindows(
        window,
        [](HWND w, LPARAM p) -> BOOL {
            auto &c = *reinterpret_cast<Children *>(p);
            wchar_t name[256]{};
            GetClassNameW(w, name, 256);
            std::wstring_view value(name);
            c.netui |= value == L"NetUIHWND";
            c.island |= value == L"Windows.UI.Composition.DesktopWindowContentBridge";
            c.winui3 |=
                value == L"Microsoft.UI.Content.DesktopChildSiteBridge" || value == L"ReunionWindowingCaptionControls";
            c.bcg |= value.starts_with(L"BCGPRibbonBar:");
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&children));
    // Framework evidence is present even while a window is minimized. Do not
    // infer a native caption from its temporary zero-sized client rectangle.
    if (children.winui3)
        return {L"winui3", L"WinUI 3 / Windows App SDK", L"Microsoft.UI.Content / 原 XAML 与 Windowing 控件树"};
    if (children.bcg)
        return {L"mfc-bcg", L"MFC / BCG Ribbon", L"BCGPRibbonBar / 原自绘标题布局"};
    if (cls.starts_with(L"Afx"))
        return {L"mfc", L"MFC", L"CWnd / 原生或自绘非客户区"};
    if (cls == L"TXGuiFoundation")
        return {L"txgui", L"TXGuiFoundation", L"自绘控件树 / 非系统标题布局"};
    if (cls.starts_with(L"Avalonia-"))
        return {L"avalonia", L"Avalonia", L"CoreCLR / 原标题树与 FluentAvalonia 公共窗口操作"};
    if (cls == L"Tauri Window")
        return {L"tauri", L"Tauri", L"Tauri Window 窗口类"};
    if (cls.starts_with(L"Chrome_"))
        return {L"chromium", L"Chromium / Electron", L"通用 HWND / 无运行时版本限制"};
    if (children.netui)
        return {L"netui", L"NetUI / Ribbon", L"通用 HWND / 无模块 ABI 限制"};
    if (cls == L"CabinetWClass")
        return {L"win32", L"Win32 Shell", L"Shell 标准非客户区 / DirectUI 客户区"};
    if (children.island)
        return {L"winui", L"WinUI / XAML Islands", L"DesktopWindowXamlSource / 原控件树"};
    if (cls == L"ConsoleWindowClass")
        return {L"console", L"Console host", L"conhost GUI thread / 原生非客户区"};
    if (cls.starts_with(L"WindowsForms10.Window."))
        return {L"winforms", L"Windows Forms", L"Form / ToolStrip"};
    if (cls.starts_with(L"HwndWrapper"))
        return {L"wpf", L"WPF", L"HwndWrapper / 通用非客户区"};
    if (cls.starts_with(L"Qt"))
        return {L"qt", L"Qt", L"Qt HWND / 无 Qt 版本限制"};
    if (cls.starts_with(L"Windows.UI.") || cls == L"ApplicationFrameWindow")
        return {L"winui", L"UWP / Windows XAML", L"Windows.UI.Xaml"};
    return {L"win32", L"Win32", L"原生窗口 / 非客户区"};
}
} // namespace styler
