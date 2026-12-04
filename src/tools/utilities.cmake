# Outils « utilitaires » ajoutés en 0.10.0 : téléchargeur web, convertisseur audio,
# détourage (Remove BG) et conversion de documents en PDF. Inclus depuis CMakeLists.txt.
foreach(_util downloader audioconv removebg document)
    file(GLOB _util_sources CONFIGURE_DEPENDS
        ${CMAKE_CURRENT_LIST_DIR}/${_util}/*.cpp ${CMAKE_CURRENT_LIST_DIR}/${_util}/*.h)
    target_sources(multitonic_core PRIVATE ${_util_sources})
endforeach()

# Lecture des documents Word / OpenDocument (moteur PDF intégré).
find_package(Qt6 REQUIRED COMPONENTS Xml)
target_link_libraries(multitonic_core PUBLIC Qt6::Xml)

# Détourage : ONNX Runtime est chargé à l'exécution (aucune dépendance de compilation
# hormis son en-tête C, licence MIT, livré dans third_party/onnxruntime).
target_include_directories(multitonic_core PRIVATE ${PROJECT_SOURCE_DIR}/third_party/onnxruntime)
if(UNIX)
    target_link_libraries(multitonic_core PUBLIC ${CMAKE_DL_LIBS})
endif()

# Icônes des outils (chemins « :/icons/utilities/… »).
file(GLOB _util_icons CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/resources/icons/utilities/*.svg)
qt_add_resources(multitonic_core "utilities_icons"
    PREFIX "/"
    BASE ${PROJECT_SOURCE_DIR}/resources
    FILES ${_util_icons})

if(MULTITONIC_BUILD_TESTS)
    qt_add_executable(tst_utilities ${PROJECT_SOURCE_DIR}/tests/tst_utilities.cpp)
    target_link_libraries(tst_utilities PRIVATE multitonic_core Qt6::Test)
    add_test(NAME tst_utilities COMMAND tst_utilities)
    set_tests_properties(tst_utilities PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 300)
endif()
