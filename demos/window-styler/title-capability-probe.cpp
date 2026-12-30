// Read-only public UIA capabilities for an explicitly owned test window.
#include <windows.h>
#include <objbase.h>
#include <oleauto.h>
#include <UIAutomation.h>
#include <wrl/client.h>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <vector>
#include <cstdlib>
#include <array>
#include <algorithm>
#include <climits>
#include "caption-geometry.h"
using Microsoft::WRL::ComPtr;
namespace {
void WriteRect(std::ostream &out, const RECT &rect) {
    out << '[' << rect.left << ',' << rect.top << ',' << rect.right << ',' << rect.bottom << ']';
}

bool ReadCaptionMessage(HWND window, UINT message, LPARAM argument, ULONGLONG deadline, DWORD_PTR &reply) {
    const auto now = GetTickCount64();
    if (now >= deadline)
        return false;
    const auto remaining = static_cast<UINT>(std::min<ULONGLONG>(deadline - now, 80));
    return SendMessageTimeoutW(window, message, 0, argument, SMTO_ABORTIFHUNG | SMTO_BLOCK, remaining, &reply) != 0;
}

// Sample region membership and original input along the edges of a
// title-only child. The coordinates in the report are relative to the root.
void WriteCaptionEdgeEvidence(std::ostream &out, HWND source, const RECT &bounds, const RECT &outer, UINT dpi,
                              ULONGLONG deadline) {
    const auto region = CreateRectRgn(0, 0, 0, 0);
    const auto kind = region ? GetWindowRgn(source, region) : ERROR;
    const bool mirrored = (GetWindowLongPtrW(source, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) != 0;
    const auto scale = [dpi](int dip) { return std::max(1, MulDiv(dip, dpi, 96)); };
    const LONG step = scale(4);
    const LONG leadingEnd = std::min(outer.right, outer.left + scale(96));
    const LONG trailingStart = std::max(leadingEnd, outer.right - scale(160));
    out << ",\"windowRegionKind\":" << kind << ",\"edgeHits\":[";
    bool first = true, complete = !mirrored;
    for (const int dipY : {4, 12, 16, 24, 32, 40, 48}) {
        const LONG y = outer.top + scale(dipY);
        if (!complete || y < bounds.top || y >= bounds.bottom || y < SHRT_MIN || y > SHRT_MAX)
            continue;
        for (LONG x = outer.left; complete && x < std::min(bounds.right, outer.right); x += step) {
            if (x >= leadingEnd && x < trailingStart)
                x += (trailingStart - x + step - 1) / step * step;
            if (x >= bounds.right || x >= outer.right)
                break;
            if (x < bounds.left || x < SHRT_MIN || x > SHRT_MAX)
                continue;
            const bool regionKnown = kind != ERROR;
            const bool inside = !regionKnown || PtInRegion(region, x - bounds.left, y - bounds.top);
            DWORD_PTR hit{};
            complete = !inside || ReadCaptionMessage(source, WM_NCHITTEST, MAKELPARAM(x, y), deadline, hit);
            if (!complete)
                break;
            if (!first)
                out << ',';
            first = false;
            out << '[' << x - outer.left << ',' << y - outer.top << ',';
            if (regionKnown)
                out << (inside ? "true" : "false");
            else
                out << "null";
            out << ',';
            if (inside)
                out << static_cast<LRESULT>(hit);
            else
                out << "null";
            out << ']';
        }
    }
    out << "],\"edgeHitsComplete\":" << (complete && !first ? "true" : "false");
    if (region)
        DeleteObject(region);
}

void WriteCaptionCommandSource(std::ostream &out, HWND root, HWND source, DWORD expectedPid, ULONGLONG deadline) {
    const styler::WindowGeometryScope geometry(source);
    RECT bounds{}, after{};
    DWORD pid{}, finalPid{};
    const auto thread = GetWindowThreadProcessId(source, &pid);
    const bool known = thread && pid == expectedPid && (source == root || IsChild(root, source)) &&
                       GetWindowRect(source, &bounds) && !IsRectEmpty(&bounds);
    TITLEBARINFOEX title{sizeof(title)};
    DWORD_PTR ignored{};
    const bool responded =
        known && ReadCaptionMessage(source, WM_GETTITLEBARINFOEX, reinterpret_cast<LPARAM>(&title), deadline, ignored);
    const auto hitAt = [&](LONG x, LONG y, DWORD_PTR &hit) {
        return known && PtInRect(&bounds, {x, y}) && x >= SHRT_MIN && x <= SHRT_MAX && y >= SHRT_MIN && y <= SHRT_MAX &&
               ReadCaptionMessage(source, WM_NCHITTEST, MAKELPARAM(x, y), deadline, hit);
    };
    out << "{\"hwnd\":" << reinterpret_cast<UINT_PTR>(source) << ",\"thread\":" << thread << ",\"bounds\":";
    WriteRect(out, bounds);
    out << ",\"titleInfoResponded\":" << (responded ? "true" : "false") << ",\"titleBar\":";
    WriteRect(out, title.rcTitleBar);
    out << ",\"commands\":[";
    constexpr int indices[] = {5, 2, 3};
    constexpr LRESULT roles[] = {HTCLOSE, HTMINBUTTON, HTMAXBUTTON};
    for (size_t i = 0; i < std::size(indices); ++i) {
        const auto index = indices[i];
        const auto &rect = title.rgrect[index];
        if (i)
            out << ',';
        out << "{\"role\":" << roles[i] << ",\"state\":" << title.rgstate[index] << ",\"bounds\":";
        WriteRect(out, rect);
        DWORD_PTR hit{};
        out << ",\"centerHit\":";
        if (!IsRectEmpty(&rect) &&
            hitAt(rect.left + (rect.right - rect.left) / 2, rect.top + (rect.bottom - rect.top) / 2, hit))
            out << static_cast<LRESULT>(hit);
        else
            out << "null";
        out << '}';
    }
    // Some title-only children expose non-client commands without filling
    // TITLEBARINFOEX. Retain the roles observed on three rows in the child.
    unsigned rolesObserved{};
    bool hitScanComplete = source != root && known;
    if (hitScanComplete) {
        const LONG height = bounds.bottom - bounds.top;
        const LONG step = std::max(1L, (bounds.right - bounds.left + 31) / 32);
        for (const LONG y : {bounds.top + height / 4, bounds.top + height / 2, bounds.bottom - 1 - height / 4}) {
            for (LONG x = bounds.left; x < bounds.right; x += step) {
                DWORD_PTR hit{};
                if (!hitAt(x, y, hit)) {
                    hitScanComplete = false;
                    break;
                }
                for (size_t i = 0; i < std::size(roles); ++i)
                    if (static_cast<LRESULT>(hit) == roles[i])
                        rolesObserved |= 1u << i;
            }
            if (!hitScanComplete)
                break;
        }
    }
    const bool stable = known && GetWindowThreadProcessId(source, &finalPid) == thread && finalPid == pid &&
                        GetWindowRect(source, &after) && EqualRect(&bounds, &after) &&
                        (source == root || IsChild(root, source));
    out << "],\"rolesObserved\":" << rolesObserved << ",\"hitScanComplete\":" << (hitScanComplete ? "true" : "false")
        << ",\"stable\":" << (stable ? "true" : "false");
    if (source == root) {
        MENUBARINFO menu{sizeof(menu)};
        const bool menuKnown = GetMenuBarInfo(root, OBJID_SYSMENU, 0, &menu) && !IsRectEmpty(&menu.rcBar);
        out << ",\"systemMenuBounds\":";
        if (menuKnown)
            WriteRect(out, menu.rcBar);
        else
            out << "null";
    } else {
        // Inspect the root beside a title child. Its reported bounding box
        // alone cannot distinguish a tall title control from client content.
        RECT outer{}, client{};
        const auto dpi = GetDpiForWindow(root);
        const bool direct = GetParent(source) == root;
        out << ",\"directChild\":" << (direct ? "true" : "false")
            << ",\"sameThreadAsRoot\":" << (thread == GetWindowThreadProcessId(root, nullptr) ? "true" : "false")
            << ",\"rootHitsAlongRightEdge\":[";
        if (stable && direct && dpi && GetWindowRect(root, &outer) && styler::GetScreenClientRect(root, client) &&
            bounds.right >= SHRT_MIN && bounds.right <= SHRT_MAX && bounds.right < outer.right) {
            const LONG estimatedBottom = client.top + MulDiv(36, dpi, 96);
            const LONG first = std::max(bounds.top, estimatedBottom - MulDiv(4, dpi, 96));
            const LONG last = std::min({bounds.bottom + MulDiv(4, dpi, 96), outer.bottom, LONG(SHRT_MAX)});
            const auto edgeDeadline = GetTickCount64() + 150;
            for (LONG y = std::max(first, LONG(SHRT_MIN)); y < last && y - first < 64; ++y) {
                DWORD_PTR hit{};
                if (!ReadCaptionMessage(root, WM_NCHITTEST, MAKELPARAM(bounds.right, y), edgeDeadline, hit))
                    break;
                if (y != std::max(first, LONG(SHRT_MIN)))
                    out << ',';
                out << '[' << bounds.right - outer.left << ',' << y - outer.top << ',' << static_cast<LRESULT>(hit)
                    << ']';
            }
        }
        out << ']';
        if (stable && direct && dpi && GetWindowRect(root, &outer))
            WriteCaptionEdgeEvidence(out, source, bounds, outer, dpi, deadline);
        RECT finalSource{}, finalRoot{};
        out << ",\"edgeGeometryStable\":"
            << (stable && GetParent(source) == root && GetWindowRect(source, &finalSource) &&
                        EqualRect(&bounds, &finalSource) && GetWindowRect(root, &finalRoot) &&
                        EqualRect(&outer, &finalRoot)
                    ? "true"
                    : "false");
    }
    out << '}';
}

void WriteCaptionCommandEvidence(std::ostream &out, HWND root, const RECT &outer, DWORD pid) {
    struct Children {
        RECT band;
        DWORD pid;
        std::array<HWND, 8> windows{};
        size_t count{}, visited{};
        bool limited{};
    } children{outer, pid};
    children.band.bottom = std::min(outer.bottom, outer.top + MulDiv(60, GetDpiForWindow(root), 96));
    EnumChildWindows(
        root,
        [](HWND child, LPARAM data) -> BOOL {
            auto &c = *reinterpret_cast<Children *>(data);
            if (++c.visited > 256) {
                c.limited = true;
                return FALSE;
            }
            DWORD childPid{};
            RECT rect{};
            GetWindowThreadProcessId(child, &childPid);
            if (childPid != c.pid || !IsWindowVisible(child) || !GetWindowRect(child, &rect) || IsRectEmpty(&rect) ||
                rect.left < c.band.left || rect.right > c.band.right || rect.top < c.band.top ||
                rect.bottom > c.band.bottom)
                return TRUE;
            if (c.count == c.windows.size()) {
                c.limited = true;
                return FALSE;
            }
            c.windows[c.count++] = child;
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&children));
    const auto deadline = GetTickCount64() + 800;
    out << ",\"captionCommandSources\":[";
    WriteCaptionCommandSource(out, root, root, pid, deadline);
    for (size_t i = 0; i < children.count; ++i) {
        out << ',';
        WriteCaptionCommandSource(out, root, children.windows[i], pid, deadline);
    }
    out << "],\"captionSourceEnumerationLimited\":" << (children.limited ? "true" : "false");
}

struct VisibleSlotEvidence {
    RECT candidate{};
    unsigned hitCalls{};
    LRESULT conflictingHit{};
    bool hitSearchCompleted{}, dragVerified{};
};

VisibleSlotEvidence InspectVisibleSlot(HWND window, const RECT &outer, const DWORD *pixels, LONG width, LONG height) {
    VisibleSlotEvidence proof;
    const auto adapter = reinterpret_cast<UINT_PTR>(GetPropW(window, styler::AdapterProperty));
    if (adapter != static_cast<UINT_PTR>(styler::Adapter::Extended))
        return proof;
    const auto dpi = GetDpiForWindow(window);
    POINT client{};
    if (!dpi || !ClientToScreen(window, &client))
        return proof;
    const LONG center = client.y - outer.top + MulDiv(18, dpi, 96);
    const LONG padding = MulDiv(9, dpi, 96);
    const LONG slotWidth = MulDiv(76, dpi, 96);
    const LONG margin = MulDiv(4, dpi, 96);
    const LONG top = center - padding, bottom = center + padding + 1;
    if (top < 0 || bottom > height || slotWidth <= 0 || outer.left < -32768 || outer.left + width > 32768 ||
        outer.top + top < -32768 || outer.top + bottom > 32768)
        return proof;

    const LONG searchLeft = MulDiv(84, dpi, 96);
    LONG run = searchLeft;
    for (LONG x = searchLeft + 1; x <= width; ++x) {
        bool edge = x == width;
        for (LONG y = top; y < bottom && !edge; ++y) {
            const auto row = pixels + size_t(y) * width;
            const auto color = row[x] & 0xffffffu;
            edge = color == 0xff00ffu || color != (row[x - 1] & 0xffffffu);
        }
        if (!edge)
            continue;
        if (x - run >= slotWidth + 2 * margin) {
            proof.candidate = {run + margin, top, run + margin + slotWidth, bottom};
            break;
        }
        run = x;
    }
    if (IsRectEmpty(&proof.candidate))
        return proof;

    const auto deadline = GetTickCount64() + 800;
    const auto &candidate = proof.candidate;
    for (LONG x = candidate.left; x < candidate.right; ++x) {
        for (LONG y = candidate.top; y < candidate.bottom; ++y) {
            DWORD_PTR hit{};
            if (GetTickCount64() >= deadline ||
                !SendMessageTimeoutW(window, WM_NCHITTEST, 0, MAKELPARAM(outer.left + x, outer.top + y),
                                     SMTO_ABORTIFHUNG | SMTO_BLOCK, 30, &hit))
                return proof;
            ++proof.hitCalls;
            if (static_cast<LRESULT>(hit) != HTCAPTION) {
                proof.conflictingHit = static_cast<LRESULT>(hit);
                proof.hitSearchCompleted = true;
                return proof;
            }
        }
    }
    RECT after{};
    proof.hitSearchCompleted =
        GetWindowRect(window, &after) && EqualRect(&outer, &after) && GetDpiForWindow(window) == dpi;
    proof.dragVerified = proof.hitSearchCompleted;
    return proof;
}

bool SaveOriginalRaster(HWND window, DWORD ownerPid, const RECT &outer, const std::filesystem::path &path,
                        VisibleSlotEvidence &proof) {
    // Bound the probe to a title strip under the explicitly owned HWND.
    const LONG width = std::min(640L, outer.right - outer.left), height = 80;
    if (width < 200 || outer.bottom - outer.top < height)
        return false;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void *pixels{};
    const auto dc = CreateCompatibleDC(nullptr);
    if (!dc)
        return false;
    const auto bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    const auto previous = bitmap ? SelectObject(dc, bitmap) : nullptr;
    bool saved{};
    if (previous && previous != HGDI_ERROR) {
        constexpr DWORD sentinel = 0x00ff00ff;
        const DWORD bytes = width * height * sizeof(DWORD);
        std::fill_n(static_cast<DWORD *>(pixels), width * height, sentinel);
        RECT after{};
        DWORD pid{};
        if (PrintWindow(window, dc, PW_RENDERFULLCONTENT) && GdiFlush() && GetWindowThreadProcessId(window, &pid) &&
            pid == ownerPid && GetWindowRect(window, &after) && EqualRect(&outer, &after)) {
            const auto first = static_cast<const DWORD *>(pixels);
            if (std::any_of(first, first + width * height, [](DWORD rgb) { return (rgb & 0xffffffu) != sentinel; })) {
                BITMAPFILEHEADER header{};
                header.bfType = 0x4d42;
                header.bfOffBits = sizeof(header) + sizeof(info.bmiHeader);
                header.bfSize = header.bfOffBits + bytes;
                std::ofstream output(path, std::ios::binary | std::ios::trunc);
                output.write(reinterpret_cast<const char *>(&header), sizeof(header));
                output.write(reinterpret_cast<const char *>(&info.bmiHeader), sizeof(info.bmiHeader));
                output.write(static_cast<const char *>(pixels), bytes);
                output.close();
                saved = bool(output);
                if (saved)
                    proof = InspectVisibleSlot(window, outer, first, width, height);
            }
        }
        SelectObject(dc, previous);
    }
    if (bitmap)
        DeleteObject(bitmap);
    DeleteDC(dc);
    return saved;
}
bool ReadCaptionCenters(HWND window, std::array<POINT, 3> &centers) {
    DWORD_PTR paints{};
    if (!GetPropW(window, styler::OwnerProperty) ||
        !SendMessageTimeoutW(window, styler::DiagnosticMessage(), WPARAM(styler::Metric::CaptionPaints), 0,
                             SMTO_ABORTIFHUNG | SMTO_BLOCK, 50, &paints) ||
        !paints)
        return false;
    for (unsigned index = 0; index < centers.size(); ++index) {
        DWORD_PTR x{}, y{};
        if (!SendMessageTimeoutW(window, styler::DiagnosticMessage(), WPARAM(styler::Metric::ButtonCenterX), index,
                                 SMTO_ABORTIFHUNG | SMTO_BLOCK, 50, &x) ||
            !SendMessageTimeoutW(window, styler::DiagnosticMessage(), WPARAM(styler::Metric::ButtonCenterY), index,
                                 SMTO_ABORTIFHUNG | SMTO_BLOCK, 50, &y))
            return false;
        centers[index] = {static_cast<LONG>(x), static_cast<LONG>(y)};
    }
    return true;
}
} // namespace
int wmain(int argc, wchar_t **argv) {
    const bool raster = argc == 5 && !wcscmp(argv[4], L"--original-raster");
    const bool captionCommands = argc == 5 && !wcscmp(argv[4], L"--caption-commands");
    const bool windowTree = argc == 5 && !wcscmp(argv[4], L"--window-tree");
    const bool layoutButtons = argc == 5 && !wcscmp(argv[4], L"--layout-buttons");
    const bool frameworkTree = layoutButtons || (argc == 5 && !wcscmp(argv[4], L"--framework-tree"));
    const bool tree = windowTree || frameworkTree;
    if (argc != 4 && !raster && !captionCommands && !tree)
        return 2;
    const auto window = reinterpret_cast<HWND>(_wcstoui64(argv[1], nullptr, 0));
    const auto expected = wcstoul(argv[2], nullptr, 10);
    DWORD pid{};
    if (!IsWindow(window) || !GetWindowThreadProcessId(window, &pid) || pid != expected)
        return 3;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    RECT outer{};
    if (!frameworkTree && !GetWindowRect(window, &outer))
        return 3;
    const auto reportPath = std::filesystem::path(argv[3]);
    auto rasterPath = reportPath;
    rasterPath.replace_extension(L".bmp");
    LARGE_INTEGER start{}, finish{}, frequency{};
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&start);
    VisibleSlotEvidence slot;
    const bool rasterWritten = raster && SaveOriginalRaster(window, pid, outer, rasterPath, slot);
    QueryPerformanceCounter(&finish);
    const auto rasterMicroseconds =
        frequency.QuadPart ? (finish.QuadPart - start.QuadPart) * 1000000 / frequency.QuadPart : 0;
    RECT band = outer;
    if (!frameworkTree)
        band.bottom = band.top + MulDiv(36, GetDpiForWindow(window), 96);
    std::array<POINT, 3> centers{};
    const bool centersKnown = !frameworkTree && ReadCaptionCenters(window, centers);
    auto hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(hr))
        return 4;
    int code{};
    {
        ComPtr<IUIAutomation> automation;
        hr = CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation));
        ComPtr<IUIAutomation2> timed;
        if (SUCCEEDED(hr) && SUCCEEDED(automation.As(&timed))) {
            timed->put_ConnectionTimeout(500);
            timed->put_TransactionTimeout(500);
        }
        ComPtr<IUIAutomationElement> root;
        if (SUCCEEDED(hr))
            hr = automation->ElementFromHandle(window, &root);
        ComPtr<IUIAutomationTreeWalker> walker;
        if (SUCCEEDED(hr))
            hr = automation->get_RawViewWalker(&walker);
        std::ofstream out(reportPath, std::ios::trunc);
        if (frameworkTree) {
            out << "{\"pid\":" << pid << ",\"hr\":" << static_cast<unsigned long>(hr)
                << ",\"frameworkTree\":true,\"elements\":[";
        } else {
            out << "{\"pid\":" << pid << ",\"hr\":" << static_cast<unsigned long>(hr) << ",\"outer\":[" << outer.left
                << "," << outer.top << "," << outer.right << "," << outer.bottom << "],\"buttonCenters\":[";
            if (centersKnown)
                for (unsigned index = 0; index < centers.size(); ++index)
                    out << (index ? "," : "") << "[" << centers[index].x << "," << centers[index].y << "]";
            const auto &candidate = slot.candidate;
            out << "],\"visibleSlotCandidate\":[" << candidate.left << "," << candidate.top << "," << candidate.right
                << "," << candidate.bottom << "],\"elements\":[";
        }
        unsigned visited{}, candidates{}, movable{}, failures{};
        bool first = true, exhausted{};
        struct PendingElement {
            ComPtr<IUIAutomationElement> element;
            unsigned parent{};
            bool ownedPopup{};
        };
        std::vector<PendingElement> pending;
        if (SUCCEEDED(hr) && root && walker)
            pending.push_back({root, 0});
        const auto writeTreeString = [&](const wchar_t *value) {
            char utf8[1024]{};
            WideCharToMultiByte(CP_UTF8, 0, value, -1, utf8, sizeof(utf8), nullptr, nullptr);
            for (char &ch : utf8)
                if (ch && static_cast<unsigned char>(ch) < 32)
                    ch = ' ';
            out << std::quoted(utf8);
        };
        const auto traversalStart = GetTickCount64();
        constexpr ULONGLONG treeBudgetMs = 6000;
        while (!pending.empty() && visited < 512 && (!tree || GetTickCount64() - traversalStart < treeBudgetMs)) {
            auto node = std::move(pending.back());
            pending.pop_back();
            ++visited;
            const auto &element = node.element;
            const bool siblingInPopup = node.ownedPopup;
            int elementPid{};
            const bool sameProcess = !tree || (SUCCEEDED(element->get_CurrentProcessId(&elementPid)) &&
                                               static_cast<DWORD>(elementPid) == pid);
            bool descend = sameProcess;
            if (frameworkTree && sameProcess) {
                // Neither mode reads text, accessible names, documents or another
                // process. Only the optional comparison records root/button bounds.
                int type{};
                if (FAILED(element->get_CurrentControlType(&type)))
                    ++failures;
                descend = type && type != UIA_DocumentControlTypeId;
                BSTR framework{}, className{};
                element->get_CurrentFrameworkId(&framework);
                element->get_CurrentClassName(&className);
                BOOL offscreen{};
                const bool known = SUCCEEDED(element->get_CurrentIsOffscreen(&offscreen));
                if (!first)
                    out << ',';
                first = false;
                out << "{\"id\":" << visited << ",\"parent\":" << node.parent << ",\"controlType\":" << type
                    << ",\"framework\":";
                writeTreeString(framework ? framework : L"");
                out << ",\"class\":";
                writeTreeString(className ? className : L"");
                if (known)
                    out << ",\"offscreen\":" << (offscreen ? "true" : "false");
                if (layoutButtons && (!node.parent || type == UIA_ButtonControlTypeId)) {
                    RECT rect{};
                    BOOL enabled{};
                    if (SUCCEEDED(element->get_CurrentIsEnabled(&enabled)))
                        out << ",\"enabled\":" << (enabled ? "true" : "false");
                    if (SUCCEEDED(element->get_CurrentBoundingRectangle(&rect)))
                        out << ",\"rect\":[" << rect.left << ',' << rect.top << ',' << rect.right << ',' << rect.bottom
                            << ']';
                }
                out << '}';
                SysFreeString(framework);
                SysFreeString(className);
            }
            if (windowTree && sameProcess) {
                int type{};
                UIA_HWND native{};
                BOOL offscreen{};
                RECT rect{};
                element->get_CurrentControlType(&type);
                element->get_CurrentNativeWindowHandle(&native);
                element->get_CurrentIsOffscreen(&offscreen);
                element->get_CurrentBoundingRectangle(&rect);
                if (!first)
                    out << ',';
                first = false;
                out << "{\"id\":" << visited << ",\"parent\":" << node.parent << ",\"controlType\":" << type
                    << ",\"nativeHwnd\":" << reinterpret_cast<UINT_PTR>(native)
                    << ",\"offscreen\":" << (offscreen ? "true" : "false") << ",\"rect\":[" << rect.left << ','
                    << rect.top << ',' << rect.right << ',' << rect.bottom << ']';
                if (native) {
                    const auto hwnd = reinterpret_cast<HWND>(native);
                    DWORD windowPid{};
                    if (GetWindowThreadProcessId(hwnd, &windowPid) && windowPid == pid) {
                        wchar_t caption[256]{};
                        GetWindowTextW(hwnd, caption, ARRAYSIZE(caption));
                        const auto owner = GetWindow(hwnd, GW_OWNER);
                        node.ownedPopup = node.ownedPopup || owner == window;
                        out << ",\"win32Owner\":" << reinterpret_cast<UINT_PTR>(owner)
                            << ",\"win32Parent\":" << reinterpret_cast<UINT_PTR>(GetAncestor(hwnd, GA_PARENT))
                            << ",\"win32Visible\":" << (IsWindowVisible(hwnd) ? "true" : "false")
                            << ",\"win32Enabled\":" << (IsWindowEnabled(hwnd) ? "true" : "false")
                            << ",\"win32Style\":" << static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_STYLE))
                            << ",\"win32ExStyle\":" << static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_EXSTYLE))
                            << ",\"win32Caption\":";
                        writeTreeString(caption);
                        if (owner == window && IsWindowVisible(hwnd)) {
                            RECT bounds{};
                            const auto dpi = GetDpiForWindow(hwnd);
                            const auto deadline = GetTickCount64() + 250;
                            out << ",\"topEdgeHits\":[";
                            bool firstHit = true;
                            if (dpi && GetWindowRect(hwnd, &bounds) && !IsRectEmpty(&bounds) &&
                                bounds.left >= SHRT_MIN && bounds.right - 1 <= SHRT_MAX && bounds.top >= SHRT_MIN &&
                                bounds.bottom - 1 <= SHRT_MAX) {
                                for (const int dip : {12, 24, 36}) {
                                    const LONG y = bounds.top + MulDiv(dip, dpi, 96);
                                    if (y >= bounds.bottom)
                                        break;
                                    for (const int column : {1, 5, 9}) {
                                        const LONG x = bounds.left + MulDiv(bounds.right - bounds.left, column, 10);
                                        DWORD_PTR hit{};
                                        if (!firstHit)
                                            out << ',';
                                        firstHit = false;
                                        out << "{\"x\":" << x - bounds.left << ",\"y\":" << y - bounds.top
                                            << ",\"hit\":";
                                        if (ReadCaptionMessage(hwnd, WM_NCHITTEST, MAKELPARAM(x, y), deadline, hit))
                                            out << static_cast<LRESULT>(hit);
                                        else
                                            out << "null";
                                        out << '}';
                                    }
                                }
                            }
                            out << ']';
                        }
                    }
                }
                if (node.ownedPopup && !offscreen) {
                    BSTR name{};
                    if (SUCCEEDED(element->get_CurrentName(&name)) && name && *name) {
                        out << ",\"accessibleName\":";
                        writeTreeString(name);
                    }
                    SysFreeString(name);
                }
                out << '}';
            }
            RECT rect{}, intersection{};
            if (!tree && SUCCEEDED(element->get_CurrentBoundingRectangle(&rect)) && element.Get() != root.Get() &&
                rect.top >= band.top && rect.bottom <= band.bottom && IntersectRect(&intersection, &rect, &band)) {
                int type{};
                UIA_HWND native{};
                element->get_CurrentControlType(&type);
                element->get_CurrentNativeWindowHandle(&native);
                ComPtr<IUIAutomationTransformPattern> transform;
                const auto pattern = element->GetCurrentPatternAs(UIA_TransformPatternId, IID_PPV_ARGS(&transform));
                BOOL canMove{};
                if (SUCCEEDED(pattern) && transform)
                    transform->get_CurrentCanMove(&canMove);
                ComPtr<IUIAutomationDockPattern> dock;
                const auto dockResult = element->GetCurrentPatternAs(UIA_DockPatternId, IID_PPV_ARGS(&dock));
                unsigned centerMask{};
                if (centersKnown)
                    for (unsigned index = 0; index < centers.size(); ++index)
                        if (PtInRect(&rect, centers[index]))
                            centerMask |= 1u << index;
                if (!first)
                    out << ",";
                first = false;
                ++candidates;
                movable += canMove != FALSE;
                out << "{\"controlType\":" << type << ",\"nativeHwnd\":" << reinterpret_cast<UINT_PTR>(native)
                    << ",\"rect\":[" << rect.left << "," << rect.top << "," << rect.right << "," << rect.bottom << "]"
                    << ",\"transformHr\":" << static_cast<unsigned long>(pattern)
                    << ",\"transformAvailable\":" << (transform ? "true" : "false")
                    << ",\"canMove\":" << (canMove ? "true" : "false")
                    << ",\"dockHr\":" << static_cast<unsigned long>(dockResult)
                    << ",\"dockAvailable\":" << (dock ? "true" : "false") << ",\"buttonCenterMask\":" << centerMask
                    << "}";
            }
            ComPtr<IUIAutomationElement> sibling, child;
            if (element.Get() != root.Get()) {
                auto next = walker->GetNextSiblingElement(element.Get(), &sibling);
                failures += FAILED(next);
                if (SUCCEEDED(next) && sibling)
                    pending.push_back({sibling, node.parent, siblingInPopup});
            }
            if (descend) {
                const auto down = walker->GetFirstChildElement(element.Get(), &child);
                failures += FAILED(down);
                if (SUCCEEDED(down) && child)
                    pending.push_back({child, visited, node.ownedPopup});
            }
        }
        exhausted = !pending.empty();
        if (frameworkTree) {
            DWORD finalPid{};
            if (!GetWindowThreadProcessId(window, &finalPid) || finalPid != pid)
                code = 5;
            out << "],\"visited\":" << visited << ",\"navigationFailures\":" << failures
                << ",\"exhausted\":" << (exhausted ? "true" : "false");
        } else {
            RECT finalBounds{};
            DWORD finalPid{};
            std::array<POINT, 3> finalCenters{};
            bool stable = centersKnown && GetWindowThreadProcessId(window, &finalPid) && finalPid == pid &&
                          GetWindowRect(window, &finalBounds) && EqualRect(&outer, &finalBounds) &&
                          ReadCaptionCenters(window, finalCenters);
            for (unsigned index = 0; stable && index < centers.size(); ++index)
                stable = centers[index].x == finalCenters[index].x && centers[index].y == finalCenters[index].y;
            out << "],\"visited\":" << visited << ",\"titleCandidates\":" << candidates << ",\"movable\":" << movable
                << ",\"navigationFailures\":" << failures << ",\"exhausted\":" << (exhausted ? "true" : "false")
                << ",\"buttonCentersStable\":" << (stable ? "true" : "false")
                << ",\"originalRasterRequested\":" << (raster ? "true" : "false")
                << ",\"originalRasterWritten\":" << (rasterWritten ? "true" : "false")
                << ",\"rasterDiagnosticMicroseconds\":" << rasterMicroseconds
                << ",\"visibleSlotHitCalls\":" << slot.hitCalls
                << ",\"visibleSlotConflictingHit\":" << slot.conflictingHit
                << ",\"visibleSlotHitSearchCompleted\":" << (slot.hitSearchCompleted ? "true" : "false")
                << ",\"visibleSlotDragVerified\":" << (slot.dragVerified ? "true" : "false");
            if (captionCommands)
                WriteCaptionCommandEvidence(out, window, outer, pid);
        }
        out << "}\n";
        if (FAILED(hr) || !out || (tree && first))
            code = 5;
    }
    CoUninitialize();
    return code;
}
