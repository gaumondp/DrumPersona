# dp_compose -- the composition core (L2). Depends on dp_model; pure C++, no
# JUCE/audio.

add_library(dp_compose STATIC
    src/compose.cpp
    src/playability.cpp
    src/feel.cpp
    src/fill.cpp
    src/grid.cpp
    src/import.cpp
    src/style_grid.cpp
    src/style_generate.cpp
    src/persona_from_midi.cpp
    src/intro.cpp
    src/simplify.cpp
    src/meter_fit.cpp)

target_include_directories(dp_compose PUBLIC include)
target_compile_features(dp_compose PUBLIC cxx_std_17)
target_link_libraries(dp_compose PUBLIC dp_model dp_time)

if (DP_BUILD_TESTS)
    add_executable(dp_compose_tests
        tests/compose_test.cpp
        tests/kit_routing_test.cpp
        tests/reach_test.cpp
        tests/pulse_test.cpp
        tests/cross_test.cpp
        tests/era_styles_test.cpp
        tests/playability_test.cpp
        tests/feel_test.cpp
        tests/fill_test.cpp
        tests/grid_test.cpp
        tests/import_test.cpp
        tests/style_grid_test.cpp
        tests/style_generate_test.cpp
        tests/persona_from_midi_test.cpp
        tests/intro_test.cpp
        tests/simplify_test.cpp
        tests/meter_fit_test.cpp
        tests/signature_test.cpp)
    target_link_libraries(dp_compose_tests PRIVATE dp_compose dp_model dp_time Catch2::Catch2WithMain)
    target_compile_definitions(dp_compose_tests PRIVATE
        DP_ASSETS_XML_DIR="${CMAKE_SOURCE_DIR}/../assets-xml")
    catch_discover_tests(dp_compose_tests PROPERTIES LABELS core)
endif()
