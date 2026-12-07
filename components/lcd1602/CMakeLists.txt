idf_component_register(SRCS "lcd1602.c" "lcd_panel.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_driver_gpio alarm_logic
    PRIV_REQUIRES esp_rom freertos)
