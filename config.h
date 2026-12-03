#pragma once

#ifndef LED_STATES_MAX_LEDS
#    define LED_STATES_MAX_LEDS 3
#endif

#ifndef LED_STATES_MAX_FSMS_PER_LED
#    define LED_STATES_MAX_FSMS_PER_LED 8
#endif

// Timed indications are sampled at this interval, so every duration is rounded up to it.
#ifndef LED_STATES_TICK_MS
#    define LED_STATES_TICK_MS 20
#endif

#ifndef LED_STATES_DEFAULT_FLASH_MS
#    define LED_STATES_DEFAULT_FLASH_MS 120
#endif

#ifndef LED_STATES_DEFAULT_BLINK_ON_MS
#    define LED_STATES_DEFAULT_BLINK_ON_MS 80
#endif

#ifndef LED_STATES_DEFAULT_BLINK_OFF_MS
#    define LED_STATES_DEFAULT_BLINK_OFF_MS 120
#endif
