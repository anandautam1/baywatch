set(srcs "app_main.c" "desk_ble.c" "settings.c" "wifi.c" "web.c" "display.c" "button.c")
set(reqs linak bt nvs_flash esp_wifi esp_netif esp_event esp_http_server esp_timer json
         esp_lcd esp_driver_i2c esp_driver_gpio mdns)
if(CONFIG_DESK_MATTER)
    list(APPEND srcs "matter.cpp")
    list(APPEND reqs esp_matter)
endif()
idf_component_register(
    SRCS ${srcs}
    INCLUDE_DIRS "."
    REQUIRES ${reqs}
    EMBED_TXTFILES "web/index.html"
)
if(CONFIG_DESK_MATTER)
    target_compile_options(${COMPONENT_LIB} PRIVATE "-DCHIP_HAVE_CONFIG_H")
    set_property(TARGET ${COMPONENT_LIB} PROPERTY CXX_STANDARD 17)
endif()
