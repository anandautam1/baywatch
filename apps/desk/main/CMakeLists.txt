set(srcs "app_main.c" "desk_ble.c" "settings.c" "wifi.c" "web.c" "display.c" "button.c" "ota.c" "led.c")
set(reqs linak bt nvs_flash esp_wifi esp_netif esp_event esp_http_server esp_timer json
         esp_lcd esp_driver_i2c esp_driver_gpio mdns app_update esp_app_format)
# Matter: requirements are resolved before Kconfig values exist, so the
# variant comes from the project (-D DESK_MATTER=1, see ../CMakeLists.txt).
if(DEFINED ENV{BAYWATCH_DESK_MATTER})
    list(APPEND reqs esp_matter)
endif()
if(CONFIG_DESK_MATTER)
    if(NOT DEFINED ENV{BAYWATCH_DESK_MATTER})
        message(FATAL_ERROR "CONFIG_DESK_MATTER needs the Matter build: just desk-build matter")
    endif()
    list(APPEND srcs "matter.cpp")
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
