cmake_minimum_required(VERSION 3.21)

project(Multitonic
    VERSION 0.17.0
    DESCRIPTION "Multitonic — la boîte à outils multimédia"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

include(GNUInstallDirs)

if(ANDROID)
    # Téléphone (Android) : ni tests (ils tournent sur ordinateur) ni sous-titres automatiques
    # (le montage vidéo demande FFmpeg et reste réservé à l'ordinateur).
    set(MULTITONIC_BUILD_TESTS OFF CACHE BOOL "Compiler les tests unitaires")
    set(MULTITONIC_WITH_WHISPER OFF CACHE BOOL "Sous-titres automatiques (whisper.cpp)")
endif()

option(MULTITONIC_BUILD_TESTS "Compiler les tests unitaires" ON)

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Widgets Svg Concurrent Network)

# ---------------------------------------------------------------------------
# Bibliothèque « cœur » : toute l'application sauf main(), pour pouvoir la tester
# ---------------------------------------------------------------------------
add_library(multitonic_core STATIC
    src/core/AppEvents.cpp
    src/core/Download.cpp
    src/core/Tool.h
    src/core/FFmpeg.cpp
    src/core/Icons.cpp
    src/core/MediaInfo.cpp
    src/core/Platform.cpp
    src/core/ProcessPool.cpp
    src/core/SecretStore.cpp
    src/core/Theme.cpp
    src/core/ToolRegistry.cpp
    src/core/Updater.cpp
    src/core/Zip.cpp
    src/app/DesktopOnlyPage.cpp
    src/app/HomePage.cpp
    src/app/MainWindow.cpp
    src/app/SettingsPage.cpp
    src/app/UpdateButton.cpp
    src/tools/library/LibraryFilterModel.cpp
    src/tools/library/LibraryPage.cpp
    src/tools/library/LibraryTool.cpp
    src/tools/library/VideoCardDelegate.cpp
    src/tools/library/VideoLibraryModel.cpp
    src/tools/converter/ConversionRunner.cpp
    src/tools/converter/ConversionSettings.cpp
    src/tools/converter/ConverterPage.cpp
    src/tools/converter/ConverterTool.cpp
    src/tools/editor/AudioPlayer.cpp
    src/tools/editor/ColorGrade.cpp
    src/tools/editor/ColorLut.cpp
    src/tools/editor/ColorPanel.cpp
    src/tools/editor/ColorWidgets.cpp
    src/tools/editor/EditProject.cpp
    src/tools/editor/EditorPage.cpp
    src/tools/editor/EditorTool.cpp
    src/tools/editor/Effects.cpp
    src/tools/editor/ExportDialog.cpp
    src/tools/editor/Fonts.cpp
    src/tools/editor/ImageFx.cpp
    src/tools/editor/InspectorPanels.cpp
    src/tools/editor/MediaPool.cpp
    src/tools/editor/PreviewEngine.cpp
    src/tools/editor/PreviewWidget.cpp
    src/tools/editor/RenderGraph.cpp
    src/tools/editor/SpeechRecognizer.cpp
    src/tools/editor/SubtitlePanel.cpp
    src/tools/editor/Subtitles.cpp
    src/tools/editor/TextRenderer.cpp
    src/tools/editor/TimelineWidget.cpp
    src/tools/editor/Transitions.cpp
    src/tools/editor/ZoomMotion.cpp
    src/tools/editor/ZoomPanel.cpp
    src/tools/editor/VisualGalleries.cpp
    resources/resources.qrc
    resources/editor_fonts.qrc
)
target_include_directories(multitonic_core PUBLIC src)
target_compile_definitions(multitonic_core PUBLIC
    MULTITONIC_VERSION="${PROJECT_VERSION}")
if(MSVC)
    # Sources en UTF-8 (textes de l'interface en français).
    target_compile_options(multitonic_core PUBLIC /utf-8 /W3)
endif()
target_link_libraries(multitonic_core PUBLIC
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Svg Qt6::Concurrent Qt6::Network)
if(WIN32)
    # Chiffrement des secrets enregistrés (DPAPI : CryptProtectData).
    target_link_libraries(multitonic_core PUBLIC crypt32)
endif()

# Son de l'aperçu du montage : Qt Multimedia (facultatif, l'aperçu est muet sans).
find_package(Qt6 6.4 QUIET COMPONENTS Multimedia)
if(TARGET Qt6::Multimedia)
    target_link_libraries(multitonic_core PUBLIC Qt6::Multimedia)
    target_compile_definitions(multitonic_core PUBLIC MULTITONIC_HAS_AUDIO)
    message(STATUS "Qt Multimedia trouvé : aperçu sonore activé")
else()
    message(STATUS "Qt Multimedia absent : l'aperçu du montage sera muet")
endif()

# Sous-titres automatiques (reconnaissance vocale hors ligne).
include(src/tools/editor/speech.cmake)


# ---------------------------------------------------------------------------
# Exécutable
# ---------------------------------------------------------------------------
set(APP_SOURCES src/main.cpp)
if(WIN32)
    # Icône et numéro de version de l'exécutable, générés depuis la version du projet.
    configure_file(resources/windows/multitonic.rc.in ${CMAKE_CURRENT_BINARY_DIR}/multitonic.rc @ONLY)
    list(APPEND APP_SOURCES ${CMAKE_CURRENT_BINARY_DIR}/multitonic.rc)
endif()

qt_add_executable(Multitonic WIN32 MACOSX_BUNDLE ${APP_SOURCES})
target_link_libraries(Multitonic PRIVATE multitonic_core)
# Les ressources Qt vivent dans la bibliothèque statique : main.cpp appelle Q_INIT_RESOURCE.
set_target_properties(Multitonic PROPERTIES
    OUTPUT_NAME Multitonic
    MACOSX_BUNDLE_GUI_IDENTIFIER fr.multitonic.app
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION})

if(ANDROID)
    # Téléphone : l'application est une bibliothèque empaquetée dans un APK (pas d'« install »).
    include(packaging/android/android.cmake)
else()
    install(TARGETS Multitonic
        BUNDLE DESTINATION .
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(MULTITONIC_BUILD_TESTS)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    enable_testing()
    qt_add_executable(tst_core tests/tst_core.cpp)
    target_link_libraries(tst_core PRIVATE multitonic_core Qt6::Test)
    add_test(NAME tst_core COMMAND tst_core)
    set_tests_properties(tst_core PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    qt_add_executable(tst_editor tests/tst_editor.cpp)
    target_link_libraries(tst_editor PRIVATE multitonic_core Qt6::Test)
    add_test(NAME tst_editor COMMAND tst_editor)
    set_tests_properties(tst_editor PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 300)
endif()

# Outils ajoutés dans leur propre fichier (une ligne chacun).
include(src/tools/audio/audio.cmake)
include(src/tools/photo/photo.cmake)
include(src/tools/studio/studio.cmake)
include(src/tools/schema/schema.cmake)
include(src/tools/utilities.cmake)
include(src/tools/media.cmake)
include(src/tools/temptaff/temptaff.cmake)
include(src/tools/regie/regie.cmake)
# Application TempTaff autonome : dans son propre dossier de compilation, pour que son APK
# ait son propre « android-build » (sinon les deux projets Gradle se mélangent).
add_subdirectory(src/temptaff_app)
# Application « Régie Chauny » autonome, même principe (son propre dossier et son propre APK).
add_subdirectory(src/regie_app)
