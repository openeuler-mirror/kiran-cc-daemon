set(TARGET_NAME health)

file(GLOB_RECURSE HEALTH_H_FILES ./*.h)
file(GLOB_RECURSE HEALTH_CPP_FILES ./*.cpp)

add_library(${TARGET_NAME} SHARED ${HEALTH_H_FILES} ${HEALTH_CPP_FILES})

set_common_shared_linker_flags()

target_include_directories(${TARGET_NAME} PUBLIC ${LIBNOTIFY_INCLUDE_DIRS})

target_link_libraries(${TARGET_NAME} PRIVATE ${LIBNOTIFY_LIBRARIES} lib-base)

install(TARGETS ${TARGET_NAME} DESTINATION ${KCC_PLUGIN_DIR}/session)
