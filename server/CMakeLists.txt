# Server logic as a library so unit tests can link it.
add_library(mbsim STATIC
  SignalGen.h SignalGen.cpp
  ServerConfig.h ServerConfig.cpp
  ServerLoop.h ServerLoop.cpp
  RequestLog.h RequestLog.cpp
)
target_include_directories(mbsim PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(mbsim PUBLIC Qt6::Core modbus PRIVATE mc_warnings)
if(WIN32)
  target_link_libraries(mbsim PUBLIC ws2_32)
endif()

add_executable(modbus_test_server main.cpp modbus_test_server.rc)
target_link_libraries(modbus_test_server PRIVATE mbsim mc_warnings)

# Install: the test server to bin/, its example configuration to share/modbus-control/ and the
# device profiles to share/modbus-control/profiles/.
install(TARGETS modbus_test_server RUNTIME DESTINATION bin)
install(FILES server.example.json DESTINATION share/modbus-control)
install(FILES profiles/cm50-like.json profiles/sparse-plc.json profiles/silent-device.json
              profiles/zeros-device.json
        DESTINATION share/modbus-control/profiles)
