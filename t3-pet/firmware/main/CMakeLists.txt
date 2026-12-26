idf_component_register(
    SRCS "main.c" "net.c" "ui.c" "orb.c" "audio.c" "icons.c"
    INCLUDE_DIRS "."
    REQUIRES esp32_s3_touch_lcd_1_85B bsp_extra microlink
             nvs_flash esp_wifi esp_netif esp_event esp_timer lwip json)

# The orb is redrawn many times a second: build it for speed.
set_source_files_properties("orb.c" PROPERTIES COMPILE_OPTIONS "-O3")
