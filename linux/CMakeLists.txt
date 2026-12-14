# BlueWake for Linux (x86-64): the unchanged host, GXRuntime/Aurora (Dawn on
# Vulkan or OpenGL, SDL3) and the donor DSP, as windows/CMakeLists.txt builds
# them for Windows. The only Linux-specific sources are the entry shim, which
# fills in default paths beside the executable, the disc chooser (SDL3's
# native open-file dialog) and the crash reporter.
#
# Built by scripts/linux/build.py with gcc (the generated game-module chunks
# compile far faster under gcc than clang); see docs/LINUX.md.
cmake_minimum_required(VERSION 3.25)
project(bluewake_linux LANGUAGES C CXX)

if(NOT UNIX OR APPLE OR WIN32)
    message(FATAL_ERROR "linux/ builds BlueWake for Linux only")
endif()

get_filename_component(BLUEWAKE_REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)

# The setup window shows the release number, as the Windows build shows it under
# BlueWake.exe's properties. Both read version.json, so neither can fall behind.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${BLUEWAKE_REPO_ROOT}/version.json)
file(READ ${BLUEWAKE_REPO_ROOT}/version.json BLUEWAKE_VERSION_JSON)
string(JSON BLUEWAKE_VERSION GET "${BLUEWAKE_VERSION_JSON}" version)
if(NOT BLUEWAKE_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "version.json: expected a version like 0.9.0, got '${BLUEWAKE_VERSION}'")
endif()
configure_file(src/bluewake_version.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/bluewake_version.h @ONLY)
set(BLUEWAKE_RECOMPCORE ${BLUEWAKE_REPO_ROOT}/ref/recompcore CACHE PATH "The RecompCore checkout to build with")
set(GXRUNTIME_DIR ${BLUEWAKE_RECOMPCORE}/GXRuntime)
set(BLUEWAKE_HOST_SRC ${BLUEWAKE_REPO_ROOT}/runtime/host/src)

option(BLUEWAKE_LINUX_DEVELOPER_TRACING "Compile BLUEWAKE_TRACE_* probes into the host" OFF)
option(BLUEWAKE_LINUX_EXTRACTOR_ONLY "Build only the disc extractor, without the desktop renderer" OFF)
option(BLUEWAKE_LINUX_REGRESSION_TESTS "Build source-only Linux host regressions" OFF)

add_compile_options("-ffile-prefix-map=${BLUEWAKE_REPO_ROOT}/=")

# Tools the builder runs on the player's disc.
add_executable(bluewake_disc_extract
    ${BLUEWAKE_REPO_ROOT}/scripts/ios/disc_extract.c
    ${BLUEWAKE_REPO_ROOT}/apple/ios/src/disc_import.c)
target_include_directories(bluewake_disc_extract PRIVATE ${BLUEWAKE_REPO_ROOT}/apple/ios/src)

# Module preparation needs the same extractor, without configuring Dawn or SDL.
if(BLUEWAKE_LINUX_EXTRACTOR_ONLY)
    return()
endif()

add_subdirectory(${GXRUNTIME_DIR} gxruntime_build EXCLUDE_FROM_ALL)

set(BLUEWAKE_HOST_SOURCES
    ${BLUEWAKE_HOST_SRC}/main.c
    ${BLUEWAKE_HOST_SRC}/aram_dma.c
    ${BLUEWAKE_HOST_SRC}/audio_capture.c
    ${BLUEWAKE_HOST_SRC}/audio_watch.c
    ${BLUEWAKE_HOST_SRC}/ipl_sram.c
    ${BLUEWAKE_HOST_SRC}/card_runtime.c
    ${BLUEWAKE_HOST_SRC}/callback_delivery.c
    ${BLUEWAKE_HOST_SRC}/cycle_domain.c
    ${BLUEWAKE_HOST_SRC}/delivery_digest.c
    ${BLUEWAKE_HOST_SRC}/edge_intercepts.c
    ${BLUEWAKE_HOST_SRC}/return_census.c
    ${BLUEWAKE_HOST_SRC}/interrupt_sources.c
    ${BLUEWAKE_HOST_SRC}/cold_fallback.c
    ${BLUEWAKE_HOST_SRC}/external_memory.c
    ${BLUEWAKE_HOST_SRC}/fpu_context.c
    ${BLUEWAKE_HOST_SRC}/pad_event_schedule.c
    ${BLUEWAKE_HOST_SRC}/pad_waypoint.c
    ${BLUEWAKE_HOST_SRC}/pad_wire.c
    ${BLUEWAKE_HOST_SRC}/rel_scratch_allocator.c
    ${BLUEWAKE_HOST_SRC}/scheduler_contract.c
    ${BLUEWAKE_HOST_SRC}/fast_load.c
    ${BLUEWAKE_HOST_SRC}/dpad_menus.c
    ${BLUEWAKE_HOST_SRC}/jump_button.c
    ${BLUEWAKE_HOST_SRC}/climb.c
    ${BLUEWAKE_HOST_SRC}/save_state.c
    ${BLUEWAKE_HOST_SRC}/sprint.c
    ${BLUEWAKE_HOST_SRC}/turbo.c
    ${BLUEWAKE_HOST_SRC}/letterbox.c
    ${BLUEWAKE_HOST_SRC}/opening.c
    ${BLUEWAKE_HOST_SRC}/quick_doors.c
    ${BLUEWAKE_HOST_SRC}/haptics.c
    ${BLUEWAKE_HOST_SRC}/draw_tags.c
    ${BLUEWAKE_HOST_SRC}/forest_water.c
    ${BLUEWAKE_HOST_SRC}/hd_look.c
    ${BLUEWAKE_HOST_SRC}/fps_watch.c
    ${BLUEWAKE_HOST_SRC}/perf_monitor.c
    ${BLUEWAKE_HOST_SRC}/game_options.c
    ${BLUEWAKE_HOST_SRC}/settings_menu.cpp
    ${BLUEWAKE_HOST_SRC}/desktop_menu.cpp
    ${BLUEWAKE_HOST_SRC}/desktop_settings.cpp
    ${BLUEWAKE_HOST_SRC}/texture_pack_menu.cpp
    ${BLUEWAKE_HOST_SRC}/dolphin_save_menu.cpp
    ${BLUEWAKE_REPO_ROOT}/apple/ios/src/dolphin_save_import.c
    ${BLUEWAKE_HOST_SRC}/wwhd/formats.cpp
    ${BLUEWAKE_HOST_SRC}/wwhd/addrlib.cpp
    ${BLUEWAKE_HOST_SRC}/wwhd/hd.cpp
    ${BLUEWAKE_HOST_SRC}/wwhd/imaging.cpp
    ${BLUEWAKE_HOST_SRC}/wwhd/sha256.cpp
    ${BLUEWAKE_HOST_SRC}/wwhd/ui.cpp
    ${BLUEWAKE_HOST_SRC}/wwhd/pack.cpp
    ${BLUEWAKE_HOST_SRC}/wwhd/output_staging.cpp
    ${BLUEWAKE_HOST_SRC}/wwhd/import_job.cpp
    ${BLUEWAKE_HOST_SRC}/wwhd/disc_image.cpp
    ${BLUEWAKE_HOST_SRC}/wwhd/wiiu_disc.cpp
    ${BLUEWAKE_HOST_SRC}/mouse_camera.c)

add_executable(bluewake
    src/linux_entry.c
    src/linux_disc.c
    src/linux_steam.c
    src/linux_setup.cpp
    ${BLUEWAKE_REPO_ROOT}/apple/ios/src/disc_import_stages.c
    ${BLUEWAKE_REPO_ROOT}/apple/ios/src/disc_import.c
    src/linux_crash.cpp
    ${BLUEWAKE_HOST_SOURCES})
# The unchanged host keeps its own entry point under another name; the shim
# owns main() and hands over after setting the defaults.
set_source_files_properties(${BLUEWAKE_HOST_SRC}/main.c PROPERTIES
    COMPILE_DEFINITIONS "main=bluewake_host_main")
target_link_libraries(bluewake PRIVATE gxruntime GXRuntime::aurora xxhash ZLIB::ZLIB ${CMAKE_DL_LIBS} pthread)
include("${BLUEWAKE_REPO_ROOT}/cmake/wwhd_disc_crypto.cmake")
target_link_libraries(bluewake PRIVATE bluewake_wwhd_disc_crypto)
if(TARGET imgui)
    target_link_libraries(bluewake PRIVATE imgui)
endif()
set_target_properties(bluewake PROPERTIES LINKER_LANGUAGE CXX OUTPUT_NAME bluewake)
target_include_directories(bluewake PRIVATE
    ${CMAKE_CURRENT_BINARY_DIR}/generated
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${BLUEWAKE_HOST_SRC}
    ${BLUEWAKE_REPO_ROOT}/windows/src
    ${BLUEWAKE_REPO_ROOT}/apple/ios/src
    ${GXRUNTIME_DIR}/include
    ${BLUEWAKE_RECOMPCORE}/Source/Core/Core/PowerPC/StaticRecomp)
target_compile_definitions(bluewake PRIVATE
    DOLRECOMP_CPU_HEADER="core/cpu.h"
    BLUEWAKE_ENABLE_DEVELOPER_TRACING=$<BOOL:${BLUEWAKE_LINUX_DEVELOPER_TRACING}>
    BLUEWAKE_EDGE_CENSUS=0
    BLUEWAKE_LINUX=1)

# The donor DSP (Dolphin's DSP interpreter and its high-level Zelda ucode, from
# RecompCore) compiled from source, with only the Common services it needs
# (apple/ios/src/dsp_common_shim.cpp), as on iOS and Windows.
set(_donor ${BLUEWAKE_RECOMPCORE})
set(_dsp ${_donor}/Source/Core/Core/DSP)
add_library(bluewake_dsp_donor STATIC
    ${_dsp}/DSPAccelerator.cpp ${_dsp}/DSPAnalyzer.cpp ${_dsp}/DSPAssembler.cpp
    ${_dsp}/DSPCaptureLogger.cpp ${_dsp}/DSPCodeUtil.cpp ${_dsp}/DSPCore.cpp
    ${_dsp}/DSPDisassembler.cpp ${_dsp}/DSPHWInterface.cpp ${_dsp}/DSPMemoryMap.cpp
    ${_dsp}/DSPStacks.cpp ${_dsp}/DSPTables.cpp ${_dsp}/LabelMap.cpp
    ${_dsp}/Interpreter/DSPIntArithmetic.cpp ${_dsp}/Interpreter/DSPIntBranch.cpp
    ${_dsp}/Interpreter/DSPIntExtOps.cpp ${_dsp}/Interpreter/DSPIntLoadStore.cpp
    ${_dsp}/Interpreter/DSPIntMisc.cpp ${_dsp}/Interpreter/DSPIntMultiplier.cpp
    ${_dsp}/Interpreter/DSPIntTables.cpp ${_dsp}/Interpreter/DSPInterpreter.cpp
    ${_dsp}/Jit/DSPEmitterBase.cpp
    ${_donor}/Source/Core/Core/HW/DSPHLE/DSPHLE.cpp
    ${_donor}/Source/Core/Core/HW/DSPHLE/MailHandler.cpp
    ${_donor}/Source/Core/Core/HW/DSPHLE/UCodes/AESnd.cpp
    ${_donor}/Source/Core/Core/HW/DSPHLE/UCodes/ASnd.cpp
    ${_donor}/Source/Core/Core/HW/DSPHLE/UCodes/AX.cpp
    ${_donor}/Source/Core/Core/HW/DSPHLE/UCodes/AXWii.cpp
    ${_donor}/Source/Core/Core/HW/DSPHLE/UCodes/CARD.cpp
    ${_donor}/Source/Core/Core/HW/DSPHLE/UCodes/GBA.cpp
    ${_donor}/Source/Core/Core/HW/DSPHLE/UCodes/INIT.cpp
    ${_donor}/Source/Core/Core/HW/DSPHLE/UCodes/ROM.cpp
    ${_donor}/Source/Core/Core/HW/DSPHLE/UCodes/UCodes.cpp
    ${_donor}/Source/Core/Core/HW/DSPHLE/UCodes/Zelda.cpp
    ${_donor}/Source/Core/Core/HW/DSPHLE/UCodes/ZeldaUCodesTable.cpp
    ${BLUEWAKE_REPO_ROOT}/apple/ios/src/dsp_common_shim.cpp)
target_include_directories(bluewake_dsp_donor PUBLIC
    ${_donor}/Source/Core ${_donor}/Source ${_donor}/Externals
    ${_donor}/Externals/xxhash/xxHash
    ${BLUEWAKE_REPO_ROOT}/apple/ios/dsp_generated)
# No _M_X86_64: that selects Dolphin's x64 DSP JIT, and BlueWake runs the DSP
# interpreter everywhere (DSPEmitterNull), as on iOS and Windows.
target_compile_definitions(bluewake_dsp_donor PUBLIC
    _ARCH_64=1 FMT_EXCEPTIONS=0
    __STDC_CONSTANT_MACROS __STDC_LIMIT_MACROS)
target_compile_features(bluewake_dsp_donor PUBLIC cxx_std_23)
target_compile_options(bluewake_dsp_donor PRIVATE -fno-strict-aliasing -w)
target_link_libraries(bluewake_dsp_donor PUBLIC fmt::fmt xxhash ZLIB::ZLIB)

add_library(bluewake_dsp_adapter STATIC
    ${BLUEWAKE_HOST_SRC}/dsp_adapter.cpp
    ${BLUEWAKE_HOST_SRC}/dsp_adapter_c.cpp
    ${BLUEWAKE_HOST_SRC}/dsp_adapter_donor_stubs.cpp
    ${BLUEWAKE_HOST_SRC}/dsp_hle_backend.cpp)
target_link_libraries(bluewake_dsp_adapter PUBLIC bluewake_dsp_donor)
target_compile_definitions(bluewake PRIVATE BLUEWAKE_HAS_DSP_ADAPTER=1)
target_link_libraries(bluewake PRIVATE bluewake_dsp_adapter)

if(BLUEWAKE_LINUX_REGRESSION_TESTS)
    include("${BLUEWAKE_REPO_ROOT}/cmake/picto_peek_test.cmake")
    enable_testing()
    # The native-math oracle requires a local player-owned module and remains an
    # explicit build; the synthetic guard and work-pool tests remain public-safe.
    include("${BLUEWAKE_REPO_ROOT}/cmake/native_math_tests.cmake")
    bluewake_add_native_math_tests()
    add_subdirectory(${BLUEWAKE_REPO_ROOT}/tests/native_work_pool native_work_pool_tests)

    add_executable(bluewake_fast_blocks_test EXCLUDE_FROM_ALL ${BLUEWAKE_REPO_ROOT}/tests/fast_blocks_test.c)
    target_include_directories(bluewake_fast_blocks_test PRIVATE
        ${GXRUNTIME_DIR}/include
        ${BLUEWAKE_RECOMPCORE}/Source/Core/Core/PowerPC/StaticRecomp)
    target_link_libraries(bluewake_fast_blocks_test PRIVATE ${CMAKE_DL_LIBS})

    add_executable(bluewake_cycle_domain_test
        ${BLUEWAKE_REPO_ROOT}/tests/cycle_domain_test.c ${BLUEWAKE_HOST_SRC}/cycle_domain.c)
    add_executable(bluewake_interrupt_sources_test
        ${BLUEWAKE_REPO_ROOT}/tests/interrupt_sources_test.c
        ${BLUEWAKE_HOST_SRC}/cycle_domain.c ${BLUEWAKE_HOST_SRC}/interrupt_sources.c)
    add_executable(bluewake_delivery_digest_test
        ${BLUEWAKE_REPO_ROOT}/tests/delivery_digest_test.c ${BLUEWAKE_HOST_SRC}/delivery_digest.c)
    add_executable(bluewake_composite_dispatch_loop_test
        ${BLUEWAKE_REPO_ROOT}/tests/composite_dispatch_loop_test.c
        ${BLUEWAKE_REPO_ROOT}/cmake/composite/dispatch_loop.c)
    add_executable(bluewake_edge_intercepts_test
        ${BLUEWAKE_REPO_ROOT}/tests/edge_intercepts_test.c
        ${BLUEWAKE_HOST_SRC}/edge_intercepts.c ${BLUEWAKE_HOST_SRC}/game_options.c ${BLUEWAKE_HOST_SRC}/card_runtime.c)
    add_executable(bluewake_card_state_loaded_test ${BLUEWAKE_REPO_ROOT}/tests/card_state_loaded_test.c)
    target_include_directories(bluewake_card_state_loaded_test PRIVATE ${BLUEWAKE_HOST_SRC})
    target_link_libraries(bluewake_card_state_loaded_test PRIVATE gxruntime)
    set_target_properties(bluewake_card_state_loaded_test PROPERTIES LINKER_LANGUAGE CXX)
    foreach(_case marker saved kept)
        add_test(NAME bluewake_card_state_loaded_${_case}_test COMMAND bluewake_card_state_loaded_test ${_case})
    endforeach()
    foreach(TEST_NAME cycle_domain interrupt_sources delivery_digest composite_dispatch_loop edge_intercepts)
        set(TEST_TARGET bluewake_${TEST_NAME}_test)
        target_include_directories(${TEST_TARGET} PRIVATE
            ${BLUEWAKE_HOST_SRC} ${BLUEWAKE_REPO_ROOT}/cmake/composite)
        target_link_libraries(${TEST_TARGET} PRIVATE gxruntime)
        set_target_properties(${TEST_TARGET} PROPERTIES LINKER_LANGUAGE CXX)
        add_test(NAME ${TEST_TARGET} COMMAND ${TEST_TARGET})
    endforeach()

    # The direct-call check (cmake/composite/direct_calls.h): in this optimized
    # build the constant addresses take the plain check, as in the game module.
    add_executable(bluewake_direct_calls_test
        ${BLUEWAKE_REPO_ROOT}/tests/direct_calls_test.c
        ${BLUEWAKE_REPO_ROOT}/cmake/composite/direct_calls.c)
    target_include_directories(bluewake_direct_calls_test PRIVATE
        ${GXRUNTIME_DIR}/include ${BLUEWAKE_REPO_ROOT}/cmake/composite ${BLUEWAKE_REPO_ROOT}/tests)
    target_compile_definitions(bluewake_direct_calls_test PRIVATE
        BLUEWAKE_EDGE_FILTER=1 BW_EDGE_WATCH_INCLUDE="direct_call_watch.inc")
    add_test(NAME bluewake_direct_calls_test COMMAND bluewake_direct_calls_test)

    # Source-only contracts for helpers awaiting whole-module qualification.
    foreach(_variant plain global cache)
        set(TEST_TARGET bluewake_gather_memory_${_variant}_test)
        add_executable(${TEST_TARGET}
            ${BLUEWAKE_REPO_ROOT}/tests/gather_memory_test.c
            ${BLUEWAKE_REPO_ROOT}/cmake/composite/gather_pipe.c)
        target_include_directories(${TEST_TARGET} PRIVATE
            ${BLUEWAKE_REPO_ROOT}/cmake/composite ${GXRUNTIME_DIR}/tests)
        target_link_libraries(${TEST_TARGET} PRIVATE gxruntime)
        set_target_properties(${TEST_TARGET} PROPERTIES LINKER_LANGUAGE CXX)
        if(_variant STREQUAL "global")
            target_compile_definitions(${TEST_TARGET} PRIVATE
                BW_GUEST_MEM1=bw_test_mem1 BW_GUEST_MEM1_SIZE=0x02000000u)
        elseif(_variant STREQUAL "cache")
            target_compile_definitions(${TEST_TARGET} PRIVATE BLUEWAKE_GATHER_ALIAS_CACHE=1)
        endif()
        add_test(NAME ${TEST_TARGET} COMMAND ${TEST_TARGET})
    endforeach()

    # RecompCore #48's guest-alias resolver against the registration-order rule it
    # implements (11 million accesses, overlapping sets, removes, page edges).
    foreach(_variant plain global)
        set(TEST_TARGET bluewake_guest_alias_lookup_${_variant}_test)
        add_executable(${TEST_TARGET} ${GXRUNTIME_DIR}/tests/guest_alias_lookup_test.c)
        target_link_libraries(${TEST_TARGET} PRIVATE gxruntime)
        set_target_properties(${TEST_TARGET} PROPERTIES LINKER_LANGUAGE CXX)
        if(_variant STREQUAL "global")
            target_compile_definitions(${TEST_TARGET} PRIVATE
                BW_GUEST_MEM1=bw_test_mem1 BW_GUEST_MEM1_SIZE=0x02000000u)
        endif()
        add_test(NAME ${TEST_TARGET} COMMAND ${TEST_TARGET})
    endforeach()

    # The host's gather-writer selection, including Linux's batching default (#531).
    add_executable(bluewake_gather_host_test
        ${BLUEWAKE_REPO_ROOT}/tests/gather_host_test.c
        ${BLUEWAKE_REPO_ROOT}/cmake/composite/gather_pipe.c)
    target_include_directories(bluewake_gather_host_test PRIVATE
        ${GXRUNTIME_DIR}/include ${BLUEWAKE_REPO_ROOT}/cmake/composite ${BLUEWAKE_HOST_SRC})
    target_link_libraries(bluewake_gather_host_test PRIVATE gxruntime)
    set_target_properties(bluewake_gather_host_test PROPERTIES LINKER_LANGUAGE CXX)
    add_test(NAME bluewake_gather_host_test COMMAND bluewake_gather_host_test)
    # Smooth Motion: blending, verdicts, pacing and its overload/verdict counts.
    add_executable(bluewake_frame_interp_test ${GXRUNTIME_DIR}/graphics/aurora/tests/frame_interp_test.cpp)
    target_link_libraries(bluewake_frame_interp_test PRIVATE gxruntime GXRuntime::aurora GXRuntime::gxcore)
    add_test(NAME bluewake_frame_interp_test COMMAND bluewake_frame_interp_test)
    set_tests_properties(bluewake_frame_interp_test PROPERTIES TIMEOUT 30)

    # Efficient soft effects: which draws take the half-size buffer, their runs,
    # and that the buffer blended once equals each quad blended in turn.
    add_executable(bluewake_soft_effects_test ${GXRUNTIME_DIR}/graphics/aurora/tests/soft_effects_test.cpp)
    target_link_libraries(bluewake_soft_effects_test PRIVATE GXRuntime::gxcore)
    add_test(NAME bluewake_soft_effects_test COMMAND bluewake_soft_effects_test)
    set_tests_properties(bluewake_soft_effects_test PROPERTIES TIMEOUT 30)

    add_executable(bluewake_linux_steam_test ${BLUEWAKE_REPO_ROOT}/tests/linux_steam_test.c)
    add_test(NAME bluewake_linux_steam_test COMMAND bluewake_linux_steam_test)
    set_tests_properties(bluewake_linux_steam_test PROPERTIES TIMEOUT 30)

    add_executable(bluewake_linux_disc_test ${BLUEWAKE_REPO_ROOT}/tests/linux_disc_test.c)
    target_include_directories(bluewake_linux_disc_test PRIVATE ${BLUEWAKE_HOST_SRC} ${BLUEWAKE_REPO_ROOT}/apple/ios/src)
    target_link_libraries(bluewake_linux_disc_test PRIVATE gxruntime GXRuntime::aurora xxhash)
    set_target_properties(bluewake_linux_disc_test PROPERTIES LINKER_LANGUAGE CXX)
    add_test(NAME bluewake_linux_disc_test COMMAND bluewake_linux_disc_test)
    set_tests_properties(bluewake_linux_disc_test PROPERTIES TIMEOUT 30)

    add_executable(bluewake_disc_space_test
        ${BLUEWAKE_REPO_ROOT}/tests/disc_space_test.c
        ${BLUEWAKE_REPO_ROOT}/apple/ios/src/disc_import.c)
    target_include_directories(bluewake_disc_space_test PRIVATE ${BLUEWAKE_REPO_ROOT}/apple/ios/src)
    set_target_properties(bluewake_disc_space_test PROPERTIES LINKER_LANGUAGE CXX)
    add_test(NAME bluewake_disc_space_test COMMAND bluewake_disc_space_test)
    set_tests_properties(bluewake_disc_space_test PROPERTIES TIMEOUT 30)

    add_executable(bluewake_disc_import_cancel_test
        ${BLUEWAKE_REPO_ROOT}/tests/disc_import_cancel_test.c)
    target_include_directories(bluewake_disc_import_cancel_test PRIVATE
        ${BLUEWAKE_REPO_ROOT}/apple/ios/src)
    set_target_properties(bluewake_disc_import_cancel_test PROPERTIES LINKER_LANGUAGE CXX)
    add_test(NAME bluewake_disc_import_cancel_test COMMAND bluewake_disc_import_cancel_test)
    set_tests_properties(bluewake_disc_import_cancel_test PROPERTIES TIMEOUT 60)

    # What text a disc carries (#652): the message archives and the font, and
    # the record the first run writes beside the game files.
    add_executable(bluewake_disc_text_scan_test
        ${BLUEWAKE_REPO_ROOT}/tests/disc_text_scan_test.c)
    target_include_directories(bluewake_disc_text_scan_test PRIVATE
        ${BLUEWAKE_REPO_ROOT}/apple/ios/src)
    set_target_properties(bluewake_disc_text_scan_test PROPERTIES LINKER_LANGUAGE CXX)
    add_test(NAME bluewake_disc_text_scan_test COMMAND bluewake_disc_text_scan_test)
    set_tests_properties(bluewake_disc_text_scan_test PROPERTIES TIMEOUT 60)

    add_executable(bluewake_disc_import_stages_test
        ${BLUEWAKE_REPO_ROOT}/tests/disc_import_stages_test.c
        ${BLUEWAKE_REPO_ROOT}/apple/ios/src/disc_import_stages.c)
    target_include_directories(bluewake_disc_import_stages_test PRIVATE ${BLUEWAKE_REPO_ROOT}/apple/ios/src)
    add_test(NAME bluewake_disc_import_stages_test COMMAND bluewake_disc_import_stages_test)

    add_executable(bluewake_crash_text_test ${BLUEWAKE_REPO_ROOT}/tests/crash_text_test.c)
    add_test(NAME bluewake_crash_text_test COMMAND bluewake_crash_text_test)

    add_executable(bluewake_launch_marker_test ${BLUEWAKE_REPO_ROOT}/tests/launch_marker_test.c)
    target_include_directories(bluewake_launch_marker_test PRIVATE ${BLUEWAKE_HOST_SRC})
    add_test(NAME bluewake_launch_marker_test COMMAND bluewake_launch_marker_test)

    add_executable(bluewake_settings_state_test ${BLUEWAKE_REPO_ROOT}/tests/settings_state_test.cpp)
    target_compile_features(bluewake_settings_state_test PRIVATE cxx_std_20)
    target_include_directories(bluewake_settings_state_test PRIVATE ${GXRUNTIME_DIR}/graphics/aurora/include)
    add_test(NAME bluewake_settings_state_test COMMAND bluewake_settings_state_test)

    add_executable(bluewake_settings_table_test ${BLUEWAKE_REPO_ROOT}/tests/settings_table_test.cpp)
    target_compile_features(bluewake_settings_table_test PRIVATE cxx_std_20)
    add_test(NAME bluewake_settings_table_test COMMAND bluewake_settings_table_test)

    add_executable(bluewake_texture_pack_status_test ${BLUEWAKE_REPO_ROOT}/tests/texture_pack_status_test.cpp)
    target_compile_features(bluewake_texture_pack_status_test PRIVATE cxx_std_20)
    add_test(NAME bluewake_texture_pack_status_test COMMAND bluewake_texture_pack_status_test)

    add_executable(bluewake_perf_monitor_platform_test
        ${BLUEWAKE_REPO_ROOT}/tests/perf_monitor_platform_test.cpp
        ${BLUEWAKE_HOST_SRC}/perf_monitor.c)
    target_compile_features(bluewake_perf_monitor_platform_test PRIVATE cxx_std_20)
    target_include_directories(bluewake_perf_monitor_platform_test PRIVATE ${BLUEWAKE_HOST_SRC})
    target_compile_options(bluewake_perf_monitor_platform_test PRIVATE -Wall -Wextra -Werror)
    target_link_libraries(bluewake_perf_monitor_platform_test PRIVATE ${CMAKE_DL_LIBS})
    add_test(NAME bluewake_perf_monitor_platform_test COMMAND bluewake_perf_monitor_platform_test)
    set_tests_properties(bluewake_perf_monitor_platform_test PROPERTIES TIMEOUT 30)

    add_executable(bluewake_settings_file_test ${BLUEWAKE_REPO_ROOT}/tests/settings_file_test.cpp)
    target_compile_features(bluewake_settings_file_test PRIVATE cxx_std_20)
    target_include_directories(bluewake_settings_file_test PRIVATE ${GXRUNTIME_DIR}/graphics/aurora/include)
    add_test(NAME bluewake_settings_file_test COMMAND bluewake_settings_file_test)

    add_executable(bluewake_input_remap_test ${BLUEWAKE_REPO_ROOT}/tests/input_remap_test.cpp)
    target_compile_features(bluewake_input_remap_test PRIVATE cxx_std_20)
    target_include_directories(bluewake_input_remap_test PRIVATE ${GXRUNTIME_DIR}/graphics/aurora/include)
    target_link_libraries(bluewake_input_remap_test PRIVATE ${AURORA_SDL3_TARGET})
    add_test(NAME bluewake_input_remap_test COMMAND bluewake_input_remap_test)
    set_tests_properties(bluewake_input_remap_test PROPERTIES TIMEOUT 15)

    add_executable(bluewake_save_state_test ${BLUEWAKE_REPO_ROOT}/tests/save_state_test.c ${BLUEWAKE_HOST_SRC}/save_state.c)
    target_include_directories(bluewake_save_state_test PRIVATE ${BLUEWAKE_HOST_SRC})
    target_link_libraries(bluewake_save_state_test PRIVATE ZLIB::ZLIB)
    add_test(NAME bluewake_save_state_test COMMAND bluewake_save_state_test)

    add_executable(bluewake_restart_request_test ${BLUEWAKE_REPO_ROOT}/tests/restart_request_test.cpp)
    add_test(NAME bluewake_restart_request_test COMMAND bluewake_restart_request_test)

    # Shared host tests that reach Linux just by building from main, the same
    # way they reach Windows: the deferred-DVD-completion queue and the cache
    # flush fallback. dvd_completion needs ZLIB for save_state.c's checksum.
    include("${BLUEWAKE_REPO_ROOT}/cmake/host_state_save_test.cmake")
    target_link_libraries(bluewake_host_state_save_failure_test PRIVATE ZLIB::ZLIB)
    include("${BLUEWAKE_REPO_ROOT}/cmake/dvd_completion_test.cmake")
    target_include_directories(bluewake_dvd_completion_test PRIVATE ${BLUEWAKE_HOST_SRC} ${GXRUNTIME_DIR}/include)
    target_link_libraries(bluewake_dvd_completion_test PRIVATE gxruntime ZLIB::ZLIB)
    set_target_properties(bluewake_dvd_completion_test PROPERTIES LINKER_LANGUAGE CXX)
    include("${BLUEWAKE_REPO_ROOT}/cmake/cache_flush_fallback_test.cmake")
    include("${BLUEWAKE_REPO_ROOT}/cmake/wwhd_import_job_test.cmake")
    include("${BLUEWAKE_REPO_ROOT}/cmake/wwhd_disc_image_test.cmake")
    target_link_libraries(bluewake_cache_flush_fallback_test PRIVATE gxruntime)
    set_target_properties(bluewake_cache_flush_fallback_test PROPERTIES LINKER_LANGUAGE CXX)
endif()

# Aurora's bundled pipeline cache (the same seed the Windows build ships).
set(BLUEWAKE_PIPELINE_SEED "${BLUEWAKE_REPO_ROOT}/windows/resources/initial_pipeline_cache.db")
add_custom_command(TARGET bluewake POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${BLUEWAKE_PIPELINE_SEED}" $<TARGET_FILE_DIR:bluewake>
    VERBATIM)
