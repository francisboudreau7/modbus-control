# Loop simulator (level 101, flow 201, temperature 301): process model, Modbus server and scenario files (mbloop), the window
# (mbloopui) and the executable.
add_library(mbloop STATIC
  Regulator.h Regulator.cpp
  ProcessModel.h ProcessModel.cpp
  ControlLoop.h ControlLoop.cpp
  LevelProcess.h LevelProcess.cpp
  FlowProcess.h FlowProcess.cpp
  TemperatureProcess.h TemperatureProcess.cpp
  LoopModel.h LoopModel.cpp
  LoopServer.h LoopServer.cpp
  Scenario.h Scenario.cpp
  LoopController.h LoopController.cpp
)
target_include_directories(mbloop PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(mbloop PUBLIC Qt6::Core modbus PRIVATE mc_warnings)
if(WIN32)
  target_link_libraries(mbloop PUBLIC ws2_32)
endif()
set_target_properties(mbloop PROPERTIES AUTOMOC ON)

add_library(mbloopui STATIC
  ProcessSchematic.h
  LoopWindow.h LoopWindow.cpp
  FlowSchematic.h FlowSchematic.cpp
  TemperatureSchematic.h TemperatureSchematic.cpp
)
target_link_libraries(mbloopui PUBLIC mbloop Qt6::Widgets PRIVATE mbcore mc_warnings)
set_target_properties(mbloopui PROPERTIES AUTOMOC ON)

add_executable(modbus_loop_sim WIN32 main.cpp modbus_loop_sim.rc)
target_link_libraries(modbus_loop_sim PRIVATE mbloopui mbcore mc_warnings)
target_compile_definitions(modbus_loop_sim PRIVATE MBLOOP_VERSION="${PROJECT_VERSION}")

install(TARGETS modbus_loop_sim RUNTIME DESTINATION bin)
