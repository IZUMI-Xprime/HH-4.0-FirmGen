/* Carrier pin facts; only the ESP32 platform adapter consumes this header. */
#ifndef BOARD_PINS_H
#define BOARD_PINS_H
#include "app_config.h"

/* OR equals sum only when each single-bit pin mask is unique. */
#define BOARD_PIN_MASK_OR ((1ULL<<9)|(1ULL<<15)|(1ULL<<16)|(1ULL<<0)|(1ULL<<7)|(1ULL<<3)|(1ULL<<4)|(1ULL<<5)|(1ULL<<2)|(1ULL<<1)|(1ULL<<8)|(1ULL<<6)|(1ULL<<17)|(1ULL<<18)|(1ULL<<14)|(1ULL<<APP_LED_GPIO))
#define BOARD_PIN_MASK_SUM ((1ULL<<9)+(1ULL<<15)+(1ULL<<16)+(1ULL<<0)+(1ULL<<7)+(1ULL<<3)+(1ULL<<4)+(1ULL<<5)+(1ULL<<2)+(1ULL<<1)+(1ULL<<8)+(1ULL<<6)+(1ULL<<17)+(1ULL<<18)+(1ULL<<14)+(1ULL<<APP_LED_GPIO))
_Static_assert(BOARD_PIN_MASK_OR == BOARD_PIN_MASK_SUM, "Carrier GPIO assignments overlap");
_Static_assert(APP_LED_GPIO == 23, "Carrier LED must not reuse I5");
#define BOARD_I2C_AVAILABLE (0)
#endif /* BOARD_PINS_H */
