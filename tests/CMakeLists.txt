# mc_add_qtest(<name> LIBS <libs...>): QtTest executable from <name>.cpp, registered with CTest.
function(mc_add_qtest name)
  cmake_parse_arguments(ARG "" "" "LIBS" ${ARGN})
  add_executable(${name} ${name}.cpp)
  target_link_libraries(${name} PRIVATE Qt6::Test mc_warnings ${ARG_LIBS})
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES
    ENVIRONMENT_MODIFICATION "${MC_TEST_PATH}"
    TIMEOUT 120)
endfunction()

# Test processes find our DLLs in bin/ and Qt's DLLs in the Qt install, even when only a
# single test target was built (windeployqt has not run).
set(MC_TEST_PATH
  "PATH=path_list_prepend:${QT6_INSTALL_PREFIX}/${QT6_INSTALL_BINS}"
  "PATH=path_list_prepend:${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/$<$<CONFIG:Debug>:debug/>bin"
  "PATH=path_list_prepend:${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
  # Otherwise QtTest sends its report to the debugger on Windows, and a failure shows no reason.
  "QT_FORCE_STDERR_LOGGING=set:1")

mc_add_qtest(tst_smoke LIBS mbcore)
# Qt6Test is not pulled in by the app's deployment, so deploy it for the test binaries.
if(WINDEPLOYQT_EXECUTABLE)
  set_target_properties(tst_smoke PROPERTIES JOB_POOL_LINK qt_deploy) # see src/app
  add_custom_command(TARGET tst_smoke POST_BUILD
    COMMAND "${WINDEPLOYQT_EXECUTABLE}"
            $<IF:$<CONFIG:Debug>,--debug,--release>
            --no-translations --no-compiler-runtime --no-opengl-sw
            --dir "$<TARGET_FILE_DIR:tst_smoke>" "$<TARGET_FILE:tst_smoke>"
    VERBATIM)
endif()

# Core unit tests
mc_add_qtest(tst_tagcodec LIBS mbcore)
mc_add_qtest(tst_blockplanner LIBS mbcore)
mc_add_qtest(tst_recorder LIBS mbcore)
mc_add_qtest(tst_projectio LIBS mbcore)
mc_add_qtest(tst_csvexporter LIBS mbcore)
mc_add_qtest(tst_stepanalysis LIBS mbcore)
mc_add_qtest(tst_analysiscsv LIBS mbcore)
mc_add_qtest(tst_sessionio LIBS mbcore)
mc_add_qtest(tst_encodingdetect LIBS mbcore)
mc_add_qtest(tst_tuning LIBS mbcore)
mc_add_qtest(tst_pidform LIBS mbcore)
mc_add_qtest(tst_closedloop LIBS mbcore)
mc_add_qtest(tst_closedloopsim LIBS mbcore)
mc_add_qtest(tst_integrating LIBS mbcore)
mc_add_qtest(tst_ultimate LIBS mbcore)
mc_add_qtest(tst_writelog LIBS mbcore)
mc_add_qtest(tst_language LIBS mbcore)
mc_add_qtest(tst_portable LIBS mbcore)
mc_add_qtest(tst_recentlist LIBS mbcore)
mc_add_qtest(tst_recoverystore LIBS mbcore)
mc_add_qtest(tst_stepwatch LIBS mbcore mbloop)
mc_add_qtest(tst_frame LIBS mbcore mctestsupport)
mc_add_qtest(tst_registerscan LIBS mbcore mctestsupport)
target_compile_definitions(tst_language PRIVATE MC_TRANSLATIONS_DIR="${PROJECT_SOURCE_DIR}/translations")
mc_add_qtest(tst_pollbits LIBS mbcore $<$<BOOL:${WIN32}>:ws2_32>)
mc_add_qtest(tst_docslinks LIBS mbui)
mc_add_qtest(tst_loopmodel LIBS mbloop)
mc_add_qtest(tst_looptuning LIBS mbloop mbcore)
target_include_directories(tst_looptuning PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/support")
mc_add_qtest(tst_loopserver LIBS mbloop)
mc_add_qtest(tst_scenario LIBS mbloop mbcore)
target_include_directories(tst_scenario PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/support")
mc_add_qtest(tst_flowprocess LIBS mbloopui mbcore)
mc_add_qtest(tst_temperatureprocess LIBS mbloopui mbcore)
target_compile_definitions(tst_scenario PRIVATE MC_EXAMPLES_DIR="${PROJECT_SOURCE_DIR}/examples")
mc_add_qtest(tst_loopwindow LIBS mbloopui mbcore)
set_property(TEST tst_loopwindow tst_flowprocess tst_temperatureprocess APPEND PROPERTY ENVIRONMENT_MODIFICATION
  "QT_QPA_PLATFORM=set:offscreen"
  "QT_QPA_FONTDIR=set:$ENV{WINDIR}/Fonts"
  "QT_PLUGIN_PATH=set:${QT6_INSTALL_PREFIX}/${QT6_INSTALL_PLUGINS}")

# Test server unit tests
mc_add_qtest(tst_signalgen LIBS mbsim)
mc_add_qtest(tst_serverconfig LIBS mbsim)
mc_add_qtest(tst_requestlog LIBS mbsim)
target_compile_definitions(tst_serverconfig PRIVATE
  MC_SERVER_PROFILES_DIR="${PROJECT_SOURCE_DIR}/server/profiles")

# UI tests run on the offscreen platform plugin from the Qt install.
foreach(name tst_tagtablemodel tst_cursorpanel tst_exportimage
             tst_clipboard tst_quickwrite tst_trendplot
             tst_exportcsvdialog tst_plotcursors tst_encodingdialog tst_encodingmonitor
             tst_richtext tst_addtagdialog tst_analysispanel tst_writelogpanel
             tst_numbertext tst_simulationdialog tst_closedlooppage
             tst_labreport tst_ultimatepage tst_openlooppage
             tst_stepassistant tst_connectionbar tst_tracepanel tst_registerexplorer)
  mc_add_qtest(${name} LIBS mbui)
  set_property(TEST ${name} APPEND PROPERTY ENVIRONMENT_MODIFICATION
    "QT_QPA_PLATFORM=set:offscreen"
    "QT_QPA_FONTDIR=set:$ENV{WINDIR}/Fonts"
    "QT_PLUGIN_PATH=set:${QT6_INSTALL_PREFIX}/${QT6_INSTALL_PLUGINS}")
endforeach()

# AppController + MainWindow, offscreen, with the real test server.
mc_add_qtest(tst_appcontroller LIBS mbui)
set_property(TEST tst_appcontroller APPEND PROPERTY ENVIRONMENT_MODIFICATION
  "QT_QPA_PLATFORM=set:offscreen"
  "QT_QPA_FONTDIR=set:$ENV{WINDIR}/Fonts"
  "QT_PLUGIN_PATH=set:${QT6_INSTALL_PREFIX}/${QT6_INSTALL_PLUGINS}")
target_compile_definitions(tst_appcontroller PRIVATE
  MC_TEST_SERVER_PATH="$<TARGET_FILE:modbus_test_server>"
  MC_LOOP_SIM_PATH="$<TARGET_FILE:modbus_loop_sim>"
  MC_EXAMPLES_DIR="${PROJECT_SOURCE_DIR}/examples")
# About 100 s in a debug build: ctest runs it as three parts that can overlap.
set(appcontroller_parts tst_appcontroller)
foreach(part 2 3)
  add_test(NAME tst_appcontroller_part${part} COMMAND tst_appcontroller)
  get_test_property(tst_appcontroller ENVIRONMENT_MODIFICATION environment)
  set_tests_properties(tst_appcontroller_part${part} PROPERTIES
    ENVIRONMENT_MODIFICATION "${environment};MC_TEST_SHARD=set:${part}/3")
  list(APPEND appcontroller_parts tst_appcontroller_part${part})
endforeach()
set_property(TEST tst_appcontroller APPEND PROPERTY ENVIRONMENT_MODIFICATION "MC_TEST_SHARD=set:1/3")
set_tests_properties(${appcontroller_parts} PROPERTIES TIMEOUT 300)
add_dependencies(tst_appcontroller modbus_test_server modbus_loop_sim)

# SimulatorLauncher: starts the real Loop Simulator (headless, --port 0).
mc_add_qtest(tst_simulatorlauncher LIBS mbui)
target_compile_definitions(tst_simulatorlauncher PRIVATE
  MC_LOOP_SIM_PATH="$<TARGET_FILE:modbus_loop_sim>")
add_dependencies(tst_simulatorlauncher modbus_loop_sim)

# Integration: starts modbus_test_server and talks to it through mbcore.
mc_add_qtest(tst_integration LIBS mbcore)
target_compile_definitions(tst_integration PRIVATE
  MC_TEST_SERVER_PATH="$<TARGET_FILE:modbus_test_server>")
add_dependencies(tst_integration modbus_test_server)

# Test wave: shared helpers (seeded random, raw Modbus client, fake device, watchdog, level
# golden driver) and the stress / fuzz / rule / guide-number tests. Labels let them be run or
# skipped: ctest -L stress, ctest -LE "stress|fuzz". MC_TEST_LONG=1 runs the long versions,
# MC_TEST_SEED=<n> replays a seed.
add_library(mctestsupport STATIC
  support/TestSupport.h support/TestSupport.cpp
  support/RawModbusClient.h support/RawModbusClient.cpp
  support/FakeModbusDevice.h support/FakeModbusDevice.cpp
  support/LevelGoldenDriver.h)
target_include_directories(mctestsupport PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/support")
target_link_libraries(mctestsupport PUBLIC Qt6::Core Qt6::Network PRIVATE mc_warnings)

mc_add_qtest(tst_stress_loopserver LIBS mbloop mctestsupport)
target_compile_definitions(tst_stress_loopserver PRIVATE MC_EXAMPLES_DIR="${PROJECT_SOURCE_DIR}/examples")
mc_add_qtest(tst_stress_client LIBS mbcore mbsim mctestsupport)
target_compile_definitions(tst_stress_client PRIVATE
  MC_TEST_SERVER_PATH="$<TARGET_FILE:modbus_test_server>")
add_dependencies(tst_stress_client modbus_test_server)
set_tests_properties(tst_stress_loopserver tst_stress_client PROPERTIES LABELS stress)

mc_add_qtest(tst_physicsrules LIBS mbloop mctestsupport)
target_compile_definitions(tst_physicsrules PRIVATE
  MC_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
  MC_EXAMPLES_DIR="${PROJECT_SOURCE_DIR}/examples")
set_tests_properties(tst_physicsrules PROPERTIES LABELS rules)

mc_add_qtest(tst_fuzz_servers LIBS mbloop mbsim mctestsupport)
mc_add_qtest(tst_fuzz_client LIBS mbcore mctestsupport)
mc_add_qtest(tst_modbusconnection LIBS mbcore mctestsupport)
mc_add_qtest(tst_serverprofiles LIBS mbsim mctestsupport)
mc_add_qtest(tst_pollscan LIBS mbcore mbsim mctestsupport)
target_compile_definitions(tst_pollscan PRIVATE
  MC_SERVER_PROFILES_DIR="${PROJECT_SOURCE_DIR}/server/profiles")
mc_add_qtest(tst_fuzz_files LIBS mbcore mbloop mbsim mctestsupport)
target_compile_definitions(tst_fuzz_files PRIVATE
  MC_EXAMPLES_DIR="${PROJECT_SOURCE_DIR}/examples"
  MC_SERVER_EXAMPLE="${PROJECT_SOURCE_DIR}/server/server.example.json")
set_tests_properties(tst_fuzz_servers tst_fuzz_client tst_fuzz_files PROPERTIES LABELS fuzz)

mc_add_qtest(tst_guidenumbers LIBS mbloop mbcore mctestsupport)
target_compile_definitions(tst_guidenumbers PRIVATE
  MC_DOCS_DIR="${PROJECT_SOURCE_DIR}/docs"
  MC_EXAMPLES_DIR="${PROJECT_SOURCE_DIR}/examples")
set_tests_properties(tst_guidenumbers PROPERTIES LABELS docs)

add_test(NAME app_smoke COMMAND modbus_control --smoke)
add_test(NAME server_version COMMAND modbus_test_server --version)
set_tests_properties(app_smoke server_version PROPERTIES
  ENVIRONMENT_MODIFICATION "${MC_TEST_PATH}"
  TIMEOUT 60)
