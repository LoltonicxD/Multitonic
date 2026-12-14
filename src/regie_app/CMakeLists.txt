# ---------------------------------------------------------------------------
# Application « Régie Chauny » autonome (0.17.0) : stock de gélatines LEE et planning de saison,
# dans sa propre fenêtre, avec son installeur Windows (RegieChauny-Setup.exe), son APK Android et
# son bouton « Mise à jour ». Elle réutilise multitonic_core (page Régie, base data.js du site,
# thème, mises à jour). Ajoutée par add_subdirectory depuis le CMakeLists.txt principal.
# ---------------------------------------------------------------------------
set(REGIE_APP_SOURCES
    ${CMAKE_CURRENT_LIST_DIR}/main.cpp
    ${CMAKE_CURRENT_LIST_DIR}/RegieWindow.cpp
    ${CMAKE_CURRENT_LIST_DIR}/RegieWindow.h)
if(WIN32)
    configure_file(${PROJECT_SOURCE_DIR}/resources/windows/regie.rc.in
                   ${CMAKE_CURRENT_BINARY_DIR}/regie.rc @ONLY)
    list(APPEND REGIE_APP_SOURCES ${CMAKE_CURRENT_BINARY_DIR}/regie.rc)
endif()

qt_add_executable(RegieChauny WIN32 MACOSX_BUNDLE ${REGIE_APP_SOURCES})
target_link_libraries(RegieChauny PRIVATE multitonic_core)
set_target_properties(RegieChauny PROPERTIES
    OUTPUT_NAME RegieChauny
    # RegieChauny.exe à côté de Multitonic.exe (dossier de compilation principal).
    RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}
    MACOSX_BUNDLE_GUI_IDENTIFIER fr.multitonic.regiechauny
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION})

if(ANDROID)
    # Troisième APK (fr.multitonic.regiechauny), installable à côté de Multitonic et TempTaff.
    set_target_properties(RegieChauny PROPERTIES
        QT_ANDROID_PACKAGE_SOURCE_DIR ${PROJECT_SOURCE_DIR}/packaging/regie-android
        QT_ANDROID_VERSION_NAME ${PROJECT_VERSION}
        QT_ANDROID_VERSION_CODE ${MULTITONIC_ANDROID_VERSION_CODE}
        QT_ANDROID_MIN_SDK_VERSION 28
        QT_ANDROID_TARGET_SDK_VERSION 35)
    add_android_openssl_libraries(RegieChauny)
else()
    install(TARGETS RegieChauny
        BUNDLE DESTINATION .
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
