# Reconnaissance vocale hors ligne pour les sous-titres automatiques du montage : whisper.cpp
# (licence MIT), compilé avec l'application et lié statiquement. Le modèle de langue n'est pas
# livré : il est téléchargé à la demande depuis l'application (ou choisi sur le disque).
option(MULTITONIC_WITH_WHISPER "Sous-titres automatiques (whisper.cpp)" ON)

if(MULTITONIC_WITH_WHISPER)
    include(FetchContent)
    # Bibliothèques statiques, processeur seulement, sans OpenMP (aucune DLL à livrer en plus).
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    set(WHISPER_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(WHISPER_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(WHISPER_BUILD_SERVER OFF CACHE BOOL "" FORCE)
    set(WHISPER_ALL_WARNINGS OFF CACHE BOOL "" FORCE)
    set(GGML_OPENMP OFF CACHE BOOL "" FORCE)
    set(GGML_CCACHE OFF CACHE BOOL "" FORCE)
    # Exécutable distribué : pas d'optimisation pour la machine de compilation, mais AVX2
    # (tous les processeurs x86-64 depuis 2013) pour une transcription rapide.
    set(GGML_NATIVE OFF CACHE BOOL "" FORCE)
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|x86_64|x64")
        set(GGML_AVX ON CACHE BOOL "" FORCE)
        set(GGML_AVX2 ON CACHE BOOL "" FORCE)
        set(GGML_FMA ON CACHE BOOL "" FORCE)
        set(GGML_F16C ON CACHE BOOL "" FORCE)
    endif()

    FetchContent_Declare(whisper
        GIT_REPOSITORY https://github.com/ggml-org/whisper.cpp.git
        GIT_TAG v1.9.6
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(whisper)

    target_link_libraries(multitonic_core PUBLIC whisper)
    target_compile_definitions(multitonic_core PUBLIC MULTITONIC_HAS_WHISPER)
    message(STATUS "whisper.cpp : sous-titres automatiques activés")
endif()
