# ---------------------------------------------------------------------------
# Outil « Studio audio » (éditeur façon Audacity) — inclus depuis CMakeLists.txt
# ---------------------------------------------------------------------------
target_sources(multitonic_core PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/AudioEngine.cpp
    ${CMAKE_CURRENT_LIST_DIR}/AudioIO.cpp
    ${CMAKE_CURRENT_LIST_DIR}/AudioPage.cpp
    ${CMAKE_CURRENT_LIST_DIR}/AudioProject.cpp
    ${CMAKE_CURRENT_LIST_DIR}/AudioTool.cpp
    ${CMAKE_CURRENT_LIST_DIR}/AudioDialogs.cpp
    ${CMAKE_CURRENT_LIST_DIR}/Dsp.cpp
    ${CMAKE_CURRENT_LIST_DIR}/Effects.cpp
    ${CMAKE_CURRENT_LIST_DIR}/TrackView.cpp
    ${CMAKE_CURRENT_LIST_DIR}/WaveformCache.cpp
    ${CMAKE_CURRENT_LIST_DIR}/audio.qrc
)

if(MULTITONIC_BUILD_TESTS)
    qt_add_executable(tst_audio ${CMAKE_CURRENT_SOURCE_DIR}/tests/tst_audio.cpp)
    target_link_libraries(tst_audio PRIVATE multitonic_core Qt6::Test)
    add_test(NAME tst_audio COMMAND tst_audio)
    set_tests_properties(tst_audio PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 300)
endif()
