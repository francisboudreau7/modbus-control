# Developer tool (MC_BUILD_DOC_PICTURES): renders the documentation pictures. Not installed, not
# a test.
add_executable(mc_doc_pictures main.cpp)
target_link_libraries(mc_doc_pictures PRIVATE mbui mbcore mbloopui mbloop mc_warnings)
target_compile_definitions(mc_doc_pictures PRIVATE MC_EXAMPLES_DIR="${PROJECT_SOURCE_DIR}/examples")

# Runnable in place, also when only this target is built.
if(WINDEPLOYQT_EXECUTABLE)
  set_target_properties(mc_doc_pictures PROPERTIES JOB_POOL_LINK qt_deploy) # see src/app
  add_custom_command(TARGET mc_doc_pictures POST_BUILD
    COMMAND "${WINDEPLOYQT_EXECUTABLE}"
            $<IF:$<CONFIG:Debug>,--debug,--release>
            --no-translations --no-compiler-runtime --no-opengl-sw
            --dir "$<TARGET_FILE_DIR:mc_doc_pictures>"
            "$<TARGET_FILE:mc_doc_pictures>" "$<TARGET_FILE:Qwt::Qwt>"
    VERBATIM)
endif()
