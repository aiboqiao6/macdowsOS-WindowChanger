#include "adapter-api.h"
#include "native-frame-link.h"
#include <metahost.h>
#include <string>
#pragma comment(lib, "mscoree.lib")

namespace {
DWORD Execute(const styler::AdapterContextV1 *c, const wchar_t *method) {
    if (!styler::ValidContext(c))
        return ERROR_INVALID_PARAMETER;
    HMODULE self{};
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&Execute), &self);
    wchar_t path[32768]{};
    GetModuleFileNameW(self, path, 32768);
    std::wstring file(path);
    file.resize(file.find_last_of(L'\\') + 1);
    if (GetModuleHandleW(L"coreclr.dll")) {
        auto fxr = GetModuleHandleW(L"hostfxr.dll");
        if (!fxr)
            return ERROR_NOT_SUPPORTED;
        using Init = int(__cdecl *)(const wchar_t *, const void *, void **);
        using Delegate = int(__cdecl *)(void *, int, void **);
        using Close = int(__cdecl *)(void *);
        // hostfxr exports use HOSTFXR_CALLTYPE (__cdecl). Its returned
        // CoreCLR loader and platform-default UnmanagedCallersOnly entries
        // use __stdcall on Win32. Mixing them unbalances the x86 stack.
        using Load =
            int(__stdcall *)(const wchar_t *, const wchar_t *, const wchar_t *, const wchar_t *, void *, void **);
        using Invoke = int(__stdcall *)(const wchar_t *, int);
        auto init = reinterpret_cast<Init>(GetProcAddress(fxr, "hostfxr_initialize_for_runtime_config"));
        auto get = reinterpret_cast<Delegate>(GetProcAddress(fxr, "hostfxr_get_runtime_delegate"));
        auto close = reinterpret_cast<Close>(GetProcAddress(fxr, "hostfxr_close"));
        if (!init || !get || !close)
            return ERROR_PROC_NOT_FOUND;
        wchar_t exe[32768]{};
        const DWORD length = GetModuleFileNameW(nullptr, exe, ARRAYSIZE(exe));
        if (!length || length == ARRAYSIZE(exe))
            return ERROR_NOT_SUPPORTED;
        std::wstring config(exe, length);
        auto dot = config.find_last_of(L'.');
        if (dot == std::wstring::npos || dot < config.find_last_of(L"\\/"))
            return ERROR_NOT_SUPPORTED;
        config.resize(dot);
        config += L".runtimeconfig.json";
#ifdef STYLER_DESKTOP_CONFIG
        // Framework-dependent single-file hosts keep the configuration
        // inside the bundle. hostfxr requires a real file for a secondary
        // context. Use our own baseline only when the sidecar is absent.
        // A denied or invalid host configuration must still fail closed.
        if (GetFileAttributesW(config.c_str()) == INVALID_FILE_ATTRIBUTES) {
            if (GetLastError() != ERROR_FILE_NOT_FOUND)
                return ERROR_NOT_SUPPORTED;
            config = file + STYLER_DESKTOP_CONFIG;
        }
#endif
        void *context{};
        int status = init(config.c_str(), nullptr, &context);
        if (status < 0 || !context)
            return ERROR_NOT_SUPPORTED;
        void *loader{};
        status = get(context, 5, &loader);
        close(context);
        if (status < 0 || !loader)
            return ERROR_NOT_SUPPORTED;
#ifdef STYLER_WINFORMS_CORE_NAME
        auto assembly = file + STYLER_WINFORMS_CORE_NAME L".dll";
        std::wstring type = L"Macdows.WinFormsInline.Entry, " STYLER_WINFORMS_CORE_NAME;
#else
        auto assembly = file + STYLER_WPF_CORE;
        std::wstring type = L"Macdows.WpfInline.Entry, " STYLER_WPF_CORE_NAME;
#endif
        std::wstring coreMethod = L"Core";
        coreMethod += method;
        void *entry{};
        status = reinterpret_cast<Load>(loader)(assembly.c_str(), type.c_str(), coreMethod.c_str(),
                                                reinterpret_cast<const wchar_t *>(-1), nullptr, &entry);
        if (status < 0 || !entry)
            return static_cast<DWORD>(status);
        std::wstring argument = std::to_wstring(reinterpret_cast<UINT_PTR>(c->window)) + L"|" +
                                std::to_wstring(reinterpret_cast<UINT_PTR>(c->owner)) + L"|" +
                                std::to_wstring(c->adapterId);
        return reinterpret_cast<Invoke>(entry)(argument.c_str(), static_cast<int>(argument.size()));
    }
    if (!GetModuleHandleW(L"clr.dll"))
        return ERROR_NOT_SUPPORTED;
#ifdef STYLER_WINFORMS_CORE_NAME
    file += STYLER_WINFORMS_MANAGED;
    constexpr auto entryType = L"Macdows.WinFormsInline.Entry";
#else
    file += STYLER_WPF_MANAGED;
    auto entryType = L"Macdows.WpfInline.Entry";
#endif
    ICLRMetaHost *meta{};
    ICLRRuntimeInfo *runtime{};
    ICLRRuntimeHost *host{};
    HRESULT hr = CLRCreateInstance(CLSID_CLRMetaHost, IID_PPV_ARGS(&meta));
    if (SUCCEEDED(hr))
        hr = meta->GetRuntime(L"v4.0.30319", IID_PPV_ARGS(&runtime));
    BOOL loaded = FALSE;
    if (SUCCEEDED(hr))
        hr = runtime->IsLoaded(GetCurrentProcess(), &loaded);
    if (SUCCEEDED(hr) && !loaded)
        hr = E_NOTIMPL;
    if (SUCCEEDED(hr))
        hr = runtime->GetInterface(CLSID_CLRRuntimeHost, IID_PPV_ARGS(&host));
    std::wstring argument = std::to_wstring(reinterpret_cast<UINT_PTR>(c->window)) + L"|" +
                            std::to_wstring(reinterpret_cast<UINT_PTR>(c->owner)) + L"|" +
                            std::to_wstring(c->adapterId);
    DWORD result = ERROR_NOT_SUPPORTED;
#ifndef STYLER_WINFORMS_CORE_NAME
    // Capture the UI thread's domain before switching to the CLR entry domain.
    // The reference is borrowed by DomainEntry only for this synchronous call.
    ICorRuntimeHost *domains{};
    IUnknown *current{};
    if (SUCCEEDED(hr) && SUCCEEDED(runtime->GetInterface(CLSID_CorRuntimeHost, IID_PPV_ARGS(&domains)))) {
        IUnknown *primary{};
        if (SUCCEEDED(domains->CurrentDomain(&current)) && current && SUCCEEDED(domains->GetDefaultDomain(&primary)) &&
            primary != current) {
            argument = std::to_wstring(reinterpret_cast<UINT_PTR>(current)) + L"|" + method + L"|" + argument;
            entryType = L"Macdows.WpfInline.DomainEntry";
            method = L"Invoke";
        }
        if (primary)
            primary->Release();
        domains->Release();
    }
#endif
    if (SUCCEEDED(hr))
        hr = host->ExecuteInDefaultAppDomain(file.c_str(), entryType, method, argument.c_str(), &result);
#ifndef STYLER_WINFORMS_CORE_NAME
    if (current)
        current->Release();
#endif
    if (host)
        host->Release();
    if (runtime)
        runtime->Release();
    if (meta)
        meta->Release();
    return FAILED(hr) ? static_cast<DWORD>(hr) : result;
}
} // namespace
#ifdef STYLER_WINFORMS_CORE_NAME
// The anchored workspace and the empty MDI client share a USER32 frame.
// Resolve their managed controls again on attach, before changing the frame.
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutWithFrameV1(const styler::AdapterContextV1 *c,
                                                                            styler::OpenNativeFrameV1 open) {
    if (!styler::ValidContext(c) || c->adapterId != 283)
        return ERROR_INVALID_PARAMETER;
    const auto result = Execute(c, open ? L"AttachWithFrame" : L"ProbeWithFrame");
    if (result != 0x4d464d31)
        return result;
    // Return unsupported during CREATE so the hook schedules its existing
    // before-show retry. The form may still change its MDI role meanwhile.
    if (!IsWindowVisible(c->window) && GetPropW(c->window, styler::PendingShowProperty) != c->owner)
        return ERROR_NOT_SUPPORTED;
    return open ? open(c, nullptr) : ERROR_SUCCESS;
}
#else
// Keep the normal WPF path for first show, existing reusable docks and
// custom titles. An untouched live presenter cannot acquire a new parent
// without unloading the document. USER32 can exchange just its frame.
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutWithFrameV1(const styler::AdapterContextV1 *c,
                                                                            styler::OpenNativeFrameV1 open) {
    if (!styler::ValidContext(c) || c->adapterId != 258)
        return ERROR_INVALID_PARAMETER;
    // A native HMENU precedes the WPF client. For a confirmed default
    // frame use the USER32 caption row above that menu even on first show.
    if (!IsWindowVisible(c->window) && GetMenu(c->window) &&
        GetPropW(c->window, styler::PendingShowProperty) == c->owner &&
        Execute(c, L"ProbeLoadedFrame") == ERROR_SUCCESS)
        return open ? open(c, nullptr) : ERROR_SUCCESS;
    const auto result = Execute(c, open ? L"Attach" : L"Probe");
    if (result != ERROR_NOT_SUPPORTED || !IsWindowVisible(c->window) ||
        (GetWindowLongW(c->window, GWL_STYLE) & WS_CAPTION) != WS_CAPTION)
        return result;
    if (Execute(c, L"ProbeLoadedFrame") != ERROR_SUCCESS)
        return ERROR_NOT_SUPPORTED;
    return open ? open(c, nullptr) : ERROR_SUCCESS;
}
#endif
#if defined(STYLER_WINFORMS_CORE_NAME) && defined(STYLER_ULTRA_TOOLBARS)
// Separate from the read-only title probe. This never claims the dock owner.
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsWatchFloatingToolsV1(const styler::AdapterContextV1 *c) {
    if (GetModuleHandleW(L"coreclr.dll") || !GetModuleHandleW(L"clr.dll"))
        return ERROR_NOT_SUPPORTED;
    return Execute(c, L"WatchTools");
}
#endif
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutProbeV1(const styler::AdapterContextV1 *c) {
    return Execute(c, L"Probe");
}
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutAttachV1(const styler::AdapterContextV1 *c) {
    return Execute(c, L"Attach");
}
