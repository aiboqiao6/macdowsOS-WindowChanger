#include "../../netui-tree.h"
#include <filesystem>
#include <fstream>

namespace {
std::filesystem::path OfficeReportPath(const wchar_t *prefix) {
    HMODULE self{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&OfficeReportPath), &self))
        return {};
    wchar_t path[32768]{};
    const auto length = GetModuleFileNameW(self, path, ARRAYSIZE(path));
    if (!length || length >= ARRAYSIZE(path))
        return {};
    return std::filesystem::path(path).parent_path() / (prefix + std::to_wstring(GetCurrentProcessId()) + L".json");
}
} // namespace

#ifdef OFFICE_FLOW
#include "office-flow.h"
#endif

extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutProbeV1(const styler::AdapterContextV1 *context) {
    if (!styler::ValidContext(context) || context->adapterId != 269 ||
        GetWindowThreadProcessId(context->window, nullptr) != GetCurrentThreadId())
        return ERROR_INVALID_PARAMETER;
#ifdef OFFICE_FLOW
    if (!Runtime()) return ERROR_REVISION_MISMATCH;
#else
    if (!Runtime(true)) return ERROR_REVISION_MISMATCH;
#endif
    const auto path = OfficeReportPath(L"office-readonly-");
    if (!path.empty()) {
        std::ofstream output(path);
        if (output) {
            const auto match = FindOfficeCaption(context->window, nullptr, &output);
#ifdef OFFICE_FLOW
            if (match.parent && OfficeFlowAllowed()) return ERROR_SUCCESS;
#endif
        }
    }
    return ERROR_NOT_SUPPORTED;
}

extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutAttachV1(const styler::AdapterContextV1 *context) {
#ifdef OFFICE_FLOW
    if (styler::ValidContext(context) && context->adapterId == 269 &&
        GetWindowThreadProcessId(context->window, nullptr) == GetCurrentThreadId() && Runtime() && OfficeFlowAllowed())
        TestOfficeFlow(context->window);
#endif
    return ERROR_NOT_SUPPORTED;
}
