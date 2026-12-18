# Included by the pinned Launcher's top-level CMakeLists.txt after s4ui/s4midi.
set(S4_LINK_SDK "" CACHE PATH "Blob-verified Ableton Link checkout")
if(NOT EXISTS "${S4_LINK_SDK}/AbletonLinkConfig.cmake")
  message(FATAL_ERROR "Set S4_LINK_SDK to the verified Link 4.1.1 dependency directory")
endif()
include("${S4_LINK_SDK}/AbletonLinkConfig.cmake")
add_executable(link-ui src/ui.cpp)
target_link_libraries(link-ui PRIVATE s4ui)
add_executable(s4-linkd daemon/main.cpp)
target_include_directories(s4-linkd PRIVATE daemon jack-headers)
target_link_libraries(s4-linkd PRIVATE Ableton::Link dl pthread atomic)
# The existing s4midi target is shared: never preload two MIDI injectors.

set_target_properties(link-ui s4-linkd PROPERTIES BUILD_WITH_INSTALL_RPATH TRUE INSTALL_RPATH "$ORIGIN/lib")

# Test-only CLAP harness; hardware controls are unsupported, so it is not shipped.
add_library(esc-link-receiver MODULE receiver/receiver.cpp)
target_include_directories(esc-link-receiver PRIVATE daemon receiver/sdk/include)
target_link_libraries(esc-link-receiver PRIVATE pthread atomic)
set_target_properties(esc-link-receiver PROPERTIES PREFIX "" OUTPUT_NAME "ESC_LINK_RECEIVER_010" SUFFIX ".clap"
  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN TRUE
  BUILD_WITH_INSTALL_RPATH TRUE INSTALL_RPATH "$ORIGIN/lib")
add_executable(link-receiver-check receiver/tests/host.cpp)
target_include_directories(link-receiver-check PRIVATE daemon receiver/sdk/include)
target_compile_options(link-receiver-check PRIVATE -UNDEBUG)
target_link_libraries(link-receiver-check PRIVATE dl pthread atomic)
set_target_properties(link-receiver-check PROPERTIES BUILD_WITH_INSTALL_RPATH TRUE INSTALL_RPATH "$ORIGIN/../lib")

add_library(esc-link-pd-receiver MODULE receiver/pd/receiver.cpp)
target_include_directories(esc-link-pd-receiver PRIVATE daemon receiver/pd/sdk)
target_compile_definitions(esc-link-pd-receiver PRIVATE PDINSTANCE=1)
target_link_libraries(esc-link-pd-receiver PRIVATE pthread atomic)
set_target_properties(esc-link-pd-receiver PROPERTIES PREFIX "" OUTPUT_NAME "esc_link_receive_v110~" SUFFIX ".pd_linux"
  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN TRUE
  BUILD_WITH_INSTALL_RPATH TRUE INSTALL_RPATH "$ORIGIN/lib")

add_executable(link-ipv4ll-run src/ipv4ll-run.cpp)
