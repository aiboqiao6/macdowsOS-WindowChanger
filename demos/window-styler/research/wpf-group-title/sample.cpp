// Synthetic input for a trace viewer's document window. The private logger
// receives only the marker provider in this process, with no kernel flags.
#include <windows.h>
#include <evntrace.h>
#include <TraceLoggingProvider.h>
#include <cstdio>
#include <cstddef>

TRACELOGGING_DEFINE_PROVIDER(markers, "WindowChanger.Test.Title",
    (0x8d46eb55,0x96cd,0x4d7a,0xab,0x7d,0x3f,0xec,0xd7,0x9b,0x1c,0x8c));

int wmain(int argc, wchar_t **argv) {
    struct Options {
        EVENT_TRACE_PROPERTIES properties;
        wchar_t name[128], path[MAX_PATH];
    } storage{};
    if (argc != 2 || GetFileAttributesW(argv[1]) != INVALID_FILE_ATTRIBUTES ||
        GetLastError() != ERROR_FILE_NOT_FOUND || wcscpy_s(storage.path, argv[1])) return 2;
    wchar_t name[128];
    swprintf_s(name, L"WindowChanger-Test-Title-%lu", GetCurrentProcessId());
    auto &p = storage.properties;
    p.Wnode.BufferSize = sizeof(storage);
    p.Wnode.Flags = WNODE_FLAG_TRACED_GUID;
    p.Wnode.ClientContext = 1;
    p.Wnode.Guid = TraceLoggingProviderId(markers);
    p.LogFileMode = EVENT_TRACE_PRIVATE_LOGGER_MODE | EVENT_TRACE_PRIVATE_IN_PROC |
                    EVENT_TRACE_FILE_MODE_SEQUENTIAL;
    p.MaximumFileSize = 1;
    p.LoggerNameOffset = offsetof(Options, name);
    p.LogFileNameOffset = offsetof(Options, path);
    TRACEHANDLE session{};
    if (FAILED(TraceLoggingRegister(markers))) return 3;
    ULONG result = StartTraceW(&session, name, &p);
    std::printf("start=%lu", result);
    if (!result) {
        result = EnableTraceEx2(session, &p.Wnode.Guid, EVENT_CONTROL_CODE_ENABLE_PROVIDER,
                                TRACE_LEVEL_INFORMATION, 0, 0, 1000, nullptr);
        std::printf(" enable=%lu", result);
        if (!result && !TraceLoggingProviderEnabled(markers, TRACE_LEVEL_INFORMATION, 0))
            result = ERROR_NOT_READY;
        if (!result) {
            for (int i = 0; i < 3; ++i)
                TraceLoggingWrite(markers, "Sample", TraceLoggingLevel(TRACE_LEVEL_INFORMATION),
                                  TraceLoggingInt32(i, "Step"));
        }
        const auto stop = ControlTraceW(session, nullptr, &p, EVENT_TRACE_CONTROL_STOP);
        std::printf(" stop=%lu buffers=%lu lost=%lu", stop, p.BuffersWritten, p.EventsLost);
        if (!result && (stop || !p.BuffersWritten || p.EventsLost)) result = ERROR_WRITE_FAULT;
    }
    TraceLoggingUnregister(markers);
    std::printf(" result=%lu\n", result);
    return result ? 1 : 0;
}
