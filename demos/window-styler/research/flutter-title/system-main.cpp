// Observe the two ordinary SDK windows. Only the desktop controller may
// install a title. Reports come from the real window_manager methods.
#include <windows.h>
#include <commctrl.h>
#include <flutter/dart_project.h>
#include <filesystem>
#include <fstream>
#include <string_view>
#include "flutter_window.h"
#pragma comment(lib, "comctl32.lib")

namespace {
#ifdef WC_FIXED_RUNNER
constexpr bool fixedRunner = true;
#else
constexpr bool fixedRunner = false;
#endif
constexpr UINT OpenChild = WM_APP + 237;
std::wofstream logFile;
int closeCount{};
bool shown[3]{};
int pendingRestore = -1;
bool stock{}, preserveMaximize{}, afterFull{};
int OwnerItems() {
  return fixedRunner ? 2 : afterFull && preserveMaximize ? 3 : 4;
}
bool Read(HWND h, UINT_PTR id, std::wstring_view stage, int expected) {
  const auto menu = GetMenu(h);
  const auto count = GetMenuItemCount(menu);
  const auto style = GetWindowLongW(h, GWL_STYLE);
  const auto kind = UINT_PTR(GetPropW(h, L"Macdows.WindowStyler.Inline.v4"));
  const auto pending = UINT_PTR(GetPropW(h, L"Macdows.WindowStyler.OriginalTitle.v1"));
  const auto timing = UINT_PTR(GetPropW(h, L"Macdows.WindowStyler.AttachTiming.v1"));
  const auto view = FindWindowExW(h, nullptr, L"FLUTTERVIEW", nullptr);
  if (stock) {
    logFile << "STOCK " << id << ' ' << stage << " style=" << std::hex << style
            << std::dec << " items=" << count << std::endl;
    return true;
  }
  bool ok = view && timing == 1;
  if (expected == 0) {
    ok = ok && !menu && !kind && pending == 2;
  } else {
    RECT frame{}, lamp{};
    ok = ok && kind == 301 && !pending && (style & WS_CAPTION) == WS_BORDER &&
        count == expected && GetMenuItemID(menu, count - 1) == 0xefa3 &&
        GetWindowRect(h, &frame) && GetMenuItemRect(h, menu, 0, &lamp) &&
        lamp.right > lamp.left && lamp.left >= frame.left &&
        lamp.left - frame.left <= GetSystemMetricsForDpi(SM_CXMENUSIZE, GetDpiForWindow(h));
    for (int i = 0; i < expected - 1 && ok; ++i)
      ok = GetMenuItemID(menu, i) == 0xefa0u + i;
  }
  logFile << (ok ? "PASS " : "FAIL ") << id << ' ' << stage << " style=" << std::hex << style
          << std::dec << " items=" << count << " inline=" << kind << " pending=" << pending
          << " timing=" << timing << " view=" << bool(view) << std::endl;
  return ok;
}
void SelectClose(HWND h) {
  const auto menu = GetMenu(h);
  SendMessageW(h, WM_ENTERMENULOOP, 0, 0);
  SendMessageW(h, WM_INITMENU, WPARAM(menu), 0);
  SendMessageW(h, WM_MENUSELECT, MAKEWPARAM(0xefa0, MF_MOUSESELECT), LPARAM(menu));
  SendMessageW(h, WM_MENUSELECT, MAKEWPARAM(0, 0xffff), 0);
  SendMessageW(h, WM_EXITMENULOOP, 0, 0);
  SendMessageW(h, WM_COMMAND, 0xefa0, 0);
}
LRESULT CALLBACK Watch(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
  if (msg == WM_STYLECHANGED && w == WPARAM(GWL_STYLE) && l && id == 1) {
    const auto& change = *reinterpret_cast<const STYLESTRUCT*>(l);
    logFile << "style " << std::hex << change.styleOld << " -> " << change.styleNew << std::dec << std::endl;
  }
  if (!stock && msg == WM_STYLECHANGED && w == WPARAM(GWL_STYLE) && shown[id] &&
      !GetPropW(h, L"Macdows.WindowStyler.Owner.v1")) {
    const auto style = GetWindowLongW(h, GWL_STYLE);
    const auto mask = WS_CAPTION | WS_SYSMENU | WS_MAXIMIZEBOX | WS_MINIMIZEBOX;
    const auto expected = WS_CAPTION | WS_SYSMENU | (id == 1 && !fixedRunner ?
        WS_MINIMIZEBOX | (OwnerItems() == 4 ? WS_MAXIMIZEBOX : 0) : 0);
    const bool ok = !GetMenu(h) && (style & mask) == expected;
    logFile << (ok ? "PASS " : "FAIL ") << id << " restored style=" << std::hex << style
            << std::dec << std::endl;
  }
  if (!stock && id == 1 && pendingRestore >= 0 && msg == WM_SIZE && w == SIZE_RESTORED && !IsIconic(h)) {
    const int expected = pendingRestore;
    pendingRestore = -1;
    const bool ok = expected ? GetMenu(h) && GetMenuItemCount(GetMenu(h)) == expected : !GetMenu(h);
    logFile << (ok ? "PASS" : "FAIL") << " first restored size " << expected
            << " items=" << GetMenuItemCount(GetMenu(h)) << std::endl;
  }
  if (msg == WM_NCDESTROY) RemoveWindowSubclass(h, Watch, id);
  if (msg == WM_CLOSE && id == 2) ++closeCount;
  const auto result = DefSubclassProc(h, msg, w, l);
  if (msg == WM_WINDOWPOSCHANGED && l && !shown[id] &&
      (reinterpret_cast<WINDOWPOS*>(l)->flags & SWP_SHOWWINDOW)) {
    shown[id] = true;
    Read(h, id, L"first show", id == 1 ? (fixedRunner ? 2 : 4) : 0);
  }
  if (msg == WM_SETTEXT && l && shown[id]) {
    const std::wstring_view stage(reinterpret_cast<LPCWSTR>(l));
    if (id == 1 && (stage == L"iconic-client" || stage == L"iconic-system")) {
      pendingRestore = stage == L"iconic-client" ? 0 : 4;
      logFile << (IsIconic(h) ? "PASS " : "FAIL ") << id << ' ' << stage << " minimized" << std::endl;
      return result;
    }
    const bool client = stage == L"returned-client" || stage == L"initial-client" || stage == L"own-frame" || stage == L"fullscreen";
    const bool command = stage == L"blocked-close" || stage == L"veto-close";
    if (stage == L"system-again") SendMessageW(h, WM_THEMECHANGED, 0, 0);
    if (stage == L"restore-system") afterFull = true;
    const auto expected = client ? 0 : stage == L"no-maximize" ? 3 :
        (fixedRunner || command || stage == L"child-ready") ? 2 : id == 1 ? OwnerItems() : 4;
    const bool ok = Read(h, id, stage, expected);
    if (stage == L"owner-ready") PostMessageW(h, stock ? WM_CLOSE : OpenChild, 0, 0);
    if (command && ok) {
      SelectClose(h);
      if (stage == L"blocked-close" && closeCount) logFile << "FAIL disabled close" << std::endl;
    }
    if (stage == L"child-ready") {
      const auto parent = reinterpret_cast<HWND>(data);
      const bool same = GetWindow(h, GW_OWNER) == parent && IsWindowVisible(parent) &&
          GetPropW(h, L"Macdows.WindowStyler.Owner.v1") &&
          GetPropW(parent, L"Macdows.WindowStyler.Owner.v1") == GetPropW(h, L"Macdows.WindowStyler.Owner.v1");
      logFile << (same && closeCount == 1 ? "PASS" : "FAIL") << " child veto and owner" << std::endl;
    }
  }
  return result;
}
}

int APIENTRY wWinMain(HINSTANCE, HINSTANCE, wchar_t*, int) {
  wchar_t path[32768]{};
  if (!GetEnvironmentVariableW(L"WC_FLUTTER_CAPTION_LOG", path, ARRAYSIZE(path))) return 5;
  stock = GetEnvironmentVariableW(L"WC_FLUTTER_STOCK", nullptr, 0) != 0;
  preserveMaximize = GetEnvironmentVariableW(L"WC_FLUTTER_KEEP_MAX", nullptr, 0) != 0;
  logFile.open(std::filesystem::path(path));
  if (!logFile) return 6;
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  flutter::DartProject main_project(L"data"), child_project(L"data");
  main_project.set_dart_entrypoint_arguments({fixedRunner ? "fixed" : "owner"});
  child_project.set_dart_entrypoint_arguments({"child"});
  FlutterWindow owner(main_project), child(child_project);
  if (!owner.Create(L"Flutter owner", {10, 10}, {940, 580})) return 1;
  owner.SetQuitOnClose(true);
  auto parent = owner.GetHandle();
  if (!SetWindowSubclass(parent, Watch, 1, 0)) return 2;
  MSG msg{};
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    if (msg.hwnd == parent && msg.message == OpenChild) {
      if (child.GetHandle() || !child.Create(L"Flutter tool", {30, 30}, {680, 390})) return 3;
      auto h = child.GetHandle();
      SetWindowLongPtrW(h, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(parent));
      if (GetWindow(h, GW_OWNER) != parent || IsWindowVisible(h) ||
          !SetWindowSubclass(h, Watch, 2, reinterpret_cast<DWORD_PTR>(parent))) return 4;
      continue;
    }
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  CoUninitialize();
  return 0;
}
