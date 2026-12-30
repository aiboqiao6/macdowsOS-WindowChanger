// Two Flutter engines. The plugin resolves each command through the
// registrar's own view, so the child must not affect its owner.
#include <windows.h>
#include <commctrl.h>
#include <flutter/dart_project.h>
#include <fstream>
#include "flutter_window.h"
#pragma comment(lib, "comctl32.lib")

namespace {
constexpr UINT OpenChild = WM_APP + 237;
LRESULT CALLBACK Watch(HWND h, UINT message, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
  if (id == 1 && message == WM_SETTEXT && l &&
      !lstrcmpW(reinterpret_cast<LPCWSTR>(l), L"owner-ready"))
    PostMessageW(h, OpenChild, 0, 0);
  if (message == WM_NCDESTROY) {
    RemoveWindowSubclass(h, Watch, id);
    if (id == 2) {
      auto owner = reinterpret_cast<HWND>(data);
      if (IsWindowVisible(owner) && !IsZoomed(owner) && !IsIconic(owner)) {
        std::ofstream("flutter-relationship.log", std::ios::app) << "PASS relationship caption\n";
        PostMessageW(owner, WM_CLOSE, 0, 0);
      }
    }
  }
  return DefSubclassProc(h, message, w, l);
}
}

int APIENTRY wWinMain(HINSTANCE, HINSTANCE, wchar_t*, int) {
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  flutter::DartProject main_project(L"data"), child_project(L"data");
  main_project.set_dart_entrypoint_arguments({"owner"});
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
      std::ofstream("flutter-relationship.log") << "owned before show\n";
      continue;
    }
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  CoUninitialize();
  return 0;
}
