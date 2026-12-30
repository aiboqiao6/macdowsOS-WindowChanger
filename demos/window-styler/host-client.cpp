#include "host-client.h"
#include "inline.h"
#include "architecture.h"
#include "startup-hook.h"
#include "startup-bridge/api.h"
#include <appmodel.h>
#include <objbase.h>

namespace styler {
GuardedSession::GuardedSession(HWND controller, bool visualOnly, const std::wstring &helper)
    : controller_(controller), direct_(!visualOnly), remote_(!helper.empty()) {
    auto exe = helper.empty() ? ExecutableDirectory() + L"\\WindowStyleHost.exe" : helper;
    auto line = L"\"" + exe + L"\" --owner " + std::to_wstring(reinterpret_cast<UINT_PTR>(controller));
    if (visualOnly)
        line += L" --visual-only";
    GUID id{};
    wchar_t token[40]{};
    if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, token, 40)) return;
    const auto name = std::wstring(L"Local\\WindowChanger.HostReady.") + token;
    line += L" --ready " + name;
    const auto ready = CreateEventW(nullptr, TRUE, FALSE, name.c_str());
    if (!ready) return;
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION info{};
    if (!CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup,
                        &info)) {
        CloseHandle(ready);
        return;
    }
    CloseHandle(info.hThread);
    process_ = info.hProcess;
    processId_ = info.dwProcessId;
    HANDLE waits[]{ready, process_};
    const auto wake = WaitForMultipleObjects(2, waits, FALSE, 3000);
    CloseHandle(ready);
    if (wake != WAIT_OBJECT_0) return;
    struct Find {
        DWORD pid;
        HWND parent;
        HWND found;
    } find{processId_, controller_, nullptr};
    EnumWindows(
        [](HWND w, LPARAM data) -> BOOL {
            auto &f = *reinterpret_cast<Find *>(data);
            DWORD pid{};
            GetWindowThreadProcessId(w, &pid);
            if (pid == f.pid && GetPropW(w, HostParentProperty) == f.parent) {
                f.found = w;
                return FALSE;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&find));
    host_ = find.found;
}
LRESULT GuardedSession::Request(HostCommand command, HWND target, UINT_PTR appearance) const {
    if (!host_ || !process_ || WaitForSingleObject(process_, 0) != WAIT_TIMEOUT)
        return -1;
    DWORD_PTR result{};
    if (!SendMessageTimeoutW(host_, HostMessage(), static_cast<WPARAM>(command) | (appearance << 8),
                             reinterpret_cast<LPARAM>(target), SMTO_ABORTIFHUNG | SMTO_BLOCK, 2500, &result))
        return -1;
    return static_cast<LRESULT>(result);
}
GuardedSession::~GuardedSession() {
    Request(HostCommand::Stop);
    if (process_)
        CloseHandle(process_); // host also watches our HWND/process
}
Result GuardedSession::Apply(HWND window, UINT_PTR appearance, AttachTiming timing) {
    if (appearance != DefaultAppearance && !ValidAppearance(appearance))
        return {false, L"初始外观参数无效。"};
    if (direct_ && !remote_ && DifferentArchitecture(window)) {
        auto helper = PeerExecutable(window, L"WindowStyleHost.exe");
        if (helper.empty())
            return {false, L"缺少匹配目标位数的注入辅助进程，请使用完整 x64 + x86 包。"};
        if (!peer_)
            peer_ = std::make_unique<GuardedSession>(controller_, false, helper);
        return peer_->Apply(window, appearance, timing);
    }
    const auto options = appearance | (timing == AttachTiming::BeforeShow ? BeforeShowFlag : 0);
    const auto reply = static_cast<HostApplyReply>(Request(HostCommand::Apply, window, direct_ ? options : 0));
    if (reply != HostApplyReply::Attached && reply != HostApplyReply::AppearanceIncomplete) {
        auto reason = WindowTitle(host_);
        return {false, reason.empty() ? L"目标进程未确认布局附加，请查看权限、运行时和布局检查结果。" : reason, true,
                reply == HostApplyReply::LayoutDeclined, reply == HostApplyReply::WaitingForShow};
    }
    if (direct_)
        return {true, WindowTitle(host_), reply == HostApplyReply::Attached};
    auto mask = reinterpret_cast<UINT_PTR>(GetPropW(window, VisualMaskProperty));
    auto changes = reinterpret_cast<UINT_PTR>(GetPropW(window, VisualChangedProperty));
    return {true, mask == 1 ? changes ? L"已接管：仅调整圆角，无法安全读取的配色保留。"
                                      : L"已接管：原本已是圆角，未新增外观改动；自绘内容和配色保留。"
                            : L"已原位接管；保留原始尺寸、客户区与标题控件。"};
}
DWORD GuardedSession::StartStartupWatch(DWORD pid, const std::wstring &rules) {
    if (!host_)
        return ERROR_INVALID_WINDOW_HANDLE;
    if (!direct_ || !pid || rules.empty() || rules.size() >= StartupRuleCapacity)
        return ERROR_INVALID_PARAMETER;
    if (!remote_ && DifferentArchitecture(pid)) {
        if (!peer_) {
            auto helper = PeerExecutable(pid, L"WindowStyleHost.exe");
            if (helper.empty())
                return ERROR_MOD_NOT_FOUND;
            peer_ = std::make_unique<GuardedSession>(controller_, false, helper);
        }
        return peer_->StartStartupWatch(pid, rules);
    }
    COPYDATASTRUCT data{pid, static_cast<DWORD>(rules.size() * sizeof(wchar_t)), const_cast<wchar_t *>(rules.data())};
    DWORD_PTR result{};
    SetLastError(ERROR_SUCCESS);
    const bool delivered =
        SendMessageTimeoutW(host_, WM_COPYDATA, reinterpret_cast<WPARAM>(controller_), reinterpret_cast<LPARAM>(&data),
                            SMTO_ABORTIFHUNG | SMTO_BLOCK, 2500, &result) != 0;
    const auto messageError = GetLastError();
    const DWORD error = !delivered   ? (messageError ? messageError : ERROR_TIMEOUT)
                        : result > 0 ? static_cast<DWORD>(result - 1)
                                     : ERROR_GEN_FAILURE;
    startupReady_ = error == ERROR_SUCCESS;
    startupTarget_ = startupReady_ ? pid : 0;
    if (remote_ || pid != StartupDesktopTarget)
        return error;
    if (!peer_) {
        auto helper = SiblingX86OrX64Executable(L"WindowStyleHost.exe");
        if (helper.empty())
            return error;
        peer_ = std::make_unique<GuardedSession>(controller_, false, helper);
    }
    const auto peerError = peer_->StartStartupWatch(pid, rules);
    return error == ERROR_SUCCESS ? peerError : error;
}
bool GuardedSession::CoversStartup(HWND window) const {
    if (GetPropW(window, startup_bridge::ErrorProperty))
        return false;
    const auto preparedBy = [&](HWND host) {
        return host &&
               (GetPropW(window, RequestProperty) == host ||
                (GetPropW(window, OwnerProperty) == host && GetPropW(window, SynchronousStartupProperty) == host));
    };
    // A registered PID is only a promise of delivery. Keep hidden fallback
    // available unless this exact HWND is already prepared or in flight.
    if (!preparedBy(host_) && !(peer_ && preparedBy(peer_->host_)))
        return false;
    // Console and packaged windows may receive out-of-context notifications even
    // when INCONTEXT was requested. Keep their hidden-window fallback available.
    wchar_t name[64]{};
    if (!GetClassNameW(window, name, ARRAYSIZE(name)) || !wcscmp(name, L"ConsoleWindowClass"))
        return false;
    DWORD pid{};
    if (!GetWindowThreadProcessId(window, &pid))
        return false;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process)
        return false;
    USHORT own{}, native{}, target{}, targetNative{};
    UINT32 packageLength{};
    const bool compatible = IsWow64Process2(GetCurrentProcess(), &own, &native) &&
                            IsWow64Process2(process, &target, &targetNative) && native == targetNative &&
                            GetPackageFamilyName(process, &packageLength, nullptr) == APPMODEL_ERROR_NO_PACKAGE;
    CloseHandle(process);
    if (!compatible)
        return false;
    const auto watcher = own == target ? this : peer_.get();
    return watcher && preparedBy(watcher->host_) && watcher->startupReady_ && watcher->process_ &&
           (watcher->startupTarget_ == StartupDesktopTarget || watcher->startupTarget_ == pid) &&
           WaitForSingleObject(watcher->process_, 0) == WAIT_TIMEOUT;
}
void GuardedSession::StopStartup() {
    startupReady_ = false;
    startupTarget_ = 0;
    Request(HostCommand::StopStartup);
    if (peer_)
        peer_->StopStartup();
}
Result GuardedSession::Restore(HWND window) {
    if (peer_ && DifferentArchitecture(window))
        return peer_->Restore(window);
    bool ok = Request(HostCommand::Restore, window) == 1;
    return {ok, ok ? L"已还原原始外观。" : L"尚未确认还原。若窗口仍在执行操作，请在操作结束后查看。"};
}
Result GuardedSession::RestoreAll() {
    bool ok = Request(HostCommand::RestoreAll) == 1;
    if (peer_)
        ok = peer_->RestoreAll().ok && ok;
    return {ok, ok ? L"所有外观已还原。" : L"部分外观等待还原。"};
}
bool GuardedSession::Owns(HWND window) const {
    return host_ && GetPropW(window, OwnerProperty) == host_ || peer_ && peer_->Owns(window);
}
size_t GuardedSession::Count() const {
    auto value = Request(HostCommand::Count);
    return (value < 0 ? 0 : static_cast<size_t>(value)) + (peer_ ? peer_->Count() : 0);
}
} // namespace styler
