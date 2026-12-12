file(GLOB_RECURSE header_files ${BEAM_INCLUDE_PATH}/Beam/ServicesTests/*.hpp)
file(GLOB_RECURSE source_files ${BEAM_SOURCE_PATH}/ServicesTests/*.cpp)
add_executable(ServicesTests ${header_files} ${source_files})
beam_configure_target(ServicesTests DEPENDENCIES OPEN_SSL OPEN_SSL_BASE)
set_source_files_properties(${header_files} PROPERTIES HEADER_FILE_ONLY TRUE)
target_link_libraries(ServicesTests PUBLIC BeamRoutines)
if(WIN32)
  target_link_libraries(ServicesTests PUBLIC crypt32)
endif()
add_custom_command(TARGET ServicesTests POST_BUILD COMMAND ServicesTests)
beam_install_target(ServicesTests "${TEST_INSTALL_DIRECTORY}/$<CONFIG>")
file(GLOB_RECURSE
  profiler_header_files ${BEAM_INCLUDE_PATH}/Beam/ServicesProfiler/*.hpp)
file(GLOB_RECURSE
  profiler_source_files ${BEAM_SOURCE_PATH}/ServicesProfiler/*.cpp)
add_executable(
  ServicesProfiler ${profiler_header_files} ${profiler_source_files})
beam_configure_target(ServicesProfiler DEPENDENCIES
  BOOST CRYPTOPP OPEN_SSL OPEN_SSL_BASE TCLAP ZLIB)
set_source_files_properties(
  ${profiler_header_files} PROPERTIES HEADER_FILE_ONLY TRUE)
target_link_libraries(ServicesProfiler PUBLIC BeamRoutines)
if(WIN32)
  target_link_libraries(ServicesProfiler PUBLIC crypt32)
endif()
beam_install_target(ServicesProfiler "${PROFILER_INSTALL_DIRECTORY}/$<CONFIG>")
