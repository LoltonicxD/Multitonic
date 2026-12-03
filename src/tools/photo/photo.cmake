# Outil « Éditeur photo » : sources, icônes et tests, inclus depuis CMakeLists.txt
# (un seul fichier pour que l'outil reste isolé des autres).
set(_photo_dir ${CMAKE_CURRENT_LIST_DIR})
file(GLOB _photo_sources CONFIGURE_DEPENDS ${_photo_dir}/*.cpp ${_photo_dir}/*.h)
target_sources(multitonic_core PRIVATE ${_photo_sources})

# Icônes propres à l'outil, compilées dans la bibliothèque (chemins « :/icons/photo/… »).
file(GLOB _photo_icons CONFIGURE_DEPENDS
     ${PROJECT_SOURCE_DIR}/resources/icons/photo/*.svg)
qt_add_resources(multitonic_core "photo_icons"
    PREFIX "/"
    BASE ${PROJECT_SOURCE_DIR}/resources
    FILES ${_photo_icons})

if(MULTITONIC_BUILD_TESTS)
    qt_add_executable(tst_photo ${PROJECT_SOURCE_DIR}/tests/tst_photo.cpp)
    target_link_libraries(tst_photo PRIVATE multitonic_core Qt6::Test)
    add_test(NAME tst_photo COMMAND tst_photo)
    set_tests_properties(tst_photo PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 300)
endif()
