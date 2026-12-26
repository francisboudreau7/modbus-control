# UI classes as a library so widget/model tests can link them.
add_library(mbui STATIC
  MainWindow.h MainWindow.cpp
  AppController.h AppController.cpp
  ConnectionBar.h ConnectionBar.cpp
  TagTableModel.h TagTableModel.cpp
  TagTableWidget.h TagTableWidget.cpp
  WriteController.h WriteController.cpp
  TrendPlot.h TrendPlot.cpp
  PlotCursors.h PlotCursors.cpp
  CursorPanel.h CursorPanel.cpp
  ExportImageDialog.h ExportImageDialog.cpp
  ExportCsvDialog.h ExportCsvDialog.cpp
  AnalysisPanel.h AnalysisPanel.cpp
  AnalysisCommon.h AnalysisCommon.cpp
  OpenLoopPage.h OpenLoopPage.cpp
  ClosedLoopPage.h ClosedLoopPage.cpp
  UltimatePage.h UltimatePage.cpp
  LabReport.h LabReport.cpp
  ClipboardCopy.h ClipboardCopy.cpp
  QuickWritePanel.h QuickWritePanel.cpp
  EncodingDialog.h EncodingDialog.cpp
  AddTagDialog.h AddTagDialog.cpp
  DocsLinks.h DocsLinks.cpp
  EncodingMonitor.h EncodingMonitor.cpp
  RichText.h RichText.cpp
  WriteLogPanel.h WriteLogPanel.cpp
  NumberSpinBox.h NumberSpinBox.cpp
  SimulationCatalog.h SimulationCatalog.cpp
  SimulationDialog.h SimulationDialog.cpp
  SimulatorLauncher.h SimulatorLauncher.cpp
  StepAssistant.h StepAssistant.cpp
  TracePanel.h TracePanel.cpp
  RegisterExplorer.h RegisterExplorer.cpp
)
target_include_directories(mbui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(mbui PUBLIC mbcore Qt6::Widgets Qt6::Svg Qt6::PrintSupport Qt6::Network Qwt::Qwt
                           PRIVATE mc_warnings)

add_executable(modbus_control WIN32 main.cpp modbus_control.rc)
target_link_libraries(modbus_control PRIVATE mbui mc_warnings)
# Window icon images (regenerate with tools/make_icons.ps1).
qt_add_resources(modbus_control "icons" PREFIX "/icons" BASE "${PROJECT_SOURCE_DIR}/assets/icon/png"
  FILES
    "${PROJECT_SOURCE_DIR}/assets/icon/png/logo-16.png"
    "${PROJECT_SOURCE_DIR}/assets/icon/png/logo-24.png"
    "${PROJECT_SOURCE_DIR}/assets/icon/png/logo-32.png"
    "${PROJECT_SOURCE_DIR}/assets/icon/png/logo-48.png"
    "${PROJECT_SOURCE_DIR}/assets/icon/png/logo-64.png"
    "${PROJECT_SOURCE_DIR}/assets/icon/png/logo-128.png"
    "${PROJECT_SOURCE_DIR}/assets/icon/png/logo-256.png")

# Make the exe runnable in place: deploy Qt DLLs and plugins next to it.
find_program(WINDEPLOYQT_EXECUTABLE windeployqt HINTS "${QT_ROOT}/bin" "${Qt6_DIR}/../../../bin")
if(WINDEPLOYQT_EXECUTABLE)
  # windeployqt copies into the shared bin folder: targets that run it link one at a time, or two of
  # them can write the same DLL at the same moment.
  set_property(GLOBAL APPEND PROPERTY JOB_POOLS qt_deploy=1)
  set_target_properties(modbus_control PROPERTIES JOB_POOL_LINK qt_deploy)
  add_custom_command(TARGET modbus_control POST_BUILD
    COMMAND "${WINDEPLOYQT_EXECUTABLE}"
            $<IF:$<CONFIG:Debug>,--debug,--release>
            --no-translations --no-compiler-runtime --no-opengl-sw
            --dir "$<TARGET_FILE_DIR:modbus_control>"
            "$<TARGET_FILE:modbus_control>" "$<TARGET_FILE:Qwt::Qwt>"
    COMMENT "Deploying Qt runtime with windeployqt"
    VERBATIM)
endif()

# Install: the GUI executable goes to bin/. Qt and the other runtime DLLs are added by cmake/Deploy.cmake.
install(TARGETS modbus_control RUNTIME DESTINATION bin)