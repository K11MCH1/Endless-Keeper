# BuildTargets.cmake - source collection, executables, per-target flags + linking.

file(GLOB_RECURSE KEEPERFX_SOURCES_C   CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/*.c")
file(GLOB_RECURSE KEEPERFX_SOURCES_CXX CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/*.cpp")

# Functional-test harness is off by default (FTEST_DEBUG defaults to 0).
list(FILTER KEEPERFX_SOURCES_C   EXCLUDE REGEX "/src/ftests/")
list(FILTER KEEPERFX_SOURCES_CXX EXCLUDE REGEX "/src/ftests/")

# Desktop platform filtering (matches the hand Makefiles).
if(WIN32)
    list(FILTER KEEPERFX_SOURCES_CXX EXCLUDE REGEX "/PlatformLinux\\.cpp$")
elseif(UNIX AND NOT APPLE)
    list(FILTER KEEPERFX_SOURCES_CXX EXCLUDE REGEX "/PlatformWindows\\.cpp$")
    list(FILTER KEEPERFX_SOURCES_CXX EXCLUDE REGEX "/WindowCompositorWin\\.cpp$")
endif()

# Window icon
if(NOT WIN32)
    set(KFX_ICON_PNG "${CMAKE_SOURCE_DIR}/res/keeperfx_icon256-24bpp.png")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${KFX_ICON_PNG}")
    file(READ "${KFX_ICON_PNG}" _icon_hex HEX)
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _icon_bytes "${_icon_hex}")
    set(KFX_ICON_C "${CMAKE_BINARY_DIR}/generated/window_icon.c")
    file(WRITE "${KFX_ICON_C}.in"
        "const unsigned char kfx_window_icon_png[] = {${_icon_bytes}};\n"
        "const unsigned int kfx_window_icon_png_size = sizeof(kfx_window_icon_png);\n")
    configure_file("${KFX_ICON_C}.in" "${KFX_ICON_C}" COPYONLY)
    list(APPEND KEEPERFX_SOURCES_C "${KFX_ICON_C}")
endif()

add_executable(keeperfx       ${KEEPERFX_SOURCES_C} ${KEEPERFX_SOURCES_CXX})
add_executable(keeperfx_hvlog ${KEEPERFX_SOURCES_C} ${KEEPERFX_SOURCES_CXX})

# Research (candidate 10): undefined-behaviour checks without a runtime library (MinGW GCC has no libubsan): the
# endless world's own sources are compiled so that undefined behaviour executes an illegal instruction; the game's
# crash handler then logs where. A test build only.
option(KFX_UBSAN_TRAP "Trap on undefined behaviour in the endless world sources (test builds)" OFF)
if(KFX_UBSAN_TRAP)
    file(GLOB _kfx_ub_sources ${CMAKE_SOURCE_DIR}/src/world_*.c)
    list(APPEND _kfx_ub_sources ${CMAKE_SOURCE_DIR}/src/net_state.c ${CMAKE_SOURCE_DIR}/src/kfx_jobs.c)
    set_source_files_properties(${_kfx_ub_sources} PROPERTIES COMPILE_OPTIONS
        "-fsanitize=signed-integer-overflow,shift,integer-divide-by-zero,bounds,null,unreachable,vla-bound,return,bool,enum;-fsanitize-undefined-trap-on-error")
endif()
# Link-time optimisation (candidate 4 of 2026-11-11: the turn 29% shorter on a 50-dungeon server). Off by default: the
# link takes 10 to 20 minutes, and that the game behaves the same has not been proven yet (the replays can't verify
# a chunked world while the chunk manager's budget is in wall-clock time).
option(KFX_LTO "Link-time optimisation for keeperfx (a slower link, a faster game)" ON)
if(KFX_LTO)
    set_target_properties(keeperfx PROPERTIES INTERPROCEDURAL_OPTIMIZATION ON)
endif()
target_compile_definitions(keeperfx       PUBLIC BFDEBUG_LEVEL=0)
target_compile_definitions(keeperfx_hvlog PUBLIC BFDEBUG_LEVEL=10)

set(KFX_TARGETS keeperfx keeperfx_hvlog)

# This changes how each translation unit addresses the live Game, never its layout.
option(ENDLESS_WIN_WRITE_WATCH "Test native Windows Game dirty-page reporting" OFF)
option(ENDLESS_LOCAL_PERFORMANCE "Enable local Endless save and drawing defaults on Windows" ${MINGW})
if(ENDLESS_LOCAL_PERFORMANCE AND WIN32 AND MINGW)
    foreach(_t IN LISTS KFX_TARGETS)
        target_compile_definitions(${_t} PRIVATE ENDLESS_LOCAL_PERFORMANCE=1)
    endforeach()
endif()
if(ENDLESS_WIN_WRITE_WATCH OR (ENDLESS_LOCAL_PERFORMANCE AND WIN32 AND MINGW))
    if(NOT WIN32 OR NOT MINGW)
        message(FATAL_ERROR "ENDLESS_WIN_WRITE_WATCH requires Windows MinGW")
    endif()
    foreach(_t IN LISTS KFX_TARGETS)
        target_compile_definitions(${_t} PRIVATE ENDLESS_WIN_WRITE_WATCH=1)
    endforeach()
endif()

if(WIN32)
    foreach(_t IN LISTS KFX_TARGETS)
        target_sources(${_t} PRIVATE "${CMAKE_SOURCE_DIR}/res/keeperfx_stdres.rc")
    endforeach()

    # bfd is slow; prefer LLD when it's actually available (LINKER_TYPE needs
    # CMake >= 3.29, harmlessly ignored on older CMake). MSYS2 doesn't ship an
    # i686 lld at all (only mingw64/ucrt64/clang64), so forcing LLD
    # unconditionally breaks the 32-bit MinGW build with "collect2.exe: fatal
    # error: cannot find 'ld'" - detect it instead of assuming it's there.
    find_program(KFX_LLD_LINKER NAMES ld.lld ld.lld.exe)
    if(KFX_LLD_LINKER)
        foreach(_t IN LISTS KFX_TARGETS)
            set_property(TARGET ${_t} PROPERTY LINKER_TYPE LLD)
        endforeach()
    endif()

    if(NOT MSVC)
        # keeperfx.exe itself is statically linked against libgcc/libstdc++
        # (see apply_keeperfx_link_flags), but vcpkg builds its own packages
        # (openal-soft, fmt) with that toolchain's own default flags, which
        # link them dynamically against libgcc_s_dw2-1.dll/libstdc++-6.dll/
        # libwinpthread-1.dll. Those normally live alongside the compiler
        # itself in a standard MinGW layout - copy them next to the exe so
        # the game can actually launch (no install step needed for this).
        get_filename_component(_kfx_mingw_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
        foreach(_t IN LISTS KFX_TARGETS)
            foreach(_dll libgcc_s_dw2-1.dll libgcc_s_seh-1.dll libstdc++-6.dll libwinpthread-1.dll)
                if(EXISTS "${_kfx_mingw_bin}/${_dll}")
                    add_custom_command(TARGET ${_t} POST_BUILD
                        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                            "${_kfx_mingw_bin}/${_dll}" "$<TARGET_FILE_DIR:${_t}>"
                        VERBATIM)
                endif()
            endforeach()
        endforeach()
    endif()
endif()

foreach(_t IN LISTS KFX_TARGETS)
    # Put src/ on the include path so sources in subdirectories (src/kfx/platform/, ...)
    # can use "pre_inc.h" and "kfx/platform/Foo.h" style includes.
    target_include_directories(${_t} PRIVATE "${CMAKE_SOURCE_DIR}/src")
    apply_keeperfx_warnings(${_t})
    apply_keeperfx_link_flags(${_t})
    kfx_link_dependencies(${_t})
    apply_windows_system_libs(${_t})
    apply_keeperfx_debug_split(${_t})
    # Tracy profiler (FetchContent target — compiled from source, matches CRT).
    if(KEEPERFX_TRACY AND TARGET TracyClient)
        target_link_libraries(${_t} PRIVATE TracyClient)
    endif()
endforeach()

option(ENDLESS_COMPACT_BUCKETS "Use 32-bit links within the Win64 drawing pool" OFF)
if((ENDLESS_COMPACT_BUCKETS OR ENDLESS_LOCAL_PERFORMANCE) AND WIN32 AND MINGW AND CMAKE_SIZEOF_VOID_P EQUAL 8)
    set_property(SOURCE "${CMAKE_SOURCE_DIR}/src/engine_render.c"
        "${CMAKE_SOURCE_DIR}/src/kfx/renderer/opengl/GLWorldViewRenderer.cpp"
        "${CMAKE_SOURCE_DIR}/src/kfx/renderer/vulkan/VkWorldViewRenderer.cpp"
        APPEND PROPERTY COMPILE_DEFINITIONS ENDLESS_COMPACT_BUCKETS=1)
endif()

# Optional page copier for the Windows experiment. Keep default builds independent of Cargo.
option(ENDLESS_RUST_SNAPSHOT "Compile the optional Windows 7 Rust snapshot worker" OFF)
if(ENDLESS_RUST_SNAPSHOT)
    if(NOT WIN32 OR NOT MINGW)
        message(FATAL_ERROR "ENDLESS_RUST_SNAPSHOT requires Windows MinGW")
    endif()
    find_program(EK_SNAPSHOT_CARGO cargo HINTS "$ENV{HOME}/.cargo/bin" REQUIRED)
    if(CMAKE_SIZEOF_VOID_P EQUAL 4)
        set(snapshot_target i686-win7-windows-gnu)
    else()
        set(snapshot_target x86_64-win7-windows-gnu)
    endif()
    set(snapshot_dir "${CMAKE_SOURCE_DIR}/rust/ek_rust")
    set(snapshot_lib "${CMAKE_BINARY_DIR}/rust/${snapshot_target}/release/libek_rust.a")
    add_custom_command(OUTPUT "${snapshot_lib}"
        COMMAND "${EK_SNAPSHOT_CARGO}" +nightly-2026-11-20 build --release --locked --offline
            -Z build-std=std,panic_abort --manifest-path "${snapshot_dir}/Cargo.toml" --target "${snapshot_target}"
            --target-dir "${CMAKE_BINARY_DIR}/rust" -j 1
        DEPENDS "${snapshot_dir}/src/lib.rs" "${snapshot_dir}/Cargo.toml" "${snapshot_dir}/Cargo.lock"
        VERBATIM)
    add_custom_target(ek_snapshot_build DEPENDS "${snapshot_lib}")
    set_property(SOURCE "${CMAKE_SOURCE_DIR}/src/kfx/save/SaveManager.cpp" APPEND PROPERTY
        COMPILE_DEFINITIONS ENDLESS_RUST_SNAPSHOT=1)
    foreach(_t IN LISTS KFX_TARGETS)
        add_dependencies(${_t} ek_snapshot_build)
        target_link_libraries(${_t} PRIVATE "${snapshot_lib}" kernel32 advapi32 ntdll userenv ws2_32)
    endforeach()
endif()

kfx_status("BUILD" "${CMAKE_CXX_COMPILER_ID} -> keeperfx, keeperfx_hvlog")

# Save format tests (tests/save): links only the save codec, the field tables and zlib, no game code.
# Off by default. Build with -DKFX_SAVE_TESTS=ON, run with ctest.
option(KFX_SAVE_TESTS "Build the save format tests (kfx_save_tests)" OFF)
if(KFX_SAVE_TESTS)
    enable_testing()
    file(GLOB KFX_SAVE_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_SOURCE_DIR}/src/kfx/save/core/*.cpp" "${CMAKE_SOURCE_DIR}/src/kfx/save/core/schema/*.c")
    add_executable(kfx_save_tests
        "${CMAKE_SOURCE_DIR}/tests/save/kfx_save_tests.c"
        "${CMAKE_SOURCE_DIR}/tools/save-tool/save_digest.c"
        "${CMAKE_SOURCE_DIR}/tools/save-tool/save_validate.c"
        ${KFX_SAVE_SOURCES})
    target_include_directories(kfx_save_tests PRIVATE
        "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/tools/save-tool" "${KFX_CENTITOML_SRC}"
        $<TARGET_PROPERTY:kfx_sdl3,INTERFACE_INCLUDE_DIRECTORIES>)
    target_compile_definitions(kfx_save_tests PRIVATE BFDEBUG_LEVEL=0 DEBUG=0)
    if(WIN32)
        target_link_libraries(kfx_save_tests PRIVATE zlib_static)
    else()
        target_link_libraries(kfx_save_tests PRIVATE PkgConfig::ZLIB)
    endif()
    add_test(NAME kfx_save_tests COMMAND kfx_save_tests)
    kfx_status("TESTS" "kfx_save_tests (ctest)")
endif()
