set(TARGET_NAME kcd-test-health-memory)
set(NOTIFY_TARGET_NAME kcd-test-health-notifyd)

add_executable(${NOTIFY_TARGET_NAME} fake-notifier.cpp)
target_include_directories(${NOTIFY_TARGET_NAME} PRIVATE ${GIOMM_INCLUDE_DIRS})
target_link_libraries(${NOTIFY_TARGET_NAME} PRIVATE ${GIOMM_LIBRARIES})

add_executable(
  ${TARGET_NAME} health-memory-test.cpp
  ${PROJECT_SOURCE_DIR}/plugins/health/memory/memory-helper.cpp)
add_dependencies(${TARGET_NAME} health ${NOTIFY_TARGET_NAME})

target_include_directories(${TARGET_NAME} PRIVATE ${GTEST_INCLUDE_DIRS}
                                                ${GMODULE_INCLUDE_DIRS}
                                                ${LIBNOTIFY_INCLUDE_DIRS})

target_compile_definitions(
  ${TARGET_NAME}
  PRIVATE
    -DHEALTH_PLUGIN_PATH="$<TARGET_FILE:health>"
    -DHEALTH_SCHEMA_DIR="${CMAKE_BINARY_DIR}/data/schemas"
    -DHEALTH_NOTIFY_BIN="$<TARGET_FILE:${NOTIFY_TARGET_NAME}>")

target_link_libraries(
  ${TARGET_NAME}
  PRIVATE ${GTEST_LIBRARIES} ${GMODULE_LIBRARIES} ${LIBNOTIFY_LIBRARIES}
          lib-base)

if(GTEST_VERSION AND NOT (GTEST_VERSION VERSION_LESS "1.13"))
  set_target_properties(${TARGET_NAME} PROPERTIES CXX_STANDARD 14
                                                  CXX_STANDARD_REQUIRED ON)
endif()

add_test(NAME health-memory COMMAND ${TARGET_NAME})
set_tests_properties(health-memory PROPERTIES TIMEOUT 120)
