idf_component_register(SRCS "usb_sd.c"
    PRIV_REQUIRES read_pico fatfs sdmmc esp_hw_support esp_driver_usb_serial_jtag nvs_flash esp_timer esp_http_server)
