# Opt-in only for Windows hosts with multiple window_manager 0.3.9 engines.
# Include after flutter/generated_plugins.cmake. Keep the upstream plugin and
# its license in the dependency tree. Never edit the shared pub cache.
function(window_changer_isolate_legacy_channel)
  get_target_property(folder window_manager_plugin SOURCE_DIR)
  get_target_property(sources window_manager_plugin SOURCES)
  set(original "${folder}/window_manager_plugin.cpp")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${original}")
  file(READ "${original}" code)
  string(REPLACE "\r\n" "\n" code "${code}")
  string(SHA256 digest "${code}")
  if(NOT digest STREQUAL "f7ecc9b0a9569a60675005cabb68ee09a298601b276513fdd2819f0561f25d4b"
      OR NOT "window_manager_plugin.cpp" IN_LIST sources)
    message(FATAL_ERROR "Expected the stock Windows window_manager 0.3.9 plugin. Remove the owned-window include for other versions.")
  endif()

  # Keep registration and teardown on the same registrar. A process-wide
  # channel routes owner events to the last engine and is reset by its exit.
  string(FIND "${code}" "std::unique_ptr<" start)
  string(FIND "${code}" "class WindowManagerPlugin" stop)
  math(EXPR length "${stop} - ${start}")
  string(SUBSTRING "${code}" ${start} ${length} member)
  string(REPLACE "${member}" "" code "${code}")
  string(REPLACE " private:\n" " private:\n  ${member}" code "${code}")
  set(create "  auto plugin = std::make_unique<WindowManagerPlugin>(registrar);")
  string(REPLACE "${create}\n" "" code "${code}")
  string(REPLACE "  channel = std::make_unique" "${create}\n  plugin->channel = std::make_unique" code "${code}")
  string(REPLACE "  channel->SetMethodCallHandler" "  plugin->channel->SetMethodCallHandler" code "${code}")

  # The stock registrar allocates one manager per engine and drops the raw
  # pointer during plugin destruction. Release it with the engine instead.
  string(REPLACE "WindowManager* window_manager;" "std::unique_ptr<WindowManager> window_manager;" code "${code}")
  string(REPLACE "window_manager = new WindowManager();" "window_manager = std::make_unique<WindowManager>();" code "${code}")

  set(generated "${CMAKE_CURRENT_BINARY_DIR}/window_manager_owned.cpp")
  # The plugin target lives in another directory. The generated source must
  # exist at configure time even with the older Flutter CMake policy set.
  if(EXISTS "${generated}")
    file(READ "${generated}" previous)
  endif()
  if(NOT "${previous}" STREQUAL "${code}")
    file(WRITE "${generated}" "${code}")
  endif()
  list(REMOVE_ITEM sources "window_manager_plugin.cpp")
  list(APPEND sources "${generated}")
  set_property(TARGET window_manager_plugin PROPERTY SOURCES "${sources}")
  target_include_directories(window_manager_plugin PRIVATE "${folder}")
endfunction()

window_changer_isolate_legacy_channel()
