// The managed Forms session owns the controller lease and the restored
// document captions. USER32 independently owns the implicit or application HMENU.
#include "adapter-api.h"
#include "win32-mdi-caption.h"
#include <new>

namespace {
using namespace styler::win32_mdi;
class FormsMenu final : public Session {
    HWND root;
    Caption strip;
    unsigned depth{};
    bool released{};

    static void Enter(Session &session, bool entering) {
        auto &self = static_cast<FormsMenu &>(session);
        if (entering)
            ++self.depth;
        else if (!--self.depth && self.released)
            delete &self;
    }
    static LRESULT CALLBACK Dispatch(HWND, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto &self = *reinterpret_cast<FormsMenu *>(data);
        Enter(self, true);
        const auto result = self.strip.Dispatch(msg, w, l);
        if (msg == WM_NCDESTROY && !self.released)
            self.Close();
        Enter(self, false);
        return result;
    }

  public:
    explicit FormsMenu(HWND window) : root(window), strip(window, true) {
        externalHost = true;
        activity = Enter;
    }
    static FormsMenu *Find(HWND root) {
        DWORD_PTR data{};
        return GetWindowSubclass(root, Dispatch, 1, &data) ? reinterpret_cast<FormsMenu *>(data) : nullptr;
    }
    int Extent(UINT key) const {
        return strip.LampExtent(key == 9);
    }
    bool Open(HWND area, bool merged) {
        Enter(*this, true);
        if (Start(root, area) && Running() && (!merged || Active()) &&
            SetWindowSubclass(root, Dispatch, 1, reinterpret_cast<DWORD_PTR>(this))) {
            caption = &strip;
            RefreshTitle();
            if (strip.Active())
                DrawMenuBar(root);
        }
        const bool ready = !released && Running() && strip.Active() && strip.Current();
        if (!ready)
            Close();
        Enter(*this, false);
        return ready;
    }
    bool Close() {
        if (released)
            return true;
        Enter(*this, true);
        released = true;
        if (Running() && !Stop())
            released = false;
        if (released)
            RemoveWindowSubclass(root, Dispatch, 1);
        const bool done = released;
        Enter(*this, false);
        return done;
    }
};
} // namespace

// Only the adapter that already resolved Form and MdiClient calls this
// on their UI thread. No pointer or hook ownership crosses the CLR boundary.
extern "C" __declspec(dllexport) int WINAPI MacdowsFormsMdiV1(HWND root, HWND client, UINT operation) {
    const auto thread = GetCurrentThreadId();
    if (!root || GetWindowThreadProcessId(root, nullptr) != thread)
        return FALSE;
    auto *current = FormsMenu::Find(root);
    if (operation == 2)
        return !current || current->Close();
    if (operation == 9 || operation == 10)
        return current ? current->Extent(operation) : 0;
    if (operation > 1 || current || !client || GetParent(client) != root ||
        GetWindowThreadProcessId(client, nullptr) != thread)
        return FALSE;
    const int count = GetMenuItemCount(GetMenu(root));
    Row row;
    const bool merged = count >= 4 && row.Match(root, client, true);
    if (count < 0)
        return FALSE;
    if (!merged) {
        for (int i = 0; i < count; ++i) {
            auto item = Item();
            if (!GetMenuItemInfoW(GetMenu(root), i, TRUE, &item) || !Row::BusinessPopup(item))
                return FALSE;
        }
    }
    if (!operation)
        return TRUE;
    auto *menu = new (std::nothrow) FormsMenu(root);
    return menu && menu->Open(client, merged);
}
