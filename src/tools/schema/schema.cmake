# Outil « Plan de feu et régie » : sources, icônes et tests, inclus depuis CMakeLists.txt
# (un seul fichier pour que l'outil reste isolé des autres).
set(_schema_dir ${CMAKE_CURRENT_LIST_DIR})
file(GLOB _schema_sources CONFIGURE_DEPENDS ${_schema_dir}/*.cpp ${_schema_dir}/*.h)
target_sources(multitonic_core PRIVATE ${_schema_sources})

# Icônes propres à l'outil (chemins « :/icons/schema/… »).
file(GLOB _schema_icons CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/resources/icons/schema/*.svg)
qt_add_resources(multitonic_core "schema_icons"
    PREFIX "/"
    BASE ${PROJECT_SOURCE_DIR}/resources
    FILES ${_schema_icons})

if(MULTITONIC_BUILD_TESTS)
    qt_add_executable(tst_schema ${PROJECT_SOURCE_DIR}/tests/tst_schema.cpp)
    target_link_libraries(tst_schema PRIVATE multitonic_core Qt6::Test)
    add_test(NAME tst_schema COMMAND tst_schema)
    set_tests_properties(tst_schema PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 300)
endif()
