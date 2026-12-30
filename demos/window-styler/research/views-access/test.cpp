// This module operates only on BrowserWindows owned by its own test thread.
#include "measured-caption.h"
#include <sstream>
#include <cstring>
#include <cstdint>
namespace {
using Handle = void *;
using Callback = Handle (*)(Handle, Handle);
template <class F> F api(const char *name) {
    auto p = GetProcAddress(GetModuleHandleW(nullptr), name);
    if (!p)
        std::terminate();
    return reinterpret_cast<F>(p);
}
Handle reply(Handle env, const std::string &s) {
    Handle v{};
    api<int (*)(Handle, const char *, size_t, Handle *)>("napi_create_string_utf8")(env, s.c_str(), s.size(), &v);
    return v;
}

using namespace styler;
std::string exercise(HWND h, int op) {
    static const auto owner = CreateWindowExW(0, L"STATIC", L"Views test", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
                                              GetModuleHandleW(nullptr), nullptr);
    std::ostringstream out;
    static winrt::com_ptr<IAccessible> cached;
    if (op == 6 || op == 7) {
        if (op == 6) {
            auto token = SendMessageW(h, WM_GETOBJECT, 0, OBJID_CLIENT);
            cached = nullptr;
            if (token <= 0 || FAILED(ObjectFromLresult(token, IID_IAccessible, 0, cached.put_void())) || !cached)
                return "no client";
        }
        auto acc = cached;
        for (int depth = 0; depth < 2 && acc; ++depth) {
            VARIANT index{};
            index.vt = VT_I4;
            index.lVal = 1;
            winrt::com_ptr<IDispatch> d;
            if (FAILED(acc->get_accChild(index, d.put())) || !d)
                return "no parent";
            acc = d.try_as<IAccessible>();
        }
        long count = 0;
        if (!acc || FAILED(acc->get_accChildCount(&count)))
            return "no count";
        out << "frameChildren=" << count;
        if (op == 7)
            cached = nullptr;
        return out.str();
    }
    if (op == 1) {
        if (!owner || GetPropW(h, RequestProperty) || GetPropW(h, OwnerProperty))
            return "occupied";
        out << "candidate=" << int(measured::Candidate(h));
        if (!SetPropW(h, RequestProperty, owner))
            return "property error";
        const bool attached = measured::Attach(h, owner);
        RemovePropW(h, RequestProperty);
        out << " attached=" << attached;
    } else if (op == 3) {
        out << "restored=" << (SendMessageW(h, DetachMessage(), WPARAM(owner), 0) == Acknowledged);
    } else if (op == 4 || op == 5) {
        if (GetPropW(h, OwnerProperty) != owner)
            return "wrong owner";
        auto bar = HWND(GetPropW(h, InlineControlProperty));
        if (!bar)
            return "no lights";
        auto button = GetDlgItem(bar, op == 4 ? 3 : 1);
        if (!button || !IsWindowEnabled(button))
            return "no button";
        SendMessageW(button, BM_CLICK, 0, 0);
        return "click";
    }
    RECT frame{};
    GetWindowRect(h, &frame);
    auto dpi = GetDpiForWindow(h);
    out << " dpi=" << dpi << " bar=" << (GetPropW(h, InlineControlProperty) != nullptr)
        << " lease=" << (GetPropW(h, OwnerLeaseProperty) != nullptr) << " zoom=" << bool(IsZoomed(h));
    if (GetPropW(h, InlineControlProperty) && GetPropW(h, OwnerProperty) == owner) {
        auto metric = [&](int id, int i) { return LONG(SendMessageW(h, DiagnosticMessage(), id, i)); };
        for (int i = 0; i < 3; ++i) {
            POINT p{metric(16, i), metric(17, i)}, old{metric(23, i), metric(24, i)};
            out << " lamp=" << p.x - frame.left << "," << p.y - frame.top << " old=" << old.x - frame.left << ","
                << old.y - frame.top << " hit=" << SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM(old.x, old.y));
        }
    }
    return out.str();
}
Handle inspect(Handle env, Handle info) {
    Handle args[2]{};
    size_t n = 2, length{};
    void *data{};
    auto read = api<int (*)(Handle, Handle, size_t *, Handle *, Handle *, void **)>("napi_get_cb_info");
    auto buffer = api<int (*)(Handle, Handle, void **, size_t *)>("napi_get_buffer_info");
    if (read(env, info, &n, args, nullptr, nullptr) || !n || buffer(env, args[0], &data, &length) ||
        length != sizeof(HWND))
        return reply(env, "invalid");
    HWND h{};
    memcpy(&h, data, sizeof(h));
    if (GetWindowThreadProcessId(h, nullptr) != GetCurrentThreadId() || GetAncestor(h, GA_ROOT) != h)
        return reply(env, "foreign");
    if (n == 2) {
        int32_t op{};
        auto number = api<int (*)(Handle, Handle, int32_t *)>("napi_get_value_int32");
        if (number(env, args[1], &op))
            return reply(env, "bad mode");
        return reply(env, exercise(h, op));
    }
    return reply(env, "operation required");
}
} // namespace
extern "C" __declspec(dllexport) Handle napi_register_module_v1(Handle env, Handle) {
    Handle fn{};
    auto make = api<int (*)(Handle, const char *, size_t, Callback, void *, Handle *)>("napi_create_function");
    return make(env, "inspect", 7, inspect, nullptr, &fn) ? nullptr : fn;
}
