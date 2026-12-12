file(GLOB_RECURSE source_files ${BEAM_SOURCE_PATH}/ThreadingTests/*.cpp)
add_executable(ThreadingTests ${header_files} ${source_files})
beam_configure_target(ThreadingTests DEPENDENCIES CRYPTOPP)
target_link_libraries(ThreadingTests PUBLIC BeamRoutines)
add_custom_command(TARGET ThreadingTests
  POST_BUILD COMMAND ThreadingTests)
beam_install_target(ThreadingTests "${TEST_INSTALL_DIRECTORY}/$<CONFIG>")
file(GLOB_RECURSE
  functional_source_files ${BEAM_SOURCE_PATH}/ThreadingFunctionalTests/*.cpp)
add_executable(ThreadingFunctionalTests ${functional_source_files})
beam_configure_target(ThreadingFunctionalTests DEPENDENCIES CRYPTOPP)
target_link_libraries(ThreadingFunctionalTests PUBLIC BeamRoutines)
beam_install_target(
  ThreadingFunctionalTests "${TEST_INSTALL_DIRECTORY}/$<CONFIG>")
file(GLOB_RECURSE
  profiler_header_files ${BEAM_INCLUDE_PATH}/Beam/ThreadingProfiler/*.hpp)
file(GLOB_RECURSE
  profiler_source_files ${BEAM_SOURCE_PATH}/ThreadingProfiler/*.cpp)
add_executable(
  ThreadingProfiler ${profiler_header_files} ${profiler_source_files})
beam_configure_target(ThreadingProfiler DEPENDENCIES
  BOOST CRYPTOPP OPEN_SSL OPEN_SSL_BASE TCLAP)
set_source_files_properties(
  ${profiler_header_files} PROPERTIES HEADER_FILE_ONLY TRUE)
target_link_libraries(ThreadingProfiler PUBLIC BeamProfiler)
if(WIN32)
  target_link_libraries(ThreadingProfiler PUBLIC crypt32)
endif()
beam_install_target(ThreadingProfiler "${PROFILER_INSTALL_DIRECTORY}/$<CONFIG>")
