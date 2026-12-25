# dp_model — the data model (L1). Pure C++, NO audio/JUCE dependency, so it is
# unit-tested on its own.

add_library(dp_model STATIC
    src/domain.cpp
    src/def.cpp
    src/tree.cpp
    src/io.cpp
    src/song_structure.cpp
    src/song_shape.cpp
    src/robust.cpp
    src/drummer_edit.cpp
    src/kit_edit.cpp
    src/patch.cpp
    src/notes.cpp
    src/prefs.cpp
    src/theme.cpp
    src/surface.cpp
    src/catalog.cpp
    src/kit_suggest.cpp
    src/output_layout.cpp
    src/bar_rows.cpp
    src/bar_edits.cpp)

target_include_directories(dp_model PUBLIC include)
target_compile_features(dp_model PUBLIC cxx_std_17)

# --- Tests (Catch2 v3 via FetchContent) -------------------------------------
if (DP_BUILD_TESTS)
    add_executable(dp_model_tests
        tests/domain_test.cpp
        tests/io_test.cpp
        tests/shipped_assets_test.cpp
        tests/structure_test.cpp
        tests/song_shape_test.cpp
        tests/robust_test.cpp
        tests/data_root_test.cpp
        tests/drummer_edit_test.cpp
        tests/kit_test.cpp
        tests/kit_sound_test.cpp
        tests/patch_test.cpp
        tests/notes_test.cpp
        tests/theme_test.cpp
        tests/surface_test.cpp
        tests/intro_test.cpp
        tests/num_test.cpp
        tests/catalog_test.cpp
        tests/kit_suggest_test.cpp
        tests/piece_mask_test.cpp
        tests/mood_test.cpp
        tests/output_layout_test.cpp
        tests/bar_rows_test.cpp
        tests/bar_edits_test.cpp)
    target_link_libraries(dp_model_tests PRIVATE dp_model Catch2::Catch2WithMain)
    # Absolute path to the shipped XML assets, for the shipped-assets test.
    target_compile_definitions(dp_model_tests PRIVATE
        DP_ASSETS_XML_DIR="${CMAKE_SOURCE_DIR}/../assets-xml")
    catch_discover_tests(dp_model_tests PROPERTIES LABELS core)
endif()
