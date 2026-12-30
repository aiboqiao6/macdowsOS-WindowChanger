#include "../adapter-api.h"
// Contract fixture: A declined layout must leave the original controls intact.
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutProbeV1(const styler::AdapterContextV1 *c) {
    return styler::ValidContext(c) ? ERROR_NOT_SUPPORTED : ERROR_INVALID_PARAMETER;
}
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutAttachV1(const styler::AdapterContextV1 *) {
    return ERROR_INVALID_DATA;
}
