cmake_minimum_required(VERSION 3.22)
project(MacdowsWindowStyler VERSION 0.1.0 LANGUAGES C CXX RC)
enable_testing()
set_property(GLOBAL PROPERTY USE_FOLDERS ON)
set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT WindowStyler)

if(NOT WIN32)
    message(FATAL_ERROR "This demo requires Windows 10 1809 or newer.")
endif()

option(STYLER_QT_FRONTEND "Build the on-demand Qt Quick frontend" ON)
set(STYLER_FILES_SOURCE "" CACHE PATH "Optional macdowsOS Files checkout for the shared operation alert")
if(STYLER_QT_FRONTEND AND CMAKE_SIZEOF_VOID_P EQUAL 8)
    if(NOT Qt6_DIR AND EXISTS "C:/Qt/6.11.1/msvc2022_64/lib/cmake/Qt6/Qt6Config.cmake")
        list(APPEND CMAKE_PREFIX_PATH "C:/Qt/6.11.1/msvc2022_64")
    endif()
    find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2)
endif()
option(STYLER_FRAMEWORK_RESEARCH "Build framework research fixtures" OFF)
option(STYLER_WINFORMS_ADAPTER "Build the Windows Forms command-driven ToolStrip title adapter" ON)
set(STYLER_ULTRA_TOOLBARS_DIR "" CACHE PATH "Optional Infragistics WinForms 11.1 reference directory (build only)")
option(STYLER_WPF_ADAPTER "Build the WPF panel and window template title adapter" ON)
option(STYLER_QT_ADAPTER "Build the matching x64 Qt title adapter" ON)
set(STYLER_QT_MSVC_KITS "" CACHE STRING "Additional x64 MSVC Qt kit roots, separated by semicolons")
set(STYLER_QT_MINGW_ROOT "" CACHE PATH "Additional x64 MinGW Qt kit with the same Qt version")
set(STYLER_MINGW_BIN "C:/Qt/Tools/mingw1310_64/bin" CACHE PATH "Matching MinGW bin directory")
option(STYLER_QT_SAMPLES "Build Qt Widgets / Qt Quick test applications" OFF)
option(STYLER_WPF_SAMPLES "Build real .NET 9 WPF compatibility targets" OFF)
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(styler_x64_default ON)
else()
    set(styler_x64_default OFF)
endif()
option(STYLER_WINUI3_EXPERIMENT "Build the WinUI 3 custom Grid title adapter" ${styler_x64_default})
option(STYLER_AVALONIA_INLINE "Build the verified Avalonia 11.3.12 / FluentAvalonia 2.5 original title backend" ${styler_x64_default})
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_executable(PeImportTests pe-imports-tests.cpp)
add_test(NAME native_pe_import_boundaries COMMAND PeImportTests)
add_compile_definitions(UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00)
if(CMAKE_SIZEOF_VOID_P EQUAL 8 AND (STYLER_QT_ADAPTER OR STYLER_QT_SAMPLES))
    find_package(Qt6 REQUIRED COMPONENTS Widgets Quick)
endif()
if(MSVC)
    add_compile_options(/W4 /permissive- /utf-8 /EHsc)
endif()

# Optional toolkit integration. This library is loaded by the participating
# UI thread and is never registered as a generic automatic window matcher.
add_library(WindowCaptionHost SHARED system-caption-host.cpp win32-menu-inline.cpp)
target_compile_definitions(WindowCaptionHost PRIVATE WINDOWCHANGER_LOCAL_TK)
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set_target_properties(WindowCaptionHost PROPERTIES OUTPUT_NAME "WindowCaptionHost64")
else()
    set_target_properties(WindowCaptionHost PROPERTIES OUTPUT_NAME "WindowCaptionHost32")
endif()
target_link_libraries(WindowCaptionHost PRIVATE dwmapi advapi32 gdi32 comctl32 oleacc ole32 oleaut32 windowsapp)
add_library(adapter_registry STATIC adapter-registry.cpp)

add_library(MacdowsStyleHook SHARED hook.cpp)
target_link_libraries(MacdowsStyleHook PRIVATE adapter_registry advapi32 comctl32 gdi32 dwmapi oleacc ole32 oleaut32 windowsapp)
# A pinned DLL cannot be overwritten or replaced inside a running target.
# Content-address the filename so a rebuilt controller loads its own revision.
function(styler_revision_input path output)
    get_filename_component(input "${path}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${input}")
    file(SHA256 "${input}" digest)
    set(${output} "${digest}" PARENT_SCOPE)
endfunction()

function(styler_optional_revision_input feature path output)
    if(${feature})
        styler_revision_input("${path}" digest)
        set(${output} "${digest}" PARENT_SCOPE)
    else()
        set(${output} "" PARENT_SCOPE)
    endif()
endfunction()

set(menu_title_profile "[Adapter301]\nName=USER32 system title and fixed dialog layout\nExistingTitle=1\nRetryBeforeShow=1\nFramework=win32menu\nAnyWindow=1\nRequiredModules=user32.dll,comctl32.dll\n")
set(mdi_title_profile "[Adapter295]\nName=Win32 MDI frame and merged document menu\nExistingTitle=1\nRetryBeforeShow=1\nFramework=win32mdi\nChildClass=MDIClient\nRequiredModules=user32.dll,comctl32.dll\n")
styler_revision_input("win32-mdi-title.h" mdi_title_hash)
styler_revision_input("win32-mdi-inline.cpp" mdi_binding_hash)
styler_revision_input("hook.cpp" hook_hash)
set(composed_inputs caption-light.h caption-surface.h xaml-light.h measured-candidate.h measured-caption.h measured-geometry.h client-caption.h native-composed-frame.h native-dwm-caption.h native-caption-input.h native-caption-frame.h)
foreach(file views-caption-access.h native-ribbon-surface.h win32-ribbon-lane.h ${composed_inputs} native-display-events.h native-zoom-menu.h dwm-presentation.h native-dialog-presentation.h win32-menu-inline.cpp xui-caption.h native-toolbar-lights.h native-menu-paint.h win32-mdi-caption.h native-frame-link.h win32-awt-menu.h win32-frame-role.h native-caption-access.h)
    styler_revision_input("${file}" menu_input_hash)
    string(APPEND hook_hash "${menu_input_hash}")
endforeach()
string(APPEND hook_hash "${menu_title_profile}${mdi_title_profile}${mdi_title_hash}${mdi_binding_hash}")
if(MSVC AND NOT CMAKE_GENERATOR_PLATFORM MATCHES "ARM")
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        set(mfc_arch x64)
    else()
        set(mfc_arch x86)
    endif()
    get_filename_component(mfc_tools "${CMAKE_CXX_COMPILER}" DIRECTORY)
    get_filename_component(mfc_default "${mfc_tools}/../../../atlmfc" ABSOLUTE)
    if(NOT EXISTS "${mfc_default}/lib/${mfc_arch}/mfc140u.lib")
        set(mfc_default "")
    endif()
    set(STYLER_MFC_SDK "${mfc_default}" CACHE PATH "MFC 14 SDK root (include and matching import libraries, optional)")
    if(STYLER_MFC_SDK)
        if(NOT EXISTS "${STYLER_MFC_SDK}/lib/${mfc_arch}/mfc140u.lib")
            message(FATAL_ERROR "STYLER_MFC_SDK requires MFC 14 import library for ${mfc_arch}")
        endif()
        foreach(file mfc-mdi-inline.cpp mfc-title-events.h mfc-mdi-document.h win32-mdi-workspace.h "${STYLER_MFC_SDK}/include/afxext.h")
            styler_revision_input("${file}" part)
            string(APPEND hook_hash "${part}")
        endforeach()
    endif()
endif()
if(MSVC AND CMAKE_SIZEOF_VOID_P EQUAL 8 AND NOT CMAKE_GENERATOR_PLATFORM MATCHES "ARM")
    set(inset_profile "[Adapter262]\nName=Settings navigation header\nExistingTitle=1\nRetryBeforeShow=1\nFramework=winui\nClass=Windows.UI.Core.CoreWindow\nRequiredProperty=Macdows.WindowStyler.EmbeddedFrame.v11\nRequiredModules=Windows.UI.Xaml.dll\n")
    set(frame_profile "[Adapter263]\nName=Settings composition title\nExistingTitle=1\nRetryBeforeShow=1\nFramework=winui\nClass=ApplicationFrameWindow\nChildClass=ApplicationFrameTitleBarWindow\nRequiredModules=ApplicationFrame.dll\nModuleCodeView=364A364E553DE50F96EA7A71CEA2E6761\n")
    set(island_profile "[Adapter296]\nName=Desktop XAML presenter with independent caption drag routing\nExistingTitle=1\nRetryBeforeShow=1\nFramework=winui\nChildClass=Windows.UI.Composition.DesktopWindowContentBridge\nRequiredModules=Windows.UI.Xaml.dll,comctl32.dll\n")
    set(netui_profile "[Adapter297]\nName=NetUI document title\nExistingTitle=1\nRetryBeforeShow=1\nFramework=netui\nChildClass=NetUIHWND\nRequiredModules=mso40uiwin32client.dll,mso98win32client.dll,mso.dll\n")
    set(dui_profile "[Adapter299]\nName=Shared DuiLib split and notice captions\nExistingTitle=1\nRetryBeforeShow=1\nFramework=duilib\nAnyWindow=1\nRequiredModules=DuiLib.dll,comctl32.dll\nModuleCodeView=237DB01472ED4E13997EB131B26CA2F01\n")
    string(APPEND hook_hash "${inset_profile}${frame_profile}${island_profile}${netui_profile}${dui_profile}")
endif()
if(mfc_arch AND STYLER_MFC_SDK)
    if(NOT EXISTS "${STYLER_MFC_SDK}/include/afxribbonbar.h" OR
       NOT EXISTS "${STYLER_MFC_SDK}/lib/${mfc_arch}/mfc140u.lib")
        message(FATAL_ERROR "STYLER_MFC_SDK requires ${mfc_arch} MFC 14 headers and libraries")
    endif()
    set(mfc_profile "[Adapter298]\nName=MFC 14 Ribbon application menu caption\nExistingTitle=1\nRetryBeforeShow=1\nFramework=mfc\nClassPrefix=Afx:\nChildClass=Afx:RibbonBar:\nRequiredModules=mfc140u.dll,comctl32.dll\n")
    string(APPEND hook_hash "${mfc_profile}")
    foreach(file mfc-ribbon-inline.cpp mfc-title-events.h mfc-ribbon-title.h mfc-ribbon-document.h mfc-ribbon-live.h ${composed_inputs} native-caption-access.h)
        styler_revision_input("${file}" part)
        string(APPEND hook_hash "${part}")
    endforeach()
    styler_revision_input("${STYLER_MFC_SDK}/include/afxribbonbar.h" mfc_abi)
    string(APPEND hook_hash "${mfc_abi}")
endif()
if(MSVC AND CMAKE_SIZEOF_VOID_P EQUAL 8 AND NOT CMAKE_GENERATOR_PLATFORM MATCHES "ARM")
    foreach(file applicationframe-inline.cpp uwp-inset.cpp embedded-frame.h island-roots.h pe-identity.h duilib-shared-inline.cpp duilib-shared.h island-title.h island-drag-caption.h island-desktop-caption.h island-inline.cpp
                 netui-tree.h netui-document.h netui-file-page.h netui-floating.h netui-document-inline.cpp)
        styler_revision_input("${file}" part)
        string(APPEND hook_hash "${part}")
    endforeach()
else()
    set(gf_profile "[Adapter300]\nName=GF split-pane native title\nExistingTitle=1\nRetryBeforeShow=1\nFramework=txgui\nClass=TXGuiFoundation\nRequiredModules=GF.dll,Common.dll,comctl32.dll\nModuleCodeView=D262C6B9151B474885A4AF86943CFC6318\n")
    string(APPEND hook_hash "${gf_profile}")
    foreach(file txgui-split-inline.cpp txgui-title.h txgui-window.h pe-identity.h)
        styler_revision_input("${file}" part)
        string(APPEND hook_hash "${part}")
    endforeach()
    foreach(part_name gf-api split-host split-select order stack-order frame-layout events paint-observer caption)
        styler_revision_input("research/framework-probe/txgui-${part_name}.h" part)
        string(APPEND hook_hash "${part}")
    endforeach()
endif()
styler_revision_input("protocol.h" protocol_hash)
styler_revision_input("startup-native-caption-proof.h" native_caption_proof_hash)
if(CMAKE_SIZEOF_VOID_P EQUAL 8 AND (STYLER_QT_ADAPTER OR STYLER_QT_SAMPLES))
    styler_revision_input("qt-inline.cpp" qt_hash)
    styler_revision_input("qt-title-leases.h" qt_lease_hash)
    string(APPEND qt_hash "${qt_lease_hash}")
    set(qt_mdi_inputs ${composed_inputs} qt-mdi-session.h qt-mdi-document.h qt-mdi-title.h qt-mdi-commands.h qt-title-light.h qt-stock-dock.h qt-live-dock.h)
    foreach(input IN LISTS qt_mdi_inputs)
        styler_revision_input("${input}" part)
        string(APPEND qt_hash "${part}")
    endforeach()
    set(qt_title_profile "[Adapter256]\nName=Qt Widgets original title layout\nExistingTitle=1\nRetryBeforeShow=1\nFramework=qt\nClassPrefix=Qt6\n")
    styler_revision_input("qt-quick-inline.cpp" quick_hash)
    set(quick_title_profile "[Adapter257]\nName=Qt Quick original title layout\nExistingTitle=1\nRetryBeforeShow=1\nFramework=qt\nClassPrefix=Qt6\n")
    string(APPEND qt_hash "${qt_title_profile}${quick_title_profile}${quick_hash}${Qt6_VERSION}")
    set(msvc_versions "")
    foreach(root IN LISTS STYLER_QT_MSVC_KITS)
        cmake_path(ABSOLUTE_PATH root NORMALIZE)
        set(config "${root}/lib/cmake/Qt6/Qt6ConfigVersionImpl.cmake")
        if(NOT EXISTS "${config}" AND EXISTS "${root}/lib/cmake/Qt5/Qt5Config.cmake")
            if(qt5_root)
                message(FATAL_ERROR "Duplicate Qt 5 Widgets kit: ${root}")
            endif()
            set(qt5_root "${root}")
            set(qt5_profile "[Adapter284]\nName=Qt 5 Widgets original title layout\nExistingTitle=1\nRetryBeforeShow=1\nFramework=qt\nClassPrefix=Qt5152QWindow\nRequiredModules=Qt5Core.dll,Qt5Gui.dll,Qt5Widgets.dll\nQtVersion=5.15.2\nQtCompatiblePatch=5.15.19\n")
            string(APPEND qt_hash "${qt5_profile}")
            continue()
        endif()
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${config}")
        file(STRINGS "${config}" version_line REGEX "^set\\(PACKAGE_VERSION \"")
        if(NOT version_line MATCHES "^set\\(PACKAGE_VERSION \"(6\\.[0-9]+\\.[0-9]+)\"\\)$")
            message(FATAL_ERROR "Cannot identify Qt kit: ${root}")
        endif()
        set(ver "${CMAKE_MATCH_1}")
        if(ver IN_LIST msvc_versions OR ver VERSION_EQUAL Qt6_VERSION)
            message(FATAL_ERROR "Duplicate MSVC Qt version: ${ver}")
        endif()
        list(APPEND msvc_versions "${ver}")
        set(qt_root_${ver} "${root}")
    endforeach()
    list(SORT msvc_versions COMPARE NATURAL)
    list(JOIN msvc_versions "," msvc_csv)
    string(APPEND qt_hash "${msvc_csv}")
    if(STYLER_QT_MINGW_ROOT OR STYLER_QT_MSVC_KITS)
        styler_revision_input("qt-variants/CMakeLists.txt" mingw_revision)
        string(APPEND qt_hash "${mingw_revision}${STYLER_MINGW_BIN}${STYLER_QT_MINGW_ROOT}")
    endif()
endif()
styler_revision_input("adapter-api.h" abi_hash)
styler_revision_input("adapter-owner-watch.h" owner_watch_hash)
styler_revision_input("adapter-registry.cpp" registry_hash)
styler_revision_input("mfc-ribbon-role.h" ribbon_role_hash)
string(APPEND registry_hash "${ribbon_role_hash}")
styler_revision_input("adapter-registry.h" registry_header_hash)
styler_optional_revision_input(STYLER_WPF_ADAPTER "wpf-inline.cpp" wpf_hash)
if(STYLER_WPF_ADAPTER OR STYLER_WINFORMS_ADAPTER)
    styler_revision_input("desktop.runtimeconfig.json" desktop_config_hash)
    styler_revision_input("managed-restore.cs" managed_restore_hash)
    string(APPEND wpf_hash "${desktop_config_hash}${managed_restore_hash}")
endif()
if(STYLER_WPF_ADAPTER)
    # WPF may publish its HWND before the original DockPanel is available.
    # Include this one-shot show policy in the packaged runtime revision.
    set(wpf_title_profile "[Adapter258]\nName=WPF DockPanel, Grid and StackPanel title layout\nExistingTitle=1\nRetryBeforeShow=1\nFramework=wpf\nClassPrefix=HwndWrapper[\nModulesAny=clr.dll,coreclr.dll\n")
    string(APPEND wpf_hash "${wpf_title_profile}")
endif()
styler_optional_revision_input(STYLER_WPF_ADAPTER "wpf-inline.cs" managed_hash)
styler_optional_revision_input(STYLER_WPF_ADAPTER "wpf-light.cs" wpf_light_hash)
styler_optional_revision_input(STYLER_WPF_ADAPTER "wpf-caption-suppression.cs" suppression_hash)
styler_optional_revision_input(STYLER_WPF_ADAPTER "wpf-native-caption.cs" native_caption_hash)
styler_optional_revision_input(STYLER_WPF_ADAPTER "wpf-stock-frame.cs" stock_frame_hash)
styler_optional_revision_input(STYLER_WPF_ADAPTER "wpf-ribbon.cs" ribbon_hash)
styler_optional_revision_input(STYLER_WPF_ADAPTER "wpf-image-title.cs" image_title_hash)
styler_optional_revision_input(STYLER_WPF_ADAPTER "wpf-click-title.cs" click_title_hash)
styler_optional_revision_input(STYLER_WPF_ADAPTER "wpf-embedded-title.cs" embedded_title_hash)
styler_optional_revision_input(STYLER_WPF_ADAPTER "wpf-group-title.cs" group_title_hash)
styler_optional_revision_input(STYLER_WPF_ADAPTER "wpf-adapter/MacdowsWpfCore.csproj" wpf_project_hash)
string(APPEND managed_hash "${wpf_project_hash}${group_title_hash}${embedded_title_hash}${suppression_hash}${wpf_light_hash}${native_caption_hash}${stock_frame_hash}${ribbon_hash}${image_title_hash}${click_title_hash}")
if(STYLER_WINFORMS_ADAPTER)
    set(forms_profile "[Adapter283]\nName=Windows Forms docked frame, MDI document menu and title ToolStrip\nExistingTitle=1\nRetryBeforeShow=1\nFramework=winforms\nClassPrefix=WindowsForms10.Window.\nModulesAny=clr.dll,coreclr.dll\n")
    if(STYLER_ULTRA_TOOLBARS_DIR)
        add_compile_definitions(STYLER_ULTRA_TOOLBARS=1)
        string(REPLACE "title ToolStrip" "title ToolStrip and UltraWinToolbars floating and Ribbon captions" forms_profile "${forms_profile}")
        set(forms_extra winforms-title/UltraFloatingTitle.cs winforms-title/UltraRibbonTitle.cs)
        foreach(lib Shared Win Win.UltraWinToolbars)
            list(APPEND forms_extra "${STYLER_ULTRA_TOOLBARS_DIR}/Infragistics2.${lib}.v11.1.dll")
        endforeach()
    endif()
    list(APPEND forms_extra winforms-title/FormsLight.cs winforms-title/NotificationTitle.cs winforms-title/NotificationFrame.cs winforms-title/DockedFrame.cs winforms-title/PageHeaderTitle.cs winforms-title/MaterialTitle.cs wpf-native-caption.cs)
    string(APPEND managed_hash "${forms_profile}")
    foreach(name wpf-inline.cpp winforms-mdi.cpp winforms-title/Entry.cs winforms-title/TitleStrip.cs winforms-title/DocumentTitle.cs winforms-title/WinFormsTitle.csproj ${forms_extra})
        styler_revision_input("${name}" part)
        string(APPEND managed_hash "${part}")
    endforeach()
endif()
if(STYLER_WPF_ADAPTER AND CMAKE_SIZEOF_VOID_P EQUAL 8)
    add_subdirectory(research/visual-studio-title)
    set_target_properties(MacdowsVisualStudioTitle PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
endif()
styler_optional_revision_input(STYLER_WINUI3_EXPERIMENT "winui3-inline.cpp" winui3_hash)
if(STYLER_WINUI3_EXPERIMENT)
    styler_revision_input("research/winui3-probe/title-roots.h" winui3_roots_hash)
    styler_revision_input("winui3-titlebar.h" winui3_control_hash)
    styler_revision_input("measured-bridge.cpp" measured_bridge_hash)
    string(APPEND winui3_hash "${measured_bridge_hash}")
    styler_revision_input("winui3-caption-buttons.h" winui3_buttons_hash)
    styler_revision_input("native-caption-access.h" winui3_access_hash)
    foreach(input IN LISTS composed_inputs)
        styler_revision_input("${input}" part)
        string(APPEND winui3_frame_hash "${part}")
    endforeach()
    string(APPEND winui3_hash "${winui3_control_hash}${winui3_buttons_hash}${winui3_access_hash}${winui3_frame_hash}")
    styler_revision_input("winui3-navigation.h" winui3_navigation_hash)
    styler_revision_input("winui3-tab-route.h" winui3_route_hash)
    string(APPEND winui3_hash "${winui3_navigation_hash}${winui3_route_hash}")
    set(winui3_profile "[Adapter266]\nName=WinUI 3 TitleBar and custom title Grid\nExistingTitle=1\nRetryBeforeShow=1\nFramework=winui3\nChildClass=Microsoft.UI.Content.DesktopChildSiteBridge\nRequiredModules=Microsoft.UI.Xaml.dll\n")
    string(APPEND winui3_hash "${winui3_roots_hash}${winui3_profile}")
endif()
if(STYLER_WINUI3_EXPERIMENT)
    styler_revision_input("pe-identity.h" pe_hash)
endif()
styler_revision_input("module-capabilities.h" capabilities_hash)
styler_revision_input("nonclient-frame.h" frame_hash)
styler_revision_input("native-style-view.h" style_view_hash)
styler_revision_input("pe-imports.h" imports_hash)
string(APPEND style_view_hash "${imports_hash}")

styler_revision_input("session.cpp" session_hash)
styler_revision_input("session.h" session_header_hash)
foreach(name inline.cpp framework.cpp remote-call-lifetime.h module-snapshot.h startup-window-role.h caption-geometry.h adapter-window-role.h)
    styler_revision_input("${name}" policy_hash)
    string(APPEND session_header_hash "${policy_hash}")
endforeach()
set(avalonia_hash "${STYLER_AVALONIA_INLINE}")
if(STYLER_AVALONIA_INLINE)
    set(avalonia_profile "[Adapter280]\nName=FluentAvalonia AppWindow original title Grid\nExistingTitle=1\nRetryBeforeShow=1\nFramework=avalonia\nClassPrefix=Avalonia-\nRequiredModules=coreclr.dll,hostfxr.dll\n")
    styler_revision_input("native-caption-access.h" avalonia_access_hash)
    styler_revision_input("native-caption-frame.h" avalonia_frame_hash)
    string(APPEND avalonia_hash "${avalonia_profile}${avalonia_access_hash}${avalonia_frame_hash}")
    foreach(name native.cpp backend.cs bridge.cs Backend.csproj Bridge.csproj CMakeLists.txt)
        styler_revision_input("research/avalonia-adapter/${name}" part)
        string(APPEND avalonia_hash "${part}")
    endforeach()
endif()
string(APPEND session_header_hash "${avalonia_hash}")
# The bootstrap resolves adapters beside its own mapped image. Include shipped
# original-tree backends so a rebuilt package cannot reuse an older bootstrap
# whose directory still contains the previous adapter registry.
styler_revision_input("startup-hook.h" startup_hook_hash)
styler_revision_input("window-rules.h" window_rules_hash)
set(research_features "${STYLER_QT_SAMPLES};${STYLER_WINUI3_EXPERIMENT}${visual_studio_title_revision}")
string(SHA256 revision "${research_features}${startup_hook_hash}${window_rules_hash}${hook_hash}${protocol_hash}${native_caption_proof_hash}${qt_hash}${abi_hash}${owner_watch_hash}${registry_hash}${registry_header_hash}${wpf_hash}${managed_hash}${pe_hash}${capabilities_hash}${frame_hash}${style_view_hash}${session_hash}${session_header_hash}${winui3_hash}")
string(SUBSTRING "${revision}" 0 12 revision)
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(hook_name "MacdowsStyleHook64-${revision}-$<LOWER_CASE:$<CONFIG>>")
else()
    set(hook_name "MacdowsStyleHook32-${revision}-$<LOWER_CASE:$<CONFIG>>")
endif()
# Release and Debug can coexist in a still-running target. Keep the strict
# same-image guard, but never give two different configurations one basename.
set_target_properties(MacdowsStyleHook PROPERTIES OUTPUT_NAME "${hook_name}")
if(STYLER_WPF_ADAPTER)
set(wpf_managed "MacdowsWpfManaged-${revision}.dll")
set(wpf_core_name "MacdowsWpfCore-${revision}")
add_library(MacdowsWpfInline SHARED wpf-inline.cpp)
target_compile_definitions(MacdowsWpfInline PRIVATE STYLER_WPF_MANAGED=L"${wpf_managed}" STYLER_WPF_CORE=L"${wpf_core_name}.dll" STYLER_WPF_CORE_NAME=L"${wpf_core_name}")
set_target_properties(MacdowsWpfInline PROPERTIES OUTPUT_NAME "MacdowsWpfInline-${CMAKE_SIZEOF_VOID_P}-${revision}")
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(framework "$ENV{WINDIR}/Microsoft.NET/Framework64/v4.0.30319")
else()
    set(framework "$ENV{WINDIR}/Microsoft.NET/Framework/v4.0.30319")
endif()
set(managed_dir "${CMAKE_BINARY_DIR}/managed/${revision}")
add_custom_command(OUTPUT "${managed_dir}/${wpf_managed}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${managed_dir}"
    COMMAND "${framework}/csc.exe" /nologo /target:library "/out:${managed_dir}/${wpf_managed}"
        "/reference:${framework}/WPF/PresentationFramework.dll" "/reference:${framework}/WPF/PresentationCore.dll"
        "/reference:${framework}/WPF/UIAutomationProvider.dll" "/reference:${framework}/WPF/UIAutomationTypes.dll"
        "/reference:${framework}/WPF/WindowsBase.dll" /reference:System.Xaml.dll /reference:Accessibility.dll wpf-inline.cs managed-restore.cs wpf-caption-suppression.cs wpf-light.cs wpf-native-caption.cs wpf-stock-frame.cs wpf-ribbon.cs wpf-image-title.cs wpf-click-title.cs wpf-group-title.cs wpf-embedded-title.cs
    DEPENDS wpf-inline.cs managed-restore.cs wpf-caption-suppression.cs wpf-light.cs wpf-native-caption.cs wpf-stock-frame.cs wpf-ribbon.cs wpf-image-title.cs wpf-click-title.cs wpf-group-title.cs wpf-embedded-title.cs WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" VERBATIM)
add_custom_target(WpfManaged DEPENDS "${managed_dir}/${wpf_managed}")
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(wpf_test_platform x64)
else()
    set(wpf_test_platform x86)
endif()
set(frame_test "${managed_dir}/ManagedFramePolicy.exe")
add_custom_command(OUTPUT "${frame_test}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${managed_dir}"
    COMMAND "${framework}/csc.exe" /nologo /target:exe "/platform:${wpf_test_platform}" "/out:${frame_test}"
        /reference:System.Windows.Forms.dll /reference:System.Drawing.dll /reference:Accessibility.dll
        wpf-native-caption.cs research\\installed-platformui\\FramePolicy.cs
    DEPENDS wpf-native-caption.cs research/installed-platformui/FramePolicy.cs
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" VERBATIM)
add_custom_target(ManagedFrameFixture ALL DEPENDS "${frame_test}")
add_test(NAME managed_dwm_frame COMMAND IsolatedDesktopRunner --inactive --timeout-ms 9000
    --startup-desktop "${frame_test}" --dwm)
set(grid_test "${managed_dir}/WpfTitleGridTests.exe")
add_custom_command(OUTPUT "${grid_test}"
    COMMAND "${framework}/csc.exe" /nologo /target:exe "/platform:${wpf_test_platform}" "/out:${grid_test}"
        "/reference:${framework}/WPF/PresentationFramework.dll" "/reference:${framework}/WPF/PresentationCore.dll"
        "/reference:${framework}/WPF/WindowsBase.dll" /reference:System.Xaml.dll
        "/reference:${framework}/WPF/UIAutomationProvider.dll" "/reference:${framework}/WPF/UIAutomationTypes.dll"
        "/reference:${framework}/WPF/System.Windows.Controls.Ribbon.dll" /reference:Accessibility.dll
        "/reference:${managed_dir}/${wpf_managed}" wpf-title-grid-tests.cs wpf-view-title-tests.cs wpf-ribbon-tests.cs wpf-image-title-tests.cs wpf-click-title-tests.cs wpf-group-title-tests.cs
    DEPENDS wpf-title-grid-tests.cs wpf-view-title-tests.cs wpf-ribbon-tests.cs wpf-image-title-tests.cs wpf-click-title-tests.cs wpf-group-title-tests.cs WpfManaged WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" VERBATIM)
add_custom_target(WpfGridFixture ALL DEPENDS "${grid_test}")
add_test(NAME wpf_queued_restore COMMAND IsolatedDesktopRunner --inactive --timeout-ms 10000
    --startup-desktop "${grid_test}" --queued-restore)
set_tests_properties(wpf_queued_restore PROPERTIES TIMEOUT 15)
add_test(NAME wpf_command_handoff COMMAND "${grid_test}" --handoff)
add_test(NAME wpf_title_grid COMMAND "${grid_test}")
add_test(NAME wpf_leading_write COMMAND "${grid_test}" --leading-write)
add_test(NAME wpf_leading_border COMMAND IsolatedDesktopRunner --inactive --timeout-ms 13000
    --startup-desktop "${grid_test}" --leading-border)
add_test(NAME wpf_leading_sized COMMAND IsolatedDesktopRunner --inactive --timeout-ms 13000
    --startup-desktop "${grid_test}" --leading-sized)
add_test(NAME wpf_leading_grid COMMAND IsolatedDesktopRunner --inactive --timeout-ms 13000
    --startup-desktop "${grid_test}" --leading-grid)
add_test(NAME wpf_leading_buttons COMMAND IsolatedDesktopRunner --inactive --timeout-ms 13000
    --startup-desktop "${grid_test}" --leading-buttons)
set_tests_properties(wpf_leading_border wpf_leading_sized wpf_leading_grid wpf_leading_buttons PROPERTIES TIMEOUT 17)
add_test(NAME wpf_mirrored_write COMMAND "${grid_test}" --mirrored-write)
add_test(NAME wpf_mirrored_columns COMMAND "${grid_test}" --mirrored-columns)
add_test(NAME wpf_grid_neighbors COMMAND "${grid_test}" --grid-neighbors)
add_test(NAME wpf_mirrored_parent COMMAND "${grid_test}" --mirrored-parent)
set_tests_properties(wpf_command_handoff wpf_title_grid wpf_mirrored_columns wpf_mirrored_write wpf_leading_write wpf_grid_neighbors wpf_mirrored_parent PROPERTIES TIMEOUT 10)
add_test(NAME wpf_content_template COMMAND IsolatedDesktopRunner --inactive --timeout-ms 10000
    --startup-desktop "${grid_test}" --content-template)
add_test(NAME wpf_pending_slot COMMAND "${grid_test}" --pending-slot)
set_tests_properties(wpf_pending_slot PROPERTIES TIMEOUT 10)
add_test(NAME wpf_group_title COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop "${grid_test}" --group-title)
add_test(NAME wpf_dock_title COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop "${grid_test}" --dock-title)
add_test(NAME wpf_icon_title COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop "${grid_test}" --icon-title)
add_test(NAME wpf_click_title COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop "${grid_test}" --click-title)
add_test(NAME wpf_image_slot COMMAND IsolatedDesktopRunner --inactive --timeout-ms 12000
    --startup-desktop "${grid_test}" --image-slot)
add_test(NAME wpf_image_title COMMAND IsolatedDesktopRunner --inactive --timeout-ms 12000
    --startup-desktop "${grid_test}" --image-title)
add_test(NAME wpf_system_menu_title COMMAND IsolatedDesktopRunner --inactive --timeout-ms 13000
    --startup-desktop "${grid_test}" --system-menu-title)
add_test(NAME wpf_view_title COMMAND IsolatedDesktopRunner --inactive --timeout-ms 13000
    --startup-desktop "${grid_test}" --view)
add_test(NAME wpf_ribbon_title COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop "${grid_test}" --ribbon)
add_test(NAME wpf_ribbon_slot COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop "${grid_test}" --ribbon --slot-cycle)
add_test(NAME wpf_ribbon_dock_top COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop "${grid_test}" --ribbon --dock-top)
add_test(NAME wpf_ribbon_slot_basic COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop "${grid_test}" --ribbon --slot-cycle --basic)
add_test(NAME wpf_ribbon_interrupt COMMAND IsolatedDesktopRunner --inactive --timeout-ms 18000
    --startup-desktop "${grid_test}" --ribbon --interrupt)
foreach(theme basic generic)
    add_test(NAME wpf_ribbon_route_${theme} COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
        --startup-desktop "${grid_test}" --ribbon "--${theme}" --ribbon-route)
    add_test(NAME wpf_ribbon_policy_${theme} COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
        --startup-desktop "${grid_test}" --ribbon "--${theme}" --ribbon-policy)
endforeach()
foreach(theme basic generic menu)
    add_test(NAME wpf_ribbon_${theme} COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
        --startup-desktop "${grid_test}" --ribbon "--${theme}")
endforeach()
add_dependencies(WpfGridFixture IsolatedDesktopRunner)
add_dependencies(MacdowsWpfInline WpfManaged)
add_custom_command(TARGET MacdowsWpfInline POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "${managed_dir}/${wpf_managed}" "$<TARGET_FILE_DIR:MacdowsWpfInline>/${wpf_managed}")
endif()
if(STYLER_FRAMEWORK_RESEARCH AND CMAKE_SIZEOF_VOID_P EQUAL 8)
    add_executable(XamlInlineTarget WIN32 xaml-inline-target.cpp)
    target_link_libraries(XamlInlineTarget PRIVATE windowsapp ole32)
endif()
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    if(STYLER_WINUI3_EXPERIMENT AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/out/winui3-sdk/winrt/Microsoft.UI.Xaml.h")
        target_sources(MacdowsStyleHook PRIVATE measured-bridge.cpp)
        target_compile_definitions(MacdowsStyleHook PRIVATE STYLER_BRIDGE_REGIONS)
        target_include_directories(MacdowsStyleHook PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/out/winui3-sdk")
        add_library(MacdowsWinUI3Inline SHARED winui3-inline.cpp)
        set_property(TARGET MacdowsWinUI3Inline PROPERTY MSVC_RUNTIME_LIBRARY MultiThreadedDLL)
        target_compile_definitions(MacdowsWinUI3Inline PRIVATE _ITERATOR_DEBUG_LEVEL=0)
        target_include_directories(MacdowsWinUI3Inline PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/out/winui3-sdk")
        target_link_libraries(MacdowsWinUI3Inline PRIVATE windowsapp ole32 oleaut32 oleacc comctl32)
        set_target_properties(MacdowsWinUI3Inline PROPERTIES OUTPUT_NAME "MacdowsWinUI3Inline-${revision}")
        add_executable(WinUI3InlineTarget WIN32 research/winui3-probe/target.cpp)
        target_include_directories(WinUI3InlineTarget PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/out/winui3-sdk")
        target_link_libraries(WinUI3InlineTarget PRIVATE windowsapp ole32 comctl32)
    endif()
endif()
if(STYLER_WPF_ADAPTER OR STYLER_AVALONIA_INLINE OR STYLER_WPF_SAMPLES OR STYLER_WINFORMS_ADAPTER)
find_program(DOTNET_EXECUTABLE dotnet REQUIRED)
endif()
if(STYLER_WINFORMS_ADAPTER)
    set(forms_name "MacdowsFormsCore-${revision}")
    set(forms_legacy "MacdowsFormsManaged-${revision}")
    set(forms_dir "${CMAKE_BINARY_DIR}/managed/forms-${revision}")
    function(styler_forms_build target assembly)
        add_custom_command(OUTPUT "${forms_dir}/${assembly}.dll"
            COMMAND "${DOTNET_EXECUTABLE}" build "${CMAKE_CURRENT_SOURCE_DIR}/winforms-title/WinFormsTitle.csproj"
                -f "${target}" -c Release -o "${forms_dir}" "-p:AssemblyName=${assembly}" "-p:UltraToolbarsDir=${STYLER_ULTRA_TOOLBARS_DIR}" --artifacts-path "${forms_dir}/obj/${target}"
            DEPENDS managed-restore.cs winforms-title/Entry.cs winforms-title/TitleStrip.cs winforms-title/DocumentTitle.cs winforms-title/WinFormsTitle.csproj ${forms_extra} VERBATIM)
    endfunction()
    styler_forms_build(net8.0-windows "${forms_name}")
    styler_forms_build(net48 "${forms_legacy}")
    add_custom_target(FormsManaged DEPENDS "${forms_dir}/${forms_name}.dll" "${forms_dir}/${forms_legacy}.dll")
    add_library(MacdowsFormsInline SHARED wpf-inline.cpp winforms-mdi.cpp)
    target_link_libraries(MacdowsFormsInline PRIVATE comctl32 gdi32 user32 oleacc ole32 oleaut32 windowsapp)
    target_compile_definitions(MacdowsFormsInline PRIVATE STYLER_WINFORMS_CORE_NAME=L"${forms_name}" STYLER_WINFORMS_MANAGED=L"${forms_legacy}.dll")
    set_target_properties(MacdowsFormsInline PROPERTIES OUTPUT_NAME "MacdowsFormsInline-${CMAKE_SIZEOF_VOID_P}-${revision}")
    add_dependencies(MacdowsFormsInline FormsManaged)
    add_custom_command(TARGET MacdowsFormsInline POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${forms_dir}/${forms_name}.dll" "${forms_dir}/${forms_legacy}.dll" "$<TARGET_FILE_DIR:MacdowsFormsInline>" VERBATIM)
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        set(forms_arch x64)
    else()
        set(forms_arch x86)
    endif()
    set(forms_fixture "${CMAKE_BINARY_DIR}/forms-fixture")
    add_custom_command(OUTPUT "${forms_fixture}/TitleStripFixture.exe"
        COMMAND "${DOTNET_EXECUTABLE}" build "${CMAKE_CURRENT_SOURCE_DIR}/winforms-title/Fixture.csproj"
            -f net8.0-windows -c Release --arch "${forms_arch}" --no-self-contained -o "${forms_fixture}" --artifacts-path "${forms_fixture}/obj"
        DEPENDS winforms-title/FormsLight.cs winforms-title/TitleStrip.cs winforms-title/Fixture.cs winforms-title/Fixture.csproj VERBATIM)
    set(forms_legacy_fixture "${forms_fixture}/legacy")
    add_custom_command(OUTPUT "${forms_legacy_fixture}/TitleStripFixture.exe"
        COMMAND "${DOTNET_EXECUTABLE}" build "${CMAKE_CURRENT_SOURCE_DIR}/winforms-title/Fixture.csproj"
            -f net48 -c Release "-p:PlatformTarget=${forms_arch}" -o "${forms_legacy_fixture}" --artifacts-path "${forms_legacy_fixture}/obj"
        DEPENDS winforms-title/FormsLight.cs winforms-title/TitleStrip.cs winforms-title/Fixture.cs winforms-title/Fixture.csproj VERBATIM)
    add_custom_target(FormsFixture ALL DEPENDS "${forms_fixture}/TitleStripFixture.exe" "${forms_legacy_fixture}/TitleStripFixture.exe")
    add_test(NAME winforms_legacy_title COMMAND "${forms_legacy_fixture}/TitleStripFixture.exe")
    set_tests_properties(winforms_legacy_title PROPERTIES TIMEOUT 10)
    add_test(NAME winforms_command_title COMMAND "${forms_fixture}/TitleStripFixture.exe")
    set_tests_properties(winforms_command_title PROPERTIES TIMEOUT 10)
    add_test(NAME winforms_faces_core COMMAND IsolatedDesktopRunner --inactive --timeout-ms 10000
        --startup-desktop "${forms_fixture}/TitleStripFixture.exe" --faces)
    add_test(NAME winforms_faces_legacy COMMAND IsolatedDesktopRunner --inactive --timeout-ms 10000
        --startup-desktop "${forms_legacy_fixture}/TitleStripFixture.exe" --faces)
    add_test(NAME winforms_mdi_legacy COMMAND IsolatedDesktopRunner --inactive --timeout-ms 8000
        "${forms_legacy_fixture}/TitleStripFixture.exe" --mdi-check)
    add_test(NAME winforms_mdi_core COMMAND IsolatedDesktopRunner --inactive --timeout-ms 8000
        "${forms_fixture}/TitleStripFixture.exe" --mdi-check)
    add_test(NAME winforms_queued_legacy COMMAND IsolatedDesktopRunner --inactive --timeout-ms 10000
        "${forms_legacy_fixture}/TitleStripFixture.exe" --queued-restore "${forms_dir}/${forms_legacy}.dll")
    add_test(NAME winforms_queued_core COMMAND IsolatedDesktopRunner --inactive --timeout-ms 10000
        "${forms_fixture}/TitleStripFixture.exe" --queued-restore "${forms_dir}/${forms_name}.dll")
    set_tests_properties(winforms_queued_legacy winforms_queued_core PROPERTIES TIMEOUT 15)
    add_test(NAME winforms_expired_legacy COMMAND IsolatedDesktopRunner --inactive --timeout-ms 8000
        "${forms_legacy_fixture}/TitleStripFixture.exe" --expired "${forms_dir}/${forms_legacy}.dll")
    add_test(NAME winforms_expired_core COMMAND IsolatedDesktopRunner --inactive --timeout-ms 8000
        "${forms_fixture}/TitleStripFixture.exe" --expired "${forms_dir}/${forms_name}.dll")
    set_tests_properties(winforms_expired_legacy winforms_expired_core PROPERTIES TIMEOUT 12)
    add_dependencies(FormsFixture FormsManaged)
    add_test(NAME winforms_edge_legacy COMMAND IsolatedDesktopRunner --inactive --timeout-ms 8000
        "${forms_legacy_fixture}/TitleStripFixture.exe" --edge)
    add_test(NAME winforms_edge_core COMMAND IsolatedDesktopRunner --inactive --timeout-ms 8000
        "${forms_fixture}/TitleStripFixture.exe" --edge)
    set_tests_properties(winforms_edge_legacy winforms_edge_core PROPERTIES TIMEOUT 12)
    add_test(NAME winforms_roles_legacy COMMAND IsolatedDesktopRunner --inactive --timeout-ms 8000
        "${forms_legacy_fixture}/TitleStripFixture.exe" --role-change)
    add_test(NAME winforms_roles_core COMMAND IsolatedDesktopRunner --inactive --timeout-ms 8000
        "${forms_fixture}/TitleStripFixture.exe" --role-change)
    add_test(NAME winforms_interrupt_legacy COMMAND IsolatedDesktopRunner --inactive --timeout-ms 12000
        "${forms_legacy_fixture}/TitleStripFixture.exe" --interruptions "${forms_dir}/${forms_legacy}.dll")
    add_test(NAME winforms_interrupt_core COMMAND IsolatedDesktopRunner --inactive --timeout-ms 12000
        "${forms_fixture}/TitleStripFixture.exe" --interruptions "${forms_dir}/${forms_name}.dll")
    set_tests_properties(winforms_interrupt_legacy winforms_interrupt_core PROPERTIES TIMEOUT 16)
    add_test(NAME winforms_transitions_legacy COMMAND IsolatedDesktopRunner --inactive --timeout-ms 8000
        "${forms_legacy_fixture}/TitleStripFixture.exe" --transitions)
    add_test(NAME winforms_transitions_core COMMAND IsolatedDesktopRunner --inactive --timeout-ms 8000
        "${forms_fixture}/TitleStripFixture.exe" --transitions)
    set_tests_properties(winforms_transitions_legacy winforms_transitions_core PROPERTIES TIMEOUT 12)
    add_test(NAME winforms_handoff_legacy COMMAND "${forms_legacy_fixture}/TitleStripFixture.exe" --handoff)
    add_test(NAME winforms_handoff_core COMMAND "${forms_fixture}/TitleStripFixture.exe" --handoff)
    set_tests_properties(winforms_handoff_legacy winforms_handoff_core PROPERTIES TIMEOUT 10)
    set_tests_properties(winforms_mdi_legacy winforms_mdi_core winforms_roles_legacy winforms_roles_core PROPERTIES TIMEOUT 12)
endif()
if(STYLER_AVALONIA_INLINE AND CMAKE_SIZEOF_VOID_P EQUAL 8)
    add_subdirectory(research/avalonia-adapter)
endif()
if(STYLER_WPF_ADAPTER)
add_custom_command(OUTPUT "${managed_dir}/${wpf_core_name}.dll"
    COMMAND ${DOTNET_EXECUTABLE} build "${CMAKE_CURRENT_SOURCE_DIR}/wpf-adapter/MacdowsWpfCore.csproj"
        --configuration Release --output "${managed_dir}" "-p:AssemblyName=${wpf_core_name}"
        "-p:BaseIntermediateOutputPath=${CMAKE_BINARY_DIR}/obj/wpf-adapter/"
    DEPENDS wpf-inline.cs managed-restore.cs wpf-caption-suppression.cs wpf-light.cs wpf-native-caption.cs wpf-stock-frame.cs wpf-ribbon.cs wpf-image-title.cs wpf-click-title.cs wpf-group-title.cs wpf-embedded-title.cs wpf-adapter/MacdowsWpfCore.csproj VERBATIM)
add_custom_target(WpfCoreManaged DEPENDS "${managed_dir}/${wpf_core_name}.dll")
add_dependencies(MacdowsWpfInline WpfCoreManaged)
add_custom_command(TARGET MacdowsWpfInline POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "${managed_dir}/${wpf_core_name}.dll" "$<TARGET_FILE_DIR:MacdowsWpfInline>/${wpf_core_name}.dll")
endif()
if(STYLER_FRAMEWORK_RESEARCH AND STYLER_WPF_ADAPTER)
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(wpf_platform x64)
else()
    set(wpf_platform x86)
endif()
add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/wpf-target/WpfInlineTarget.exe"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/wpf-target"
    COMMAND "${framework}/csc.exe" /nologo /target:winexe "/platform:${wpf_platform}" "/out:${CMAKE_BINARY_DIR}/wpf-target/WpfInlineTarget.exe"
        "/reference:${framework}/WPF/PresentationFramework.dll" "/reference:${framework}/WPF/PresentationCore.dll"
        "/reference:${framework}/WPF/UIAutomationProvider.dll" "/reference:${framework}/WPF/UIAutomationTypes.dll"
        "/reference:${framework}/WPF/WindowsBase.dll" /reference:System.Xaml.dll wpf-inline-target.cs
    DEPENDS wpf-inline-target.cs WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" VERBATIM)
add_custom_target(WpfInlineTarget ALL DEPENDS "${CMAKE_BINARY_DIR}/wpf-target/WpfInlineTarget.exe")
add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/wpf-target-core/WpfInlineCoreTarget.exe"
    COMMAND ${DOTNET_EXECUTABLE} build "${CMAKE_CURRENT_SOURCE_DIR}/wpf-target-core/WpfInlineCoreTarget.csproj"
        --configuration Release --output "${CMAKE_BINARY_DIR}/wpf-target-core"
        "-p:BaseIntermediateOutputPath=${CMAKE_BINARY_DIR}/obj/wpf-target-core/"
    DEPENDS wpf-inline-target.cs wpf-target-core/WpfInlineCoreTarget.csproj VERBATIM)
add_custom_target(WpfInlineCoreTarget ALL DEPENDS "${CMAKE_BINARY_DIR}/wpf-target-core/WpfInlineCoreTarget.exe")
endif()
if(CMAKE_SIZEOF_VOID_P EQUAL 8 AND (STYLER_QT_ADAPTER OR STYLER_QT_SAMPLES))
    if(MSVC AND Qt6_VERSION VERSION_EQUAL "6.11.1")
        add_library(WindowChangerMdi MODULE qt-mdi-plugin.cpp qt-mdi-plugin.json qt-mdi-commands.h qt-mdi-title.h qt-mdi-document.h qt-title-light.h qt-stock-dock.h qt-live-dock.h)
        set_target_properties(WindowChangerMdi PROPERTIES AUTOMOC ON)
        target_sources(WindowChangerMdi PRIVATE qt-inline.cpp)
        target_compile_definitions(WindowChangerMdi PRIVATE STYLER_QT_HOST_PLUGIN=1 _WIN32_WINNT=0x0A00)
        target_link_libraries(WindowChangerMdi PRIVATE Qt6::Widgets comctl32)
        add_dependencies(MacdowsStyleHook WindowChangerMdi)
    endif()
    add_library(MacdowsQtInline SHARED qt-inline.cpp)
    target_link_libraries(MacdowsQtInline PRIVATE Qt6::Widgets comctl32)
    if(MSVC AND Qt6_VERSION VERSION_EQUAL "6.11.1")
        find_package(Qt6 6.11.1 EXACT REQUIRED COMPONENTS WidgetsPrivate)
        target_link_libraries(MacdowsQtInline PRIVATE Qt6::WidgetsPrivate)
        target_compile_definitions(MacdowsQtInline PRIVATE STYLER_QT_LIVE_DOCK)
    endif()
    set_target_properties(MacdowsQtInline PROPERTIES OUTPUT_NAME "MacdowsQtInline64-${revision}")
    find_package(Qt6 REQUIRED COMPONENTS QuickPrivate)
    add_library(MacdowsQtQuickInline SHARED qt-quick-inline.cpp)
    target_link_libraries(MacdowsQtQuickInline PRIVATE Qt6::QuickPrivate comctl32)
    set_target_properties(MacdowsQtQuickInline PROPERTIES AUTOMOC ON OUTPUT_NAME "MacdowsQtQuickInline64-${revision}")
    add_dependencies(MacdowsStyleHook MacdowsQtInline MacdowsQtQuickInline)
    if(STYLER_QT_MINGW_ROOT)
        find_program(TITLE_NINJA ninja HINTS "C:/Qt/Tools/Ninja" REQUIRED)
        if(NOT EXISTS "${STYLER_MINGW_BIN}/g++.exe" OR NOT EXISTS "${STYLER_QT_MINGW_ROOT}/lib/cmake/Qt6/Qt6Config.cmake")
            message(FATAL_ERROR "Set STYLER_MINGW_BIN and STYLER_QT_MINGW_ROOT to a matching x64 toolchain and Qt kit.")
        endif()
        set(gnu_dir "${CMAKE_BINARY_DIR}/qt-variants/mingw")
        set(gnu_widgets "MacdowsQtMinGWInline64-${revision}.dll")
        set(gnu_quick "MacdowsQtQuickMinGWInline64-${revision}.dll")
        add_custom_command(OUTPUT "${gnu_dir}/${gnu_widgets}" "${gnu_dir}/${gnu_quick}"
            COMMAND "${CMAKE_COMMAND}" -E env "PATH=${STYLER_MINGW_BIN};${STYLER_QT_MINGW_ROOT}/bin;$ENV{PATH}"
                "${CMAKE_COMMAND}" -S "${CMAKE_CURRENT_SOURCE_DIR}/qt-variants" -B "${gnu_dir}" -G Ninja
                "-DCMAKE_MAKE_PROGRAM=${TITLE_NINJA}" "-DCMAKE_CXX_COMPILER=${STYLER_MINGW_BIN}/g++.exe"
                "-DCMAKE_PREFIX_PATH=${STYLER_QT_MINGW_ROOT}" "-DTITLE_QT_VERSION=${Qt6_VERSION}"
                "-DTITLE_REVISION=${revision}" -DCMAKE_BUILD_TYPE=Release
            COMMAND "${CMAKE_COMMAND}" -E env "PATH=${STYLER_MINGW_BIN};${STYLER_QT_MINGW_ROOT}/bin;$ENV{PATH}"
                "${CMAKE_COMMAND}" --build "${gnu_dir}" --parallel 2
            DEPENDS qt-variants/CMakeLists.txt qt-inline.cpp qt-quick-inline.cpp qt-title-leases.h ${qt_mdi_inputs} adapter-api.h adapter-owner-watch.h protocol.h VERBATIM)
        add_custom_target(QtMinGWModules DEPENDS "${gnu_dir}/${gnu_widgets}" "${gnu_dir}/${gnu_quick}")
        add_dependencies(MacdowsStyleHook QtMinGWModules)
        add_custom_command(TARGET MacdowsStyleHook POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${gnu_dir}/${gnu_widgets}" "${gnu_dir}/${gnu_quick}" "$<TARGET_FILE_DIR:MacdowsStyleHook>" VERBATIM)
    endif()
    set(widget_versions ${msvc_versions})
    if(qt5_root)
        list(APPEND widget_versions 5.15.2)
        set(qt_root_5.15.2 "${qt5_root}")
    endif()
    foreach(ver IN LISTS widget_versions)
        set(root "${qt_root_${ver}}")
        set(dir "${CMAKE_BINARY_DIR}/qt-variants/msvc-${ver}")
        set(widgets "MacdowsQtInline64-${ver}-${revision}.dll")
        set(quick "MacdowsQtQuickInline64-${ver}-${revision}.dll")
        set(platform_args "")
        if(CMAKE_GENERATOR_PLATFORM)
            list(APPEND platform_args -A "${CMAKE_GENERATOR_PLATFORM}")
        endif()
        set(out "${dir}")
        if(CMAKE_CONFIGURATION_TYPES)
            string(APPEND out "/Release")
        endif()
        set(outputs "${out}/${widgets}")
        set(variant_targets WidgetsTitle)
        if(ver STREQUAL "5.15.2")
            set(kit_dir "-DQt5_DIR=${root}/lib/cmake/Qt5")
            set(kit_config "${root}/lib/cmake/Qt5Core/Qt5CoreConfigVersion.cmake")
            set(qt5_widgets "${widgets}")
            set(qt5_fixture "${out}/WidgetsFixture.exe")
            set(qt5_build "${dir}")
        else()
            set(kit_dir "-DQt6_DIR=${root}/lib/cmake/Qt6")
            set(kit_config "${root}/lib/cmake/Qt6/Qt6ConfigVersionImpl.cmake")
            list(APPEND outputs "${out}/${quick}")
            list(APPEND variant_targets QuickTitle)
            string(APPEND msvc_runtime "${widgets}\n${quick}\n")
        endif()
        add_custom_command(OUTPUT ${outputs}
            COMMAND "${CMAKE_COMMAND}" -S "${CMAKE_CURRENT_SOURCE_DIR}/qt-variants" -B "${dir}"
                -G "${CMAKE_GENERATOR}" ${platform_args} "-DCMAKE_PREFIX_PATH=${root}"
                "${kit_dir}" "-DTITLE_QT_VERSION=${ver}"
                "-DTITLE_REVISION=${revision}" -DCMAKE_BUILD_TYPE=Release
            COMMAND "${CMAKE_COMMAND}" --build "${dir}" --config Release --parallel 2 --target ${variant_targets}
            DEPENDS qt-variants/CMakeLists.txt qt-inline.cpp qt-quick-inline.cpp qt-title-leases.h ${qt_mdi_inputs}
                adapter-api.h adapter-owner-watch.h protocol.h "${kit_config}" VERBATIM)
        add_custom_target(QtMsvc-${ver} DEPENDS ${outputs})
        add_dependencies(MacdowsStyleHook QtMsvc-${ver})
        add_custom_command(TARGET MacdowsStyleHook POST_BUILD COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            ${outputs} "$<TARGET_FILE_DIR:MacdowsStyleHook>" VERBATIM)
    endforeach()
    # Do not load a Qt generic plugin into a different C++ runtime.
    # Build opt-in hosts separately from the controller adapters.
    set(host_plugins)
    function(title_host_kit tag ver kit)
        set(build "${CMAKE_BINARY_DIR}/qt-host/${tag}")
        set(plugin "${build}/Release/WindowChangerMdi.dll")
        set(launcher "${CMAKE_COMMAND}")
        if(tag MATCHES "^mingw-")
            string(REPLACE ";" "\\;" host_env "PATH=${STYLER_MINGW_BIN};${kit}/bin;$ENV{PATH}")
            set(launcher "${CMAKE_COMMAND}" -E env "${host_env}" "${CMAKE_COMMAND}")
            set(options -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_MAKE_PROGRAM=${TITLE_NINJA}" "-DCMAKE_CXX_COMPILER=${STYLER_MINGW_BIN}/g++.exe")
        else()
            set(options -G "${CMAKE_GENERATOR}")
            if(NOT CMAKE_CONFIGURATION_TYPES)
                list(APPEND options -DCMAKE_BUILD_TYPE=Release)
            endif()
            if(CMAKE_GENERATOR_PLATFORM)
                list(APPEND options -A "${CMAKE_GENERATOR_PLATFORM}")
            endif()
        endif()
        add_custom_command(OUTPUT "${plugin}"
            COMMAND ${launcher} -S "${CMAKE_CURRENT_SOURCE_DIR}/qt-host" -B "${build}" ${options}
                "-DCMAKE_PREFIX_PATH=${kit}" "-DHOST_QT_VERSION=${ver}"
            COMMAND ${launcher} --build "${build}" --config Release --parallel 2 --target WindowChangerMdi
            DEPENDS qt-host/CMakeLists.txt qt-mdi-plugin.cpp qt-mdi-plugin.json qt-title-light.h
                    qt-inline.cpp ${composed_inputs} qt-title-leases.h qt-mdi-session.h
                    adapter-api.h adapter-owner-watch.h protocol.h
                    qt-mdi-commands.h qt-mdi-title.h qt-mdi-document.h qt-stock-dock.h VERBATIM)
        set(host_plugins ${host_plugins} "${plugin}" PARENT_SCOPE)
    endfunction()
    if(STYLER_QT_MINGW_ROOT AND Qt6_VERSION VERSION_EQUAL "6.11.1")
        title_host_kit("mingw-${Qt6_VERSION}" "${Qt6_VERSION}" "${STYLER_QT_MINGW_ROOT}")
    endif()
    foreach(ver IN LISTS widget_versions)
        if(ver STREQUAL "5.15.2" OR ver STREQUAL "6.4.1" OR ver STREQUAL "6.8.3" OR ver STREQUAL "6.10.3")
            title_host_kit("msvc-${ver}" "${ver}" "${qt_root_${ver}}")
        endif()
    endforeach()
    add_custom_target(QtHostKits DEPENDS ${host_plugins})
    add_dependencies(MacdowsStyleHook QtHostKits)
    add_executable(QuickNativeDialogTests research/qt-quick-popup/native-dialog.cpp)
    target_link_libraries(QuickNativeDialogTests PRIVATE Qt6::Quick Qt6::Widgets comctl32)
    add_dependencies(QuickNativeDialogTests MacdowsQtQuickInline MacdowsMenuInline IsolatedDesktopRunner)
    add_test(NAME qt_quick_native_dialog COMMAND IsolatedDesktopRunner --inactive --timeout-ms 20000 --startup-desktop
        $<TARGET_FILE:QuickNativeDialogTests> $<TARGET_FILE:MacdowsQtQuickInline> $<TARGET_FILE:MacdowsMenuInline>)
    set_tests_properties(qt_quick_native_dialog PROPERTIES
        ENVIRONMENT "QT_FORCE_STDERR_LOGGING=1;QT_QUICK_BACKEND=software"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(QuickTitleTests qt-quick-title-tests.cpp)
    target_link_libraries(QuickTitleTests PRIVATE Qt6::Quick)
    add_dependencies(QuickTitleTests MacdowsQtQuickInline IsolatedDesktopRunner)
    add_test(NAME qt_quick_title_layout COMMAND IsolatedDesktopRunner --inactive --timeout-ms 15000 --startup-desktop
        $<TARGET_FILE:QuickTitleTests> $<TARGET_FILE:MacdowsQtQuickInline>)
    add_test(NAME qt_quick_owner_change COMMAND IsolatedDesktopRunner --inactive --timeout-ms 10000 --startup-desktop
        $<TARGET_FILE:QuickTitleTests> $<TARGET_FILE:MacdowsQtQuickInline> --owner-change)
    add_test(NAME qt_quick_restore_change COMMAND IsolatedDesktopRunner --inactive --timeout-ms 10000 --startup-desktop
        $<TARGET_FILE:QuickTitleTests> $<TARGET_FILE:MacdowsQtQuickInline> --restore-change)
    add_test(NAME qt_quick_held_modal COMMAND IsolatedDesktopRunner --inactive --timeout-ms 10000 --startup-desktop
        $<TARGET_FILE:QuickTitleTests> $<TARGET_FILE:MacdowsQtQuickInline> --held-modal)
    add_test(NAME qt_quick_held_state COMMAND IsolatedDesktopRunner --inactive --timeout-ms 10000 --startup-desktop
        $<TARGET_FILE:QuickTitleTests> $<TARGET_FILE:MacdowsQtQuickInline> --held-state)
    add_test(NAME qt_quick_silent_flags COMMAND IsolatedDesktopRunner --inactive --timeout-ms 10000 --startup-desktop
        $<TARGET_FILE:QuickTitleTests> $<TARGET_FILE:MacdowsQtQuickInline> --silent-flags)
    add_test(NAME qt_quick_held_permission COMMAND IsolatedDesktopRunner --inactive --timeout-ms 10000 --startup-desktop
        $<TARGET_FILE:QuickTitleTests> $<TARGET_FILE:MacdowsQtQuickInline> --held-permission)
    add_test(NAME qt_quick_held_command COMMAND IsolatedDesktopRunner --inactive --timeout-ms 10000 --startup-desktop
        $<TARGET_FILE:QuickTitleTests> $<TARGET_FILE:MacdowsQtQuickInline> --held-command)
    add_test(NAME qt_quick_retired_strip COMMAND IsolatedDesktopRunner --inactive --timeout-ms 10000 --startup-desktop
        $<TARGET_FILE:QuickTitleTests> $<TARGET_FILE:MacdowsQtQuickInline> --retired-strip)
    add_test(NAME qt_quick_title_page COMMAND IsolatedDesktopRunner --inactive --timeout-ms 13000 --startup-desktop
        $<TARGET_FILE:QuickTitleTests> $<TARGET_FILE:MacdowsQtQuickInline> --title-page)
    add_test(NAME qt_quick_title_commands COMMAND IsolatedDesktopRunner --inactive --timeout-ms 15000 --startup-desktop
        $<TARGET_FILE:QuickTitleTests> $<TARGET_FILE:MacdowsQtQuickInline> --capabilities)
    add_test(NAME qt_quick_title_first_loader COMMAND IsolatedDesktopRunner --inactive --timeout-ms 15000 --startup-desktop
        $<TARGET_FILE:QuickTitleTests> $<TARGET_FILE:MacdowsQtQuickInline> --first-loader)
    add_test(NAME qt_quick_title_anchored COMMAND IsolatedDesktopRunner --inactive --timeout-ms 15000 --startup-desktop
        $<TARGET_FILE:QuickTitleTests> $<TARGET_FILE:MacdowsQtQuickInline> --anchored)
    add_test(NAME qt_quick_title_bindings COMMAND IsolatedDesktopRunner --inactive --timeout-ms 15000 --startup-desktop
        $<TARGET_FILE:QuickTitleTests> $<TARGET_FILE:MacdowsQtQuickInline> --bound)
    add_test(NAME qt_quick_tool_content COMMAND IsolatedDesktopRunner --inactive --timeout-ms 15000 --startup-desktop
        $<TARGET_FILE:QuickTitleTests> $<TARGET_FILE:MacdowsQtQuickInline> --tool-content)
    add_test(NAME qt_quick_popup_skin COMMAND IsolatedDesktopRunner --inactive --timeout-ms 15000 --startup-desktop
        $<TARGET_FILE:QuickTitleTests> $<TARGET_FILE:MacdowsQtQuickInline> --popup-skin)
    add_test(NAME qt_quick_popup_edges COMMAND IsolatedDesktopRunner --inactive --timeout-ms 15000 --startup-desktop
        $<TARGET_FILE:QuickTitleTests> $<TARGET_FILE:MacdowsQtQuickInline> --popup-edges)
    add_test(NAME qt_quick_loader_edges COMMAND IsolatedDesktopRunner --inactive --timeout-ms 15000 --startup-desktop
        $<TARGET_FILE:QuickTitleTests> $<TARGET_FILE:MacdowsQtQuickInline> --loader-edges)
    add_test(NAME qt_quick_loader_input COMMAND IsolatedDesktopRunner --inactive --timeout-ms 15000 --startup-desktop
        $<TARGET_FILE:QuickTitleTests> $<TARGET_FILE:MacdowsQtQuickInline> --loader-input)
    set_tests_properties(qt_quick_silent_flags qt_quick_loader_input qt_quick_restore_change qt_quick_owner_change qt_quick_held_modal qt_quick_held_state qt_quick_held_command qt_quick_held_permission qt_quick_popup_edges qt_quick_loader_edges qt_quick_title_layout qt_quick_retired_strip qt_quick_title_page qt_quick_title_commands qt_quick_title_bindings qt_quick_title_anchored qt_quick_title_first_loader qt_quick_tool_content qt_quick_popup_skin
        PROPERTIES ENVIRONMENT "QT_FORCE_STDERR_LOGGING=1"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
endif()

add_executable(RemoteCallLifetimeTests remote-call-lifetime-tests.cpp)
add_test(NAME remote_call_argument_lifetime COMMAND RemoteCallLifetimeTests)
set_tests_properties(remote_call_argument_lifetime PROPERTIES TIMEOUT 15)

add_executable(ModuleSnapshotTests module-snapshot-tests.cpp)
add_test(NAME remote_module_snapshot_deadline COMMAND ModuleSnapshotTests)
set_tests_properties(remote_module_snapshot_deadline PROPERTIES TIMEOUT 15)
add_subdirectory(startup-bridge)
add_library(styler_session STATIC session.cpp architecture.cpp)
add_executable(WindowEligibilityTests window-eligibility-tests.cpp)
target_link_libraries(WindowEligibilityTests PRIVATE styler_session)
add_test(NAME generic_window_eligibility COMMAND WindowEligibilityTests)
set_tests_properties(generic_window_eligibility PROPERTIES TIMEOUT 15 RUN_SERIAL TRUE)
add_executable(SlotImageTests tests/slot-image-tests.cpp app.manifest)
target_link_libraries(SlotImageTests PRIVATE user32 gdi32)
add_test(NAME caption_slot_image COMMAND IsolatedDesktopRunner --inactive --timeout-ms 15000
         --startup-desktop $<TARGET_FILE:SlotImageTests>)
add_executable(OuterTitleTests tests/outer-title-tests.cpp)
target_link_libraries(OuterTitleTests PRIVATE user32 gdi32 dwmapi)
add_test(NAME outer_title_frame COMMAND IsolatedDesktopRunner --inactive --timeout-ms 25000
         --startup-desktop $<TARGET_FILE:OuterTitleTests>)
add_executable(MeasuredGeometryTests tests/measured-geometry-tests.cpp)
target_link_libraries(MeasuredGeometryTests PRIVATE user32)
add_test(NAME measured_caption_geometry COMMAND MeasuredGeometryTests)
add_executable(MeasuredPendingTests tests/measured-pending-tests.cpp)
target_link_libraries(MeasuredPendingTests PRIVATE user32 gdi32 comctl32 advapi32 dwmapi oleacc ole32 oleaut32 windowsapp)
add_test(NAME measured_caption_pending COMMAND MeasuredPendingTests)
add_test(NAME measured_caption_peer COMMAND IsolatedDesktopRunner --inactive --timeout-ms 9000
         --startup-desktop $<TARGET_FILE:MeasuredPendingTests> --peer)
add_test(NAME measured_caption_dispatchers COMMAND IsolatedDesktopRunner --inactive --timeout-ms 9000
         --startup-desktop $<TARGET_FILE:MeasuredPendingTests> --dispatchers)
add_test(NAME measured_caption_cold COMMAND IsolatedDesktopRunner --inactive --timeout-ms 12000
         --startup-desktop $<TARGET_FILE:MeasuredPendingTests> --compact-cold)
set_tests_properties(measured_caption_peer measured_caption_dispatchers measured_caption_cold PROPERTIES TIMEOUT 15 RUN_SERIAL TRUE)
add_test(NAME measured_caption_owned COMMAND IsolatedDesktopRunner --inactive --timeout-ms 9000
         --startup-desktop $<TARGET_FILE:MeasuredPendingTests> --owned)
set_tests_properties(measured_caption_owned PROPERTIES TIMEOUT 15 RUN_SERIAL TRUE)
set_tests_properties(measured_caption_pending PROPERTIES TIMEOUT 25 RUN_SERIAL TRUE)
target_link_libraries(styler_session PUBLIC adapter_registry comctl32 advapi32 dwmapi shell32 ole32)
add_dependencies(styler_session StartupBridge)
add_executable(StartupBridgeStyleTests startup-bridge-style-tests.cpp)
target_link_libraries(StartupBridgeStyleTests PRIVATE user32 dwmapi advapi32)
add_dependencies(StartupBridgeStyleTests StartupBridge MacdowsStyleHook)
add_executable(LocalThreadStartupTests local-thread-startup-tests.cpp)
target_link_libraries(LocalThreadStartupTests PRIVATE user32 dwmapi advapi32)
add_dependencies(LocalThreadStartupTests StartupBridge MacdowsStyleHook)
# Manual, private-desktop feasibility experiment. Not built, packaged or run by default.
add_library(StartupRouteProbe SHARED EXCLUDE_FROM_ALL startup-bridge/route-probe.cpp)
target_link_libraries(StartupRouteProbe PRIVATE user32)
# A separate, CRT-free origin tests whether dependency loading explains error 126.
set_target_properties(StartupRouteProbe PROPERTIES OUTPUT_NAME StartupRouteProbeNoCrt)
if(MSVC)
    target_compile_options(StartupRouteProbe PRIVATE /GS- /Zl)
    target_link_options(StartupRouteProbe PRIVATE /NODEFAULTLIB)
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        target_link_options(StartupRouteProbe PRIVATE /ENTRY:DllMain)
    else()
        target_link_options(StartupRouteProbe PRIVATE /ENTRY:DllMain@12)
    endif()
endif()
add_executable(StartupRouteProbeTests EXCLUDE_FROM_ALL startup-route-probe-tests.cpp)
target_link_libraries(StartupRouteProbeTests PRIVATE user32)
add_dependencies(StartupRouteProbeTests StartupRouteProbe)
add_library(LocalStartupExperiment SHARED startup-bridge/local-bootstrap.cpp)
add_library(startup_experiment_minhook STATIC third_party/minhook/src/buffer.c third_party/minhook/src/hook.c third_party/minhook/src/trampoline.c)
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    target_sources(startup_experiment_minhook PRIVATE third_party/minhook/src/hde/hde64.c)
else()
    target_sources(startup_experiment_minhook PRIVATE third_party/minhook/src/hde/hde32.c)
endif()
target_link_libraries(LocalStartupExperiment PRIVATE user32 startup_experiment_minhook)
add_executable(StartupRegionAttributionTests startup-region-attribution-tests.cpp)
target_link_libraries(StartupRegionAttributionTests PRIVATE user32 gdi32 dwmapi)
add_test(NAME startup_region_attribution_transitions COMMAND StartupRegionAttributionTests)
set_tests_properties(startup_region_attribution_transitions PROPERTIES TIMEOUT 15 RUN_SERIAL TRUE)
add_executable(StartupApiEntryTests startup-api-entry-tests.cpp)
target_link_libraries(StartupApiEntryTests PRIVATE user32 startup_experiment_minhook)
add_test(NAME startup_api_prepares_before_display COMMAND StartupApiEntryTests)
set_tests_properties(startup_api_prepares_before_display PROPERTIES TIMEOUT 15 RUN_SERIAL TRUE)
# Manual capture environment; never switches desktops during a normal CTest run.
add_executable(IsolatedDesktopRunner isolated-desktop-runner.cpp)
add_executable(Win32WizardDialogProbe EXCLUDE_FROM_ALL research/win32-menu/PageWizard.cpp)
target_link_libraries(Win32WizardDialogProbe PRIVATE comctl32)
add_executable(Win32BlankChartProbe EXCLUDE_FROM_ALL research/win32-menu/BlankChart.cpp)
target_link_libraries(Win32BlankChartProbe PRIVATE ole32 uuid)
add_executable(Win32CommonDialogProbe EXCLUDE_FROM_ALL research/win32-menu/CommonDialogs.cpp)
target_link_libraries(Win32CommonDialogProbe PRIVATE comctl32 ole32 shell32 uuid)
add_executable(OwnedSheetCheck EXCLUDE_FROM_ALL research/win32-menu/owned-sheet.cpp)
target_link_libraries(OwnedSheetCheck PRIVATE comctl32 dwmapi)
add_dependencies(OwnedSheetCheck MacdowsMenuInline IsolatedDesktopRunner)
add_test(NAME owned_common_tab_sheet COMMAND IsolatedDesktopRunner --inactive --timeout-ms 13000
    --startup-desktop $<TARGET_FILE:OwnedSheetCheck> $<TARGET_FILE:MacdowsMenuInline>)
add_test(NAME fixed_client_edge_dialog COMMAND IsolatedDesktopRunner --inactive --timeout-ms 13000
    --startup-desktop $<TARGET_FILE:OwnedSheetCheck> $<TARGET_FILE:MacdowsMenuInline> --client-edge)
add_executable(Win32MenuFrameTests research/win32-menu/MenuFrame.cpp)
add_dependencies(Win32MenuFrameTests MacdowsMenuInline IsolatedDesktopRunner)
include(WindowChangerDwm.cmake)
windowchanger_route_dwm(Win32MenuFrameTests)
if(MSVC)
    get_filename_component(compiler_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
    if(EXISTS "${compiler_bin}/../../../atlmfc/include/atlhost.h")
        set(STYLER_WTL_INCLUDE "" CACHE PATH "Optional WTL Include directory for indirect dialog tests")
        if(EXISTS "${STYLER_WTL_INCLUDE}/atldlgs.h")
            add_executable(Win32IndirectFormTests research/win32-menu/MenuFrame.cpp)
            add_dependencies(Win32IndirectFormTests MacdowsMenuInline IsolatedDesktopRunner)
            target_include_directories(Win32IndirectFormTests SYSTEM PRIVATE "${STYLER_WTL_INCLUDE}")
            target_compile_definitions(Win32IndirectFormTests PRIVATE STYLER_TEST_WTL)
            # WTL 9.1 headers rely on delayed template parsing.
            set_property(TARGET Win32IndirectFormTests PROPERTY CXX_STANDARD 17)
            target_compile_options(Win32IndirectFormTests PRIVATE /permissive)
            target_link_libraries(Win32IndirectFormTests PRIVATE comctl32 ole32 oleaut32 uuid)
            add_test(NAME win32_wtl_indirect_dialog COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
                --startup-desktop $<TARGET_FILE:Win32IndirectFormTests> $<TARGET_FILE:MacdowsMenuInline> --wtl-dialog)
        endif()
        target_compile_definitions(Win32MenuFrameTests PRIVATE STYLER_TEST_ATL_AX)
        target_link_libraries(Win32MenuFrameTests PRIVATE ole32 oleaut32 uuid)
        add_test(NAME win32_atl_activex_frame COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
            --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --atl-ax)
    endif()
endif()
add_test(NAME win32_panel_options COMMAND IsolatedDesktopRunner --inactive --timeout-ms 20000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --panel-options)
add_test(NAME win32_modal_body COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --modal-body)
add_test(NAME win32_topic_frame COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --topic-frame)
add_test(NAME win32_paired_view COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --paired-view)
add_test(NAME win32_tabbed_report COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --tabbed-report)
add_test(NAME win32_tree_report_frame COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --tree-report)
add_test(NAME win32_shell_styles COMMAND IsolatedDesktopRunner --inactive --timeout-ms 12000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --shell-styles)
add_test(NAME win32_directui_transfer COMMAND IsolatedDesktopRunner --inactive --timeout-ms 12000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --directui-transfer)
add_test(NAME win32_directui_navigation COMMAND IsolatedDesktopRunner --inactive --timeout-ms 12000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --directui-navigation)
add_test(NAME win32_directui_report_frame COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --directui-report)
add_test(NAME win32_standalone_dialog_form COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --dialog-form)
add_test(NAME win32_atl_split_workspace COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --atl-workspace)
add_test(NAME win32_atl_list_frame COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --atl-list)
add_test(NAME win32_list_panes_frame COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --list-panes)
add_test(NAME win32_net_dialog COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --net-dialog)
add_test(NAME win32_mfc_owned_page COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --mfc-owned-page)
add_test(NAME win32_directui_wizard COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --directui-wizard)
add_test(NAME win32_directui_sizing_wizard COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --directui-sizing-wizard)
add_test(NAME win32_directui_min_wizard COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --directui-min-wizard)
add_test(NAME win32_directui_tree_form COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --directui-tree-form)
add_test(NAME win32_directui_scroll_wizard COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --directui-scroll-wizard)
add_test(NAME win32_composition_site COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --composition-site)
add_test(NAME win32_composition_island COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --composition-island)
add_test(NAME win32_wizard_rim COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --wizard-rim)
add_test(NAME win32_wizard_rim_unaware COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --wizard-rim-unaware)
add_test(NAME win32_paired_page_body COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --paired-page-body)
add_test(NAME win32_reserved_frame COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --reserved-frame)
add_test(NAME win32_menu_frame COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline>)
add_test(NAME win32_native_fields COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --native-fields)
add_test(NAME win32_vcl_system_frame COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --vcl)
add_test(NAME win32_vcl_unaware_frame COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --vcl-unaware)
add_test(NAME win32_static_qt_dialog COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --static-qt)
add_test(NAME win32_log_views COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --log-views)
add_test(NAME win32_editor_frame COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --editor)
add_test(NAME win32_slider_panel COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --slider-panel)
add_test(NAME win32_keypad_frame COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --keypad)
add_test(NAME win32_dialog_pages COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --dialog-pages)
add_test(NAME win32_surface_frame COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --surface)
add_test(NAME win32_preview_frame COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --preview)
add_test(NAME win32_scroll_text_frame COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --scroll-text)
add_test(NAME win32_command_bar_frame COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --command-bars)
add_test(NAME win32_xui_system_frame COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MenuFrameTests> $<TARGET_FILE:MacdowsMenuInline> --xui)
add_executable(Win32MdiRuntimeTests research/win32-mdi/runtime.cpp)
target_link_libraries(Win32MdiRuntimeTests PRIVATE comctl32)
add_dependencies(Win32MdiRuntimeTests MacdowsMdiInline IsolatedDesktopRunner)
add_test(NAME win32_mdi_runtime COMMAND IsolatedDesktopRunner --inactive --timeout-ms 12000
    --startup-desktop $<TARGET_FILE:Win32MdiRuntimeTests> $<TARGET_FILE:MacdowsMdiInline>
    "${CMAKE_CURRENT_BINARY_DIR}/win32-mdi-runtime-$<CONFIG>.log")
add_executable(Win32MdiTitleTests research/win32-mdi/target.cpp)
target_link_libraries(Win32MdiTitleTests PRIVATE comctl32)
add_dependencies(Win32MdiTitleTests IsolatedDesktopRunner)
add_test(NAME win32_mdi_merged_menu COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MdiTitleTests> "${CMAKE_CURRENT_BINARY_DIR}/win32-mdi-$<CONFIG>.log")
add_executable(Win32MdiAnsiTests research/win32-mdi/target.cpp)
target_link_libraries(Win32MdiAnsiTests PRIVATE comctl32)
add_dependencies(Win32MdiAnsiTests IsolatedDesktopRunner)
add_test(NAME win32_mdi_ansi_menu COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
    --startup-desktop $<TARGET_FILE:Win32MdiAnsiTests> "${CMAKE_CURRENT_BINARY_DIR}/win32-mdi-ansi-$<CONFIG>.log")
target_compile_definitions(Win32MdiAnsiTests PRIVATE STYLER_MDI_ANSI)
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    if(TARGET MacdowsWinUI3Inline)
        add_library(WinUI3CaptionChildSuite SHARED winui3-caption-child-tests.cpp)
        target_link_libraries(WinUI3CaptionChildSuite PRIVATE windowsapp comctl32)
        add_executable(WinUI3CaptionChildTests tests/controller/winui3-caption-main.cpp)
        target_link_libraries(WinUI3CaptionChildTests PRIVATE WinUI3CaptionChildSuite)
        add_dependencies(WinUI3CaptionChildTests IsolatedDesktopRunner)
        add_test(NAME winui3_caption_child COMMAND IsolatedDesktopRunner --inactive --timeout-ms 7500
            --startup-desktop $<TARGET_FILE:WinUI3CaptionChildTests>)
        add_test(NAME winui3_caption_local_create COMMAND IsolatedDesktopRunner --inactive --timeout-ms 7500
            --startup-desktop $<TARGET_FILE:WinUI3CaptionChildTests> --local-create)
    endif()
    add_executable(Win32IslandFrameProbe EXCLUDE_FROM_ALL research/xaml-probe/NativeFrame.cpp)
    target_link_libraries(Win32IslandFrameProbe PRIVATE windowsapp ole32 uxtheme)
    add_executable(IslandTitleCheck island-title-check.cpp)
    target_link_libraries(IslandTitleCheck PRIVATE windowsapp ole32 comctl32 oleacc oleaut32)
    foreach(role desktop desktop-owned tab-strip inner-lights frame-presenter frame-presenter-owned frame-permission frame-permission-owned core-presenter core-presenter-page core-session core-session-page core-session-frame core-inset core-inset-secondary core-inset-conflict core-inset-pane core-inset-direct frame-band frame-band-owned core-command core-command-owned core-disabled-command core-compact core-compact-owned core-compact-commands core-compact-layers)
        add_test(NAME island_title_${role} COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
            --startup-desktop $<TARGET_FILE:IslandTitleCheck> --${role})
    endforeach()
    add_dependencies(IslandTitleCheck IsolatedDesktopRunner)
    add_test(NAME island_title_native_drag COMMAND IsolatedDesktopRunner --inactive --timeout-ms 18000
        --startup-desktop $<TARGET_FILE:IslandTitleCheck> --native-drag
        "${CMAKE_CURRENT_SOURCE_DIR}/research/xaml-probe/drag-presenter.xaml")
    if(island_profile)
        foreach(layout back back-grid back-pane back-direct)
            string(REPLACE "-" "_" test_layout "${layout}")
            add_test(NAME island_title_discover_${test_layout} COMMAND IsolatedDesktopRunner --inactive --timeout-ms 16000
                --startup-desktop $<TARGET_FILE:IslandTitleCheck> --discover-${layout} $<TARGET_FILE:MacdowsIslandInline>)
        endforeach()
        foreach(scenario refresh bridge inner)
            add_test(NAME island_title_native_${scenario} COMMAND IsolatedDesktopRunner --inactive --timeout-ms 18000
                --startup-desktop $<TARGET_FILE:IslandTitleCheck> --native-${scenario}
                "${CMAKE_CURRENT_SOURCE_DIR}/research/xaml-probe/drag-presenter.xaml" $<TARGET_FILE:MacdowsIslandInline>)
        endforeach()
        add_test(NAME island_title_command_band COMMAND IsolatedDesktopRunner --inactive --timeout-ms 18000
            --startup-desktop $<TARGET_FILE:IslandTitleCheck> --command-band $<TARGET_FILE:MacdowsIslandInline>)
        add_test(NAME island_title_filter_commands COMMAND IsolatedDesktopRunner --inactive --timeout-ms 18000
            --startup-desktop $<TARGET_FILE:IslandTitleCheck> --filter-commands $<TARGET_FILE:MacdowsIslandInline>)
        add_test(NAME island_title_filter_root COMMAND IsolatedDesktopRunner --inactive --timeout-ms 18000
            --startup-desktop $<TARGET_FILE:IslandTitleCheck> --filter-root $<TARGET_FILE:MacdowsIslandInline>)
        add_test(NAME island_title_filter_content COMMAND IsolatedDesktopRunner --inactive --timeout-ms 18000
            --startup-desktop $<TARGET_FILE:IslandTitleCheck> --filter-content $<TARGET_FILE:MacdowsIslandInline>)
        add_test(NAME island_title_filter_joint COMMAND IsolatedDesktopRunner --inactive --timeout-ms 18000
            --startup-desktop $<TARGET_FILE:IslandTitleCheck> --filter-joint $<TARGET_FILE:MacdowsIslandInline>)
        add_test(NAME island_title_filter_source COMMAND IsolatedDesktopRunner --inactive --timeout-ms 18000
            --startup-desktop $<TARGET_FILE:IslandTitleCheck> --filter-source $<TARGET_FILE:MacdowsIslandInline>)
        add_test(NAME island_title_filter COMMAND IsolatedDesktopRunner --inactive --timeout-ms 18000
            --startup-desktop $<TARGET_FILE:IslandTitleCheck> --filter-band $<TARGET_FILE:MacdowsIslandInline>)
    endif()
    add_test(NAME island_title_commands COMMAND IsolatedDesktopRunner --inactive --timeout-ms 12000
        --startup-desktop $<TARGET_FILE:IslandTitleCheck>)
    add_test(NAME island_title_pending_command COMMAND IsolatedDesktopRunner --inactive --timeout-ms 12000
        --startup-desktop $<TARGET_FILE:IslandTitleCheck> --pending-command)
    add_test(NAME island_title_mode_return COMMAND IsolatedDesktopRunner --inactive --timeout-ms 12000
        --startup-desktop $<TARGET_FILE:IslandTitleCheck> --mode-return)
    add_test(NAME island_title_navigation COMMAND IsolatedDesktopRunner --inactive --timeout-ms 12000
        --startup-desktop $<TARGET_FILE:IslandTitleCheck> --navigation)
    add_test(NAME island_title_page_icon COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
        --startup-desktop $<TARGET_FILE:IslandTitleCheck> --page-icon-title)
    add_test(NAME island_title_icon_text COMMAND IsolatedDesktopRunner --inactive --timeout-ms 13000
        --startup-desktop $<TARGET_FILE:IslandTitleCheck> --icon-title)
    add_test(NAME island_title_form COMMAND IsolatedDesktopRunner --inactive --timeout-ms 13000
        --startup-desktop $<TARGET_FILE:IslandTitleCheck> --form-title)
    add_test(NAME island_title_page COMMAND IsolatedDesktopRunner --inactive --timeout-ms 13500
        --startup-desktop $<TARGET_FILE:IslandTitleCheck> --page-title)
    add_test(NAME island_title_page_owned COMMAND IsolatedDesktopRunner --inactive --timeout-ms 13500
        --startup-desktop $<TARGET_FILE:IslandTitleCheck> --page-owned)
    add_test(NAME island_title_gripper COMMAND IsolatedDesktopRunner --inactive --timeout-ms 13500
        --startup-desktop $<TARGET_FILE:IslandTitleCheck> --gripper-title)
    add_test(NAME island_title_gripper_owned COMMAND IsolatedDesktopRunner --inactive --timeout-ms 13500
        --startup-desktop $<TARGET_FILE:IslandTitleCheck> --gripper-owned)
    add_test(NAME island_title_floating COMMAND IsolatedDesktopRunner --inactive --timeout-ms 13500
        --startup-desktop $<TARGET_FILE:IslandTitleCheck> --floating-title)
    add_test(NAME island_title_floating_owned COMMAND IsolatedDesktopRunner --inactive --timeout-ms 13500
        --startup-desktop $<TARGET_FILE:IslandTitleCheck> --floating-owned)
    add_test(NAME island_title_insets COMMAND IsolatedDesktopRunner --inactive --timeout-ms 13000
        --startup-desktop $<TARGET_FILE:IslandTitleCheck> --inset-title)
    add_test(NAME island_title_rows COMMAND IsolatedDesktopRunner --inactive --timeout-ms 12000
        --startup-desktop $<TARGET_FILE:IslandTitleCheck> --row-change)
endif()
target_link_libraries(IsolatedDesktopRunner PRIVATE user32)

add_executable(CaptionHostTests caption-host-tests.cpp app.manifest)
target_link_libraries(CaptionHostTests PRIVATE dwmapi user32 WindowCaptionHost)
add_dependencies(CaptionHostTests IsolatedDesktopRunner)
add_test(NAME native_caption_host_zoom COMMAND IsolatedDesktopRunner --inactive --timeout-ms 12000
    --startup-desktop $<TARGET_FILE:CaptionHostTests>)

if(MSVC)
    foreach(mode source link)
        set(sample DwmFirstLayout_${mode})
        add_executable(${sample} tests/dwm-first-layout.cpp app.manifest)
        if(mode STREQUAL "source")
            windowchanger_route_dwm(${sample})
        else()
            windowchanger_link_dwm(${sample} WindowCaptionHost)
        endif()
        add_dependencies(${sample} IsolatedDesktopRunner)
        add_test(NAME native_dwm_first_layout_${mode} COMMAND IsolatedDesktopRunner --inactive --timeout-ms 12000
            --startup-desktop $<TARGET_FILE:${sample}>)
    endforeach()
    add_library(DwmLinkClient STATIC tests/dwm-link-client.c)
    # A separate toolkit DLL resolves DWM imports independently of its EXE.
    add_library(DwmLinkToolkit SHARED tests/dwm-link-client.c)
    target_compile_definitions(DwmLinkToolkit PRIVATE WINDOWCHANGER_TOOLKIT_TEST)
    windowchanger_link_dwm(DwmLinkToolkit WindowCaptionHost)
    add_executable(DwmLinkTests tests/dwm-link-tests.cpp app.manifest)
    target_link_libraries(DwmLinkTests PRIVATE DwmLinkClient DwmLinkToolkit user32)
    windowchanger_link_dwm(DwmLinkTests WindowCaptionHost)
    add_dependencies(DwmLinkTests IsolatedDesktopRunner)
    add_test(NAME native_dwm_link COMMAND IsolatedDesktopRunner --inactive --timeout-ms 12000
        --startup-desktop $<TARGET_FILE:DwmLinkTests>)
endif()

add_executable(NativeStyleErrorTests native-style-error-tests.cpp)
target_link_libraries(NativeStyleErrorTests PRIVATE user32 dwmapi comctl32)
add_test(NAME native_style_api_error_contract COMMAND NativeStyleErrorTests)
set_tests_properties(native_style_api_error_contract PROPERTIES TIMEOUT 15)

add_executable(NativeMenuLightTests research/win32-menu/menu-light-paint.cpp)
target_link_libraries(NativeMenuLightTests PRIVATE user32 gdi32 comctl32)
add_test(NAME native_menu_light_paint COMMAND NativeMenuLightTests)
add_dependencies(NativeMenuLightTests IsolatedDesktopRunner)
add_test(NAME native_toolbar_light_layout COMMAND IsolatedDesktopRunner --inactive --timeout-ms 15000
    --startup-desktop $<TARGET_FILE:NativeMenuLightTests> --toolbar)

add_executable(StartupCaptionSignatureTests startup-caption-signature-tests.cpp)
target_link_libraries(StartupCaptionSignatureTests PRIVATE user32 gdi32 d3d11 dxgi dwmapi)
add_test(NAME startup_caption_spatial_proof COMMAND StartupCaptionSignatureTests)
add_test(NAME startup_background_spatial_proof COMMAND StartupCaptionSignatureTests --background-proof)
set_tests_properties(startup_background_spatial_proof PROPERTIES RUN_SERIAL TRUE TIMEOUT 15)

add_executable(CompositionTypeFixture composition-type-fixture.cpp)
target_link_libraries(CompositionTypeFixture PRIVATE user32 gdi32 d3d11 dxgi dcomp)
add_subdirectory(research/views-probe)
set_target_properties(ViewsCaptionProbe PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
add_executable(TitleCapabilityProbe title-capability-probe.cpp)
 target_link_libraries(TitleCapabilityProbe PRIVATE user32 gdi32 ole32 oleaut32 uiautomationcore)
add_executable(ExternalLocalStartupTests external-local-startup-tests.cpp)
target_link_libraries(ExternalLocalStartupTests PRIVATE user32 dwmapi advapi32 d3d11 dxgi)
add_dependencies(ExternalLocalStartupTests LocalStartupExperiment LocalThreadStartupTests StartupBridge MacdowsStyleHook CompositionTypeFixture TitleCapabilityProbe)
if(MSVC)
    add_executable(LocalThreadDelayedStartupTarget local-thread-startup-tests.cpp)
    target_link_libraries(LocalThreadDelayedStartupTarget PRIVATE user32 delayimp)
    target_link_options(LocalThreadDelayedStartupTarget PRIVATE /DELAYLOAD:user32.dll /DELAYLOAD:gdi32.dll)
    add_dependencies(LocalThreadDelayedStartupTarget StartupBridge MacdowsStyleHook)
    add_dependencies(ExternalLocalStartupTests LocalThreadDelayedStartupTarget)
endif()
add_executable(LocalBootstrapLifecycleTests local-bootstrap-lifecycle-tests.cpp)
target_link_libraries(LocalBootstrapLifecycleTests PRIVATE user32 advapi32)
add_dependencies(LocalBootstrapLifecycleTests LocalStartupExperiment StartupBridge MacdowsStyleHook)
add_test(NAME local_bootstrap_endpoint_lifetime COMMAND LocalBootstrapLifecycleTests $<TARGET_FILE:LocalStartupExperiment> $<TARGET_FILE:StartupBridge> $<TARGET_FILE:MacdowsStyleHook>)
set_tests_properties(local_bootstrap_endpoint_lifetime PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE)
add_test(NAME local_api_endpoint_lifetime COMMAND LocalBootstrapLifecycleTests $<TARGET_FILE:LocalStartupExperiment> $<TARGET_FILE:StartupBridge> $<TARGET_FILE:MacdowsStyleHook> --api)
set_tests_properties(local_api_endpoint_lifetime PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE)
target_compile_definitions(styler_session PRIVATE STYLER_STARTUP_BRIDGE_NAME=L"$<TARGET_FILE_NAME:StartupBridge>")
target_compile_definitions(styler_session PRIVATE STYLER_HOOK_NAME=L"${hook_name}.dll")
add_executable(StartupStationProbeTests EXCLUDE_FROM_ALL startup-station-probe-tests.cpp)
target_link_libraries(StartupStationProbeTests PRIVATE user32 advapi32)

add_executable(StartupOriginSessionTests EXCLUDE_FROM_ALL startup-origin-session-tests.cpp)
target_link_libraries(StartupOriginSessionTests PRIVATE styler_session d3d11 dxgi)
target_compile_definitions(StartupOriginSessionTests PRIVATE STYLER_TEST_HOOK_NAME=L"$<TARGET_FILE_NAME:MacdowsStyleHook>")
add_dependencies(StartupOriginSessionTests LocalThreadStartupTests StartupBridge MacdowsStyleHook)
add_executable(StartupSessionIsolationTests startup-session-isolation-tests.cpp)
target_link_libraries(StartupSessionIsolationTests PRIVATE styler_session)
add_test(NAME startup_session_policy_isolation COMMAND StartupSessionIsolationTests)
set_tests_properties(startup_session_policy_isolation PROPERTIES TIMEOUT 15)

add_library(styler_visual STATIC visual.cpp host-client.cpp inline.cpp framework.cpp)
target_link_libraries(styler_visual PUBLIC adapter_registry styler_session dwmapi ole32 oleaut32 uiautomationcore)
add_executable(StartupCoverageContractTests startup-coverage-contract-tests.cpp)
target_link_libraries(StartupCoverageContractTests PRIVATE styler_visual)
add_test(NAME startup_coverage_requires_target_evidence COMMAND StartupCoverageContractTests)
set_tests_properties(startup_coverage_requires_target_evidence PROPERTIES TIMEOUT 15 RUN_SERIAL TRUE)
add_executable(WindowStyleHost host.cpp)
target_link_libraries(WindowStyleHost PRIVATE styler_visual)
add_dependencies(WindowStyleHost MacdowsStyleHook StartupBridge)

add_executable(WindowStyler WIN32 controller.cpp)
add_library(controller_settings STATIC controller-settings.cpp)
target_link_libraries(controller_settings PUBLIC taskschd ole32 oleaut32 advapi32)
add_executable(ControllerContract tests/controller/controller-contract.cpp)
target_link_libraries(ControllerContract PRIVATE controller_settings shell32)
add_test(NAME controller_preferences_and_retry COMMAND ControllerContract)
set_tests_properties(controller_preferences_and_retry PROPERTIES TIMEOUT 15)
add_executable(ControllerLifecycleTests tests/controller/controller-lifecycle-tests.cpp)
target_link_libraries(ControllerLifecycleTests PRIVATE controller_settings user32 dwmapi)
add_executable(ControllerFrameworkTests tests/controller/controller-framework-tests.cpp)
target_link_libraries(ControllerFrameworkTests PRIVATE controller_settings user32 gdi32)
target_link_libraries(WindowStyler PRIVATE styler_visual controller_settings shell32 uxtheme)
add_dependencies(WindowStyler WindowCaptionHost)
add_dependencies(WindowStyler WindowStyleHost)
# Same controller implementation, asInvoker manifest, isolated --test-mode namespace.
add_executable(ControllerTestHost WIN32 controller.cpp)
target_compile_definitions(ControllerTestHost PRIVATE STYLER_SNAPSHOT_FIXTURE=1)
target_link_libraries(ControllerTestHost PRIVATE styler_visual controller_settings shell32 uxtheme)
add_dependencies(ControllerTestHost WindowStyleHost)
add_dependencies(ControllerLifecycleTests ControllerTestHost IsolatedDesktopRunner)
add_test(NAME controller_outer_title COMMAND IsolatedDesktopRunner --inactive --timeout-ms 60000
    --startup-desktop $<TARGET_FILE:ControllerLifecycleTests> --outer $<TARGET_FILE:ControllerTestHost>)
set_tests_properties(controller_outer_title PROPERTIES TIMEOUT 65)
add_test(NAME controller_dwm_snapshot COMMAND IsolatedDesktopRunner --inactive --timeout-ms 20000
    --startup-desktop $<TARGET_FILE:ControllerLifecycleTests> --snapshot $<TARGET_FILE:ControllerTestHost>)
set_tests_properties(controller_dwm_snapshot PROPERTIES TIMEOUT 25)
add_test(NAME controller_first_show COMMAND IsolatedDesktopRunner --inactive --timeout-ms 24000
    --startup-desktop $<TARGET_FILE:ControllerLifecycleTests> --first-show $<TARGET_FILE:ControllerTestHost>)
set_tests_properties(controller_first_show PROPERTIES TIMEOUT 30)
add_test(NAME controller_scoped_discovery COMMAND IsolatedDesktopRunner --inactive --timeout-ms 35000
    --startup-desktop $<TARGET_FILE:ControllerLifecycleTests> --uncloak $<TARGET_FILE:ControllerTestHost>)
add_test(NAME controller_paused_startup COMMAND IsolatedDesktopRunner --inactive --timeout-ms 35000
    --startup-desktop $<TARGET_FILE:ControllerLifecycleTests> --paused-startup $<TARGET_FILE:ControllerTestHost>)
add_test(NAME controller_desktop_creation COMMAND IsolatedDesktopRunner --inactive --timeout-ms 35000
    --startup-desktop $<TARGET_FILE:ControllerLifecycleTests> --desktop-creation $<TARGET_FILE:ControllerTestHost>)
add_test(NAME controller_hidden_negative COMMAND IsolatedDesktopRunner --inactive --timeout-ms 35000
    --startup-desktop $<TARGET_FILE:ControllerLifecycleTests> --hidden-negative $<TARGET_FILE:ControllerTestHost>)
add_test(NAME controller_hidden_desktop COMMAND IsolatedDesktopRunner --inactive --timeout-ms 35000
    --startup-desktop $<TARGET_FILE:ControllerLifecycleTests> --hidden-desktop $<TARGET_FILE:ControllerTestHost>)
add_test(NAME controller_minimized_desktop COMMAND IsolatedDesktopRunner --inactive --timeout-ms 35000
    --startup-desktop $<TARGET_FILE:ControllerLifecycleTests> --minimized-desktop $<TARGET_FILE:ControllerTestHost>)
set_tests_properties(controller_scoped_discovery controller_paused_startup controller_desktop_creation controller_minimized_desktop controller_hidden_desktop controller_hidden_negative PROPERTIES TIMEOUT 45)
add_executable(ControllerUniversalTests tests/controller/controller-universal-tests.cpp)
target_link_libraries(ControllerUniversalTests PRIVATE controller_settings user32 gdi32 dwmapi d3d11 dxgi)
add_dependencies(ControllerUniversalTests ControllerTestHost)
add_executable(StartupNoDeliveryHost startup-no-delivery-host.cpp)
target_link_libraries(StartupNoDeliveryHost PRIVATE styler_session user32)
set_target_properties(StartupNoDeliveryHost PROPERTIES OUTPUT_NAME WindowStyleHost RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/no-delivery-runtime/$<CONFIG>")
add_dependencies(StartupNoDeliveryHost MacdowsStyleHook ControllerTestHost)
add_custom_command(TARGET StartupNoDeliveryHost POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:ControllerTestHost> $<TARGET_FILE_DIR:StartupNoDeliveryHost>
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:MacdowsStyleHook> $<TARGET_FILE_DIR:StartupNoDeliveryHost>)
add_dependencies(ControllerUniversalTests StartupNoDeliveryHost)
add_test(NAME acknowledged_startup_without_delivery_falls_back COMMAND ControllerUniversalTests "$<TARGET_FILE_DIR:StartupNoDeliveryHost>/ControllerTestHost.exe" $<TARGET_FILE:StyleTarget> "${CMAKE_BINARY_DIR}/no-delivery-results-$<CONFIG>" --acknowledged-undelivered-startup)
set_tests_properties(acknowledged_startup_without_delivery_falls_back PROPERTIES TIMEOUT 60 RUN_SERIAL TRUE)
# Manual, generic process-tree probe; never launches installed applications from CTest.
# Manual compositor test: explicitly gated fixtures only, never installed applications.
add_executable(WindowTypePresentationTests window-type-presentation-tests.cpp)
target_link_libraries(WindowTypePresentationTests PRIVATE controller_settings user32 gdi32 dwmapi d3d11 dxgi)
add_dependencies(WindowTypePresentationTests ControllerTestHost)
add_executable(InstalledWindowProofTests installed-window-proof-tests.cpp)
add_test(NAME installed_coverage_requires_renderer_evidence COMMAND InstalledWindowProofTests)
add_executable(InstalledWindowProbe installed-window-probe.cpp)
target_compile_definitions(InstalledWindowProbe PRIVATE STYLER_EXPECTED_HOOK_SUFFIX=L"-${revision}-$<LOWER_CASE:$<CONFIG>>.dll")
target_link_libraries(InstalledWindowProbe PRIVATE controller_settings user32 gdi32 dwmapi d3d11 dxgi pdh
                      shell32 uuid ole32 oleaut32 uiautomationcore)
add_dependencies(InstalledWindowProbe ControllerTestHost TitleCapabilityProbe ViewsCaptionProbe)
add_test(NAME installed_short_lived_events COMMAND InstalledWindowProbe --entry-events --calibrate)
set_tests_properties(installed_short_lived_events PROPERTIES TIMEOUT 10)
add_test(NAME controller_lower_integrity_startup COMMAND InstalledWindowProbe $<TARGET_FILE:ControllerTestHost>
         --require-pre-show --low-integrity LowFixture $<TARGET_FILE:StyleTarget> --pair)
set_tests_properties(controller_lower_integrity_startup PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE)
add_test(NAME controller_universal_ui COMMAND ControllerUniversalTests $<TARGET_FILE:ControllerTestHost>
         $<TARGET_FILE:StyleTarget> "${CMAKE_BINARY_DIR}/universal-ui-$<CONFIG>")
set_tests_properties(controller_universal_ui PROPERTIES TIMEOUT 60 RUN_SERIAL TRUE)
add_test(NAME controller_caption_contract COMMAND ControllerUniversalTests $<TARGET_FILE:ControllerTestHost>
         $<TARGET_FILE:StyleTarget> "${CMAKE_BINARY_DIR}/caption-contract-$<CONFIG>" --verify-caption-contract)
set_tests_properties(controller_caption_contract PROPERTIES TIMEOUT 60 RUN_SERIAL TRUE)
if(STYLER_QT_FRONTEND)
    target_compile_definitions(WindowStyler PRIVATE STYLER_QT_FRONTEND=1)
    add_executable(ControllerQtTestHost WIN32 controller.cpp)
    target_compile_definitions(ControllerQtTestHost PRIVATE STYLER_QT_FRONTEND=1)
    target_link_libraries(ControllerQtTestHost PRIVATE styler_visual controller_settings shell32 uxtheme)
    add_dependencies(ControllerQtTestHost WindowStyleHost)
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        qt_add_executable(WindowChangerUI WIN32 ui/native/qt-main.cpp ui/native/qt-bridge.cpp ui/native/qt-bridge.h)
        set_target_properties(WindowChangerUI PROPERTIES AUTOMOC ON QT_QML_MODULE_NO_IMPORT_SCAN ON)
        target_include_directories(WindowChangerUI PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
        target_link_libraries(WindowChangerUI PRIVATE Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2 dwmapi)
        qt_add_resources(WindowChangerUI frontend PREFIX "/" FILES
            ui/Main.qml
            ui/rules/AppearanceEditor.qml
            ui/rules/RuleList.qml
            ui/rules/RuleWindowPicker.qml
            ui/components/WCButton.qml
            ui/components/WindowLights.qml
            ui/components/WCCombo.qml
            ui/components/WCSwitch.qml
            ui/components/NavIcon.qml
            ui/components/Palette.js)
        set(files_checkout "${STYLER_FILES_SOURCE}")
        if(NOT files_checkout AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../../macdowsOS Files/macdowsOS Files/OperationAlert.qml")
            set(files_checkout "${CMAKE_CURRENT_SOURCE_DIR}/../../../macdowsOS Files")
        endif()
        if(files_checkout)
            set(files_sources "${files_checkout}/macdowsOS Files")
            if(STYLER_FILES_SOURCE)
                find_package(Qt6 REQUIRED COMPONENTS ShaderTools)
            else()
                find_package(Qt6 QUIET OPTIONAL_COMPONENTS ShaderTools)
            endif()
            if(TARGET Qt6::qsb)
                set(shared_alert_dir "${CMAKE_CURRENT_BINARY_DIR}/shared-files-alert")
                file(MAKE_DIRECTORY "${shared_alert_dir}")
                foreach(component IN ITEMS OperationAlert FilesDialog)
                    configure_file("${files_sources}/${component}.qml" "${shared_alert_dir}/${component}.qml" COPYONLY)
                endforeach()
                configure_file("${files_sources}/assets/icons/entity-folder.png" "${shared_alert_dir}/entity-folder.png" COPYONLY)
                configure_file("${files_sources}/rendering/shaders/dialog-glass.frag" "${shared_alert_dir}/dialog-glass.frag" COPYONLY)
                qt_add_resources(WindowChangerUI files_alert PREFIX "/files-alert" BASE "${shared_alert_dir}" FILES
                    "${shared_alert_dir}/OperationAlert.qml" "${shared_alert_dir}/FilesDialog.qml")
                qt_add_resources(WindowChangerUI files_alert_icon PREFIX "/icons" BASE "${shared_alert_dir}" FILES
                    "${shared_alert_dir}/entity-folder.png")
                set(shared_glass_source "${shared_alert_dir}/dialog-glass.frag")
                set(shared_glass_package "${shared_alert_dir}/dialog-glass.frag.qsb")
                # qsb's VS depfile splits checkout paths containing spaces. This shader has no includes.
                add_custom_command(OUTPUT "${shared_glass_package}"
                    COMMAND $<TARGET_FILE:Qt6::qsb> --glsl "100es,120,150" --hlsl 50 --msl 12
                            -o "${shared_glass_package}" "${shared_glass_source}"
                    DEPENDS Qt6::qsb "${shared_glass_source}" VERBATIM)
                qt_add_resources(WindowChangerUI files_alert_glass PREFIX "/files-shaders" BASE "${shared_alert_dir}" FILES
                    "${shared_glass_package}")
            endif()
        endif()
        get_filename_component(qt_install_root "${Qt6_DIR}/../../.." ABSOLUTE)
        find_program(STYLER_WINDEPLOYQT windeployqt HINTS "${qt_install_root}/bin" REQUIRED)
        add_custom_command(TARGET WindowChangerUI POST_BUILD
            COMMAND "${STYLER_WINDEPLOYQT}" "$<IF:$<CONFIG:Debug>,--debug,--release>" --no-translations --no-opengl-sw --no-compiler-runtime --verbose 0
                    --qmldir "${CMAKE_CURRENT_SOURCE_DIR}/ui"
                    "$<$<BOOL:${shared_alert_dir}>:--qmldir>" "$<$<BOOL:${shared_alert_dir}>:${shared_alert_dir}>"
                    "$<TARGET_FILE:WindowChangerUI>"
            COMMAND_EXPAND_LISTS VERBATIM)
        add_dependencies(WindowStyler WindowChangerUI)
        add_dependencies(ControllerQtTestHost WindowChangerUI)
        add_executable(ControllerQtTests tests/controller/controller-qt-tests.cpp)
        target_link_libraries(ControllerQtTests PRIVATE controller_settings user32)
        add_dependencies(ControllerQtTests ControllerQtTestHost)
        add_test(NAME qt_frontend_lifecycle COMMAND ControllerQtTests $<TARGET_FILE:ControllerQtTestHost>
                 $<TARGET_FILE:WindowChangerUI> $<TARGET_FILE:StyleTarget> "${CMAKE_BINARY_DIR}/qt-ui-$<CONFIG>")
        set_tests_properties(qt_frontend_lifecycle PROPERTIES TIMEOUT 70 RUN_SERIAL TRUE)
        add_test(NAME qt_frontend_desktop_startup COMMAND ControllerQtTests $<TARGET_FILE:ControllerQtTestHost>
                 --desktop-startup)
        set_tests_properties(qt_frontend_desktop_startup PROPERTIES TIMEOUT 50 RUN_SERIAL TRUE)
    endif()
endif()
add_executable(WindowInjector injector.cpp)
target_link_libraries(WindowInjector PRIVATE styler_visual shell32)
add_dependencies(WindowInjector WindowStyleHost)

add_executable(StyleTarget WIN32 target.cpp)
target_link_libraries(StyleTarget PRIVATE comctl32)

add_library(RejectProbeAdapter SHARED sdk/reject-probe-adapter.cpp)
add_executable(AdapterContractTests tests/adapters/adapter-tests.cpp)
target_link_libraries(AdapterContractTests PRIVATE styler_visual)
set_target_properties(AdapterContractTests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/sdk-check")
add_dependencies(AdapterContractTests MacdowsStyleHook RejectProbeAdapter StyleTarget WindowStyleHost)
add_custom_command(TARGET AdapterContractTests POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:WindowStyleHost> $<TARGET_FILE_DIR:AdapterContractTests>
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:MacdowsStyleHook> $<TARGET_FILE_DIR:AdapterContractTests>
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:RejectProbeAdapter> $<TARGET_FILE_DIR:AdapterContractTests>)
file(GENERATE OUTPUT "$<TARGET_FILE_DIR:AdapterContractTests>/adapters.ini"
    CONTENT "[Adapters]\nIds=514\n[Adapter514]\nName=Declined original title layout\nExistingTitle=1\nRequiredProperty=Macdows.WindowStyler.Sample\nFile=$<TARGET_FILE_NAME:RejectProbeAdapter>\n")

add_executable(StylerTests tests.cpp)
target_compile_definitions(StylerTests PRIVATE STYLER_TEST_HOOK_NAME=L"$<TARGET_FILE_NAME:MacdowsStyleHook>")
target_link_libraries(StylerTests PRIVATE styler_visual controller_settings dwmapi)
add_dependencies(StylerTests WindowStyleHost)
add_library(MacdowsMenuInline SHARED win32-menu-inline.cpp)
set_target_properties(MacdowsMenuInline PROPERTIES OUTPUT_NAME "MacdowsMenuInline-${CMAKE_SIZEOF_VOID_P}-${revision}")
target_link_libraries(MacdowsMenuInline PRIVATE dwmapi advapi32 comctl32 gdi32 user32 oleacc ole32 oleaut32 windowsapp)
add_dependencies(MacdowsStyleHook MacdowsMenuInline)

add_library(MacdowsMdiInline SHARED win32-mdi-inline.cpp)
set_target_properties(MacdowsMdiInline PROPERTIES OUTPUT_NAME "MacdowsMdiInline-${CMAKE_SIZEOF_VOID_P}-${revision}")
target_link_libraries(MacdowsMdiInline PRIVATE dwmapi advapi32 comctl32 gdi32 user32 oleacc ole32 oleaut32 windowsapp)
add_dependencies(MacdowsStyleHook MacdowsMdiInline)
add_dependencies(WindowStyler MacdowsStyleHook)
add_dependencies(StylerTests MacdowsStyleHook StyleTarget)
if(TARGET XamlInlineTarget)
    add_dependencies(StylerTests XamlInlineTarget)
    add_test(NAME xaml_os_caption_rejection COMMAND StylerTests --xaml-os-caption $<TARGET_FILE:XamlInlineTarget>)
    set_tests_properties(xaml_os_caption_rejection PROPERTIES TIMEOUT 60)
endif()
if(TARGET WpfInlineTarget)
add_dependencies(StylerTests WpfInlineTarget)
add_dependencies(StylerTests WpfInlineCoreTarget)
add_test(NAME wpf_original_layout COMMAND StylerTests --wpf-inline "${CMAKE_BINARY_DIR}/wpf-target/WpfInlineTarget.exe")
set_tests_properties(wpf_original_layout PROPERTIES TIMEOUT 60)
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    add_test(NAME wpf_core_original_layout COMMAND StylerTests --wpf-inline "${CMAKE_BINARY_DIR}/wpf-target-core/WpfInlineCoreTarget.exe")
    set_tests_properties(wpf_core_original_layout PROPERTIES TIMEOUT 60)
    set(wpf_refresh_target "${CMAKE_BINARY_DIR}/wpf-target-core/WpfInlineCoreTarget.exe")
    if(TARGET ControllerQtTests)
        # End-to-end UI check. Registration status is reported independently
        # so the first render can also be verified on the event fallback.
        function(add_wpf_desktop_check name mode)
            add_custom_target(${name}
                COMMAND ${CMAKE_COMMAND} -E env
                    --modify "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Widgets>"
                    $<TARGET_FILE:IsolatedDesktopRunner> --active --timeout-ms 45000 --startup-desktop
                    $<TARGET_FILE:ControllerQtTests> $<TARGET_FILE:ControllerQtTestHost>
                    ${mode} "${wpf_refresh_target}"
                DEPENDS IsolatedDesktopRunner ControllerQtTests ControllerQtTestHost WpfInlineCoreTarget
                USES_TERMINAL VERBATIM)
        endfunction()
        add_wpf_desktop_check(VerifyWpfDesktopFirstPaint --wpf-desktop-title-first-paint)
        add_wpf_desktop_check(VerifyWpfModalExit --wpf-modal-exit)
    endif()
else()
    set(wpf_refresh_target "${CMAKE_BINARY_DIR}/wpf-target/WpfInlineTarget.exe")
endif()
add_test(NAME wpf_title_style_refresh COMMAND StylerTests --wpf-title-refresh "${wpf_refresh_target}")
set_tests_properties(wpf_title_style_refresh PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE)

endif()
add_executable(WindowAudit audit.cpp)
target_link_libraries(WindowAudit PRIVATE styler_visual dwmapi)
add_dependencies(WindowAudit WindowStyleHost)
add_dependencies(WindowAudit MacdowsStyleHook)
foreach(script screenshot-check.ps1 screenshot-all.ps1)
    add_custom_command(TARGET WindowStyler POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/${script}" "$<TARGET_FILE_DIR:WindowStyler>/${script}")
endforeach()
add_dependencies(StylerTests WindowAudit)

set(adapter_ids "")
set(adapter_ini "")
set(runtime_files "$<TARGET_FILE_NAME:MacdowsStyleHook>\n$<TARGET_FILE_NAME:StartupBridge>\n")
if(TARGET MacdowsQtInline)
    set(adapter_ids "256")
    set(adapter_ini "${qt_title_profile}File=$<TARGET_FILE_NAME:MacdowsQtInline>\nRequiredModules=$<TARGET_FILE_NAME:Qt6::Core>,$<TARGET_FILE_NAME:Qt6::Gui>,$<TARGET_FILE_NAME:Qt6::Widgets>\nQtVersion=${Qt6_VERSION}\n")
    string(APPEND runtime_files "$<TARGET_FILE_NAME:MacdowsQtInline>\n")
    if(msvc_versions)
        string(APPEND adapter_ini "$<$<CONFIG:Release>:QtMsvcVersions=${msvc_csv}\n>")
        string(APPEND runtime_files "$<$<CONFIG:Release>:${msvc_runtime}>")
    endif()
    if(TARGET QtMinGWModules)
        string(APPEND adapter_ini "$<$<CONFIG:Release>:QtMinGWFile=${gnu_widgets}\n>")
        string(APPEND runtime_files "$<$<CONFIG:Release>:${gnu_widgets}\n>")
    endif()
endif()
if(TARGET MacdowsQtQuickInline)
    list(APPEND adapter_ids 257)
    string(APPEND adapter_ini "${quick_title_profile}File=$<TARGET_FILE_NAME:MacdowsQtQuickInline>\nRequiredModules=$<TARGET_FILE_NAME:Qt6::Core>,$<TARGET_FILE_NAME:Qt6::Gui>,$<TARGET_FILE_NAME:Qt6::Qml>,$<TARGET_FILE_NAME:Qt6::Quick>\nQtVersion=${Qt6_VERSION}\n")
    string(APPEND runtime_files "$<TARGET_FILE_NAME:MacdowsQtQuickInline>\n")
    if(msvc_versions)
        string(APPEND adapter_ini "$<$<CONFIG:Release>:QtMsvcVersions=${msvc_csv}\n>")
    endif()
    if(TARGET QtMinGWModules)
        string(APPEND adapter_ini "$<$<CONFIG:Release>:QtMinGWFile=${gnu_quick}\n>")
        string(APPEND runtime_files "$<$<CONFIG:Release>:${gnu_quick}\n>")
    endif()
endif()
if(TARGET MacdowsWpfInline OR TARGET MacdowsFormsInline)
    set(desktop_config "MacdowsDesktop-${revision}.runtimeconfig.json")
    file(GENERATE OUTPUT "$<TARGET_FILE_DIR:MacdowsStyleHook>/${desktop_config}"
         INPUT "${CMAKE_CURRENT_SOURCE_DIR}/desktop.runtimeconfig.json")
    foreach(bridge MacdowsWpfInline MacdowsFormsInline)
        if(TARGET ${bridge})
            target_compile_definitions(${bridge} PRIVATE STYLER_DESKTOP_CONFIG=L"${desktop_config}")
        endif()
    endforeach()
    string(APPEND runtime_files "${desktop_config}\n")
endif()
if(TARGET MacdowsWpfInline)
    add_dependencies(MacdowsStyleHook MacdowsWpfInline)
    add_dependencies(StylerTests MacdowsWpfInline)
    list(APPEND adapter_ids 258)
    string(APPEND adapter_ini "${wpf_title_profile}File=$<TARGET_FILE_NAME:MacdowsWpfInline>\n")
    string(APPEND runtime_files "$<TARGET_FILE_NAME:MacdowsWpfInline>\n${wpf_managed}\n${wpf_core_name}.dll\n")
endif()
if(TARGET MacdowsFormsInline)
    add_dependencies(MacdowsStyleHook MacdowsFormsInline)
    add_dependencies(StylerTests MacdowsFormsInline)
    list(APPEND adapter_ids 283)
    string(APPEND adapter_ini "${forms_profile}File=$<TARGET_FILE_NAME:MacdowsFormsInline>\n")
    string(APPEND runtime_files "$<TARGET_FILE_NAME:MacdowsFormsInline>\n${forms_name}.dll\n${forms_legacy}.dll\n")
endif()
if(TARGET MacdowsVisualStudioTitle)
    add_dependencies(MacdowsStyleHook MacdowsVisualStudioTitle)
    list(APPEND adapter_ids 282)
    string(APPEND adapter_ini "[Adapter282]\nName=WPF PlatformUI Shell original title layout\nExistingTitle=1\nRetryBeforeShow=1\nFramework=wpf\nClassPrefix=HwndWrapper[\nModulesAny=Microsoft.VisualStudio.Shell.ViewManager.dll,Microsoft.VisualStudio.Shell.ViewManager.ni.dll,Microsoft.VisualStudio.Shell.UI.Internal.dll,Microsoft.VisualStudio.Shell.UI.Internal.ni.dll\nFile=$<TARGET_FILE_NAME:MacdowsVisualStudioTitle>\n")
    list(JOIN visual_studio_title_managed "\n" visual_studio_title_dependencies)
    string(APPEND runtime_files "$<TARGET_FILE_NAME:MacdowsVisualStudioTitle>\n${visual_studio_title_dependencies}\n")
endif()
if(TARGET MacdowsAvaloniaInline)
    add_dependencies(MacdowsStyleHook MacdowsAvaloniaInline)
    list(APPEND adapter_ids 280)
    string(APPEND adapter_ini "${avalonia_profile}File=$<TARGET_FILE_NAME:MacdowsAvaloniaInline>\n")
    string(APPEND runtime_files "$<TARGET_FILE_NAME:MacdowsAvaloniaInline>\n${avalonia_bridge_name}.dll\n${avalonia_bridge_name}.runtimeconfig.json\n${avalonia_tree_name}.dll\n")
endif()
if(TARGET MacdowsWinUI3Inline)
    add_dependencies(MacdowsStyleHook MacdowsWinUI3Inline)
    list(APPEND adapter_ids 266)
    string(APPEND adapter_ini "${winui3_profile}File=$<TARGET_FILE_NAME:MacdowsWinUI3Inline>\n")
    string(APPEND runtime_files "$<TARGET_FILE_NAME:MacdowsWinUI3Inline>\n")
endif()
if(island_profile)
    add_library(MacdowsUwpInset SHARED uwp-inset.cpp)
    target_link_libraries(MacdowsUwpInset PRIVATE windowsapp ole32 comctl32 advapi32)
    target_compile_options(MacdowsUwpInset PRIVATE /bigobj)
    add_library(MacdowsApplicationFrameInline SHARED applicationframe-inline.cpp)
    target_link_libraries(MacdowsApplicationFrameInline PRIVATE startup_experiment_minhook comctl32 gdi32 advapi32)
    foreach(part MacdowsUwpInset MacdowsApplicationFrameInline)
        set_target_properties(${part} PROPERTIES OUTPUT_NAME "${part}-${revision}")
        add_dependencies(MacdowsStyleHook ${part})
        string(APPEND runtime_files "$<TARGET_FILE_NAME:${part}>\n")
    endforeach()
    list(APPEND adapter_ids 262 263)
    string(APPEND adapter_ini "${inset_profile}File=$<TARGET_FILE_NAME:MacdowsUwpInset>\n${frame_profile}File=$<TARGET_FILE_NAME:MacdowsApplicationFrameInline>\n")
    add_library(MacdowsIslandInline SHARED island-inline.cpp)
    set_target_properties(MacdowsIslandInline PROPERTIES MSVC_RUNTIME_LIBRARY MultiThreadedDLL
        OUTPUT_NAME "MacdowsIslandInline-${revision}")
    target_compile_definitions(MacdowsIslandInline PRIVATE _ITERATOR_DEBUG_LEVEL=0)
    target_compile_options(MacdowsIslandInline PRIVATE /bigobj)
    target_link_libraries(MacdowsIslandInline PRIVATE windowsapp ole32 oleacc uuid advapi32 comctl32)
    add_dependencies(MacdowsStyleHook MacdowsIslandInline)
    list(APPEND adapter_ids 296)
    string(APPEND adapter_ini "${island_profile}File=$<TARGET_FILE_NAME:MacdowsIslandInline>\n")
    string(APPEND runtime_files "$<TARGET_FILE_NAME:MacdowsIslandInline>\n")
endif()
if(netui_profile)
    add_library(MacdowsNetUIDocument SHARED netui-document-inline.cpp)
    set_target_properties(MacdowsNetUIDocument PROPERTIES OUTPUT_NAME "MacdowsNetUIDocument-${revision}")
    target_link_libraries(MacdowsNetUIDocument PRIVATE dwmapi advapi32 comctl32 user32 gdi32 msimg32 oleacc oleaut32 ole32 windowsapp)
    add_dependencies(MacdowsStyleHook MacdowsNetUIDocument)
    list(APPEND adapter_ids 297)
    string(APPEND adapter_ini "${netui_profile}File=$<TARGET_FILE_NAME:MacdowsNetUIDocument>\n")
    string(APPEND runtime_files "$<TARGET_FILE_NAME:MacdowsNetUIDocument>\n")
endif()
if(dui_profile)
    add_library(MacdowsDuiShared SHARED duilib-shared-inline.cpp)
    set_target_properties(MacdowsDuiShared PROPERTIES OUTPUT_NAME "MacdowsDuiShared-${revision}")
    target_link_libraries(MacdowsDuiShared PRIVATE comctl32 advapi32 gdi32)
    add_dependencies(MacdowsStyleHook MacdowsDuiShared)
    list(APPEND adapter_ids 299)
    string(APPEND adapter_ini "${dui_profile}File=$<TARGET_FILE_NAME:MacdowsDuiShared>\n")
    string(APPEND runtime_files "$<TARGET_FILE_NAME:MacdowsDuiShared>\n")
endif()
if(gf_profile)
    add_library(MacdowsGfSplit SHARED txgui-split-inline.cpp)
    set_target_properties(MacdowsGfSplit PROPERTIES OUTPUT_NAME "MacdowsGfSplit-${revision}")
    target_link_libraries(MacdowsGfSplit PRIVATE comctl32 ole32 oleaut32 advapi32 oleacc windowsapp)
    add_dependencies(MacdowsStyleHook MacdowsGfSplit)
    list(APPEND adapter_ids 300)
    string(APPEND adapter_ini "${gf_profile}File=$<TARGET_FILE_NAME:MacdowsGfSplit>\n")
    string(APPEND runtime_files "$<TARGET_FILE_NAME:MacdowsGfSplit>\n")
endif()
if(mfc_arch AND STYLER_MFC_SDK)
    add_library(MacdowsMfcMdi SHARED mfc-mdi-inline.cpp)
    set_target_properties(MacdowsMfcMdi PROPERTIES MSVC_RUNTIME_LIBRARY MultiThreadedDLL
        OUTPUT_NAME "MacdowsMfcMdi-${CMAKE_SIZEOF_VOID_P}-${revision}")
    target_include_directories(MacdowsMfcMdi SYSTEM PRIVATE "${STYLER_MFC_SDK}/include")
    target_link_directories(MacdowsMfcMdi PRIVATE "${STYLER_MFC_SDK}/lib/${mfc_arch}")
    target_compile_definitions(MacdowsMfcMdi PRIVATE _AFXDLL _AFXEXT _ITERATOR_DEBUG_LEVEL=0)
    target_link_libraries(MacdowsMfcMdi PRIVATE oleacc oleaut32 runtimeobject comctl32)
    add_dependencies(MacdowsMdiInline MacdowsMfcMdi)
    target_compile_definitions(MacdowsMdiInline PRIVATE STYLER_MFC_DOCUMENT=L"$<TARGET_FILE_NAME:MacdowsMfcMdi>")
    string(APPEND runtime_files "$<TARGET_FILE_NAME:MacdowsMfcMdi>\n")
endif()
if(mfc_profile)
    add_library(MacdowsMfcRibbon SHARED mfc-ribbon-inline.cpp)
    set_target_properties(MacdowsMfcRibbon PROPERTIES MSVC_RUNTIME_LIBRARY MultiThreadedDLL
        OUTPUT_NAME "MacdowsMfcRibbon-${revision}")
    target_include_directories(MacdowsMfcRibbon SYSTEM PRIVATE "${STYLER_MFC_SDK}/include")
    target_link_directories(MacdowsMfcRibbon PRIVATE "${STYLER_MFC_SDK}/lib/${mfc_arch}")
    target_compile_definitions(MacdowsMfcRibbon PRIVATE _AFXDLL _AFXEXT _ITERATOR_DEBUG_LEVEL=0)
    target_link_libraries(MacdowsMfcRibbon PRIVATE oleacc oleaut32 runtimeobject comctl32 advapi32)
    add_dependencies(MacdowsStyleHook MacdowsMfcRibbon)
    list(APPEND adapter_ids 298)
    string(APPEND adapter_ini "${mfc_profile}File=$<TARGET_FILE_NAME:MacdowsMfcRibbon>\n")
    string(APPEND runtime_files "$<TARGET_FILE_NAME:MacdowsMfcRibbon>\n")
endif()
list(APPEND adapter_ids 295)
string(APPEND adapter_ini "${mdi_title_profile}File=$<TARGET_FILE_NAME:MacdowsMdiInline>\n")
string(APPEND runtime_files "$<TARGET_FILE_NAME:MacdowsMdiInline>\n")
list(APPEND adapter_ids 301)
string(APPEND adapter_ini "${menu_title_profile}File=$<TARGET_FILE_NAME:MacdowsMenuInline>\n")
string(APPEND runtime_files "$<TARGET_FILE_NAME:MacdowsMenuInline>\n")
list(JOIN adapter_ids "," adapter_ids)
if(qt5_widgets)
    string(APPEND adapter_ids "$<$<CONFIG:Release>:,284>")
    string(APPEND adapter_ini "$<$<CONFIG:Release>:${qt5_profile}File=${qt5_widgets}\n>")
    string(APPEND runtime_files "$<$<CONFIG:Release>:${qt5_widgets}\n>")
    add_custom_target(Qt5WidgetsFixture ALL
        COMMAND "${CMAKE_COMMAND}" --build "${qt5_build}" --config Release --target WidgetsFixture
        DEPENDS MacdowsStyleHook StartupBridge IsolatedDesktopRunner VERBATIM)
    add_executable(Qt5PatchChecks tests/controller/qt5-patch-checks.cpp)
    target_link_libraries(Qt5PatchChecks PRIVATE adapter_registry user32)
    add_dependencies(Qt5PatchChecks MacdowsStyleHook IsolatedDesktopRunner)
    add_test(NAME qt5_patch_selection COMMAND IsolatedDesktopRunner --inactive --timeout-ms 8000
        --startup-desktop $<TARGET_FILE:Qt5PatchChecks> $<TARGET_FILE_DIR:MacdowsStyleHook>
        CONFIGURATIONS Release)
    add_test(NAME qt5_widgets_first_paint COMMAND IsolatedDesktopRunner --inactive --timeout-ms 12000
        --startup-desktop "${qt5_fixture}" --startup-title $<TARGET_FILE:StartupBridge> $<TARGET_FILE:MacdowsStyleHook>
        CONFIGURATIONS Release)
    foreach(case left-edge grid-keys caption-pane close-strip dock-slot command-handoff refresh-caption focus-handoff live-stock visible-stock compact-stock capped-stock capped-editor locked-stock locked-editor styled-stock styled-editor relaxed-editor)
        add_test(NAME qt5_widgets_${case} COMMAND IsolatedDesktopRunner --inactive --timeout-ms 12000
            --startup-desktop "${qt5_fixture}" "--${case}" "$<TARGET_FILE_DIR:MacdowsStyleHook>/${qt5_widgets}"
            CONFIGURATIONS Release)
        list(APPEND qt5_checks qt5_widgets_${case})
    endforeach()
    if(TARGET ControllerQtTests)
        foreach(case idle dock native-dock)
            add_test(NAME qt5_controller_${case} COMMAND IsolatedDesktopRunner --inactive --timeout-ms 30000
                --startup-desktop $<TARGET_FILE:ControllerQtTests> $<TARGET_FILE:ControllerQtTestHost>
                "--controller-qt5-${case}" "${qt5_fixture}" CONFIGURATIONS Release)
            list(APPEND qt5_controller_checks qt5_controller_${case})
        endforeach()
        set_tests_properties(${qt5_controller_checks} PROPERTIES TIMEOUT 35 RUN_SERIAL TRUE)
    endif()
    set_tests_properties(qt5_widgets_first_paint ${qt5_checks} PROPERTIES RUN_SERIAL TRUE TIMEOUT 16)
    set_tests_properties(qt5_widgets_first_paint ${qt5_checks} ${qt5_controller_checks} PROPERTIES
        ENVIRONMENT "QT_PLUGIN_PATH=${qt5_root}/plugins;QT_FORCE_STDERR_LOGGING=1"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${qt5_root}/bin")
endif()
file(GENERATE OUTPUT "$<TARGET_FILE_DIR:WindowStyler>/adapters.ini" CONTENT "[Adapters]\nIds=${adapter_ids}\nStyleHook=$<TARGET_FILE_NAME:MacdowsStyleHook>\n${adapter_ini}")
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/runtime-$<CONFIG>.txt" CONTENT "${runtime_files}")

add_test(NAME external_adapter_contract COMMAND AdapterContractTests $<TARGET_FILE:StyleTarget>)
set_tests_properties(external_adapter_contract PROPERTIES TIMEOUT 15)
add_test(NAME target_local_thread_bootstrap COMMAND StylerTests --thread-bootstrap)
set_tests_properties(target_local_thread_bootstrap PROPERTIES TIMEOUT 30)
add_test(NAME universal_injection_policy COMMAND StylerTests --direct-policy)
add_test(NAME busy_before_show_cleanup COMMAND StylerTests --busy-before-show)
set_tests_properties(universal_injection_policy PROPERTIES TIMEOUT 30)

if(STYLER_QT_SAMPLES OR TARGET MacdowsQtInline)
    qt_add_executable(QtInlineTargets qt-inline-target.cpp)
    if(STYLER_QT_SAMPLES)
        set_target_properties(QtInlineTargets PROPERTIES WIN32_EXECUTABLE TRUE)
    endif()
    target_link_libraries(QtInlineTargets PRIVATE Qt6::Widgets styler_visual)
    target_compile_definitions(QtInlineTargets PRIVATE STYLER_TEST_SESSION)
    if(TARGET MacdowsQtInline)
        add_dependencies(QtInlineTargets IsolatedDesktopRunner MacdowsQtInline WindowStyleHost)
        add_test(NAME qt_stock_session COMMAND IsolatedDesktopRunner --inactive --timeout-ms 11000
            --startup-desktop $<TARGET_FILE:QtInlineTargets> --stock-session $<TARGET_FILE:MacdowsQtInline>)
        add_test(NAME qt_dock_workspace COMMAND IsolatedDesktopRunner --inactive --timeout-ms 11000
            --startup-desktop $<TARGET_FILE:QtInlineTargets> --dock-workspace $<TARGET_FILE:MacdowsQtInline>)
        add_test(NAME qt_caption_pane COMMAND IsolatedDesktopRunner --inactive --timeout-ms 11000
            --startup-desktop $<TARGET_FILE:QtInlineTargets> --caption-pane $<TARGET_FILE:MacdowsQtInline>)
        add_executable(QtCompositeTitleTests qt-composite-title-tests.cpp)
        target_link_libraries(QtCompositeTitleTests PRIVATE Qt6::Widgets)
        add_dependencies(QtCompositeTitleTests IsolatedDesktopRunner)
        add_test(NAME qt_composite_title COMMAND IsolatedDesktopRunner --inactive --timeout-ms 11000
            --startup-desktop $<TARGET_FILE:QtCompositeTitleTests>)
        add_test(NAME qt_grid_header COMMAND IsolatedDesktopRunner --inactive --timeout-ms 11000
            --startup-desktop $<TARGET_FILE:QtInlineTargets> --grid-header $<TARGET_FILE:MacdowsQtInline>)
        add_test(NAME qt_grid_keys COMMAND IsolatedDesktopRunner --inactive --timeout-ms 11000
            --startup-desktop $<TARGET_FILE:QtInlineTargets> --grid-keys $<TARGET_FILE:MacdowsQtInline>)
        add_test(NAME qt_close_strip COMMAND IsolatedDesktopRunner --inactive --timeout-ms 11000
            --startup-desktop $<TARGET_FILE:QtInlineTargets> --close-strip $<TARGET_FILE:MacdowsQtInline>)
        add_test(NAME qt_embedded_menu COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
            --startup-desktop $<TARGET_FILE:QtInlineTargets> --embedded-menu $<TARGET_FILE:MacdowsQtInline>)
        if(MSVC AND Qt6_VERSION VERSION_EQUAL "6.11.1")
            foreach(case capped-stock capped-editor locked-stock locked-editor styled-stock styled-editor panel-stock panel-editor relaxed-editor)
                add_test(NAME qt_${case} COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
                    --startup-desktop $<TARGET_FILE:QtInlineTargets> "--${case}" $<TARGET_FILE:MacdowsQtInline>)
            endforeach()
            add_test(NAME qt_compact_stock COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
                --startup-desktop $<TARGET_FILE:QtInlineTargets> --compact-stock $<TARGET_FILE:MacdowsQtInline>)
            add_test(NAME qt_live_stock COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
                --startup-desktop $<TARGET_FILE:QtInlineTargets> --live-stock $<TARGET_FILE:MacdowsQtInline>)
            set_tests_properties(qt_live_stock qt_compact_stock qt_capped-stock qt_capped-editor
                qt_locked-stock qt_locked-editor qt_styled-stock qt_styled-editor qt_panel-stock qt_panel-editor qt_relaxed-editor
                PROPERTIES TIMEOUT 18 RUN_SERIAL TRUE
                ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Widgets>")
        endif()
        add_test(NAME qt_visible_stock COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
            --startup-desktop $<TARGET_FILE:QtInlineTargets> --visible-stock $<TARGET_FILE:MacdowsQtInline>)
        add_test(NAME qt_nested_session COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
            --startup-desktop $<TARGET_FILE:QtInlineTargets> --nested-session $<TARGET_FILE:MacdowsQtInline>)
        add_test(NAME qt_late_center COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
            --startup-desktop $<TARGET_FILE:QtInlineTargets> --late-center $<TARGET_FILE:MacdowsQtInline>)
        foreach(page IN ITEMS custom late-custom grid group frame late-grid late-group late-frame late-tabs late-stack late-split late-scroll late-toolbox stack tabs split scroll toolbox)
            add_test(NAME qt_start_${page} COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
                --startup-desktop $<TARGET_FILE:QtInlineTargets> --start-${page} $<TARGET_FILE:MacdowsQtInline>)
            set_tests_properties(qt_start_${page} PROPERTIES TIMEOUT 18 RUN_SERIAL TRUE
                ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Widgets>")
        endforeach()
        add_test(NAME qt_home_tab COMMAND IsolatedDesktopRunner --inactive --timeout-ms 14000
            --startup-desktop $<TARGET_FILE:QtInlineTargets> --home-tab $<TARGET_FILE:MacdowsQtInline>)
        add_test(NAME qt_mdi_session COMMAND IsolatedDesktopRunner --inactive --timeout-ms 10000
            --startup-desktop $<TARGET_FILE:QtInlineTargets> --mdi-session $<TARGET_FILE:MacdowsQtInline>)
        add_test(NAME qt_restore_in_command COMMAND IsolatedDesktopRunner --inactive --timeout-ms 9500
            --startup-desktop $<TARGET_FILE:QtInlineTargets> --restore-in-command $<TARGET_FILE:MacdowsQtInline>)
        add_test(NAME qt_stop_in_command COMMAND IsolatedDesktopRunner --inactive --timeout-ms 9500
            --startup-desktop $<TARGET_FILE:QtInlineTargets> --stop-in-command)
        add_test(NAME qt_stop_only_in_command COMMAND IsolatedDesktopRunner --inactive --timeout-ms 9500
            --startup-desktop $<TARGET_FILE:QtInlineTargets> --stop-only-in-command)
        set_tests_properties(qt_late_center qt_home_tab qt_stock_session qt_dock_workspace qt_composite_title qt_grid_header qt_grid_keys qt_caption_pane qt_close_strip qt_embedded_menu qt_visible_stock qt_mdi_session qt_nested_session qt_restore_in_command qt_stop_in_command qt_stop_only_in_command PROPERTIES TIMEOUT 15 RUN_SERIAL TRUE
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Widgets>")
    endif()
endif()

if(STYLER_QT_SAMPLES)
    qt_add_executable(QtStyleTargets qt-target.cpp)
    set_target_properties(QtStyleTargets PROPERTIES QT_QML_MODULE_NO_IMPORT_SCAN ON)
    target_link_libraries(QtStyleTargets PRIVATE Qt6::Widgets Qt6::Quick)
    add_dependencies(StylerTests QtStyleTargets)
    if(TARGET MacdowsQtInline)
        add_dependencies(QtInlineTargets MacdowsStyleHook StartupBridge)
        target_compile_definitions(QtInlineTargets PRIVATE STYLER_TEST_HOOK_NAME=L"$<TARGET_FILE_NAME:MacdowsStyleHook>")
        add_test(NAME qt_split_caption COMMAND QtInlineTargets --split-caption $<TARGET_FILE:MacdowsQtInline>)
        add_test(NAME qt_title_slot COMMAND QtInlineTargets --title-slot $<TARGET_FILE:MacdowsQtInline>)
        add_test(NAME qt_dock_title COMMAND IsolatedDesktopRunner --inactive --timeout-ms 15000
            --startup-desktop $<TARGET_FILE:QtInlineTargets> --dock-slot $<TARGET_FILE:MacdowsQtInline>)
        add_test(NAME qt_owner_in_command COMMAND IsolatedDesktopRunner --inactive --timeout-ms 9500
            --startup-desktop $<TARGET_FILE:QtInlineTargets> --owner-in-command $<TARGET_FILE:MacdowsQtInline>)
        add_test(NAME qt_command_handoff COMMAND IsolatedDesktopRunner --inactive --timeout-ms 15000
            --startup-desktop $<TARGET_FILE:QtInlineTargets> --command-handoff $<TARGET_FILE:MacdowsQtInline>)
        add_test(NAME qt_transient_title COMMAND IsolatedDesktopRunner --inactive --timeout-ms 15000
            --startup-desktop $<TARGET_FILE:QtInlineTargets> --transient-title $<TARGET_FILE:MacdowsQtInline>)
        add_test(NAME qt_focus_handoff COMMAND IsolatedDesktopRunner --inactive --timeout-ms 12000
            --startup-desktop $<TARGET_FILE:QtInlineTargets> --focus-handoff $<TARGET_FILE:MacdowsQtInline>)
        set_tests_properties(qt_dock_title qt_owner_in_command qt_command_handoff qt_transient_title qt_focus_handoff PROPERTIES TIMEOUT 18 RUN_SERIAL TRUE)
        add_test(NAME qt_menu_title COMMAND IsolatedDesktopRunner --inactive --timeout-ms 10000
            --startup-desktop $<TARGET_FILE:QtInlineTargets> --menu-slot $<TARGET_FILE:MacdowsQtInline>)
        add_test(NAME qt_central_title COMMAND QtInlineTargets --central-title $<TARGET_FILE:MacdowsQtInline>)
        add_test(NAME qt_left_edge COMMAND QtInlineTargets --left-edge $<TARGET_FILE:MacdowsQtInline>)
        add_test(NAME qt_caption_role_refresh COMMAND QtInlineTargets --refresh-caption $<TARGET_FILE:MacdowsQtInline>)
        set_tests_properties(qt_split_caption qt_left_edge qt_caption_role_refresh qt_central_title qt_menu_title PROPERTIES TIMEOUT 12 RUN_SERIAL TRUE)
        add_test(NAME qt_original_title_first_paint COMMAND QtInlineTargets --startup-title
                 $<TARGET_FILE:StartupBridge> $<TARGET_FILE:MacdowsStyleHook>)
        set_tests_properties(qt_original_title_first_paint PROPERTIES TIMEOUT 10 RUN_SERIAL TRUE)
        if(TARGET ControllerQtTests)
            add_test(NAME qt_controller_dock COMMAND IsolatedDesktopRunner --inactive --timeout-ms 30000
                --startup-desktop $<TARGET_FILE:ControllerQtTests> $<TARGET_FILE:ControllerQtTestHost>
                --controller-dock $<TARGET_FILE:QtInlineTargets>)
            add_test(NAME qt_controller_native_dock COMMAND IsolatedDesktopRunner --inactive --timeout-ms 30000
                --startup-desktop $<TARGET_FILE:ControllerQtTests> $<TARGET_FILE:ControllerQtTestHost>
                --controller-native-dock $<TARGET_FILE:QtInlineTargets>)
            set_tests_properties(qt_controller_dock qt_controller_native_dock PROPERTIES TIMEOUT 35 RUN_SERIAL TRUE)
            # This opt-in verification switches to an active isolated desktop.
            add_custom_target(VerifyQtDesktopFirstPaint
                COMMAND ${CMAKE_COMMAND} -E env
                    --modify "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Widgets>"
                    $<TARGET_FILE:IsolatedDesktopRunner> --active --timeout-ms 45000 --startup-desktop
                    $<TARGET_FILE:ControllerQtTests> $<TARGET_FILE:ControllerQtTestHost>
                    --desktop-title-first-paint $<TARGET_FILE:QtInlineTargets>
                DEPENDS IsolatedDesktopRunner ControllerQtTests ControllerQtTestHost QtInlineTargets
                USES_TERMINAL VERBATIM)
        endif()
        add_dependencies(StylerTests ControllerTestHost)
        add_test(NAME qt_deferred_title COMMAND StylerTests --qt-deferred-title $<TARGET_FILE:QtInlineTargets>)
        add_test(NAME qt_owned_titles COMMAND StylerTests --qt-owned-titles $<TARGET_FILE:QtInlineTargets>)
        set_tests_properties(qt_deferred_title qt_owned_titles PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE)
        add_test(NAME qt_hidden_title_retry COMMAND StylerTests --qt-hidden-title-retry
                 $<TARGET_FILE:QtInlineTargets> $<TARGET_FILE:ControllerTestHost>)
        set_tests_properties(qt_hidden_title_retry PROPERTIES TIMEOUT 25 RUN_SERIAL TRUE)
    endif()
    add_dependencies(StylerTests QtInlineTargets)
    add_dependencies(WindowStyler QtInlineTargets)
    add_test(NAME qt_inline_injection COMMAND StylerTests --inline-framework $<TARGET_FILE:QtInlineTargets> 1)
    set_tests_properties(qt_inline_injection PROPERTIES TIMEOUT 60)
endif()

if(MSVC)
    foreach(exe ControllerQtTestHost WindowChangerUI ControllerTestHost WindowStyler WindowInjector AdapterContractTests StyleTarget StylerTests WindowAudit WindowStyleHost QtStyleTargets QtInlineTargets XamlInlineTarget IslandTitleCheck Win32IslandFrameProbe)
        if(TARGET ${exe})
            if(exe STREQUAL "WindowStyler" OR exe STREQUAL "WindowInjector")
                set(manifest admin.manifest)
            else()
                set(manifest app.manifest)
            endif()
            target_link_options(${exe} PRIVATE /MANIFEST:EMBED /MANIFESTUAC:NO "/MANIFESTINPUT:${CMAKE_CURRENT_SOURCE_DIR}/${manifest}")
        endif()
    endforeach()
endif()

if(STYLER_WPF_SAMPLES)
    if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
        message(FATAL_ERROR "The optional WPF sample is configured for x64.")
    endif()
    add_custom_target(WpfStyleTargets ALL
        COMMAND ${DOTNET_EXECUTABLE} build "${CMAKE_CURRENT_SOURCE_DIR}/wpf/WpfStyleTargets.csproj"
            --configuration $<CONFIG> --output "${CMAKE_BINARY_DIR}/wpf"
            "-p:BaseIntermediateOutputPath=${CMAKE_BINARY_DIR}/obj/wpf/"
        VERBATIM)
    add_dependencies(StylerTests WpfStyleTargets)
endif()
