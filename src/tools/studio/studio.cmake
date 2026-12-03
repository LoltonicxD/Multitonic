# Outil « Studio de diffusion » (scènes, sources, mixeur, enregistrement et direct).
# Inclus par une seule ligne dans CMakeLists.txt pour limiter les conflits entre outils.
set(STUDIO_DIR ${CMAKE_CURRENT_LIST_DIR})

target_sources(multitonic_core PRIVATE
    ${STUDIO_DIR}/AudioDsp.cpp
    ${STUDIO_DIR}/AudioMixer.cpp
    ${STUDIO_DIR}/Compositor.cpp
    ${STUDIO_DIR}/FFmpegReader.cpp
    ${STUDIO_DIR}/OutputArgs.cpp
    ${STUDIO_DIR}/Outputs.cpp
    ${STUDIO_DIR}/Platform.cpp
    ${STUDIO_DIR}/Properties.cpp
    ${STUDIO_DIR}/Scene.cpp
    ${STUDIO_DIR}/Source.cpp
    ${STUDIO_DIR}/Sources.cpp
    ${STUDIO_DIR}/StudioModel.cpp
    ${STUDIO_DIR}/StudioSettings.cpp
    ${STUDIO_DIR}/VideoFilters.cpp
    ${STUDIO_DIR}/CanvasView.cpp
    ${STUDIO_DIR}/MixerWidget.cpp
    ${STUDIO_DIR}/StudioDialogs.cpp
    ${STUDIO_DIR}/StudioSettingsDialog.cpp
    ${STUDIO_DIR}/StudioPage.cpp
    ${STUDIO_DIR}/StudioTool.cpp
    ${PROJECT_SOURCE_DIR}/resources/studio.qrc
)

if(WIN32)
    # Capture native : fenêtres (PrintWindow), écrans (DXGI), son du bureau (WASAPI).
    target_link_libraries(multitonic_core PUBLIC ole32 dwmapi dxgi user32 gdi32)
endif()

if(MULTITONIC_BUILD_TESTS)
    qt_add_executable(tst_studio ${PROJECT_SOURCE_DIR}/tests/tst_studio.cpp)
    target_link_libraries(tst_studio PRIVATE multitonic_core Qt6::Test)
    add_test(NAME tst_studio COMMAND tst_studio)
    set_tests_properties(tst_studio PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 300)
endif()
