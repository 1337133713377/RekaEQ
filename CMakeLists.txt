cmake_minimum_required(VERSION 3.24)

project(RekaPlugins VERSION 0.1.0 LANGUAGES C CXX)

option(REKA_BUILD_TESTS "Compiler les tests" ON)
option(REKA_WARNINGS_AS_ERRORS "Traiter les avertissements de notre code comme des erreurs" OFF)
set(REKA_JUCE_DIR "" CACHE PATH "Copie locale de JUCE 9 (sinon téléchargée)")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()
# Windows : les plugins se chargent sans installer les composants Visual C++.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

find_package(Threads REQUIRED)

if(REKA_JUCE_DIR)
    add_subdirectory("${REKA_JUCE_DIR}" "${CMAKE_BINARY_DIR}/juce" EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 9.0.7 GIT_SHALLOW ON)
    FetchContent_MakeAvailable(JUCE)
endif()

# --- Réduction de bruit (C, sans dépendance) ---------------------------------------------------------------------
file(GLOB rnnoise_sources CONFIGURE_DEPENDS third_party/rnnoise/src/*.c)
add_library(rnnoise STATIC ${rnnoise_sources})
target_include_directories(rnnoise SYSTEM PUBLIC third_party/rnnoise/include)
if(MSVC)
    target_compile_options(rnnoise PRIVATE /w)
    target_compile_definitions(rnnoise PRIVATE _USE_MATH_DEFINES)
else()
    target_compile_options(rnnoise PRIVATE -w -fvisibility=hidden)
endif()

# --- Traitement du son et lien voix : aucune dépendance à JUCE ---------------------------------------------------
# Fichier par fichier : JUCE compile ses modules dans nos cibles, et ses avertissements ne sont pas les nôtres.
if(MSVC)
    set(reka_warnings /W4 $<$<BOOL:${REKA_WARNINGS_AS_ERRORS}>:/WX>)
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/utf-8>)
else()
    set(reka_warnings -Wall -Wextra -Wshadow $<$<BOOL:${REKA_WARNINGS_AS_ERRORS}>:-Werror>)
endif()
file(GLOB_RECURSE reka_sources CONFIGURE_DEPENDS src/*.cpp tests/*.cpp)
set_source_files_properties(${reka_sources} PROPERTIES COMPILE_OPTIONS "${reka_warnings}")

add_library(reka_dsp STATIC src/dsp/NoiseReducer.cpp src/link/VoiceLink.cpp)
target_include_directories(reka_dsp PUBLIC src)
target_link_libraries(reka_dsp PUBLIC rnnoise)
if(UNIX)
    target_link_libraries(reka_dsp PUBLIC rt)
endif()

# --- Plugins -----------------------------------------------------------------------------------------------------
juce_add_binary_data(reka_assets SOURCES assets/Inter-Medium.ttf assets/Inter-SemiBold.ttf assets/reka_mark.png)

set(reka_definitions
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_MODAL_LOOPS_PERMITTED=0)
set(reka_modules juce::juce_audio_formats juce::juce_audio_processors juce::juce_dsp juce::juce_gui_basics)

# Les codes à quatre lettres identifient les plugins dans les projets et les .reka : ne jamais les changer.
function(reka_plugin target name code description)
    juce_add_plugin(${target}
        PRODUCT_NAME "${name}"
        DESCRIPTION "${description}"
        VERSION ${PROJECT_VERSION}
        COMPANY_NAME "REKA"
        COMPANY_COPYRIGHT "© 2026 Regrettable et Zerka"
        COMPANY_WEBSITE "https://github.com/1337133713377/RekaEQ"
        BUNDLE_ID "com.reka.${target}"
        PLUGIN_MANUFACTURER_CODE Reka
        PLUGIN_CODE ${code}
        FORMATS VST3
        VST3_CATEGORIES Fx ${ARGN})
    target_compile_definitions(${target} PUBLIC ${reka_definitions})
    target_link_libraries(${target}
        PRIVATE reka_dsp reka_assets ${reka_modules} juce::juce_audio_plugin_client
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)
    target_sources(${target} PRIVATE src/common/RekaProcessor.cpp src/common/Ui.cpp)
endfunction()

reka_plugin(RekaVoice "REKA Voice" RkVo "Chaîne micro complète pour Discord" Dynamics)
target_sources(RekaVoice PRIVATE src/plugins/Voice.cpp src/plugins/VoiceEntry.cpp)
reka_plugin(RekaEq "REKA EQ" RkEq "Égaliseur à huit bandes" EQ)
target_sources(RekaEq PRIVATE src/plugins/Eq.cpp src/plugins/EqEntry.cpp)
reka_plugin(RekaMusic "REKA Music" RkMu "Musique qui s'efface sous la voix" Dynamics)
target_sources(RekaMusic PRIVATE src/plugins/Music.cpp src/plugins/MusicShared.cpp src/plugins/MusicEntry.cpp)
reka_plugin(RekaDeck "REKA Deck" RkDk "Lecteur de musique dans le micro" Tools)
target_sources(RekaDeck PRIVATE src/plugins/Deck.cpp src/plugins/Player.cpp src/plugins/Jingles.cpp src/plugins/MusicShared.cpp src/plugins/DeckEntry.cpp)

# Les quatre plugins réunis dans build/bundle, prêts à copier dans le dossier VST3.
set(bundle_commands)
foreach(target RekaVoice RekaEq RekaMusic RekaDeck)
    get_target_property(product ${target} JUCE_PRODUCT_NAME)
    list(APPEND bundle_commands COMMAND ${CMAKE_COMMAND} -E copy_directory
        "$<GENEX_EVAL:$<TARGET_PROPERTY:${target}_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>" "${CMAKE_BINARY_DIR}/bundle/${product}.vst3")
endforeach()
add_custom_target(reka_bundle ALL ${bundle_commands} VERBATIM)
add_dependencies(reka_bundle RekaVoice_VST3 RekaEq_VST3 RekaMusic_VST3 RekaDeck_VST3)

# --- Tests -------------------------------------------------------------------------------------------------------
if(REKA_BUILD_TESTS)
    enable_testing()
    add_executable(reka_dsp_tests tests/DspTests.cpp)
    target_link_libraries(reka_dsp_tests PRIVATE reka_dsp Threads::Threads)
    add_test(NAME dsp COMMAND reka_dsp_tests)

    juce_add_gui_app(reka_plugin_tests PRODUCT_NAME reka_plugin_tests)
    set_target_properties(reka_plugin_tests PROPERTIES WIN32_EXECUTABLE OFF)
    target_sources(reka_plugin_tests PRIVATE tests/PluginTests.cpp
        src/common/RekaProcessor.cpp src/common/Ui.cpp src/plugins/Voice.cpp src/plugins/Eq.cpp src/plugins/Music.cpp
        src/plugins/MusicShared.cpp src/plugins/Deck.cpp src/plugins/Player.cpp src/plugins/Jingles.cpp)
    target_compile_definitions(reka_plugin_tests PRIVATE ${reka_definitions})
    target_link_libraries(reka_plugin_tests PRIVATE reka_dsp reka_assets ${reka_modules} juce::juce_recommended_config_flags)
    juce_add_console_app(reka_render PRODUCT_NAME reka_render)
    target_sources(reka_render PRIVATE tests/Render.cpp src/common/RekaProcessor.cpp src/common/Ui.cpp src/plugins/Voice.cpp
        src/plugins/Eq.cpp src/plugins/Music.cpp src/plugins/MusicShared.cpp)
    target_compile_definitions(reka_render PRIVATE ${reka_definitions})
    target_link_libraries(reka_render PRIVATE reka_dsp reka_assets ${reka_modules} juce::juce_recommended_config_flags)
    add_test(NAME plugins COMMAND reka_plugin_tests "${CMAKE_BINARY_DIR}/captures")
endif()
