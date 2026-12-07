idf_component_register(
    SRCS "app_main.c" "keypad_probe.c" "keypad_logic.c"
    INCLUDE_DIRS "."
    REQUIRES dht11 health alarm_logic lcd1602 connectivity device_state http_service api_logic telemetry mqtt_service mqtt_adapter time_sync cloud_command aws_iot_credentials esp_driver_gpio esp_timer log esp_adc
)
