# Outil « Régie Chauny » (0.17.0) : reprise du site « Régie Technique - Chauny » (tableau de bord,
# stock de gélatines LEE, planning de saison). La base de données est le fichier du site
# web/regie-chauny/data.js, compilé tel quel : une seule source pour le site, Multitonic et
# l'application autonome « Régie Chauny » (src/regie_app). Inclus depuis CMakeLists.txt.
file(GLOB _regie_sources CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_LIST_DIR}/*.cpp ${CMAKE_CURRENT_LIST_DIR}/*.h)
target_sources(multitonic_core PRIVATE ${_regie_sources})

# Icônes (« :/icons/regie/… »).
qt_add_resources(multitonic_core "regie_resources"
    PREFIX "/"
    BASE ${PROJECT_SOURCE_DIR}/resources
    FILES
        ${PROJECT_SOURCE_DIR}/resources/icons/regie/spot.svg
        ${PROJECT_SOURCE_DIR}/resources/icons/regie/calendar.svg
        ${PROJECT_SOURCE_DIR}/resources/icons/regie/bulb.svg)
# Le site complet (« :/web/regie-chauny/… ») : sa base data.js est lue par l'outil, son logo
# chauny.png sert d'icône, et « Ouvrir le site web » recopie les pages dans un dossier local.
qt_add_resources(multitonic_core "regie_web"
    PREFIX "/"
    BASE ${PROJECT_SOURCE_DIR}
    FILES
        ${PROJECT_SOURCE_DIR}/web/regie-chauny/data.js
        ${PROJECT_SOURCE_DIR}/web/regie-chauny/index.html
        ${PROJECT_SOURCE_DIR}/web/regie-chauny/stock.html
        ${PROJECT_SOURCE_DIR}/web/regie-chauny/planning.html
        ${PROJECT_SOURCE_DIR}/web/regie-chauny/style.css
        ${PROJECT_SOURCE_DIR}/web/regie-chauny/chauny.png)

if(MULTITONIC_BUILD_TESTS)
    qt_add_executable(tst_regie ${PROJECT_SOURCE_DIR}/tests/tst_regie.cpp)
    target_link_libraries(tst_regie PRIVATE multitonic_core Qt6::Test)
    set_target_properties(tst_regie PROPERTIES WIN32_EXECUTABLE FALSE)
    add_test(NAME tst_regie COMMAND tst_regie)
    # La base de référence est lue directement dans le dépôt (même fichier que la ressource).
    target_compile_definitions(tst_regie PRIVATE
        REGIE_DATA_FILE="${PROJECT_SOURCE_DIR}/web/regie-chauny/data.js")
    set_tests_properties(tst_regie PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
endif()
