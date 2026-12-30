#include <windows.h>
#include <jawt_md.h>
#include <new>

bool LocalAwtCaption(HWND root, bool dialog, bool install) noexcept;

namespace {
// JAWT requires all surface operations on the calling EDT. Retain no
// drawing surface, HDC or Java reference beyond this call.
HWND Peer(JNIEnv* env, jobject window) noexcept {
    JAWT awt{};
    awt.version = JAWT_VERSION_1_4;
    if (!window || !JAWT_GetAWT(env, &awt)) return nullptr;
    auto surface = awt.GetDrawingSurface(env, window);
    if (!surface) return nullptr;
    HWND hwnd{};
    if (!(surface->Lock(surface) & JAWT_LOCK_ERROR)) {
        if (auto info = surface->GetDrawingSurfaceInfo(surface)) {
            if (info->platformInfo)
                hwnd = static_cast<JAWT_Win32DrawingSurfaceInfo*>(info->platformInfo)->hwnd;
            surface->FreeDrawingSurfaceInfo(info);
        }
        surface->Unlock(surface);
    }
    awt.FreeDrawingSurface(surface);
    return hwnd;
}

// A JAWT peer belongs to the toolkit thread, not the Java EDT.
// Only a pending synchronous request from this JVM can use the temporary
// callback. No address crosses the message boundary. On timeout the EDT
// can remove its entry even if a nested layout is still running.
struct FrameRequest {
    HWND window;
    WPARAM id;
    bool dialog, install, started, done;
    FrameRequest* next;
};
SRWLOCK frameGuard = SRWLOCK_INIT;
FrameRequest* frames{};
WPARAM nextFrame{};
UINT FrameMessage() {
    static const UINT msg = RegisterWindowMessageW(L"Macdows.WindowStyler.LocalAwtFrame.v1");
    return msg;
}
LRESULT CALLBACK OnFrame(int code, WPARAM wp, LPARAM lp) noexcept {
    if (code == HC_ACTION && lp) {
        auto const m = *reinterpret_cast<const CWPSTRUCT*>(lp);
        if (m.message == FrameMessage() && m.wParam && !m.lParam) {
            bool found = false, dialog = false, install = false;
            AcquireSRWLockExclusive(&frameGuard);
            for (auto p = frames; p; p = p->next) {
                if (p->window != m.hwnd || p->id != m.wParam || p->started) continue;
                found = p->started = true;
                dialog = p->dialog;
                install = p->install;
                break;
            }
            ReleaseSRWLockExclusive(&frameGuard);
            if (found && LocalAwtCaption(m.hwnd, dialog, install)) {
                AcquireSRWLockExclusive(&frameGuard);
                for (auto p = frames; p; p = p->next)
                    if (p->window == m.hwnd && p->id == m.wParam) p->done = true;
                ReleaseSRWLockExclusive(&frameGuard);
            }
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

struct Press {
    HWND window;
    HHOOK observer;
    jlong id;
    bool interrupted;
    Press* next;
};
SRWLOCK guard = SRWLOCK_INIT;
Press* active{};
unsigned long long sequence{};

// The AWT peer thread differs from the EDT. Only mark affected presses
// here, including when Java restores the window in the same callback.
// Never call Java or USER32 while holding the list lock.
LRESULT CALLBACK OnMessage(int code, WPARAM wp, LPARAM lp) noexcept {
    if (code == HC_ACTION && lp) {
        auto const& m = *reinterpret_cast<const CWPSTRUCT*>(lp);
        if (m.message == WM_NCDESTROY ||
            ((m.message == WM_ENABLE || m.message == WM_SHOWWINDOW) && !m.wParam)) {
            AcquireSRWLockExclusive(&guard);
            for (auto p = active; p; p = p->next)
                if (p->window == m.hwnd) p->interrupted = true;
            ReleaseSRWLockExclusive(&guard);
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}
}

extern "C" JNIEXPORT jboolean JNICALL Java_org_macdows_title_WindowPress_caption(
        JNIEnv* env, jclass, jobject target, jboolean dialog, jboolean install) {
    auto hwnd = Peer(env, target);
    DWORD pid{};
    auto thread = hwnd ? GetWindowThreadProcessId(hwnd, &pid) : 0;
    if (!thread || pid != GetCurrentProcessId() || GetAncestor(hwnd, GA_ROOT) != hwnd ||
        !FrameMessage()) return JNI_FALSE;
    if (thread == GetCurrentThreadId()) return LocalAwtCaption(hwnd, dialog, install);
    auto callback = SetWindowsHookExW(WH_CALLWNDPROC, OnFrame, nullptr, thread);
    if (!callback) return JNI_FALSE;
    AcquireSRWLockExclusive(&frameGuard);
    if (!++nextFrame) ++nextFrame;
    FrameRequest request{hwnd, nextFrame, dialog != 0, install != 0, false, false, frames};
    frames = &request;
    ReleaseSRWLockExclusive(&frameGuard);
    DWORD_PTR result{};
    SendMessageTimeoutW(hwnd, FrameMessage(), request.id, 0,
                        SMTO_ABORTIFHUNG | SMTO_ERRORONEXIT, 650, &result);
    AcquireSRWLockExclusive(&frameGuard);
    for (auto slot = &frames; *slot; slot = &(*slot)->next) {
        if (*slot != &request) continue;
        *slot = request.next;
        break;
    }
    ReleaseSRWLockExclusive(&frameGuard);
    UnhookWindowsHookEx(callback);
    return request.done ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jlong JNICALL Java_org_macdows_title_WindowPress_begin(
        JNIEnv* env, jclass, jobject target) {
    auto hwnd = Peer(env, target);
    DWORD pid{};
    auto thread = hwnd ? GetWindowThreadProcessId(hwnd, &pid) : 0;
    if (!thread || pid != GetCurrentProcessId() || GetAncestor(hwnd, GA_ROOT) != hwnd ||
        !IsWindowVisible(hwnd) || !IsWindowEnabled(hwnd)) return 0;
    auto press = new(std::nothrow) Press{hwnd};
    if (!press) return 0;
    // Only the supplied window's own peer thread within this JVM.
    press->observer = SetWindowsHookExW(WH_CALLWNDPROC, OnMessage, nullptr, thread);
    if (!press->observer) { delete press; return 0; }
    AcquireSRWLockExclusive(&guard);
    if (!++sequence) ++sequence;
    auto id = press->id = static_cast<jlong>(sequence);
    press->next = active;
    active = press;
    ReleaseSRWLockExclusive(&guard);
    return id;
}

extern "C" JNIEXPORT jint JNICALL Java_org_macdows_title_WindowPress_activeCount(JNIEnv*, jclass) {
    jint count = 0;
    AcquireSRWLockShared(&guard);
    for (auto p = active; p; p = p->next) ++count;
    ReleaseSRWLockShared(&guard);
    return count;
}

extern "C" JNIEXPORT jboolean JNICALL Java_org_macdows_title_WindowPress_finish(
        JNIEnv*, jclass, jlong id) {
    AcquireSRWLockExclusive(&guard);
    Press** slot = &active;
    while (*slot && (*slot)->id != id) slot = &(*slot)->next;
    auto press = *slot;
    if (press) *slot = press->next;
    ReleaseSRWLockExclusive(&guard);
    if (!press) return JNI_FALSE;
    UnhookWindowsHookEx(press->observer);
    const bool valid = !press->interrupted && IsWindowEnabled(press->window) && IsWindowVisible(press->window);
    delete press;
    return valid ? JNI_TRUE : JNI_FALSE;
}
