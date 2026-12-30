cmake_minimum_required(VERSION 3.22)
project(VisualStudioTitleResearch LANGUAGES CXX)
find_program(DOTNET_EXECUTABLE dotnet REQUIRED)
set(CMAKE_CXX_STANDARD 20)

set(revision "")
foreach(file CMakeLists.txt ResearchAdapter.csproj ResearchEntry.cs CaptionButtons.cs FloatingTitle.cs LeadingTitleColumn.cs ../../managed-restore.cs ../../wpf-caption-suppression.cs ../../wpf-light.cs ../../wpf-native-caption.cs ../../wpf-inline.cpp ../../adapter-api.h)
    file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/${file}" part)
    string(APPEND revision "${part}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${file}")
endforeach()
string(SHA256 revision "${revision}")
string(SUBSTRING "${revision}" 0 12 revision)
set(managed "MacdowsVsTitle-${revision}")
set(core "MacdowsVsTitleCore-${revision}")
set(build_root "${CMAKE_BINARY_DIR}/managed/${revision}")
add_custom_command(OUTPUT "${build_root}/net48/${managed}.dll" "${build_root}/net8/${core}.dll"
    COMMAND "${DOTNET_EXECUTABLE}" build "${CMAKE_CURRENT_SOURCE_DIR}/ResearchAdapter.csproj"
        -c Release -f net48 -o "${build_root}/net48" "-p:AssemblyName=${managed}" --artifacts-path "${build_root}/artifacts"
    COMMAND "${DOTNET_EXECUTABLE}" build "${CMAKE_CURRENT_SOURCE_DIR}/ResearchAdapter.csproj"
        -c Release -f net8.0-windows -o "${build_root}/net8" "-p:AssemblyName=${core}" --artifacts-path "${build_root}/artifacts"
    DEPENDS ResearchAdapter.csproj ResearchEntry.cs CaptionButtons.cs FloatingTitle.cs LeadingTitleColumn.cs ../../managed-restore.cs ../../wpf-caption-suppression.cs ../../wpf-light.cs ../../wpf-native-caption.cs VERBATIM)
add_custom_target(VisualStudioTitleManaged DEPENDS "${build_root}/net48/${managed}.dll" "${build_root}/net8/${core}.dll")
add_library(MacdowsVisualStudioTitle SHARED ../../wpf-inline.cpp)
target_compile_definitions(MacdowsVisualStudioTitle PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
    STYLER_WPF_MANAGED=L"${managed}.dll" STYLER_WPF_CORE=L"${core}.dll" STYLER_WPF_CORE_NAME=L"${core}")
set_target_properties(MacdowsVisualStudioTitle PROPERTIES OUTPUT_NAME "MacdowsVisualStudioTitle-${revision}-$<LOWER_CASE:$<CONFIG>>")
add_dependencies(MacdowsVisualStudioTitle VisualStudioTitleManaged)
add_custom_command(TARGET MacdowsVisualStudioTitle POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "${build_root}/net48/${managed}.dll" "${build_root}/net8/${core}.dll" "$<TARGET_FILE_DIR:MacdowsVisualStudioTitle>" VERBATIM)

if(NOT CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    set(visual_studio_title_revision "${revision}" PARENT_SCOPE)
    set(visual_studio_title_managed "${managed}.dll;${core}.dll" PARENT_SCOPE)
endif()
