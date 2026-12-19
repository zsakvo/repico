cmake_minimum_required(VERSION 3.22)
set(IDF_TARGET esp32s3)
set(COMPONENTS main usb_sd)
get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(EXTRA_COMPONENT_DIRS "${ROOT}/factory/components" "${ROOT}/main" "${ROOT}/usb/components")
set(SDKCONFIG_DEFAULTS "${ROOT}/sdkconfig.defaults;${ROOT}/usb/sdkconfig.usb.defaults;${CMAKE_CURRENT_LIST_DIR}/sdkconfig.lumi.defaults")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(pico_next_lumi)
include("${ROOT}/usb/app.cmake")
idf_component_get_property(http_lib esp_http_client COMPONENT_LIB)
target_compile_definitions(${http_lib} PRIVATE LOG_LOCAL_LEVEL=0)

# IDF defaults to the factory app, which is the existing rescue system here.
# Keep the board's partition table and OTA selection untouched on every app update.
partition_table_get_partition_info(slot "--partition-name lumi" "offset")
if(NOT slot EQUAL 0x1a0000)
    message(FATAL_ERROR "Unexpected Lumi application offset")
endif()
idf_build_get_property(project_bin PROJECT_BIN)
foreach(t flash app-flash)
    foreach(prop IMAGES FLASH_FILE FLASH_ENTRY)
        set_property(TARGET ${t} PROPERTY ${prop})
    endforeach()
    esptool_py_flash_target_image(${t} app "${slot}" "${CMAKE_BINARY_DIR}/${project_bin}")
endforeach()

# Optimize the application hot loops in the larger single-slot layout.
target_compile_options(${app} PRIVATE -O2)
