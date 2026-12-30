#pragma once
#include "protocol.h"
namespace styler {
struct InstalledWindowProof {
    bool alive{}, owned{}, acknowledged{};
    Adapter adapter{};
    UINT_PTR originalTitlePlacement{};
    UINT_PTR captionPaints{};
    LONG captionTop{}, captionBottom{};
    bool metricsKnown{}, presentable{}, moduleOriginVerified{};
    DWORD nativeFrameRestoreError{};
    UINT_PTR preparationState{}, inlineKind{};
    bool hostedStartupPixelsVerified{};
    bool layoutMetricsKnown{}, delegatedMenuVerified{};
    LONG layoutWidth{}, layoutHeight{};
    UINT_PTR originalsVisible{}, originalsEnabled{};

    static bool UsesLayoutMetrics(Adapter adapter) {
        const auto id = static_cast<UINT_PTR>(adapter);
        return IsQtWidgetsAdapter(id) || id == 257 || id == 258 || id == 266 || id == 280 || id == 282 || id == 283 ||
               id == 295 || id == 296 || id == 299 || id == 301;
    }

    static bool MayDelegateMenu(UINT_PTR id) {
        return IsQtWidgetsAdapter(id) || id == 257 || id == 258 || id == 266 || id == 283;
    }

    bool OriginalLayoutReady() const {
        const auto id = static_cast<UINT_PTR>(adapter);
        const bool matchingKind =
            (IsQtWidgetsAdapter(id) && inlineKind == 1) || (id == 257 && inlineKind == 2) ||
            ((id == 258 || id == 282) && inlineKind == 3) || (id == 266 && inlineKind == 4) ||
            (id == 280 && inlineKind == 21) || (id == 283 && inlineKind == 22) ||
            ((id == 295 || id == 296 || id == 299) && inlineKind == id) ||
            (inlineKind == 23 &&
             (id == 301 || (MayDelegateMenu(id) && delegatedMenuVerified)));
        return matchingKind && alive && owned && acknowledged && presentable && moduleOriginVerified &&
               layoutMetricsKnown && !nativeFrameRestoreError && !preparationState && layoutWidth > 0 &&
               layoutHeight > 0 && !originalsVisible && !originalsEnabled;
    }

    bool RendererReady() const {
        if (!alive || !owned || !acknowledged || !captionPaints || captionBottom <= captionTop)
            return false;
        if (!metricsKnown || !presentable || !moduleOriginVerified || nativeFrameRestoreError || preparationState)
            return false;
        if (static_cast<UINT_PTR>(adapter) == HostedWinUIAdapter)
            return inlineKind == HostedWinUIAdapter && hostedStartupPixelsVerified;
        if (inlineKind == 9 && FrameworkAdapter(adapter))
            return true;
        if (adapter != Adapter::Native && adapter != Adapter::Extended)
            return false;
        // Native titles with controls also use the local original-row surface.
        return (adapter == Adapter::Native && !originalTitlePlacement) || originalTitlePlacement == 1;
    }
};
} // namespace styler
