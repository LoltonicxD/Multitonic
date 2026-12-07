# Outil « TempTaff » (0.13.0) : suivi d'heures base 35h, synchronisé avec le site web
# TempTaff (même base Firebase Firestore, via son API REST). Inclus depuis CMakeLists.txt.
file(GLOB _temptaff_sources CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_LIST_DIR}/*.cpp ${CMAKE_CURRENT_LIST_DIR}/*.h)
target_sources(multitonic_core PRIVATE ${_temptaff_sources})

# Icône (« :/icons/temptaff/… ») et site web embarqué (« :/web/temptaff/index.html »).
qt_add_resources(multitonic_core "temptaff_resources"
    PREFIX "/"
    BASE ${PROJECT_SOURCE_DIR}/resources
    FILES ${PROJECT_SOURCE_DIR}/resources/icons/temptaff/clock.svg)
qt_add_resources(multitonic_core "temptaff_web"
    PREFIX "/"
    BASE ${PROJECT_SOURCE_DIR}
    FILES ${PROJECT_SOURCE_DIR}/web/temptaff/index.html)

if(MULTITONIC_BUILD_TESTS)
    qt_add_executable(tst_temptaff ${PROJECT_SOURCE_DIR}/tests/tst_temptaff.cpp)
    target_link_libraries(tst_temptaff PRIVATE multitonic_core Qt6::Test)
    set_target_properties(tst_temptaff PROPERTIES WIN32_EXECUTABLE FALSE)
    add_test(NAME tst_temptaff COMMAND tst_temptaff)
    set_tests_properties(tst_temptaff PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 300)
endif()
