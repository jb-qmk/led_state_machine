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
    uint8_t reserved;  // slots kept for led_states_allocate_reserved()
} led_states_hardware_t;

// A token is one independent indication on one physical LED. The LED is lit while any of its tokens is lit.
// Tokens are never released. Every operation on LED_STATES_TOKEN_NONE does nothing.
typedef uint16_t led_states_token_t;

#define LED_STATES_TOKEN_NONE 0

#define LED_STATES_MAX_COUNT UINT16_MAX
#define LED_STATES_MAX_DURATION_MS UINT32_MAX

// Call once, from keyboard_pre_init_kb(), so that every allocation made later finds the LEDs registered.
// Put the LEDs with a dedicated purpose first: led_states_allocate() prefers the end of the array.
void led_states_init(const led_states_hardware_t* hardware, uint8_t count);

// Takes a general-purpose slot, searching the LEDs from the last one to the first.
led_states_token_t led_states_allocate(void);

// Takes a reserved slot on the given LED, an index into the array passed to led_states_init(). Without a free
// reserved slot it takes a general-purpose one, on the same LED if possible, otherwise as led_states_allocate().
led_states_token_t led_states_allocate_reserved(uint8_t led_index);

void led_states_on(led_states_token_t token);

void led_states_off(led_states_token_t token);

// Timing: a duration or on_ms of 0 turns the token off. A positive duration shorter than LED_STATES_TICK_MS counts as
// one tick. off_ms is never 0 in effect: it is at least one tick. The longest duration is LED_STATES_MAX_DURATION_MS
// (about 49.7 days). A count of 0 means the largest count, LED_STATES_MAX_COUNT: the longest blink.
void led_states_flash(led_states_token_t token);

void led_states_flash_with(led_states_token_t token, uint32_t duration_ms);

void led_states_blink(led_states_token_t token, uint16_t count);

void led_states_blink_with(led_states_token_t token, uint16_t count, uint32_t on_ms, uint32_t off_ms);

#ifdef __cplusplus
}
#endif
