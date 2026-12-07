# ---------------------------------------------------------------------------
# Paquet Android (APK) : téléphones arm64 récents (Google Pixel 9, Pixel 11…).
# Inclus depuis CMakeLists.txt seulement quand on compile avec le Qt pour Android.
# ---------------------------------------------------------------------------

# Numéro de version Android : un entier qui doit augmenter à chaque version
# (0.14.0 → 1400, 1.2.3 → 10203).
math(EXPR MULTITONIC_ANDROID_VERSION_CODE
    "${PROJECT_VERSION_MAJOR} * 10000 + ${PROJECT_VERSION_MINOR} * 100 + ${PROJECT_VERSION_PATCH}")

set_target_properties(Multitonic PROPERTIES
    QT_ANDROID_PACKAGE_SOURCE_DIR ${PROJECT_SOURCE_DIR}/packaging/android
    QT_ANDROID_VERSION_NAME ${PROJECT_VERSION}
    QT_ANDROID_VERSION_CODE ${MULTITONIC_ANDROID_VERSION_CODE}
    # Android 9 minimum ; cible Android 15 (exigence actuelle de Google Play).
    QT_ANDROID_MIN_SDK_VERSION 28
    QT_ANDROID_TARGET_SDK_VERSION 35)

# HTTPS (TempTaff/Firebase, mises à jour) : Qt pour Android a besoin des bibliothèques
# OpenSSL dans l'APK. On utilise celles, précompilées, maintenues par KDAB.
set(ANDROID_OPENSSL_DIR "" CACHE PATH "Dossier de KDAB/android_openssl (téléchargé sinon)")
if(NOT ANDROID_OPENSSL_DIR)
    include(FetchContent)
    FetchContent_Declare(android_openssl
        GIT_REPOSITORY https://github.com/KDAB/android_openssl.git
        GIT_TAG master
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(android_openssl)
    set(ANDROID_OPENSSL_DIR ${android_openssl_SOURCE_DIR})
endif()
include(${ANDROID_OPENSSL_DIR}/android_openssl.cmake)
add_android_openssl_libraries(Multitonic)
