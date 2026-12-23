pkg_check_modules(FUSE3 IMPORTED_TARGET fuse3)

set(HEALTH_NOTIFY_BIN ${CMAKE_CURRENT_BINARY_DIR}/kcd-test-notifyd)
set(HEALTH_FUSE_BIN ${CMAKE_CURRENT_BINARY_DIR}/kcd-test-fuse-fs)
set(HEALTH_TEST_BIN ${CMAKE_CURRENT_BINARY_DIR}/kcd-test-health-integration)
set(HEALTH_ANALYZER_BIN ${CMAKE_CURRENT_BINARY_DIR}/kcd-test-health-analyzer)
set(HEALTH_PLUGIN_BIN ${CMAKE_BINARY_DIR}/plugins/health/libhealth.so)
set(HEALTH_SCHEMA_DIR ${CMAKE_BINARY_DIR}/data/schemas)
set(HEALTH_MOUNT_A /mnt/health-test-a)
set(HEALTH_MOUNT_B /mnt/health-test-b)

add_executable(kcd-test-notifyd fake-notifier/main.cpp)
target_link_libraries(kcd-test-notifyd PRIVATE Qt5::Core Qt5::DBus)

add_executable(kcd-test-health-analyzer analyzer/main.cpp)

if(FUSE3_FOUND)
  add_executable(kcd-test-fuse-fs fuse-fs/main.cpp)
  target_link_libraries(kcd-test-fuse-fs PRIVATE PkgConfig::FUSE3)
else()
  message(STATUS "fuse3 not found, health-system integration test is disabled")
endif()

add_executable(
  kcd-test-health-integration
  main.cpp
  health-test-setup.cpp
  health-test-setup.h
  health-test-base.cpp
  health-test-base.h
  test-health-memory.cpp
  test-health-disk.cpp
  test-health-plugin.cpp
  health-test-harness.cpp
  health-test-harness.h
  ${PROJECT_SOURCE_DIR}/plugins/health/memory/memory-helper.cpp
  ${PROJECT_SOURCE_DIR}/plugins/health/memory/memory-helper.h)

target_include_directories(
  kcd-test-health-integration
  PRIVATE ${PROJECT_SOURCE_DIR}
          ${PROJECT_SOURCE_DIR}/include
          ${PROJECT_SOURCE_DIR}/plugins/health
          ${CMAKE_BINARY_DIR}
          ${KLOG_QT5_INCLUDE_DIRS}
          ${GSETTINGS_QT_INCLUDE_DIRS})

target_link_libraries(
  kcd-test-health-integration
  PRIVATE Qt5::Core
          Qt5::Test
          Qt5::DBus
          ${KLOG_QT5_LIBRARIES}
          ${GSETTINGS_QT_LIBRARIES})

target_compile_definitions(
  kcd-test-health-integration
  PRIVATE HEALTH_PLUGIN_PATH="${HEALTH_PLUGIN_BIN}"
          HEALTH_NOTIFY_BIN="${HEALTH_NOTIFY_BIN}"
          HEALTH_FUSE_BIN="${HEALTH_FUSE_BIN}"
          HEALTH_ANALYZER_BIN="${HEALTH_ANALYZER_BIN}"
          HEALTH_PLUGIN_BIN="${HEALTH_PLUGIN_BIN}"
          HEALTH_SCHEMA_DIR="${HEALTH_SCHEMA_DIR}")

add_dependencies(
  kcd-test-health-integration
  health
  kcd-test-notifyd
  kcd-test-health-analyzer)

if(FUSE3_FOUND)
  add_dependencies(kcd-test-health-integration kcd-test-fuse-fs)

  add_test(NAME health-system COMMAND ${HEALTH_TEST_BIN})
  set_tests_properties(
    health-system
    PROPERTIES LABELS "health-system"
               SKIP_RETURN_CODE 77
               TIMEOUT 600)
endif()
