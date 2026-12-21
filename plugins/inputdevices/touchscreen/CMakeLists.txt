set(TARGET_NAME touchscreen)

file(GLOB TOUCHSCREEN_H_FILES *.h hold/*.h cursor/*.h)
file(GLOB TOUCHSCREEN_CPP_FILES *.cpp hold/*.cpp cursor/*.cpp)

gen_dbus_stub(
  TOUCHSCREEN
  touchscreen
  com.kylinsec.
  ${CMAKE_SOURCE_DIR}/plugins/inputdevices/touchscreen/com.kylinsec.Kiran.SessionDaemon.Touchscreen.xml
)

add_library(${TARGET_NAME} SHARED ${TOUCHSCREEN_H_FILES} ${TOUCHSCREEN_CPP_FILES}
                                  ${TOUCHSCREEN_GENERATED_STUB})

set_common_shared_linker_flags()

target_include_directories(
  ${TARGET_NAME} PUBLIC ${PROJECT_BINARY_DIR}/generated ${GDKMM3_INCLUDE_DIRS}
                        ${XI_INCLUDE_DIRS} ${XTST_INCLUDE_DIRS}
                        ${XFIXES_INCLUDE_DIRS} ${GUDEV_INCLUDE_DIRS})

target_link_libraries(
  ${TARGET_NAME} PRIVATE ${KSD_LINKER_FLAGS} ${GDKMM3_LIBRARIES}
                         ${XI_LIBRARIES} ${XTST_LIBRARIES}
                         ${XFIXES_LIBRARIES} ${GUDEV_LIBRARIES}
                         inputdevices-common lib-base)

install(TARGETS ${TARGET_NAME} DESTINATION ${KCC_PLUGIN_DIR}/session)
