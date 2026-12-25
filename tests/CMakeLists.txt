include(FetchContent)
FetchContent_Declare(googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG        v1.14.0
)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

# In every build: groove-spec's conformance cases are JSON, and they run without
# the VST3 SDK.
FetchContent_Declare(nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG        v3.11.3
)
set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(nlohmann_json)

enable_testing()

add_executable(poly_tests
    aksak_swing_tests.cpp
    constraint_tests.cpp
    correlated_noise_tests.cpp
    emission_tests.cpp
    euclidean_tests.cpp
    envelope_tests.cpp
    fill_tests.cpp
    fitter_tests.cpp
    golden_tests.cpp
    groove_piece_tests.cpp
    groove_spec_conformance_tests.cpp
    groove_spec_tests.cpp
    kotekan_mode_tests.cpp
    lane_name_tests.cpp
    dynamic_shaping_tests.cpp
    subdivision_profile_tests.cpp
    response_gate_tests.cpp
    step_weight_tests.cpp
    swing_curve_tests.cpp
    tihai_tests.cpp
    swing_humanize_tests.cpp
    macro_tests.cpp
    midi_capture_tests.cpp
    midi_reader_tests.cpp
    note_sequence_tests.cpp
    offline_render_tests.cpp
    params_def_tests.cpp
    piece_render_tests.cpp
    plugin_tests.cpp
    preset_tests.cpp
    preset_conformance_tests.cpp
    central_african_preset_tests.cpp
    sanitize_tests.cpp
    scene_tests.cpp
    seed_lock_tests.cpp
    state_migration_tests.cpp
    smf_writer_tests.cpp
    wasm_api_envelope_gap_slot_tests.cpp
    wasm_api_m006_tests.cpp
    wasm_api_spec_tests.cpp
    fixed_pattern_wrap_tests.cpp
    write_envelope_body_version_tests.cpp
    state_io_header_hygiene_tests.cpp
    groovestate_copy_benchmark.cpp
    time_signature_tests.cpp
)

target_link_libraries(poly_tests
    PRIVATE poly_engine groovespec::groovespec_json nlohmann_json::nlohmann_json GTest::gtest_main
)

target_compile_definitions(poly_tests
    PRIVATE GROOVE_SPEC_DIR="${groovespec_SOURCE_DIR}"
)

jk_target_warnings(poly_tests)

include(GoogleTest)
gtest_discover_tests(poly_tests)

# --- Fuzz targets (open-source-launch M002/S02; need Clang with libFuzzer) ---
#
# Three executables, built only under BUILD_FUZZ_TESTS (declared in the
# top-level CMakeLists.txt beside the sanitizer options):
#   fuzz_state_io     — saved state through readGrooveState/readSceneState and
#                       a render of whatever survived
#   fuzz_midi_reader  — a dropped .mid through parseSMF, the fitter, and the
#                       importMidiToLane path both UI surfaces call
#   fuzz_seed_corpus  — `fuzz_seed_corpus <dir>` writes well-formed seeds into
#                       <dir>/state_io and <dir>/midi_reader (generated, not
#                       committed, so they always match the current formats)
# The nightly in .github/workflows/sanitizers.yml builds all three with Clang
# and ASan, seeds, and runs each fuzzer for a bounded time; the `fuzz` token in
# .jk/validations.yml is the local mirror.
if(BUILD_FUZZ_TESTS)
    foreach(target IN ITEMS fuzz_state_io fuzz_midi_reader)
        add_executable(${target} fuzz/${target}.cpp)
        target_link_libraries(${target} PRIVATE poly_engine)
        target_compile_features(${target} PRIVATE cxx_std_20)
        target_compile_options(${target} PRIVATE -fsanitize=fuzzer)
        target_link_options(${target} PRIVATE -fsanitize=fuzzer)
        jk_target_warnings(${target})
    endforeach()

    add_executable(fuzz_seed_corpus fuzz/seed_corpus.cpp)
    target_link_libraries(fuzz_seed_corpus PRIVATE poly_engine)
    target_compile_features(fuzz_seed_corpus PRIVATE cxx_std_20)
    jk_target_warnings(fuzz_seed_corpus)
endif()

# --- Bridge Contract Tests (require VST3 SDK for ParamID types) ---
if(NOT POLY_ENGINE_ONLY)
    FetchContent_Declare(choc
        GIT_REPOSITORY https://github.com/Tracktion/choc.git
        GIT_TAG 5685fb59db9e60d31a35df7bff0ce7967beaaf25
    )
    FetchContent_MakeAvailable(choc)

    add_executable(poly_bridge_tests
        bridge_contract_tests.cpp
        ${CMAKE_SOURCE_DIR}/plugin/source/webui/bridge_serialization.cpp
    )

    target_link_libraries(poly_bridge_tests PRIVATE
        poly_engine
        GTest::gtest_main
        sdk
        nlohmann_json::nlohmann_json
    )

    if(APPLE)
        target_link_libraries(poly_bridge_tests PRIVATE "-framework CoreFoundation")
    endif()

    target_include_directories(poly_bridge_tests PRIVATE
        ${CMAKE_SOURCE_DIR}/plugin/source
        ${PROJECT_BINARY_DIR} # projectversion.h, generated for poly_plugin (OS01); these targets compile plugin sources directly
        ${CMAKE_SOURCE_DIR}/engine/include
        ${choc_SOURCE_DIR}
    )

    target_compile_definitions(poly_bridge_tests PRIVATE
        FIXTURE_DIR="${CMAKE_SOURCE_DIR}/webui/tests/fixtures"
        SCHEMA_DIR="${CMAKE_SOURCE_DIR}/webui"
    )

    target_compile_features(poly_bridge_tests PRIVATE cxx_std_20)
    jk_target_warnings(poly_bridge_tests)
    gtest_discover_tests(poly_bridge_tests)
endif()

# --- Host Integration Tests (require VST3 SDK) ---
if(NOT POLY_ENGINE_ONLY)
    add_executable(poly_host_tests
        host/host_tests.cpp
        host/groove_spec_host_tests.cpp
        host/scene_update_tests.cpp
        host/piece_host_tests.cpp
        host/poly_test_host.cpp
        ${CMAKE_SOURCE_DIR}/plugin/source/processor.cpp
        ${CMAKE_SOURCE_DIR}/plugin/source/controller_base.cpp
        ${CMAKE_SOURCE_DIR}/plugin/source/webui/bridge_serialization.cpp
        ${vst3sdk_SOURCE_DIR}/public.sdk/source/common/memorystream.cpp
    )

    target_link_libraries(poly_host_tests PRIVATE
        poly_engine
        GTest::gtest_main
        sdk
        sdk_hosting
        nlohmann_json::nlohmann_json
    )

    if(APPLE)
        target_link_libraries(poly_host_tests PRIVATE "-framework CoreFoundation")
    endif()

    target_include_directories(poly_host_tests PRIVATE
        ${CMAKE_SOURCE_DIR}/plugin/source
        ${PROJECT_BINARY_DIR} # projectversion.h, generated for poly_plugin (OS01); these targets compile plugin sources directly
        ${CMAKE_SOURCE_DIR}/engine/include
    )

    target_compile_definitions(poly_host_tests PRIVATE
        GOLDEN_DIR="${CMAKE_SOURCE_DIR}/tests/golden"
        FIXTURE_DIR="${CMAKE_SOURCE_DIR}/tests/fixtures"
    )

    target_compile_features(poly_host_tests PRIVATE cxx_std_20)
    jk_target_warnings(poly_host_tests)
    gtest_discover_tests(poly_host_tests)

    # --- Probe Tests (require VST3 SDK + Poly processor + probe) ---
    add_executable(poly_probe_tests
        host/probe_tests.cpp
        host/poly_test_host.cpp
        ${CMAKE_SOURCE_DIR}/plugin/source/processor.cpp
        ${CMAKE_SOURCE_DIR}/plugin/source/controller_base.cpp
        ${CMAKE_SOURCE_DIR}/tools/midi_probe/source/probe_processor.cpp
        ${vst3sdk_SOURCE_DIR}/public.sdk/source/common/memorystream.cpp
    )

    target_link_libraries(poly_probe_tests PRIVATE
        poly_engine
        GTest::gtest_main
        sdk
        sdk_hosting
    )

    if(APPLE)
        target_link_libraries(poly_probe_tests PRIVATE "-framework CoreFoundation")
    endif()

    target_include_directories(poly_probe_tests PRIVATE
        ${CMAKE_SOURCE_DIR}/plugin/source
        ${PROJECT_BINARY_DIR} # projectversion.h, generated for poly_plugin (OS01); these targets compile plugin sources directly
        ${CMAKE_SOURCE_DIR}/engine/include
        ${CMAKE_SOURCE_DIR}/tools/midi_probe/source
    )

    target_compile_features(poly_probe_tests PRIVATE cxx_std_20)
    jk_target_warnings(poly_probe_tests)
    gtest_discover_tests(poly_probe_tests)
endif()
