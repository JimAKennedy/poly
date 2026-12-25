cmake_minimum_required(VERSION 3.16.0)

# The vendored VST3 SDK (fetched below) still ships sub-project CMakeLists with
# `cmake_minimum_required(VERSION 3.x)` where x < 3.10 (e.g. base/CMakeLists.txt),
# which CMake >= 3.31 flags with a deprecation warning and CMake 4.x will hard-
# error on. We do not control those third-party files (FetchContent re-fetches
# them), so raise the *minimum* policy version any stale `cmake_minimum_required`
# is allowed to request. 3.10 is the lowest value that clears the deprecation
# without silently upgrading policies we haven't audited. This propagates into
# the FetchContent sub-builds, so no per-configure -D flag is needed in the build
# script or CI workflows. Our own policies stay governed by the 3.16 line above.
if(NOT DEFINED CMAKE_POLICY_VERSION_MINIMUM)
    set(CMAKE_POLICY_VERSION_MINIMUM 3.10 CACHE STRING
        "Minimum policy version for stale third-party cmake_minimum_required calls")
endif()

# macOS 11 (Big Sur) is the minimum. Xcode 27's libc++ refuses an older
# deployment target with a #warning that -Werror promotes to an error in every
# translation unit, so 10.15 can no longer be built with a current toolchain.
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

project(poly
    VERSION 0.2.0
    DESCRIPTION "Polymetric drum pattern generator"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# --- Build options ---
option(POLY_ENGINE_ONLY "Build only the engine library and tests (no VST3 SDK)" OFF)

if(EMSCRIPTEN)
    set(POLY_ENGINE_ONLY ON CACHE BOOL "" FORCE)
endif()
option(ENABLE_ASAN "Enable AddressSanitizer" OFF)
option(ENABLE_UBSAN "Enable UndefinedBehaviorSanitizer" OFF)
option(ENABLE_TSAN "Enable ThreadSanitizer" OFF)
option(ENABLE_COVERAGE "Enable code coverage" OFF)
option(BUILD_VISUAL_TESTS "Build visual regression tests" OFF)
option(BUILD_INTERACTION_TESTS "Build headless UI interaction tests" OFF)
# OS09 (open-source-launch M002/S02): tests/CMakeLists.txt gated its libFuzzer
# targets on this option for months while nothing declared it, so the fuzzer
# built on no machine. Declared here beside the sanitizer options it is run
# with; the nightly in .github/workflows/sanitizers.yml turns it on with Clang.
option(BUILD_FUZZ_TESTS "Build the libFuzzer targets under tests/fuzz (needs Clang with -fsanitize=fuzzer)" OFF)

# jk-standards warning-flags adoption, in two phases. The roster from
# cmake/jk_warnings.cmake is applied to every first-party target; whether a
# warning is fatal depends on the target.
#
# poly_engine is at full conformance (open-source-launch M002/S03, OS11): its
# 65 warning sites were burned down and POLY_ENGINE_WARNINGS_FATAL, ON by
# default, makes a new engine warning fail the build on the change that
# introduced it — locally and on every CI compiler (GCC, Clang, MSVC,
# Emscripten). Tests, tools and the plugin still carry their pre-existing
# signedness and float-conversion sites and follow POLY_WARNINGS_FATAL, OFF
# until their own burndown; the count is recorded in
# docs/plans/open-source-launch/M002-decisions.md.
option(POLY_WARNINGS_FATAL "Treat the jk-standards warning set as errors (-Werror/-WX) for every first-party target" OFF)
option(POLY_ENGINE_WARNINGS_FATAL "Treat the jk-standards warning set as errors for poly_engine (the tests, tools and plugin follow POLY_WARNINGS_FATAL)" ON)

if(ENABLE_ASAN)
    add_compile_options(-fsanitize=address -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address)
elseif(ENABLE_UBSAN)
    add_compile_options(-fsanitize=undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=undefined)
elseif(ENABLE_TSAN)
    add_compile_options(-fsanitize=thread)
    add_link_options(-fsanitize=thread)
endif()

if(ENABLE_COVERAGE)
    add_compile_options(--coverage -fprofile-arcs -ftest-coverage)
    add_link_options(--coverage)
endif()

# The fuzz targets link -fsanitize=fuzzer, which instruments only their own
# translation unit. Without this every engine .cpp is a black box to
# libFuzzer's coverage feedback: the first seeded run reached 40 edges in the
# MIDI reader after 780k executions. fuzzer-no-link adds the instrumentation
# without the runtime, so poly_engine guides the search and the targets alone
# carry main.
if(BUILD_FUZZ_TESTS)
    add_compile_options(-fsanitize=fuzzer-no-link)
endif()

# --- Warnings ---
# cmake/jk_warnings.cmake is VENDORED verbatim from jk-standards
# (conventions/warning-flags.md), the reference implementation of the gated
# warning-flags standard, adopted via the copy-with-checksum path. The checksum
# keeps the vendored copy honest: a local edit silently forks poly's warning set
# from the standard, and the fork stays invisible until a diagnostic that should
# have failed a build quietly does not. To update, re-vendor from the upstream
# tag and refresh JK_WARNINGS_SHA256.
#   Upstream: https://github.com/JimAKennedy/jk-standards cmake/jk_warnings.cmake @ v0.5.0
set(JK_WARNINGS_SHA256 "cde085e90f2efe9feb84cbb9f79d43a29e21b8d3169efc83fb996f336008701b")
file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/cmake/jk_warnings.cmake" _jk_warnings_actual_sha)
if(NOT _jk_warnings_actual_sha STREQUAL JK_WARNINGS_SHA256)
    message(FATAL_ERROR
        "cmake/jk_warnings.cmake has drifted from the pinned jk-standards module "
        "(expected ${JK_WARNINGS_SHA256}, got ${_jk_warnings_actual_sha}). "
        "Re-vendor from the upstream tag and update JK_WARNINGS_SHA256.")
endif()
include(cmake/jk_warnings.cmake)

# Wrapper: apply the standard's roster, then demote -Werror/-WX to non-fatal
# for the targets whose burndown has not landed. CMake exposes the just-defined
# jk_target_warnings under the _jk_target_warnings alias when we override the
# name, so we delegate to the vendored implementation and only add the demotion
# flags. poly_engine is exempt from the demotion while
# POLY_ENGINE_WARNINGS_FATAL is ON; everything else is exempt only under
# POLY_WARNINGS_FATAL.
function(jk_target_warnings target)
    _jk_target_warnings(${target})
    set(_jkw_fatal ${POLY_WARNINGS_FATAL})
    if(target STREQUAL "poly_engine" AND POLY_ENGINE_WARNINGS_FATAL)
        set(_jkw_fatal ON)
    endif()
    if(NOT _jkw_fatal AND TARGET ${target})
        get_target_property(_jkw_type ${target} TYPE)
        if(NOT _jkw_type STREQUAL "INTERFACE_LIBRARY")
            target_compile_options(${target} PRIVATE
                $<$<CXX_COMPILER_ID:MSVC>:/WX->
                $<$<OR:$<CXX_COMPILER_ID:Clang>,$<CXX_COMPILER_ID:AppleClang>,$<CXX_COMPILER_ID:GNU>>:-Wno-error>)
        endif()
    endif()
endfunction()

if(NOT POLY_ENGINE_ONLY)
    # --- VST3 SDK via FetchContent ---
    include(FetchContent)
    FetchContent_Declare(vst3sdk
        GIT_REPOSITORY https://github.com/steinbergmedia/vst3sdk.git
        GIT_TAG        cc2adc90382dded9e347caf74e4532f1458715db # v3.7.12_build_20
    )

    set(SMTG_ENABLE_VST3_HOSTING_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(SMTG_ENABLE_VST3_PLUGIN_EXAMPLES  OFF CACHE BOOL "" FORCE)
    # No first-party target links VSTGUI after M053/S05 (native editor deleted;
    # WebUI is choc-webview). Turn SDK VSTGUI support off so the vstgui/
    # vstgui_uidescription/vstgui_support targets are never configured or built.
    set(SMTG_ENABLE_VSTGUI_SUPPORT        OFF CACHE BOOL "" FORCE)
    set(SMTG_RUN_VST_VALIDATOR            OFF CACHE BOOL "Run VST3 validator as post-build step")
    set(SMTG_CREATE_PLUGIN_LINK           OFF CACHE BOOL "" FORCE)

    # --- AudioUnit v2 support (macOS + Xcode generator ONLY) ---
    # The Steinberg AU wrapper (public.sdk/source/vst/auwrapper) is hard-gated on
    # `XCODE AND SMTG_ENABLE_AUV2_BUILDS` in SMTG_AddVST3AuV2.cmake, and the SDK's
    # setupCoreAudioSupport() only enables AUv2 when it can locate an AudioUnitSDK.
    # We fetch Apple's AudioUnitSDK and point SMTG_AUDIOUNIT_SDK_PATH at it BEFORE
    # the vst3sdk is made available, so its setupCoreAudioSupport() picks it up and
    # flips SMTG_ENABLE_AUV2_BUILDS on. This whole block is skipped under the Ninja
    # generator (XCODE is false there), so the existing VST3/test/pluginval CI legs
    # are completely unaffected — the AU path is purely additive.
    if(XCODE)
        FetchContent_Declare(audiounitsdk
            GIT_REPOSITORY https://github.com/apple/AudioUnitSDK.git
            # Apple tags releases as `AudioUnitSDK-<ver>`, not a bare `<ver>` —
            # the bare `1.1.0` is not a valid ref and the clone fails once the
            # FetchContent cache misses (see M051 CI: cache-miss surfaced it).
            GIT_TAG        AudioUnitSDK-1.1.0
            # AudioUnitSDK is consumed as a source tree (its AudioUnitSDK.xcodeproj is
            # built by the wrapper's PRE_BUILD step). Steer FetchContent away from
            # add_subdirectory so it never injects its own targets into our build.
            SOURCE_SUBDIR  do-not-add-this-subdir
        )
        FetchContent_MakeAvailable(audiounitsdk)
        set(SMTG_AUDIOUNIT_SDK_PATH "${audiounitsdk_SOURCE_DIR}" CACHE PATH "" FORCE)
        set(SMTG_ENABLE_AUV2_BUILDS ON CACHE BOOL "" FORCE)
        # The AU CI leg configures with -DCMAKE_OSX_ARCHITECTURES=arm64 (single
        # arch), but the SDK defaults SMTG_BUILD_UNIVERSAL_BINARY=ON, which forces
        # x86_64;arm64 onto the SDK/plugin/AU targets via smtg_target_setup_universal_binary.
        # poly_engine honours the arm64-only global, so the plugin's x86_64 slice
        # fails to find poly_engine symbols at link. Force single-arch to match.
        set(SMTG_BUILD_UNIVERSAL_BINARY OFF CACHE BOOL "" FORCE)
        # Ship the component ad-hoc signed (per D004 — no Developer-ID/notarization
        # yet, and GitHub runners have no "Apple Development" identity). The SDK's
        # default codesign identity would fail the poly_au post-build codesign; "-"
        # selects ad-hoc, matching the -adhoc_codesign already applied at link.
        set(SMTG_CODE_SIGN_IDENTITY_MAC "-" CACHE STRING "" FORCE)
    endif()

    FetchContent_MakeAvailable(vst3sdk)

    # Isolate the third-party VST3 SDK targets from the first-party warning set.
    # The jk-standards module's jk_suppress_sdk_warnings() takes one target (it
    # FATAL_ERRORs on a non-target), so iterate the SDK targets we build and
    # suppress only the ones this configuration actually defined.
    foreach(_sdk_target
        vstgui vstgui_uidescription vstgui_support
        sdk sdk_common sdk_hosting base pluginterfaces)
        if(TARGET ${_sdk_target})
            jk_suppress_sdk_warnings(${_sdk_target})
        endif()
    endforeach()
endif()

# --- groove-spec via FetchContent ---
# The language a groove document is written in, and the reader and evaluator for
# it (groove-spec M001/S02, PS03). It is outside the POLY_ENGINE_ONLY block
# because poly_engine links it in every build, the WASM one included. The pin is
# the commit the tag names, not the tag, so it cannot move. Its tests are off
# when it is not the top-level project.
include(FetchContent)
FetchContent_Declare(groovespec
    GIT_REPOSITORY https://github.com/JimAKennedy/groove-spec.git
    GIT_TAG        3998d39593f1bcba069e9cada3b5d83adc9b32cd # v2.1.0
)
FetchContent_MakeAvailable(groovespec)
foreach(_groovespec_target groovespec groovespec_json)
    jk_suppress_sdk_warnings(${_groovespec_target})
endforeach()

# --- Subdirectories ---
add_subdirectory(engine)

if(NOT POLY_ENGINE_ONLY)
    add_subdirectory(plugin)
    # open-source-launch M001/S01 (OS01): the version a DAW displays comes from
    # project(poly VERSION …) and nowhere else. The SDK helper generates
    # projectversion.h (FULL_VERSION_STR et al.) from the project version and
    # adds PROJECT_BINARY_DIR to the target's includes — but it writes the file
    # into the *current* binary dir, so it must be called from this top-level
    # list, where the two are the same directory. plugids.h reads
    # FULL_VERSION_STR from it; scripts/check-version-source.mjs fails if a
    # literal returns.
    smtg_target_configure_version_file(poly_plugin)
    add_subdirectory(tools/harness)
    add_subdirectory(tools/midi_probe)
endif()

# --- WASM build (Emscripten) ---
if(EMSCRIPTEN)
    add_executable(poly_wasm engine/src/wasm_api.cpp)
    target_link_libraries(poly_wasm PRIVATE poly_engine)
    target_include_directories(poly_wasm PRIVATE engine/include)

    set(POLY_EXPORTED_FUNCTIONS
        "_poly_create"
        "_poly_destroy"
        "_poly_preset_count"
        "_poly_preset_name"
        "_poly_preset_description"
        "_poly_load_preset"
        "_poly_render"
        "_poly_event_count"
        "_poly_event_buffer"
        "_poly_emission_count"
        "_poly_emission_buffer"
        "_poly_emission_fields_per_event"
        "_poly_active_lane_count"
        "_poly_macro_value"
        "_poly_set_macro"
        "_poly_edit_lane_int"
        "_poly_edit_lane_float"
        "_poly_lane_int"
        "_poly_lane_float"
        "_poly_lane_pattern"
        "_poly_lane_micro_timing_ptr"
        "_poly_lane_accents_ptr"
        "_poly_lane_cells_ptr"
        "_poly_lane_fixed_pattern"
        "_poly_lane_envelope_count"
        "_poly_lane_envelope_active"
        "_poly_lane_envelope_target"
        "_poly_lane_envelope_period"
        "_poly_lane_envelope_depth"
        "_poly_import_midi"
        "_poly_revert_import"
        "_poly_action_set_euclid"
        "_poly_action_toggle_step"
        "_poly_action_apply_preset"
        "_poly_action_apply_preset_to_scene"
        "_poly_action_select_scene"
        "_poly_scene_select"
        "_poly_set_morph"
        "_poly_morph_amount"
        "_poly_copy_scenes"
        "_poly_action_set_fixed_step"
        "_poly_action_set_micro_timing"
        "_poly_action_set_accent"
        "_poly_action_set_cells"
        "_poly_action_clear_cells"
        "_poly_action_set_envelope"
        "_poly_action_remove_envelope"
        "_poly_seed"
        "_poly_set_seed"
        "_poly_set_active_lane_count"
        "_poly_trigger_manual_fill"
        "_poly_set_chain_enabled"
        "_poly_chain_enabled"
        "_poly_set_chain_mode"
        "_poly_chain_mode"
        "_poly_chain_entry_count"
        "_poly_chain_add_entry"
        "_poly_chain_remove_entry"
        "_poly_set_chain_entry_scene"
        "_poly_set_chain_entry_bars"
        "_poly_chain_entry_scene"
        "_poly_chain_entry_bars"
        "_poly_load_spec"
        "_poly_spec_max_bytes"
        "_poly_spec_lane_name"
        "_poly_spec_notice_count"
        "_poly_spec_notice"
        "_poly_spec_refusal_count"
        "_poly_spec_refusal_kind"
        "_poly_spec_refusal_reason"
        "_poly_spec_refusal_lane"
        "_poly_spec_refusal_line"
        "_poly_spec_refusal_column"
        "_poly_spec_undo_scene"
        "_poly_undo_spec"
        "_poly_copy_scene"
        "_poly_piece_loaded"
        "_poly_piece_chosen"
        "_poly_choose_piece"
        "_poly_set_piece_playback"
        "_poly_copy_piece"
        "_poly_copy_passage"
        "_poly_piece_json"
        "_poly_piece_position_json"
        "_malloc"
        "_free"
    )
    list(JOIN POLY_EXPORTED_FUNCTIONS "," POLY_EXPORTED_FUNCTIONS_STR)

    target_link_options(poly_wasm PRIVATE
        "SHELL:-s MODULARIZE=1"
        "SHELL:-s EXPORT_ES6=1"
        "SHELL:-s EXPORTED_FUNCTIONS=[${POLY_EXPORTED_FUNCTIONS_STR}]"
        "SHELL:-s EXPORTED_RUNTIME_METHODS=[ccall,cwrap,getValue,UTF8ToString,HEAP8,HEAPU8,HEAP16,HEAPU16,HEAP32,HEAPU32,HEAPF32,HEAPF64]"
        "SHELL:-s ALLOW_MEMORY_GROWTH=0"
        "SHELL:-s INITIAL_MEMORY=16777216"
        "SHELL:-s NO_EXIT_RUNTIME=1"
        "SHELL:-s ENVIRONMENT=web"
        -O2
    )

    set_target_properties(poly_wasm PROPERTIES
        OUTPUT_NAME "poly_engine"
        SUFFIX ".js"
    )
endif()

enable_testing()
add_subdirectory(tests)
