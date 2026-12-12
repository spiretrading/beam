file(GLOB_RECURSE header_files ${BEAM_INCLUDE_PATH}/Beam/QueriesTests/*.hpp)
file(GLOB_RECURSE source_files ${BEAM_SOURCE_PATH}/QueriesTests/*.cpp)
add_executable(QueriesTests ${header_files} ${source_files})
beam_configure_target(QueriesTests DEPENDENCIES SQLITE)
set_source_files_properties(${header_files} PROPERTIES HEADER_FILE_ONLY TRUE)
target_link_libraries(QueriesTests PUBLIC BeamRoutines)
add_custom_command(TARGET QueriesTests POST_BUILD COMMAND QueriesTests)
beam_install_target(QueriesTests "${TEST_INSTALL_DIRECTORY}/$<CONFIG>")
file(GLOB_RECURSE
  profiler_header_files ${BEAM_INCLUDE_PATH}/Beam/QueriesProfiler/*.hpp)
file(GLOB_RECURSE
  profiler_source_files ${BEAM_SOURCE_PATH}/QueriesProfiler/*.cpp)
add_executable(
  QueriesProfiler ${profiler_header_files} ${profiler_source_files})
beam_configure_target(QueriesProfiler DEPENDENCIES
  BOOST CRYPTOPP MYSQL OPEN_SSL OPEN_SSL_BASE TCLAP VIPER YAML ZLIB)
target_compile_definitions(QueriesProfiler PRIVATE YAML_CPP_STATIC_DEFINE)
set_source_files_properties(
  ${profiler_header_files} PROPERTIES HEADER_FILE_ONLY TRUE)
target_link_libraries(QueriesProfiler PUBLIC BeamRoutines)
if(WIN32)
  target_link_libraries(
    QueriesProfiler PUBLIC Bcrypt crypt32 Secur32.Lib shlwapi ws2_32)
endif()
beam_install_target(QueriesProfiler "${PROFILER_INSTALL_DIRECTORY}/$<CONFIG>")
