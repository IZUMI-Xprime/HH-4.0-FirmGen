idf_component_register(
    SRCS "main.c" "../firmware/platforms/esp32/bringup.c"
         "../firmware/modules/hand_core.c" "../firmware/modules/hand_protocol.c"
         "../firmware/modules/hand_poses.c" "../firmware/modules/hand_motion.c" "../firmware/modules/hand_current.c" "../firmware/platforms/esp32/hand_adc.c" "../firmware/platforms/esp32/hand_pwm.c"
    INCLUDE_DIRS "." "../firmware/platforms/esp32" "../firmware/configs" "../firmware/modules"
    PRIV_REQUIRES esp_driver_gpio esp_driver_ledc esp_timer esp_driver_usb_serial_jtag esp_adc json
)
