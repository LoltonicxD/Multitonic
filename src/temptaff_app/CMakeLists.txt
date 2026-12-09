# ---------------------------------------------------------------------------
# Application TempTaff autonome (0.16.0) : le suivi d'heures dans sa propre fenêtre, avec son
# installeur Windows (TempTaff-Setup.exe), son APK Android et son bouton « Mise à jour ».
# Elle réutilise la bibliothèque multitonic_core (page TempTaff, thème, mises à jour).
# Ajouté par add_subdirectory depuis le CMakeLists.txt principal.
# ---------------------------------------------------------------------------
set(TEMPTAFF_APP_SOURCES
    ${CMAKE_CURRENT_LIST_DIR}/main.cpp
    ${CMAKE_CURRENT_LIST_DIR}/TempTaffWindow.cpp
    ${CMAKE_CURRENT_LIST_DIR}/TempTaffWindow.h
    ${CMAKE_CURRENT_LIST_DIR}/temptaff_app.qrc)
if(WIN32)
    configure_file(${PROJECT_SOURCE_DIR}/resources/windows/temptaff.rc.in
                   ${CMAKE_CURRENT_BINARY_DIR}/temptaff.rc @ONLY)
    list(APPEND TEMPTAFF_APP_SOURCES ${CMAKE_CURRENT_BINARY_DIR}/temptaff.rc)
endif()

qt_add_executable(TempTaff WIN32 MACOSX_BUNDLE ${TEMPTAFF_APP_SOURCES})
target_link_libraries(TempTaff PRIVATE multitonic_core)
set_target_properties(TempTaff PROPERTIES
    OUTPUT_NAME TempTaff
    # TempTaff.exe à côté de Multitonic.exe (dossier de compilation principal).
    RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}
    MACOSX_BUNDLE_GUI_IDENTIFIER fr.multitonic.temptaff
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION})

if(ANDROID)
    # Deuxième APK (fr.multitonic.temptaff), installable à côté de Multitonic.
    set_target_properties(TempTaff PROPERTIES
        QT_ANDROID_PACKAGE_SOURCE_DIR ${PROJECT_SOURCE_DIR}/packaging/temptaff-android
        QT_ANDROID_VERSION_NAME ${PROJECT_VERSION}
        QT_ANDROID_VERSION_CODE ${MULTITONIC_ANDROID_VERSION_CODE}
        QT_ANDROID_MIN_SDK_VERSION 28
        QT_ANDROID_TARGET_SDK_VERSION 35)
    add_android_openssl_libraries(TempTaff)
else()
    install(TARGETS TempTaff
        BUNDLE DESTINATION .
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
