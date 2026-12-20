# Same Dear ImGui release as the Windows launcher. For offline builds pass
# -DFETCHCONTENT_SOURCE_DIR_IMGUI=/path/to/imgui-1.92.4.
include(FetchContent)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()
if(NOT FETCHCONTENT_SOURCE_DIR_IMGUI AND EXISTS "${PROJECT_SOURCE_DIR}/out/deps/imgui-1.92.4/imgui.h")
    set(FETCHCONTENT_SOURCE_DIR_IMGUI "${PROJECT_SOURCE_DIR}/out/deps/imgui-1.92.4")
endif()
FetchContent_Declare(imgui URL https://github.com/ocornut/imgui/archive/refs/tags/v1.92.4.tar.gz)
FetchContent_MakeAvailable(imgui)

add_library(ek_imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdlrenderer3.cpp)
target_include_directories(ek_imgui SYSTEM PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_link_libraries(ek_imgui PUBLIC kfx_sdl3)

add_executable(ek-launcher launcher.cpp engine_view.cpp heart_sound.cpp fx.cpp net.cpp linux.cpp)
find_package(Threads REQUIRED)
target_link_libraries(ek-launcher PRIVATE ek_imgui Threads::Threads)
target_compile_options(ek-launcher PRIVATE -Wall -Wextra -Werror)
# The shared UI includes the engine's configured ver_defs.h.
set_source_files_properties(launcher.cpp PROPERTIES COMPILE_OPTIONS "-Wno-unused-function")
set_target_properties(ek-launcher PROPERTIES INSTALL_RPATH "$ORIGIN/lib")
file(GLOB launcher_data CONFIGURE_DEPENDS lang/*.po lang/own.txt linux-originals.txt)
foreach(resource IN LISTS launcher_data)
    get_filename_component(name "${resource}" NAME)
    configure_file("${resource}" "ek-launcher-data/${name}" COPYONLY)
endforeach()
configure_file(update_linux.py ek-launcher-data/update_linux.py COPYONLY)
install(FILES ${launcher_data} update_linux.py DESTINATION ek-launcher-data)
configure_file(header.png ek-header.png COPYONLY)
install(TARGETS ek-launcher RUNTIME DESTINATION .)
install(FILES header.png DESTINATION . RENAME ek-header.png)
install(FILES ${imgui_SOURCE_DIR}/LICENSE.txt DESTINATION licenses RENAME imgui.txt)
