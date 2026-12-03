#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "gpio.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    pin_t pin;
    bool active_state; // pin level that lights the LED
    uint8_t reserved; // slots kept for led_states_allocate_reserved()
} led_states_hardware_t;

// A token is one independent indication on one physical LED. The LED is lit while any of its tokens is lit.
// Tokens are never released. Every operation on LED_STATES_TOKEN_NONE does nothing.
typedef uint16_t led_states_token_t;

#define LED_STATES_TOKEN_NONE 0

static const uint32_t LED_FLASH_ON_TIME_MS = 120;
static const uint32_t LED_FLASHING_ON_TIME_MS = 80;
static const uint32_t LED_FLASHING_OFF_TIME_MS = 120;

// Call once, from keyboard_pre_init_kb(), so that every allocation made later finds the LEDs registered.
// Put the LEDs with a dedicated purpose first: led_states_allocate() prefers the end of the array.
void led_states_init(const led_states_hardware_t *hardware, uint8_t count);

// Takes a general-purpose slot, searching the LEDs from the last one to the first.
led_states_token_t led_states_allocate(void);

// Takes a reserved slot on the given LED, an index into the array passed to led_states_init(). Without a free
// reserved slot it takes a general-purpose one, on the same LED if possible, otherwise as led_states_allocate().
led_states_token_t led_states_allocate_reserved(uint8_t led_index);

// void ledOn(led_sm_t *led);
// void ledOff(led_sm_t *led);
//
// void ledFlashOnce(led_sm_t *led);
// void ledFlashOnceFor(led_sm_t *led, uint32_t flash_time_ms);
//
// void ledStartFlashing(led_sm_t *led);
// void ledStartFlashingWith(led_sm_t *led, uint32_t flashing_on_time_ms, uint32_t flashing_off_time_ms);
//
// void ledStartFlashingNTimes(led_sm_t *led, uint16_t n_times);
// void ledStartFlashingNTimesWith(led_sm_t *led, uint32_t flashing_on_time_ms, uint32_t flashing_off_time_ms, uint16_t n_times);


void led_states_on(led_states_token_t token);

void led_states_off(led_states_token_t token);

void led_states_flash(led_states_token_t token);
void led_states_flash_with(led_states_token_t token, uint32_t duration_ms);

// A count of 0 blinks until another operation on the same token.
void led_states_blink(led_states_token_t token, uint16_t count);
void led_states_blink_with(led_states_token_t token, uint16_t count, uint32_t on_ms, uint32_t off_ms);

// Prints allocations and operations to the console.
extern bool led_states_debug_enabled;

#ifdef __cplusplus
}
#endif
