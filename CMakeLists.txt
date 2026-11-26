cmake_minimum_required(VERSION 3.24)

# ---------------------------------------------------------------------------
# Plataformas: macOS (Apple Silicon nativo por defecto) y Windows x64 (MSVC).
# Estas variables deben fijarse ANTES de project().
# ---------------------------------------------------------------------------
option(KUMVOX_UNIVERSAL "macOS: binario universal (arm64;x86_64) en lugar de arm64 nativo" OFF)

if(APPLE)
    if(KUMVOX_UNIVERSAL)
        set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
    else()
        set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "" FORCE)
    endif()
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Version minima de macOS")
endif()

# Windows: runtime de MSVC estatico -> el usuario no necesita instalar el VC++ Redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(KumVox VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

option(KUMVOX_BUILD_TESTS       "Compilar los tests del nucleo DSP (sin JUCE)" ON)
# En Windows copiar a "Program Files\Common Files\VST3" exige permisos de administrador:
# alli se instala con el instalador (installer/KumVox.iss).
if(APPLE)
    option(KUMVOX_COPY_AFTER_BUILD "Copiar VST3/AU a ~/Library/Audio/Plug-Ins tras compilar" ON)
else()
    option(KUMVOX_COPY_AFTER_BUILD "Copiar el VST3 a la carpeta del sistema tras compilar" OFF)
endif()
set(KUMVOX_JUCE_PATH "" CACHE PATH "Checkout local de JUCE (vacio = descargar con FetchContent)")

# ---------------------------------------------------------------------------
# Flags comunes de optimizacion para el nucleo DSP.
# Sin -ffast-math: rompe isnan/isinf y la deteccion de denormales.
# ---------------------------------------------------------------------------
add_library(kumvox_compile_flags INTERFACE)
if(MSVC)
    # /utf-8: fuentes y literales en UTF-8. /bigobj: Eigen / plantillas grandes.
    target_compile_options(kumvox_compile_flags INTERFACE /W3 /utf-8 /bigobj /permissive- $<$<CONFIG:Release,RelWithDebInfo>:/O2>)
    target_compile_definitions(kumvox_compile_flags INTERFACE NOMINMAX WIN32_LEAN_AND_MEAN _USE_MATH_DEFINES)
else()
    target_compile_options(kumvox_compile_flags INTERFACE
        -Wall -Wextra -Wshadow -Wno-unused-parameter
        $<$<CONFIG:Release,RelWithDebInfo>:-O3 -fno-math-errno -ffp-contract=fast>)
endif()

# Afinado para la microarquitectura Apple (M1 y posteriores) en builds arm64 nativos.
set(KUMVOX_APPLE_NATIVE OFF)
if(APPLE AND NOT KUMVOX_UNIVERSAL)
    set(KUMVOX_APPLE_NATIVE ON)
    target_compile_options(kumvox_compile_flags INTERFACE -mcpu=apple-m1)
endif()

# ---------------------------------------------------------------------------
# Nucleo DSP independiente de JUCE (grid, escenas, pitch shifter).
# Se puede testear y perfilar sin el framework.
# ---------------------------------------------------------------------------
add_library(KumVoxCore STATIC
    Source/Graph/BlockTypes.cpp
    Source/Graph/ParamStore.cpp
    Source/Graph/DSPBlock.cpp
    Source/Graph/GridModel.cpp
    Source/Graph/RenderPlan.cpp
    Source/Graph/BlockFactory.cpp
    Source/Scenes/SceneBank.cpp
    Source/Core/PitchDetector.cpp
    Source/DSP/Routing/RoutingParams.cpp
    Source/DSP/Pitch/WsolaPitchShifter.cpp
    Source/DSP/Pitch/PitchShifterBlock.cpp
    Source/DSP/Utility/VolumeBlock.cpp
    Source/DSP/Pitch/PreFxBlocks.cpp
    Source/DSP/Pitch/GuitarSynthBlock.cpp
    Source/DSP/Pitch/PolyNoteDetector.cpp
    Source/DSP/Pitch/SitarBlock.cpp
    Source/DSP/Pitch/TanpuraDrone.cpp
    Source/DSP/Pitch/CharangoBlock.cpp
    Source/DSP/Pitch/InstrumentSynth.cpp
    Source/DSP/Dynamics/DynamicsBlocks.cpp
    Source/DSP/Modulation/ModulationBlocks.cpp
    Source/Voice/VoiceAnalyzer.cpp
    Source/Voice/PsolaVoice.cpp
    Source/Voice/VoiceTuner.cpp
    Source/DSP/Voice/VoiceBlocks.cpp
    Source/DSP/Time/DelayBlocks.cpp
    Source/DSP/Time/ReverbBlocks.cpp
    Source/DSP/Cab/FactoryCabs.cpp)
target_include_directories(KumVoxCore PUBLIC Source)
target_link_libraries(KumVoxCore PRIVATE kumvox_compile_flags)
set_target_properties(KumVoxCore PROPERTIES POSITION_INDEPENDENT_CODE ON)

# ---------------------------------------------------------------------------
# JUCE
# ---------------------------------------------------------------------------
include(FetchContent)

if(KUMVOX_JUCE_PATH)
    add_subdirectory(${KUMVOX_JUCE_PATH} ${CMAKE_BINARY_DIR}/JUCE)
else()
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.4
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# ---------------------------------------------------------------------------
# NeuralAmpModelerCore (MIT): inferencia NAM, archivos .nam 0.5 - 0.7 (A1 / A2).
# Se compila como OBJECT library: las arquitecturas se registran con
# inicializadores estaticos que una libreria estatica podria descartar.
# ---------------------------------------------------------------------------
FetchContent_Declare(NeuralAmpModelerCore
    GIT_REPOSITORY https://github.com/sdatkinson/NeuralAmpModelerCore.git
    GIT_TAG        v0.6.0
    GIT_SHALLOW    TRUE
    GIT_SUBMODULES "Dependencies/eigen"
    SOURCE_SUBDIR  __kumvox_no_cmake__)
FetchContent_MakeAvailable(NeuralAmpModelerCore)

# ---------------------------------------------------------------------------
# Steinberg ASIO SDK (GPLv3 option of its dual license): ASIO drivers in the
# Windows standalone. Only iasiodrv.h and the headers it pulls in are used.
# ---------------------------------------------------------------------------
option(KUMVOX_ASIO "Soporte ASIO en el standalone de Windows (SDK de Steinberg, GPLv3)" ${WIN32})
if(KUMVOX_ASIO)
    FetchContent_Declare(AsioSdk
        URL      https://download.steinberg.net/sdk_downloads/ASIO-SDK_2.3.4_2025-10-15.zip
        URL_HASH SHA256=d5ebf0c20dd2c5f43771fd0c1418f4b361bf52434ee670097cfa6b3a335e2eca
        SOURCE_SUBDIR __kumvox_no_cmake__)
    FetchContent_MakeAvailable(AsioSdk)
    if(NOT EXISTS ${asiosdk_SOURCE_DIR}/common/iasiodrv.h)
        message(FATAL_ERROR "ASIO SDK sin common/iasiodrv.h en ${asiosdk_SOURCE_DIR}")
    endif()
endif()

set(NAM_DIR ${neuralampmodelercore_SOURCE_DIR})
file(GLOB NAM_SOURCES ${NAM_DIR}/NAM/*.cpp ${NAM_DIR}/NAM/*/*.cpp)
add_library(KumVoxNam OBJECT ${NAM_SOURCES})
target_include_directories(KumVoxNam SYSTEM PUBLIC
    ${NAM_DIR} ${NAM_DIR}/Dependencies/eigen ${NAM_DIR}/Dependencies/nlohmann)
target_compile_definitions(KumVoxNam PUBLIC NAM_SAMPLE_FLOAT NAM_ENABLE_A2_FAST)
if(MSVC)
    target_compile_definitions(KumVoxNam PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN _USE_MATH_DEFINES)
    target_compile_options(KumVoxNam PRIVATE /W0 /utf-8 /bigobj $<$<CONFIG:Release,RelWithDebInfo>:/O2>)
else()
    target_compile_options(KumVoxNam PRIVATE -w $<$<CONFIG:Release,RelWithDebInfo>:-O3>)
endif()
if(KUMVOX_APPLE_NATIVE)
    target_compile_options(KumVoxNam PRIVATE -mcpu=apple-m1)
endif()
set_target_properties(KumVoxNam PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Fuentes que dependen de JUCE y/o NAM. Se compilan en el plugin y en los
# tests de integracion (los modulos JUCE no se pueden compartir entre targets).
set(KUMVOX_JUCE_SOURCES
    Source/Engine/GridEngine.cpp
    Source/DSP/JuceBlocks.cpp
    Source/DSP/Amp/NamAmpBlock.cpp
    Source/DSP/Amp/NamProfileInfo.cpp
    Source/DSP/Cab/IrLoaderBlock.cpp
    Source/DSP/Drive/OverdriveBlock.cpp
    Source/DSP/Voice/GritBlocks.cpp
    Source/DSP/Pitch/SamplerBlock.cpp
    Source/Presets/PresetManager.cpp
    Source/Presets/FactoryPresets.cpp
    Source/Field/FieldSession.cpp
    Source/Tone3000/Tone3000.cpp)

set(KUMVOX_UI_SOURCES
    Source/UI/Theme.cpp
    Source/UI/VoiceView.cpp
    Source/UI/KumVoxLookAndFeel.cpp
    Source/UI/EditorSections.cpp
    Source/UI/GridView.cpp
    Source/UI/BlockPanel.cpp
    Source/UI/EqView.cpp
    Source/UI/SampleEditorView.cpp
    Source/UI/SettingsView.cpp
    Source/UI/FieldView.cpp
    Source/UI/SimpView.cpp
    Source/UI/AboutView.cpp
    Source/UI/PresetBrowser.cpp
    Source/UI/Tone3000Picker.cpp)

# AU solo existe en macOS.
if(APPLE)
    set(KUMVOX_FORMATS VST3 AU Standalone)
else()
    set(KUMVOX_FORMATS VST3 Standalone)
endif()

# Tipografias de la interfaz (SIL OFL, ver Resources/Fonts/OFL-*.txt).
juce_add_binary_data(KumVoxFonts
    HEADER_NAME KumVoxFontData.h
    NAMESPACE KumVoxFontData
    SOURCES
        Resources/Fonts/Jost-Regular.ttf
        Resources/Fonts/Jost-SemiBold.ttf
        Resources/Fonts/Jost-Black.ttf
        Resources/Fonts/IBMPlexMono-Regular.ttf
        Resources/Fonts/IBMPlexMono-Medium.ttf
        Resources/About/kumo.jpg)
set_target_properties(KumVoxFonts PROPERTIES POSITION_INDEPENDENT_CODE ON)

set_property(SOURCE Source/UI/AboutView.cpp APPEND PROPERTY COMPILE_DEFINITIONS KUMVOX_VERSION="${PROJECT_VERSION}")

juce_add_plugin(KumVox
    PRODUCT_NAME                  "KumVox"
    COMPANY_NAME                  "KumAmp Audio"
    BUNDLE_ID                     com.kumampaudio.kumvox
    PLUGIN_MANUFACTURER_CODE      Kumo
    PLUGIN_CODE                   KVox
    FORMATS                       ${KUMVOX_FORMATS}
    IS_SYNTH                      FALSE
    NEEDS_MIDI_INPUT              TRUE     # notes -> tuner / harmony / vocoder, PC -> scenes, CC -> macros
    NEEDS_MIDI_OUTPUT             TRUE     # voice -> MIDI notes for other instruments
    IS_MIDI_EFFECT                FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS   FALSE
    AU_MAIN_TYPE                  kAudioUnitType_Effect
    VST3_CATEGORIES               Fx "Pitch Shift"
    HARDENED_RUNTIME_ENABLED      TRUE
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT    "KumVox necesita la entrada de audio para procesar tu voz."
    COPY_PLUGIN_AFTER_BUILD       ${KUMVOX_COPY_AFTER_BUILD})

target_sources(KumVox PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    ${KUMVOX_JUCE_SOURCES}
    ${KUMVOX_UI_SOURCES})

target_compile_definitions(KumVox PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0)

# TONE3000 API publishable key (t3k_pub_...): the OAuth client_id, safe to ship
# in a client. The secret key (t3k_cs_...) must never be put here.
set(KUMVOX_T3K_PUBLISHABLE_KEY "t3k_pub_BB7N5zgwXuDL_tjPaNwT4_fE5t1D91JI" CACHE STRING "Clave publica de la API de TONE3000")
set_property(SOURCE Source/Tone3000/Tone3000.cpp APPEND PROPERTY COMPILE_DEFINITIONS
    KUMVOX_T3K_PUBLISHABLE_KEY="${KUMVOX_T3K_PUBLISHABLE_KEY}")

if(KUMVOX_ASIO)
    target_compile_definitions(KumVox PUBLIC JUCE_ASIO=1)
    target_include_directories(KumVox SYSTEM PRIVATE ${asiosdk_SOURCE_DIR}/common)
endif()

target_link_libraries(KumVox
    PRIVATE
        KumVoxCore
        KumVoxNam
        KumVoxFonts
        kumvox_compile_flags
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_cryptography
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# El codigo compartido del plugin es una libreria estatica: el linker de cada
# formato descartaria los objetos NAM que solo contienen registros estaticos
# de arquitecturas (WaveNet, LSTM, A2...). Se enlazan directamente.
foreach(format VST3 AU Standalone)
    if(TARGET KumVox_${format})
        target_sources(KumVox_${format} PRIVATE $<TARGET_OBJECTS:KumVoxNam>)
    endif()
endforeach()

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(KUMVOX_BUILD_TESTS)
    enable_testing()
    # El autotune medido sobre voces sinteticas (sin JUCE).
    add_executable(KumVoxVoiceTests Tests/VoiceTests.cpp)
    target_link_libraries(KumVoxVoiceTests PRIVATE KumVoxCore kumvox_compile_flags)
    add_test(NAME KumVoxVoiceTests COMMAND KumVoxVoiceTests)

    # Procesador completo: bloques, presets, estado, escenas, latencia y capturas de la interfaz.
    juce_add_console_app(KumVoxPluginTests PRODUCT_NAME "KumVoxPluginTests")
    target_sources(KumVoxPluginTests PRIVATE Tests/PluginTests.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp
        ${KUMVOX_JUCE_SOURCES} ${KUMVOX_UI_SOURCES})
    target_compile_definitions(KumVoxPluginTests PRIVATE
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1 JucePlugin_Name="KumVox"
        KUMVOX_SNAPSHOT_DIR="${CMAKE_BINARY_DIR}/snapshots")
    target_link_libraries(KumVoxPluginTests PRIVATE
        KumVoxCore KumVoxNam KumVoxFonts kumvox_compile_flags
        juce::juce_audio_utils juce::juce_dsp juce::juce_cryptography juce::juce_recommended_config_flags)
    add_test(NAME KumVoxPluginTests COMMAND KumVoxPluginTests)

    # Carga el VST3 compilado como un DAW.
    juce_add_console_app(KumVoxHostTest PRODUCT_NAME "KumVoxHostTest")
    target_sources(KumVoxHostTest PRIVATE Tests/HostTest.cpp)
    target_compile_definitions(KumVoxHostTest PRIVATE
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_PLUGINHOST_VST3=1 JUCE_MODAL_LOOPS_PERMITTED=1
        KUMVOX_VST3_PATH="$<GENEX_EVAL:$<TARGET_PROPERTY:KumVox_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")
    target_link_libraries(KumVoxHostTest PRIVATE
        kumvox_compile_flags juce::juce_audio_processors juce::juce_recommended_config_flags)
    add_dependencies(KumVoxHostTest KumVox_VST3)
    add_test(NAME KumVoxHostTest COMMAND KumVoxHostTest)
endif()
