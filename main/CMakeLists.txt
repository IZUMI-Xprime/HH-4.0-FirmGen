idf_component_register(
    SRCS "main.c" "../firmware/modules/reply_queue.c" "../firmware/platforms/esp32/hand_tcp.c" "../firmware/platforms/esp32/hand_network.c" "../firmware/modules/ndjson_frame.c" "../firmware/modules/hand_gesture.c" "../firmware/platforms/esp32/bringup.c"
         "../firmware/modules/hand_core.c" "../firmware/modules/hand_protocol.c"
         "../firmware/modules/hand_poses.c" "../firmware/modules/hand_motion.c" "../firmware/modules/hand_current.c" "../firmware/platforms/esp32/hand_adc.c" "../firmware/platforms/esp32/hand_pwm.c" "../firmware/platforms/esp32/hand_led_ring.c" "../firmware/platforms/esp32/hand_cal_store.c"
    INCLUDE_DIRS "." "../firmware/platforms/esp32" "../firmware/configs" "../firmware/modules"
    PRIV_REQUIRES esp_wifi esp_event esp_netif nvs_flash esp_driver_gpio esp_driver_ledc esp_driver_rmt esp_timer esp_driver_usb_serial_jtag esp_adc json
)
