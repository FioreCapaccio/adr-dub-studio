cmake_minimum_required(VERSION 3.22)

project(ArotronStudio VERSION 2.82.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# macOS: build universale (Apple Silicon + Intel), da macOS 11. Si puo' ridurre con -DCMAKE_OSX_ARCHITECTURES=arm64
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

# Per compilare in locale senza riscaricare JUCE: -DFETCHCONTENT_SOURCE_DIR_JUCE=<cartella con i sorgenti JUCE>
include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.16-security
    GIT_SHALLOW    ON)
FetchContent_MakeAvailable(JUCE)

# Pitch voce: Signalsmith Stretch (MIT); scarica da se' Signalsmith Linear (MIT)
FetchContent_Declare(signalsmith-stretch
    GIT_REPOSITORY https://github.com/Signalsmith-Audio/signalsmith-stretch.git
    GIT_TAG        1.4.0
    GIT_SHALLOW    ON)
# senza Accelerate: le sue intestazioni definiscono un "Point" che urta con juce::Point, e cosi' Mac e Windows usano lo stesso codice
set(SIGNALSMITH_USE_ACCELERATE OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(signalsmith-stretch)

# Host ARA (plug-in ARA2 come Photon o Melodyne): SDK di Celemony (Apache 2.0) scaricato da git, solo ARA_API e ARA_Library.
# Per usare una copia locale: -DADR_ARA_SDK=<cartella>; per escluderlo: -DADR_ARA=OFF
option(ADR_ARA "Supporto ai plug-in ARA" ON)
if(ADR_ARA AND NOT ADR_ARA_SDK)
    FetchContent_Declare(ARA_SDK
        GIT_REPOSITORY https://github.com/Celemony/ARA_SDK.git
        GIT_TAG        releases/2.1.0
        GIT_SHALLOW    ON
        GIT_SUBMODULES "ARA_API;ARA_Library")
    FetchContent_MakeAvailable(ARA_SDK)
    set(ADR_ARA_SDK "${ara_sdk_SOURCE_DIR}")
endif()
if(NOT ADR_ARA)
    set(ADR_ARA_SDK "")
endif()
if(ADR_ARA_SDK)
    juce_set_ara_sdk_path("${ADR_ARA_SDK}")
endif()

# Windows: il manuale si mostra dentro l'app con WebView2 (SDK da NuGet: -DJUCE_WEBVIEW2_PACKAGE_LOCATION=<cartella>)
if(WIN32)
    set(_adr_wv2 NEEDS_WEBVIEW2 TRUE)
endif()

juce_add_gui_app(ArotronStudio
    ${_adr_wv2}
    PRODUCT_NAME "ADR Dub Studio"
    VERSION 2.82.0
    BUNDLE_VERSION 2.82.0
    COMPANY_NAME "Arotron"
    BUNDLE_ID "com.arotron.studio"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Resources/icon.png"
    DOCUMENT_EXTENSIONS adb arostudio
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "ADR Dub Studio usa il microfono per registrare l'audio sulle tracce."
    BLUETOOTH_PERMISSION_ENABLED TRUE
    BLUETOOTH_PERMISSION_TEXT "ADR Dub Studio usa il Bluetooth per collegare senza fili un mixer MIDI."
    CAMERA_PERMISSION_ENABLED FALSE)

juce_generate_juce_header(ArotronStudio)

# cataloghi di traduzione dell'interfaccia (testo italiano = chiave)
juce_add_binary_data(ArotronLang NAMESPACE LangData HEADER_NAME LangData.h SOURCES Resources/lang/en.txt)
target_link_libraries(ArotronStudio PRIVATE ArotronLang)

# manuale utente (HTML con immagini, in italiano e inglese): si estrae e si apre dal menu Aiuto
juce_add_binary_data(ArotronManual NAMESPACE ManualData HEADER_NAME ManualData.h SOURCES Resources/manual/manual_it.zip Resources/manual/manual_en.zip)
target_link_libraries(ArotronStudio PRIVATE ArotronManual)

# condizioni d'uso (testo del contratto, italiano e inglese)
juce_add_binary_data(ArotronEula NAMESPACE EulaData HEADER_NAME EulaData.h SOURCES Resources/eula/eula_it.txt Resources/eula/eula_en.txt Resources/legal/THIRD_PARTY_LICENSES.txt)
target_link_libraries(ArotronStudio PRIVATE ArotronEula)
file(GLOB ROOM_PHOTOS "${CMAKE_CURRENT_SOURCE_DIR}/Resources/rooms/room_*.jpg")
juce_add_binary_data(ArotronRooms NAMESPACE RoomData HEADER_NAME RoomData.h SOURCES ${ROOM_PHOTOS})
target_link_libraries(ArotronStudio PRIVATE ArotronRooms)

target_sources(ArotronStudio PRIVATE
    Source/Main.cpp
    Source/AraProbe.cpp
    Source/AraEdit.cpp
    Source/Model.cpp
    Source/AudioEngine.cpp
    Source/VideoViewer.cpp
    Source/PluginHost.cpp
    Source/BuiltinFx.cpp
    Source/PluginUi.cpp
    Source/FxGraph.cpp
    Source/ReaperTheme.cpp
    Source/ThemeManager.cpp
    Source/DubWorkflow.cpp
    Source/CueSheet.cpp
    Source/AudioAlign.cpp
    Source/AutoDuck.cpp
    Source/BoothTools.cpp
    Source/Relink.cpp
    Source/Versions.cpp
    Source/SessionCheck.cpp
    Source/WorkflowGuide.cpp
    Source/Conform.cpp
    Source/ExternalSync.cpp
    Source/ControlSurface.cpp
    Source/SecondCard.cpp
    Source/ThemeEditor.cpp
    Source/TrackIcons.cpp
    Source/Lang.cpp
    Source/EditBar.cpp
    Source/ExportEngine.cpp
    Source/ExportDialog.cpp
    Source/SessionSettings.cpp
    Source/AdrImport.cpp
    Source/ProjectImport.cpp
    Source/TakeImport.cpp
    Source/AudioTools.cpp
    Source/InfoLine.cpp
    Source/AdrPanel.cpp
    Source/TimelineView.cpp
    Source/MixerView.cpp
    Source/ResourceMonitor.cpp
    Source/SpectrumView.cpp
    Source/SampleEditor.cpp
    Source/Pool.cpp
    Source/Manual.cpp
    Source/License.cpp
    Source/StemEngine.cpp
    Source/StemSeparatorUi.cpp
    Source/Leveler.cpp
    Source/VoiceGender.cpp
    Source/LevelerUi.cpp
    Source/LicenseUi.cpp
    Source/third_party/monocypher/monocypher.c
    Source/third_party/monocypher/monocypher-ed25519.c
    Source/LogicalEditor.cpp
    Source/EqEditor.cpp
    Source/MainComponent.cpp)

# Video: su macOS AVFoundation; altrove (Windows) ffmpeg/ffprobe accanto all'app o nel PATH.
# Su macOS si puo' provare il backend ffmpeg con -DADR_FFMPEG_VIDEO=ON.
if(APPLE)
    option(ADR_FFMPEG_VIDEO "Video via ffmpeg invece di AVFoundation" OFF)
else()
    set(ADR_FFMPEG_VIDEO ON)
endif()
if(ADR_FFMPEG_VIDEO)
    target_sources(ArotronStudio PRIVATE Source/VideoSupportFfmpeg.cpp Source/FfmpegFramePlayer.cpp Source/ProcessPipe.cpp)
else()
    target_sources(ArotronStudio PRIVATE Source/VideoSupport.mm)
endif()

if(WIN32)
    target_compile_definitions(ArotronStudio PRIVATE JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1)
endif()

# Esportazione MP3: l'encoder LAME (LGPL) e' un programma separato dentro l'app (Contents/MacOS/lame), compilato da tools/build-lame.sh.
# Su Windows si usa ffmpeg.exe (con libmp3lame), gia' accanto all'app.
if(APPLE AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/bin/lame")
    add_custom_command(TARGET ArotronStudio POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/third_party/bin/lame" "$<TARGET_BUNDLE_CONTENT_DIR:ArotronStudio>/MacOS/lame")
elseif(APPLE)
    message(WARNING "third_party/bin/lame manca: lancia tools/build-lame.sh per avere l'esportazione MP3")
endif()

target_compile_definitions(ArotronStudio PRIVATE
    # macOS: disegno su un layer Metal invece della display list di CoreGraphics. Con la display list il sistema
    # riesamina a ogni fotogramma tutti i colori della finestra (headroom EDR): con molte tracce i vu-meter restavano indietro
    JUCE_COREGRAPHICS_RENDER_WITH_MULTIPLE_PAINT_CALLS=1
    JUCE_USE_CAMERA=0
    JUCE_WEB_BROWSER=1
    JUCE_USE_CURL=0
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_AU=0
    JUCE_PLUGINHOST_ARA=$<BOOL:${ADR_ARA_SDK}>
    ADR_ARA=$<BOOL:${ADR_ARA_SDK}>
    JUCE_MODAL_LOOPS_PERMITTED=0
    JUCE_APPLICATION_NAME_STRING="ADR Dub Studio"
    JUCE_APPLICATION_VERSION_STRING="2.82.0")

if(ADR_FFMPEG_VIDEO)
    target_compile_definitions(ArotronStudio PRIVATE ADR_FFMPEG_VIDEO=1)
else()
    target_compile_definitions(ArotronStudio PRIVATE ADR_FFMPEG_VIDEO=0)
endif()

if(APPLE AND NOT ADR_FFMPEG_VIDEO)
    target_link_libraries(ArotronStudio PRIVATE "-framework AVFoundation" "-framework CoreMedia")
endif()
if(NOT ADR_FFMPEG_VIDEO)
    target_link_libraries(ArotronStudio PRIVATE juce::juce_video)
endif()

if(MSVC)
    target_compile_options(ArotronStudio PRIVATE /bigobj)   # richiesto da Signalsmith Linear (molti template)
endif()

target_link_libraries(ArotronStudio
    PRIVATE
        juce::juce_audio_utils
        signalsmith-stretch
        juce::juce_cryptography
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
