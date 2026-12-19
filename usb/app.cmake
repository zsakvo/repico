# IDF maps the USB project itself. Its sibling source directories also appear
# in __FILE__ and DWARF. Prepend the broader map so IDF's specific maps win.
if(CONFIG_APP_REPRODUCIBLE_BUILD)
    idf_build_get_property(options COMPILE_OPTIONS)
    list(PREPEND options "-ffile-prefix-map=${ROOT}=/PICO_NEXT")
    idf_build_set_property(COMPILE_OPTIONS "${options}")
    idf_build_get_property(prefixes GDBINIT_FILES_PREFIX_MAP)
    file(APPEND "${prefixes}" "set substitute-path /PICO_NEXT ${ROOT}\n")
endif()

idf_component_get_property(transfer_lib read_pico_transfer COMPONENT_LIB)
target_compile_definitions(${transfer_lib} PRIVATE nvs_open=pico_next_transfer_nvs_open
    httpd_stop=pico_http_stop)
idf_component_get_property(bsp read_pico COMPONENT_LIB)
target_compile_definitions(${bsp} PRIVATE
    esp_vfs_fat_sdmmc_mount=pico_sd_mount esp_vfs_fat_sdcard_unmount=pico_sd_unmount)
idf_component_get_property(app main COMPONENT_LIB)
target_compile_definitions(${app} PRIVATE PICO_USB_MSC=1)
target_include_directories(${app} PRIVATE "${ROOT}/usb/components/usb_sd")
idf_component_get_property(tusb espressif__tinyusb COMPONENT_LIB)
target_compile_definitions(${tusb} PRIVATE CFG_TUD_TASK_EVENTS_PER_RUN=8)
