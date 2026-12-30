// Test only. Walk the public non-client UIA branch of a job-owned window.
// Never enter BrowserView (tabs, documents, page actions) or invoke a command.
#include <windows.h>
#include <objbase.h>
#include <oleauto.h>
#include <UIAutomation.h>
#include <wrl/client.h>
#include <filesystem>
#include <fstream>
#include <string_view>
#include <vector>
#include <cstdlib>

namespace {
using Microsoft::WRL::ComPtr;
using Element = ComPtr<IUIAutomationElement>;
struct String {
    BSTR value{};
    ~String() { SysFreeString(value); }
    std::wstring_view Get() const { return value ? std::wstring_view(value, SysStringLen(value)) : L""; }
};
const char* Role(IUIAutomationElement* button) {
    // No arbitrary strings leave the process. An unknown language is not
    // a reason to guess a role from index, order or geometry.
    String name;
    if (FAILED(button->get_CurrentName(&name.value))) return "unknown";
    auto label = name.Get();
    if (label == L"关闭" || label == L"Close") return "close";
    if (label == L"最小化" || label == L"Minimize") return "minimize";
    if (label == L"最大化" || label == L"Maximize") return "maximize";
    if (label == L"恢复" || label == L"还原" || label == L"向下还原" ||
        label == L"Restore" || label == L"Restore down") return "restore";
    return "unknown";
}

struct Caption {
    DWORD pid;
    ComPtr<IUIAutomationTreeWalker> walker;
    ULONGLONG deadline;
    unsigned visited{}, icons{}, labels{}, groups{};
    bool complete{true};
    std::vector<Element> buttons;

    void Visit(IUIAutomationElement* parent, unsigned depth) {
        constexpr std::wstring_view path[]{L"BrowserRootView", L"NonClientView", L"BrowserFrameViewWin",
                                           L"BrowserCaptionButtonContainer", L"WindowsCaptionButton"};
        Element current;
        if (FAILED(walker->GetFirstChildElement(parent, &current))) complete = false;
        while (current && complete) {
            if (++visited > 96 || GetTickCount64() >= deadline) { complete = false; break; }
            int process{}, type{};
            String framework, name;
            if (FAILED(current->get_CurrentProcessId(&process))) { complete = false; break; }
            if (static_cast<DWORD>(process) == pid) {
                if (FAILED(current->get_CurrentFrameworkId(&framework.value)) ||
                    FAILED(current->get_CurrentClassName(&name.value)) ||
                    FAILED(current->get_CurrentControlType(&type))) { complete = false; break; }
                if (framework.Get() == L"Chrome" && type != UIA_DocumentControlTypeId) {
                    if (depth == 3) {
                        icons += name.Get() == L"TabIconView";
                        labels += name.Get() == L"Label";
                    }
                    if (name.Get() == path[depth]) {
                        if (depth == 3) ++groups;
                        if (depth < 4) Visit(current.Get(), depth + 1);
                        else if (type == UIA_ButtonControlTypeId) buttons.push_back(current);
                        else complete = false;
                    }
                }
            }
            Element next;
            if (FAILED(walker->GetNextSiblingElement(current.Get(), &next))) complete = false;
            current = std::move(next);
        }
    }
};

// Compare UIA identities only within a single window lifetime. These
// process-local numbers are not persistent identifiers or command roles.
void WriteRuntimeId(std::ostream& out, IUIAutomationElement* button) {
    SAFEARRAY* id{};
    const auto hr = button->GetRuntimeId(&id);
    if (!id) return;
    LONG low{}, high{};
    if (SUCCEEDED(hr) && SafeArrayGetDim(id) == 1 && SafeArrayGetElemsize(id) == sizeof(LONG) &&
        SUCCEEDED(SafeArrayGetLBound(id, 1, &low)) && SUCCEEDED(SafeArrayGetUBound(id, 1, &high)) &&
        high >= low && static_cast<long long>(high) - low < 32) {
        LONG* values{};
        if (SUCCEEDED(SafeArrayAccessData(id, reinterpret_cast<void**>(&values)))) {
            out << ",\"runtimeId\":[";
            for (LONG i = 0; i <= high - low; ++i) out << (i ? "," : "") << values[i];
            out << ']';
            SafeArrayUnaccessData(id);
        }
    }
    SafeArrayDestroy(id);
}

void WriteButton(std::ostream& out, IUIAutomationElement* button) {
    BOOL enabled{}, offscreen{}, focusable{};
    RECT bounds{};
    out << "{\"role\":\"" << Role(button) << '"';
    WriteRuntimeId(out, button);
    if (SUCCEEDED(button->get_CurrentIsEnabled(&enabled))) out << ",\"enabled\":" << bool(enabled);
    if (SUCCEEDED(button->get_CurrentIsOffscreen(&offscreen))) out << ",\"offscreen\":" << bool(offscreen);
    if (SUCCEEDED(button->get_CurrentIsKeyboardFocusable(&focusable))) out << ",\"focusable\":" << bool(focusable);
    if (SUCCEEDED(button->get_CurrentBoundingRectangle(&bounds))) out << ",\"hasArea\":" << !IsRectEmpty(&bounds);
    VARIANT value{};
    if (SUCCEEDED(button->GetCurrentPropertyValueEx(UIA_IsInvokePatternAvailablePropertyId, TRUE, &value)) &&
        value.vt == VT_BOOL) out << ",\"invoke\":" << (value.boolVal == VARIANT_TRUE);
    VariantClear(&value);
    if (SUCCEEDED(button->GetCurrentPropertyValueEx(UIA_LegacyIAccessibleStatePropertyId, TRUE, &value)) &&
        value.vt == VT_I4) out << ",\"legacyState\":" << value.lVal;
    VariantClear(&value);
    out << '}';
}

int Inspect(HWND window, DWORD pid, const wchar_t* file) {
    ComPtr<IUIAutomation> automation;
    if (FAILED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation)))) return 4;
    ComPtr<IUIAutomation2> timed;
    if (SUCCEEDED(automation.As(&timed))) {
        timed->put_ConnectionTimeout(500);
        timed->put_TransactionTimeout(500);
    }
    const bool maximized = IsZoomed(window) != FALSE;
    Caption caption{pid, {}, GetTickCount64() + 6000};
    Element root;
    int process{};
    if (FAILED(automation->get_RawViewWalker(&caption.walker)) || !caption.walker ||
        FAILED(automation->ElementFromHandle(window, &root)) || !root ||
        FAILED(root->get_CurrentProcessId(&process)) || static_cast<DWORD>(process) != pid) return 5;
    caption.Visit(root.Get(), 0);
    std::ofstream out(std::filesystem::path(file), std::ios::trunc);
    out << std::boolalpha << "{\"pid\":" << pid << ",\"maximized\":" << maximized
        << ",\"visited\":" << caption.visited << ",\"icons\":" << caption.icons << ",\"labels\":" << caption.labels
        << ",\"groups\":" << caption.groups << ",\"buttons\":[";
    if (caption.complete && caption.groups == 1) {
        bool first = true;
        for (const auto& button : caption.buttons) {
            if (!first) out << ',';
            first = false;
            WriteButton(out, button.Get());
        }
    }
    DWORD finalPid{};
    caption.complete &= GetWindowThreadProcessId(window, &finalPid) && finalPid == pid &&
                        maximized == (IsZoomed(window) != FALSE) && !IsIconic(window);
    out << "],\"complete\":" << caption.complete << "}\n";
    out.close();
    return out && caption.complete ? 0 : 6;
}
}
int wmain(int argc, wchar_t** argv) {
    if (argc != 5 || wcscmp(argv[4], L"--framework-tree")) return 2;
    const auto window = reinterpret_cast<HWND>(_wcstoui64(argv[1], nullptr, 10));
    DWORD pid{};
    if (!GetWindowThreadProcessId(window, &pid) || pid != wcstoul(argv[2], nullptr, 10)) return 3;
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 4;
    const int code = Inspect(window, pid, argv[3]);
    CoUninitialize();
    return code;
}
