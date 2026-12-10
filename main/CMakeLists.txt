idf_component_register(
    SRCS "app_main.c" "camera.c" "watch.c" "wifi.c" "web.c" "led.c"
    INCLUDE_DIRS "."
    REQUIRES motion m5cam_board esp32-camera esp_http_server esp_wifi
             esp_netif esp_event nvs_flash esp_psram esp_timer mdns driver
    EMBED_TXTFILES "web/index.html"
)
