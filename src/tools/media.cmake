# Ajouts de la 0.11.0 : outils d'images « Fill et Key » et « Redimensionneur »,
# dépôt de médias persistant et publication YouTube. Inclus depuis CMakeLists.txt.
foreach(_dir imaging fillkey resizer)
    file(GLOB _media_sources CONFIGURE_DEPENDS
        ${CMAKE_CURRENT_LIST_DIR}/${_dir}/*.cpp ${CMAKE_CURRENT_LIST_DIR}/${_dir}/*.h)
    target_sources(multitonic_core PRIVATE ${_media_sources})
endforeach()
target_sources(multitonic_core PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/library/MediaVault.cpp
    ${CMAKE_CURRENT_LIST_DIR}/library/MediaVault.h
    ${CMAKE_CURRENT_LIST_DIR}/library/YouTube.cpp
    ${CMAKE_CURRENT_LIST_DIR}/library/YouTube.h
    ${CMAKE_CURRENT_LIST_DIR}/library/YouTubeDialog.cpp
    ${CMAKE_CURRENT_LIST_DIR}/library/YouTubeDialog.h)

# Icônes (chemins « :/icons/imaging/… »).
file(GLOB _media_icons CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/resources/icons/imaging/*.svg)
qt_add_resources(multitonic_core "media_icons"
    PREFIX "/"
    BASE ${PROJECT_SOURCE_DIR}/resources
    FILES ${_media_icons})

if(MULTITONIC_BUILD_TESTS)
    qt_add_executable(tst_media ${PROJECT_SOURCE_DIR}/tests/tst_media.cpp)
    target_link_libraries(tst_media PRIVATE multitonic_core Qt6::Test)
    # Programme console : le détail d'un échec reste visible dans les journaux de la CI Windows.
    set_target_properties(tst_media PROPERTIES WIN32_EXECUTABLE FALSE)
    add_test(NAME tst_media COMMAND tst_media)
    set_tests_properties(tst_media PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 300)
endif()
