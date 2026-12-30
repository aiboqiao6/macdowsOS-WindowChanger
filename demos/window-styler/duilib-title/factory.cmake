# Opt into this at source build time. Keep the installed library and original
# template files untouched. Generate the XML builder and the root handoff locally.
function(window_changer_dui_factory target source_dir)
    set(builder "${source_dir}/Core/UIDlgBuilder.cpp")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${builder}")
    file(READ "${builder}" code)
    string(REGEX MATCHALL "pControl = new CButtonUI;" matches "${code}")
    if(NOT "${matches}" STREQUAL "pControl = new CButtonUI;")
        message(FATAL_ERROR "Unexpected DuiLib XML button factory")
    endif()
    string(REPLACE "pControl = new CButtonUI;"
        "pControl = WindowChangerDui::CreateButton(pRoot, node.GetAttributeValue(_T(\"name\")));" code "${code}")
    if(NOT code MATCHES "pControl = new COptionUI;")
        message(FATAL_ERROR "Unexpected DuiLib XML option factory")
    endif()
    string(REPLACE "pControl = new COptionUI;"
        "pControl = WindowChangerDui::CreateOption(pRoot);" code "${code}")
    if(NOT code MATCHES "pControl = new CContainerUI;")
        message(FATAL_ERROR "Unexpected DuiLib XML container factory")
    endif()
    string(REPLACE "pControl = new CContainerUI;"
        "pControl = WindowChangerDui::CreateContainer(node);" code "${code}")
    string(REPLACE "pControl = new CChildLayoutUI;"
        "pControl = WindowChangerDui::CreateChildPage(node);" code "${code}")
    if(NOT code MATCHES "pControl = new CHorizontalLayoutUI;")
        message(FATAL_ERROR "Unexpected DuiLib XML horizontal layout factory")
    endif()
    string(REPLACE "pControl = new CHorizontalLayoutUI;"
        "pControl = WindowChangerDui::CreateRow(node);" code "${code}")
    if(NOT code MATCHES "pControl = new CControlUI;")
        message(FATAL_ERROR "Unexpected DuiLib XML control factory")
    endif()
    string(REPLACE "pControl = new CControlUI;"
        "pControl = WindowChangerDui::CreateGap(node);" code "${code}")
    if(NOT code MATCHES "pControl = new CTextUI;")
        message(FATAL_ERROR "Unexpected DuiLib XML text factory")
    endif()
    string(REPLACE "pControl = new CTextUI;"
        "pControl = WindowChangerDui::CreateText(node);" code "${code}")
    if(NOT code MATCHES "pControl = new CLabelUI;")
        message(FATAL_ERROR "Unexpected DuiLib XML label factory")
    endif()
    string(REPLACE "pControl = new CLabelUI;"
        "pControl = WindowChangerDui::CreateLabel(node);" code "${code}")
    if(NOT code MATCHES "pControl = new CVerticalLayoutUI;")
        message(FATAL_ERROR "Unexpected DuiLib XML vertical layout factory")
    endif()
    string(REPLACE "pControl = new CVerticalLayoutUI;"
        "pControl = WindowChangerDui::CreateColumn(node);" code "${code}")
    if(NOT code MATCHES "pControl = new CTabLayoutUI;")
        message(FATAL_ERROR "Unexpected DuiLib XML tab layout factory")
    endif()
    string(REPLACE "pControl = new CTabLayoutUI;"
        "pControl = WindowChangerDui::CreateTabs(pRoot);" code "${code}")
    string(REPLACE "#include \"StdAfx.h\"" "#include \"StdAfx.h\"\n#include \"dui-title.h\"" code "${code}")
    set(generated "${CMAKE_CURRENT_BINARY_DIR}/WindowChanger-DlgBuilder.cpp")
    file(CONFIGURE OUTPUT "${generated}" CONTENT "${code}" @ONLY)
    set_source_files_properties("${builder}" TARGET_DIRECTORY ${target} PROPERTIES HEADER_FILE_ONLY TRUE)
    target_sources(${target} PRIVATE "${generated}")
    # The non-virtual SelectItem can suppress tab notifications. Its assignment
    # runs only after rejecting invalid and unchanged selections.
    set(tabs "${source_dir}/Layout/UITabLayout.cpp")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${tabs}")
    file(READ "${tabs}" tabs_code)
    set(selection "m_iCurSel = iIndex;")
    string(FIND "${tabs_code}" "${selection}" selection_start)
    string(FIND "${tabs_code}" "${selection}" selection_last REVERSE)
    if(selection_start LESS 0 OR NOT selection_start EQUAL selection_last)
        message(FATAL_ERROR "Unexpected DuiLib tab selection")
    endif()
    string(REPLACE [=[#include "UITabLayout.h"]=] [=[#include "Layout/UITabLayout.h"
#include "dui-title.h"]=] tabs_code "${tabs_code}")
    string(REPLACE "${selection}" "WindowChangerDui::SplitPageChanging(*this);
        ${selection}" tabs_code "${tabs_code}")
    set(generated_tabs "${CMAKE_CURRENT_BINARY_DIR}/WindowChanger-UITabLayout.cpp")
    file(CONFIGURE OUTPUT "${generated_tabs}" CONTENT "${tabs_code}" @ONLY)
    set_source_files_properties("${tabs}" TARGET_DIRECTORY ${target} PROPERTIES HEADER_FILE_ONLY TRUE)
    target_sources(${target} PRIVATE "${generated_tabs}")
    # SetVirtualWnd is non-virtual and does not request layout upstream.
    # Notify only on a live route change, never while parsing a new tree.
    set(control "${source_dir}/Core/UIControl.cpp")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${control}")
    file(READ "${control}" control_code)
    set(route "m_sVirtualWnd = pstrValue;")
    string(FIND "${control_code}" "${route}" route_start)
    string(FIND "${control_code}" "${route}" route_last REVERSE)
    if(route_start LESS 0 OR NOT route_start EQUAL route_last)
        message(FATAL_ERROR "Unexpected DuiLib virtual window setter")
    endif()
    string(REPLACE [=[#include "StdAfx.h"]=] [=[#include "StdAfx.h"
#include "dui-title.h"]=] control_code "${control_code}")
    string(REPLACE "${route}" [=[const bool changed = !pstrValue || m_sVirtualWnd != pstrValue;
    m_sVirtualWnd = pstrValue;
    if (changed && m_pManager && m_pManager->GetRoot()) {
        CControlUI* top = this;
        while (top->GetParent()) top = top->GetParent();
        if (top == m_pManager->GetRoot()) {
            // A route can switch back before paint. Only cancel a gesture
            // whose original sender belongs to the changing subtree.
            if (m_pManager->IsCaptured()) {
                auto* key = dynamic_cast<WindowChangerDui::Light*>(m_pManager->GetFocus());
                for (CControlUI* node = key ? key->Source() : nullptr; node; node = node->GetParent()) {
                    if (node == this) { key->CancelPress(); break; }
                }
            }
            NeedParentUpdate();
        }
    }]=] control_code "${control_code}")
    set(generated_control "${CMAKE_CURRENT_BINARY_DIR}/WindowChanger-UIControl.cpp")
    file(CONFIGURE OUTPUT "${generated_control}" CONTENT "${control_code}" @ONLY)
    set_source_files_properties("${control}" TARGET_DIRECTORY ${target} PROPERTIES HEADER_FILE_ONLY TRUE)
    target_sources(${target} PRIVATE "${generated_control}")
    # AttachDialog forgets the click target before WM_LBUTTONUP can release
    # capture. Only the manager can tell a pressed light from a body control.
    # Release native capture last, after checking the new tree did not claim it.
    set(manager "${source_dir}/Core/UIManager.cpp")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${manager}")
    file(READ "${manager}" content)
    set(reset "    m_pEventHover = NULL;\n    m_pEventClick = NULL;\n    m_pLastToolTip = NULL;")
    set(commit "    return InitControls(pControl);")
    string(FIND "${content}" "bool CPaintManagerUI::AttachDialog(CControlUI* pControl)" attach)
    string(FIND "${content}" "${reset}" begin)
    string(FIND "${content}" "${reset}" last_begin REVERSE)
    string(FIND "${content}" "${commit}" end)
    string(FIND "${content}" "${commit}" last_end REVERSE)
    if(attach LESS 0 OR begin LESS attach OR end LESS begin OR NOT begin EQUAL last_begin OR NOT end EQUAL last_end)
        message(FATAL_ERROR "Unexpected DuiLib dialog replacement sequence")
    endif()
    string(REPLACE "#include \"StdAfx.h\"" "#include \"StdAfx.h\"\n#include \"dui-title.h\"" content "${content}")
    string(REPLACE "${reset}" [=[    m_pEventHover = NULL;
    bool releaseLight = false;
    if (m_bMouseCapture) {
        if (auto* light = dynamic_cast<WindowChangerDui::Light*>(m_pEventClick)) {
            light->CancelPress();
            m_bMouseCapture = false;
            releaseLight = ::GetCapture() == m_hWndPaint;
        }
    }
    m_pEventClick = NULL;
    m_pLastToolTip = NULL;]=] content "${content}")
    string(REPLACE "${commit}" [=[    const bool ready = InitControls(pControl);
    if (releaseLight && !m_bMouseCapture && !m_pEventClick && ::GetCapture() == m_hWndPaint)
        ::ReleaseCapture();
    return ready;]=] content "${content}")
    # The title row may be freed separately, immediately or by the posted
    # cleanup. Track only the virtual Delete call, never a retired control.
    set(reap "    if( pControl == m_pEventClick ) m_pEventClick = NULL;")
    string(FIND "${content}" "void CPaintManagerUI::ReapObjects(CControlUI* pControl)" reaper)
    string(FIND "${content}" "${reap}" clicked)
    string(FIND "${content}" "${reap}" last_clicked REVERSE)
    if(reaper LESS 0 OR clicked LESS reaper OR NOT clicked EQUAL last_clicked)
        message(FATAL_ERROR "Unexpected DuiLib control cleanup sequence")
    endif()
    string(REPLACE "#include \"dui-title.h\"" [=[#include "dui-title.h"

namespace WindowChangerDui {
namespace {
    // Both sides live in this translation unit. Nested deletes restore
    // their caller's identity, even when a control owns a cover.
    struct RetiringLight;
    thread_local RetiringLight* retiringLight = nullptr;
    struct RetiringLight {
        RetiringLight* prior = retiringLight;
        CControlUI* target;
        HWND release = nullptr;
        explicit RetiringLight(CControlUI* light) : target(light) { retiringLight = this; }
        ~RetiringLight() {
            retiringLight = prior;
            // WM_CAPTURECHANGED runs synchronously. Let ReapObjects clear
            // focus, timers and pending senders before the callback.
            if (release && ::GetCapture() == release) ::ReleaseCapture();
        }
    };
}
void Light::Delete() {
    RetiringLight current(this);
    CButtonUI::Delete();
}
}]=] content "${content}")
    string(REPLACE "${reap}" [=[    if (pControl == m_pEventClick) {
        m_pEventClick = NULL;
        auto* dying = WindowChangerDui::retiringLight;
        if (m_bMouseCapture && dying && dying->target == pControl) {
            m_bMouseCapture = false;
            if (::GetCapture() == m_hWndPaint) dying->release = m_hWndPaint;
        }
    }]=] content "${content}")
    set(generated_manager "${CMAKE_CURRENT_BINARY_DIR}/WindowChanger-UIManager.cpp")
    file(CONFIGURE OUTPUT "${generated_manager}" CONTENT "${content}" @ONLY)
    set_source_files_properties("${manager}" TARGET_DIRECTORY ${target} PROPERTIES HEADER_FILE_ONLY TRUE)
    target_sources(${target} PRIVATE "${generated_manager}")
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_FUNCTION_LIST_DIR}" "${source_dir}/Core")
endfunction()
