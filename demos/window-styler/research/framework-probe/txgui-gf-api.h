#pragma once
#include "../../pe-identity.h"
#include "txgui-caption.h"
#include <oleauto.h>
#include <wrl/client.h>
#include <cstring>

// The installed Unicode GF Win32 profile. Only resolve services already
// loaded on the owning UI thread. No class registration or factory override.
namespace {
using Microsoft::WRL::ComPtr;
thread_local BYTE* gfImage{};
bool Readable(const void *address, size_t length) {
    MEMORY_BASIC_INFORMATION info{};
    auto begin = reinterpret_cast<uintptr_t>(address);
    return address && VirtualQuery(address, &info, sizeof(info)) && info.State == MEM_COMMIT &&
           !(info.Protect & (PAGE_GUARD | PAGE_NOACCESS)) && begin + length >= begin &&
           begin + length <= reinterpret_cast<uintptr_t>(info.BaseAddress) + info.RegionSize;
}
template <class Function> Function Slot(IUnknown *object, size_t slot) {
    if (!Readable(object, sizeof(void *)))
        return nullptr;
    auto table = *reinterpret_cast<void ***>(object);
    if (!Readable(table, (slot + 1) * sizeof(void *)))
        return nullptr;
    return reinterpret_cast<Function>(table[slot]);
}

using CaptionHit = HRESULT(__cdecl *)(IUnknown *, const POINT *, IUnknown **);
CaptionHit VerifiedHit() {
    constexpr BYTE entry[]{0x55, 0x8b, 0xec, 0x5d, 0xe9, 0x57, 0x29, 0x00, 0x00};
    return !memcmp(gfImage + 0x66e20, entry, sizeof(entry)) ? reinterpret_cast<CaptionHit>(gfImage + 0x66e20) : nullptr;
}

using HintGetter = HRESULT(STDMETHODCALLTYPE*)(IUnknown*, BSTR*);
HintGetter VerifiedHint(IUnknown* button) {
    auto getter = Slot<HintGetter>(button, 0x1bc / 4);
    if (getter != reinterpret_cast<HintGetter>(gfImage + 0x3690) ||
        *reinterpret_cast<BYTE***>(button) != reinterpret_cast<BYTE**>(gfImage + 0x1f4c00)) return nullptr;
    return getter;
}
[[maybe_unused]] txcaption::Intent ReadIntent(IUnknown* button) {
    auto getter = VerifiedHint(button);
    if (!getter) return txcaption::Intent::Unknown;
    BSTR value{};
    auto hr = getter(button, &value);
    auto intent = hr == S_OK ? txcaption::Hint(value, SysStringLen(value)) : txcaption::Intent::Unknown;
    SysFreeString(value);
    return intent;
}
HRESULT FindPopup(HWND window, ComPtr<IUnknown>& popup) {
    auto gf = GetModuleHandleW(L"GF.dll");
    constexpr GUID identity{0xd262c6b9, 0x151b, 0x4748, {0x85, 0xa4, 0xaf, 0x86, 0x94, 0x3c, 0xfc, 0x63}};
    if (!styler::MatchesPdb(gf, identity, 24))
        return HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH);
    gfImage = reinterpret_cast<BYTE *>(gf);
    auto common = GetModuleHandleW(L"Common.dll");
    auto getCore = reinterpret_cast<BOOL(__cdecl *)(IUnknown **)>(
        common ? GetProcAddress(common, "?GetPlatformCore@Core@Util@@YAHPAPAUITXCore@@@Z") : nullptr);
    // The exact verified GF export calls this same import, then Core slot 8,
    // then the returned window service's slot 9. Check every HRESULT/null here;
    // unlike GFSpy's wrapper, a missing service must not be dereferenced.
    if (!getCore ||
        *reinterpret_cast<void **>(reinterpret_cast<BYTE *>(gf) + 0x1e82b4) != reinterpret_cast<void *>(getCore))
        return E_NOINTERFACE;
    ComPtr<IUnknown> core;
    getCore(&core);
    if (!core)
        return E_NOINTERFACE;
    constexpr GUID windowService{0x6c1f3073, 0x19c0, 0x47f5, {0xaa, 0xc8, 0x8f, 0x30, 0x38, 0x1d, 0x1b, 0x73}};
    using GetService = HRESULT(STDMETHODCALLTYPE *)(IUnknown *, REFGUID, IUnknown **);
    auto getService = Slot<GetService>(core.Get(), 8);
    ComPtr<IUnknown> service;
    if (!getService)
        return E_NOINTERFACE;
    auto result = getService(core.Get(), windowService, &service);
    if (FAILED(result) || !service)
        return FAILED(result) ? result : E_NOINTERFACE;
    using GetWindow = HRESULT(STDMETHODCALLTYPE *)(IUnknown *, HWND, IUnknown **);
    auto getWindow = Slot<GetWindow>(service.Get(), 9);
    if (!getWindow)
        return E_NOINTERFACE;
    result = getWindow(service.Get(), window, &popup);
    if (FAILED(result) || !popup)
        return FAILED(result) ? result : E_NOINTERFACE;
    return S_OK;
}

} // namespace
