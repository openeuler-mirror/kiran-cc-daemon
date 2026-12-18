set(TARGET_NAME kcd-test-health-memory)

add_executable(${TARGET_NAME}
  test-memory-helper.cpp
  ${PROJECT_SOURCE_DIR}/plugins/health/memory/memory-helper.cpp
  ${PROJECT_SOURCE_DIR}/plugins/health/memory/memory-helper.h)

target_include_directories(
  ${TARGET_NAME}
  PRIVATE ${PROJECT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/include ${CMAKE_BINARY_DIR})

target_link_libraries(${TARGET_NAME} PRIVATE Qt5::Core Qt5::Test)

add_test(NAME test-health-memory COMMAND ${TARGET_NAME})
set_tests_properties(test-health-memory PROPERTIES LABELS "session-daemon")
