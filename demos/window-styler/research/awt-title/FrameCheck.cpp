// Test-only JNI bridge. Look up only windows of the fixture in this JVM.
// Positions below verify USER32's layout and never place a menu item.
#include <windows.h>
#include <jni.h>
#include <string>
#include <atomic>

static HWND Fixture(JNIEnv *env, jstring title) {
    auto value = env->GetStringChars(title, nullptr);
    if (!value) return nullptr;
    std::wstring name(reinterpret_cast<const wchar_t *>(value), env->GetStringLength(title));
    env->ReleaseStringChars(title, value);
    for (auto cls : {L"SunAwtFrame", L"SunAwtDialog"}) {
        auto h = FindWindowW(cls, name.c_str());
        DWORD pid{};
        if (h && GetWindowThreadProcessId(h, &pid) && pid == GetCurrentProcessId()) return h;
    }
    return nullptr;
}

// One independent native extension on a single, not-yet-shown peer.
// A nested popup may legally reuse the number of a caption command.
namespace {
constexpr UINT inspect = 0x7a31, detail = 0xefa0;
HMENU original{}, tools{};
std::atomic<WNDPROC> peer{};
std::atomic<int> inspected{}, detailed{}, interrupted{};
std::atomic<bool> disableOnExit{};
LRESULT CALLBACK ExtensionProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_COMMAND && !l && (w == inspect || w == detail)) {
        if (w == inspect) ++inspected;
        else ++detailed;
        return 0;
    }
    if (msg == WM_EXITMENULOOP && disableOnExit.exchange(false)) {
        ++interrupted;
        EnableWindow(h, FALSE);
        EnableWindow(h, TRUE);
    }
    return CallWindowProcW(peer.load(), h, msg, w, l);
}
}

extern "C" JNIEXPORT jint JNICALL Java_FrameProbe_nativeMenu(JNIEnv *env, jclass, jstring name, jint action) {
    auto h = Fixture(env, name);
    if (!h) return -1;
    if (action == 0) {
        original = GetMenu(h);
        if (IsWindowVisible(h) || GetMenuItemCount(original) != 1) return -1;
        tools = CreatePopupMenu();
        if (!tools || !AppendMenuW(tools, MF_STRING, detail, L"Details") ||
            !AppendMenuW(original, MF_POPUP, UINT_PTR(tools), L"&Tools") ||
            !AppendMenuW(original, MF_STRING, inspect, L"&Inspect")) return -1;
        peer = reinterpret_cast<WNDPROC>(GetWindowLongPtrW(h, GWLP_WNDPROC));
        return peer.load() && SetWindowLongPtrW(h, GWLP_WNDPROC, LONG_PTR(ExtensionProc)) ? 1 : -1;
    }
    if (action == 1) return inspected.load();
    if (action == 2) return detailed.load();
    if (action == 3) { disableOnExit = true; return 1; }
    if (action == 4) return interrupted.load();
    if (action == 5) return GetMenu(h) == original && GetMenuItemCount(original) == 3 &&
                            GetSubMenu(original, 1) == tools && GetMenuItemID(original, 2) == inspect;
    if (action == 6 || action == 7) {
        const bool disabled = action == 6;
        if (EnableMenuItem(original, 2, MF_BYPOSITION | (disabled ? MF_GRAYED : MF_ENABLED)) == UINT(-1) ||
            !DrawMenuBar(h)) return -1;
        auto shown = GetMenu(h);
        return GetMenuItemID(shown, 6) == inspect && GetSubMenu(shown, 5) == tools &&
               bool(GetMenuState(shown, 6, MF_BYPOSITION) & MFS_DISABLED) == disabled;
    }
    return -1;
}

// Emulate an AWT native extension reusing a registered Java command.
extern "C" JNIEXPORT jboolean JNICALL Java_FrameProbe_extension(JNIEnv *env, jclass, jstring name, jboolean install) {
    static HMENU source{}, extra{};
    auto h = Fixture(env, name);
    if (!h) return false;
    if (install) {
        source = GetMenu(h);
        if (GetMenuItemCount(source) != 2) return false;
        const UINT id = GetMenuItemID(GetSubMenu(source,0),0);
        if (id == UINT(-1)) return false;
        extra = CreatePopupMenu();
        if (!extra || !AppendMenuW(extra,MF_STRING,id,L"Action") ||
            !AppendMenuW(source,MF_POPUP,UINT_PTR(extra),L"&Tools")) {
            if (extra) DestroyMenu(extra);
            return false;
        }
        return true;
    }
    if (!extra || GetSubMenu(source,2) != extra || !RemoveMenu(source,2,MF_BYPOSITION)) return false;
    const bool removed = DrawMenuBar(h) && GetSubMenu(GetMenu(h),6) != extra;
    return removed && DestroyMenu(extra);
}

// Ask the actual peer about the centre of its lower resize border.
extern "C" JNIEXPORT jint JNICALL Java_LocalFrameCheck_bottom(JNIEnv *env, jclass, jstring name) {
    auto h = Fixture(env, name);
    RECT box{};
    if (!h || !GetWindowRect(h, &box)) return -1;
    return jint(SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM((box.left + box.right) / 2, box.bottom - 2)));
}

// Screen coordinates of the outer and visible frames, client origin and size.
extern "C" JNIEXPORT jintArray JNICALL Java_LocalFrameCheck_geometry(JNIEnv *env, jclass, jstring name) {
    auto h = Fixture(env, name);
    RECT box{}, client{}, visible{};
    POINT origin{};
    auto dwm = GetModuleHandleW(L"dwmapi.dll");
    using Attribute = HRESULT (WINAPI *)(HWND, DWORD, PVOID, DWORD);
    auto read = dwm ? reinterpret_cast<Attribute>(GetProcAddress(dwm, "DwmGetWindowAttribute")) : nullptr;
    if (!h || !GetWindowRect(h, &box) || !GetClientRect(h, &client) || !ClientToScreen(h, &origin) ||
        !read || FAILED(read(h, 9, &visible, sizeof(visible)))) return nullptr;
    jint data[]{box.left, box.top, box.right, box.bottom, visible.left, visible.top, visible.right, visible.bottom,
                origin.x, origin.y, client.right, client.bottom};
    auto result = env->NewIntArray(12);
    if (result) env->SetIntArrayRegion(result, 0, 12, data);
    return result;
}

extern "C" JNIEXPORT jint JNICALL Java_FrameProbe_layout(JNIEnv *env, jclass, jstring name) {
    const auto h = Fixture(env, name);
    if (!h) return -1;
    auto bar = GetMenu(h);
    auto caption = GetWindowLongW(h, GWL_STYLE) & WS_CAPTION;
    if (!bar) return caption == 0 ? -2 : 0;
    int count = GetMenuItemCount(bar);
    while (count > 0 && GetSubMenu(bar, count-1)) --count;
    if (caption == WS_CAPTION && count == 0 && GetSubMenu(bar,0)) return -3;
    if (caption != WS_BORDER || count < 2 || count > 4) return -4;
    RECT last{};
    POINT origin{};
    if (!ClientToScreen(h, &origin)) return -5;
    for (int i=0; i<count; ++i) {
        RECT item{};
        if (GetMenuItemID(bar, i) != (i == count-1 ? 0xefa3u : 0xefa0u + i)) return -6;
        if (!GetMenuItemRect(h, bar, i, &item) || IsRectEmpty(&item)) return -7;
        if (i ? (item.left < last.right || item.top != last.top) : abs(item.left - origin.x) > 2) return -8;
        if (item.bottom > origin.y) return -9;
        last = item;
    }
    if (GetSubMenu(bar, count)) {
        RECT file{};
        if (!GetMenuItemRect(h,bar,count,&file) || file.top < last.bottom || file.bottom > origin.y)
            return -10;
    }
    return count - 1;
}

extern "C" JNIEXPORT jlong JNICALL Java_FrameProbe_popup(JNIEnv *env, jclass, jstring name, jint index) {
    auto h = Fixture(env, name);
    if (!h) return 0;
    auto menu = GetMenu(h);
    int i = 0;
    while (i < GetMenuItemCount(menu) && !GetSubMenu(menu,i)) ++i;
    i += index;
    auto popup = GetSubMenu(menu,i);
    if (!popup || !IsMenu(popup)) return 0;
    auto key = static_cast<jlong>(reinterpret_cast<UINT_PTR>(popup));
    return GetMenuState(menu,i,MF_BYPOSITION) & MFS_DISABLED ? -key : key;
}

extern "C" JNIEXPORT jboolean JNICALL Java_FrameProbe_choose(JNIEnv *env, jclass, jstring name, jint index) {
    auto h = Fixture(env, name);
    if (!h || !GetMenu(h)) return false;
    auto menu = GetMenu(h);
    const int count = GetMenuItemCount(menu);
    if (index < 0 || index >= count) return false;
    // KEYMENU starts on the first business item when USER32 lays out a
    // second row. HOME stays on that row. Going right wraps through the
    // system menu before returning to the first caption command.
    int start = 0;
    for (int i=1; i<count; ++i) {
        MENUITEMINFOW info{sizeof(info), MIIM_FTYPE};
        if (!GetMenuItemInfoW(menu,i,TRUE,&info)) return false;
        if (info.fType & (MFT_MENUBREAK | MFT_MENUBARBREAK)) { start = i; break; }
    }
    const int steps = index >= start ? index - start : count - start + 1 + index;
    // The real USER32 menu loop executes on the peer thread, not the EDT.
    if (!PostMessageW(h, WM_SYSCOMMAND, SC_KEYMENU, 0) ||
        !PostMessageW(h, WM_KEYDOWN, VK_HOME, 0)) return false;
    for (int i=0; i<steps; ++i)
        if (!PostMessageW(h, WM_KEYDOWN, VK_RIGHT, 0)) return false;
    if (GetSubMenu(GetMenu(h),index) && !PostMessageW(h, WM_KEYDOWN, VK_DOWN, 0)) return false;
    // USER32 posts WM_COMMAND after exiting the loop. A queued Escape
    // would arrive first and correctly cancel the pending selection.
    return PostMessageW(h, WM_KEYDOWN, VK_RETURN, 0);
}
