set(ROOT "${CMAKE_CURRENT_LIST_DIR}/..")
file(GLOB sources "${ROOT}/main/*.c" "${ROOT}/platform/*.c" "${ROOT}/reader/*.c" "${ROOT}/ui/*.c"
     "${ROOT}/runtime/*.c" "${ROOT}/runtime/vendor/*.c")
set(icon_pack "../spec/assets/public/icons.bin")
if(PICO_LOCAL_ICONS)
    set(icon_pack "../spec/assets/icons.bin")
endif()
if(NOT CMAKE_SCRIPT_MODE_FILE)
    idf_build_get_property(python PYTHON)
    file(GLOB app_files CONFIGURE_DEPENDS
         "${ROOT}/sdk-apps/org.*/*.js" "${ROOT}/sdk-apps/org.*/manifest.json"
         "${ROOT}/sdk-examples/org.*/*.js" "${ROOT}/sdk-examples/org.*/manifest.json")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
                 ${app_files} "${ROOT}/sdk-apps/release.json" "${ROOT}/tools/bundle_apps.py")
    execute_process(COMMAND "${python}" "${ROOT}/tools/bundle_apps.py"
                    RESULT_VARIABLE bundle_status)
    if(NOT bundle_status EQUAL 0)
        message(FATAL_ERROR "Failed to package the SD applications")
    endif()
endif()
idf_component_register(
    SRCS ${sources}
    INCLUDE_DIRS "." "../platform" "../reader" "../ui" "../runtime" "../runtime/vendor" "../spec" ".."
    PRIV_REQUIRES espressif__cjson esp_http_client esp-tls bt esp_wifi esp_netif esp_event lwip read_pico read_pico_search read_pico_transfer esp_driver_usb_serial_jtag nvs_flash mbedtls
                  esp_partition wear_levelling fatfs esp_driver_gpio esp_timer esp_psram
    EMBED_FILES "apps.bin" "pico_core.ttf" "../spec/assets/google-sans-flex-clock.ttf"
                "${icon_pack}" "../spec/assets/OFL.txt" "isrg_x1.der"
    EMBED_TXTFILES "../spec/assets/icon-names.txt")

if(NOT CMAKE_SCRIPT_MODE_FILE)
    # Isolate NimBLE's bond namespace from other firmware on the same NVS.
    idf_component_get_property(pager_stack bt COMPONENT_LIB)
    target_compile_definitions(${pager_stack} PRIVATE nvs_open=pager_bt_nvs_open)

    # Only the PMIC's hold delay can yield to the same UI task for sampling.
    idf_component_get_property(pmic sy7636a COMPONENT_LIB)
    target_compile_definitions(${pmic} PRIVATE vTaskDelay=pico_panel_delay)

    # Register supported font drivers only. Both firmware variants use this component.
    target_include_directories(freetype PRIVATE "${CMAKE_CURRENT_LIST_DIR}")
    target_compile_definitions(freetype PRIVATE FT_CONFIG_MODULES_H="pico_ft_modules.h")

    # GCC 15 warns on the scoped QuickJS GC root stack.
    # Keep diagnostics visible, without changing warning policy for firmware sources.
    target_compile_options(${COMPONENT_LIB} PRIVATE -fstack-usage)
    set_source_files_properties("${ROOT}/runtime/vendor/mquickjs.c"
        PROPERTIES COMPILE_OPTIONS "-Wno-error=dangling-pointer")
endif()
