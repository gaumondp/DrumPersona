# The JUCE plugin target (T5). Wires the pure engine (dp_engine/dp_compose/
# dp_model/dp_time) to JUCE: AudioProcessor emits the REAL composed groove as
# MIDI, AudioProcessorEditor hosts native controls. MIDI generator flags.
#
# Built only when DP_BUILD_PLUGIN=ON (fetches JUCE). The pure core builds/tests
# without it.

# A built plug-in is copied into the user's plug-in folders (VST3, CLAP, AU); a check build
# (tools/ci_local.sh) turns it off, so it never replaces what a DAW has loaded.
option(DP_INSTALL_PLUGIN "Copy each built plug-in into the user's plug-in folders" ON)

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    # 8.0.15, pinned by commit: a tag can be moved, a commit cannot. (No
    # GIT_SHALLOW: it only works with a branch or tag name, not a commit.)
    GIT_TAG 91ad83ae34a81e0833b1a2b0866f54846370ae53
    SOURCE_DIR "${DP_FETCH_CACHE}/juce-src") # shared by every build (src/CMakeLists.txt)
FetchContent_MakeAvailable(JUCE)

# The icon (branding/, made by tools/make_brand_assets.py): JUCE turns it into the .icns of the macOS
# bundles (VST3, AU) and the .ico of the Windows VST3 folder. macOS gets the tile on Apple's grid
# (a margin round the body); Windows and Linux get the tile that fills its square.
if (APPLE)
    set(DP_ICON_BIG "${CMAKE_SOURCE_DIR}/../branding/icon-mac-1024.png")
else()
    set(DP_ICON_BIG "${CMAKE_SOURCE_DIR}/../branding/icon-1024.png")
    set(DP_ICON_SMALL "${CMAKE_SOURCE_DIR}/../branding/linux/hicolor/32x32/apps/drumpersona.png")
endif()

juce_add_plugin(DrumPersona
    ICON_BIG "${DP_ICON_BIG}"
    ICON_SMALL "${DP_ICON_SMALL}"
    COMPANY_NAME "DrumPersona"
    BUNDLE_ID io.github.gaumondp.drumpersona
    PLUGIN_MANUFACTURER_CODE Drpm
    PLUGIN_CODE Dprs
    FORMATS AU VST3 CLAP
    PRODUCT_NAME "DrumPersona"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    # The kit library downloads over HTTPS: on Linux, JUCE's WebInputStream needs libcurl for it.
    NEEDS_CURL TRUE
    COPY_PLUGIN_AFTER_BUILD ${DP_INSTALL_PLUGIN})

FetchContent_Declare(clap-juce-extensions
    GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git
    # Pinned commit (main @ 2026-11-06): a moving branch breaks reproducible builds.
    GIT_TAG 6bde108329ff9fc24404b79b8b397261a75cf6a8
    SOURCE_DIR "${DP_FETCH_CACHE}/clap-juce-extensions-src")
FetchContent_MakeAvailable(clap-juce-extensions)
clap_juce_extensions_plugin(TARGET DrumPersona
    CLAP_ID "io.github.gaumondp.drumpersona"
    CLAP_FEATURES instrument drum-machine)

# The CLAP bundle on macOS comes with the CLAP project's own icon: ours replaces it, in the build
# folder and in the installed copy (clap-juce-extensions copies it there before this runs).
if (APPLE)
    add_custom_command(TARGET DrumPersona_CLAP POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/../branding/DrumPersona.icns"
                "$<TARGET_BUNDLE_DIR:DrumPersona_CLAP>/Contents/Resources/clap.icns"
        VERBATIM)
    if (DP_INSTALL_PLUGIN)
        add_custom_command(TARGET DrumPersona_CLAP POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "$ENV{HOME}/Library/Audio/Plug-Ins/CLAP/DrumPersona.clap/Contents/Resources"
            COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/../branding/DrumPersona.icns"
                    "$ENV{HOME}/Library/Audio/Plug-Ins/CLAP/DrumPersona.clap/Contents/Resources/clap.icns"
            VERBATIM)
    endif()
endif()

# The plugin code lives in an INTERFACE library linked by both the plugin and
# the in-process UI tests (the pamplejuce "SharedCode" pattern): each target
# compiles the same sources with the same JUCE modules, no ODR clash.
add_library(DrumPersonaShared INTERFACE)
target_sources(DrumPersonaShared INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/PluginProcessor.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/ProcessorParts.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/ProcessorShapes.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/ProcessorKit.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/ProcessorOutputs.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/ProcessorRhythm.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/ProcessorPrefs.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/Surfaces.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/ProcessorMidiIO.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/ProcessorStyleGrid.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/ProcessorThemes.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/PluginEditor.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/PluginEditorKit.cpp)

# Embed the whole XML asset library into the binary so the plugin is portable
# (works on any machine, once distributed) -- no on-disk path dependency.
file(GLOB_RECURSE DP_ASSET_XML CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/../assets-xml/*.xml")
juce_add_binary_data(DrumPersonaAssets SOURCES ${DP_ASSET_XML})
# The header logo (the pictogram, white on alpha: drawn in the theme's text
# colour). Its own namespace, so the asset loader never sees it as XML.
juce_add_binary_data(DrumPersonaArt NAMESPACE DrumPersonaArt HEADER_NAME DrumPersonaArt.h
    SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/Resources/logo_mark.png")

# The shipped textures (grey, tileable pictures a theme names with <Surface id="..."/>; the id is the
# file name without its extension). Their own namespace, so the asset loader never sees them.
file(GLOB DP_SURFACE_IMAGES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Resources/surfaces/*.jpg")
juce_add_binary_data(DrumPersonaSurfaces NAMESPACE DrumPersonaSurfaces HEADER_NAME DrumPersonaSurfaces.h
    SOURCES ${DP_SURFACE_IMAGES})

# Build stamp: a human-readable New-York-time timestamp shown at the top of the
# editor so a stale/cached binary is instantly obvious (copyable text).
# Regenerated on EVERY build (not just configure) into a generated header, so
# `cmake --build` alone refreshes it -- a configure-time stamp went stale when
# the project was only rebuilt. The custom command has no real input and an
# output nothing else produces, so it always re-runs. `date` gives the named TZ
# (CMake's string(TIMESTAMP) cannot).
set(DP_STAMP_HEADER "${CMAKE_CURRENT_BINARY_DIR}/dp_generated/dp_build_stamp.h")
add_custom_command(
    OUTPUT "${DP_STAMP_HEADER}" "${DP_STAMP_HEADER}.always"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/dp_generated"
    COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/stamp.sh" "${DP_STAMP_HEADER}"
    COMMENT "Stamping build time (New York)")
add_custom_target(dp_build_stamp DEPENDS "${DP_STAMP_HEADER}")
add_dependencies(DrumPersonaShared dp_build_stamp)

target_include_directories(DrumPersonaShared INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/Source" "${CMAKE_CURRENT_BINARY_DIR}/dp_generated")
target_compile_definitions(DrumPersonaShared INTERFACE
    JUCE_WEB_BROWSER=0 JUCE_VST3_CAN_REPLACE_VST2=0 # JUCE_USE_CURL: set by NEEDS_CURL (Linux)
    DP_HAS_BUILD_STAMP_HEADER=1)

target_link_libraries(DrumPersonaShared INTERFACE
    DrumPersonaAssets
    DrumPersonaArt
    DrumPersonaSurfaces
    dp_rt dp_engine dp_compose dp_synth dp_model dp_time
    juce::juce_audio_utils
    juce::juce_cryptography
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

target_link_libraries(DrumPersona PRIVATE DrumPersonaShared)

# dp_drummer_from_midi: a folder of drum .mid -> a drummer XML, through the
# plugin's own "From MIDI..." path (same parse, same analysis). Dev tool, not shipped.
add_executable(dp_drummer_from_midi tools/drummer_from_midi.cpp)
target_compile_definitions(dp_drummer_from_midi PRIVATE $<TARGET_PROPERTY:DrumPersona,COMPILE_DEFINITIONS>)
target_link_libraries(dp_drummer_from_midi PRIVATE DrumPersonaShared)

# dp_style_from_midi: several drum .mid of one groove family -> one style XML, each file through
# the plugin's own "Import from MIDI..." path, their weights averaged. Dev tool, not shipped.
add_executable(dp_style_from_midi tools/style_from_midi.cpp)
target_compile_definitions(dp_style_from_midi PRIVATE $<TARGET_PROPERTY:DrumPersona,COMPILE_DEFINITIONS>)
target_link_libraries(dp_style_from_midi PRIVATE DrumPersonaShared)

# dp_kit_build: a recipe of recordings -> an SFZ kit for drumpersona-kits (FLAC samples, .sfz,
# .dspreset, README, .zip, its catalogue entry), checked by loading it as the plugin does. Dev tool,
# not shipped (tools/README.md, "Building a sample kit").
add_executable(dp_kit_build tools/kit_build.cpp)
target_compile_definitions(dp_kit_build PRIVATE $<TARGET_PROPERTY:DrumPersona,COMPILE_DEFINITIONS>)
target_link_libraries(dp_kit_build PRIVATE DrumPersonaShared)

# In-process UI tests: the real processor + editor, headless, no DAW (Catch2,
# pamplejuce Tests.cmake). They inherit the plugin's JucePlugin_* definitions,
# may spin the message loop (timers), and keep user data in a temp dir
# (DP_DATA_DIR, set by tests/main.cpp).
if (DP_BUILD_TESTS)
    add_executable(DrumPersonaUiTests tests/main.cpp tests/editor_test.cpp tests/transport_test.cpp tests/rhythm_test.cpp
                                      tests/kit_state_test.cpp tests/sound_test.cpp tests/download_test.cpp
                                      tests/kit_library_test.cpp tests/layers_test.cpp tests/barlab_test.cpp
                                      tests/style_grid_state_test.cpp tests/grid_loop_test.cpp
                                      tests/surface_ui_test.cpp)
    target_compile_definitions(DrumPersonaUiTests PRIVATE
        $<TARGET_PROPERTY:DrumPersona,COMPILE_DEFINITIONS>
        JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(DrumPersonaUiTests PRIVATE DrumPersonaShared Catch2::Catch2)
    # The tests build processors on the stack (about 0.6 MB each, a host makes them on the heap):
    # an 8 MB main thread everywhere, as macOS gives (Windows gives 1 MB).
    if (MSVC)
        target_link_options(DrumPersonaUiTests PRIVATE /STACK:8388608)
    endif()
    # Labelled "ui": run serially (ctest -L ui), they share the message loop and real timers; the
    # [tooltip] ones are also RUN_SERIAL. See AGENTS.md, "Before you commit".
    catch_discover_tests(DrumPersonaUiTests DISCOVERY_MODE PRE_TEST TEST_SPEC "~[tooltip]" PROPERTIES LABELS ui)
    catch_discover_tests(DrumPersonaUiTests DISCOVERY_MODE PRE_TEST TEST_SPEC "[tooltip]"
                         PROPERTIES RUN_SERIAL TRUE LABELS "ui;serial")
    # Every TRANS() key of the UI has a French and a Spanish line.
    find_package(Python3 COMPONENTS Interpreter)
    if (Python3_FOUND)
        add_test(NAME i18n_lint COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/../tools/i18n_lint.py
                                        ${CMAKE_SOURCE_DIR}/..)
        add_test(NAME brand_lint COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/../tools/brand_lint.py
                                        ${CMAKE_SOURCE_DIR}/..)
    endif()
endif()
