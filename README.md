# LED state machine

A QMK Community Module that lets many independent parts of the firmware share a few status LEDs. Each part gets its
own token and turns "its" LED on, off, flashes it or blinks it, without knowing about anyone else. The module mixes the
requests and drives the pins.

A keyboard typically has two or three LEDs and many things to say: Caps Lock, Bluetooth pairing, macro recording, a
power-on flash. Without a shared owner, the last writer of a pin wins and a finished flash switches off an LED that
somebody else still needs.

## How it works

- Every physical LED has a fixed number of slots. A slot is a small state machine: off, on, a single flash, or
  blinking.
- A caller allocates a slot once and gets a token. All later operations take only the token.
- The LED is lit while at least one of its slots is lit (logical OR). A flash that ends changes only its own slot.
- A steady "on" therefore hides flashes of the other slots on the same LED. This is intended: the normal state of a
  status LED is off.
- Tokens are never released. A token of `LED_STATES_TOKEN_NONE` is safe: every operation on it does nothing, so
  callers do not have to check whether the allocation succeeded.

## Installation

Requires QMK with Community Modules (API 1.0.0 or newer).

Place this directory at `modules/jbanaszczyk/led_state_machine` in `qmk_firmware` or in your userspace, then add the
module to `keyboard.json`, `info.json` or `keymap.json`:

```json
{
    "modules": ["jbanaszczyk/led_state_machine"]
}
```

## Registering the LEDs

The module knows nothing about the keyboard. The keyboard registers its LEDs once, in `keyboard_pre_init_kb()`:

```c
#ifdef COMMUNITY_MODULE_LED_STATE_MACHINE_ENABLE
#    include "led_state_machine.h"

// Index 0: BT LED. Index 1: CAPS LED. Index 2: general-purpose LED.
static const led_states_hardware_t led_states_hardware[] = {
    {BT_LED_PIN, BT_LED_ON_STATE, 1},
    {LED_CAPS_LOCK_PIN, LED_PIN_ON_STATE, 1},
    {STATUS_LED_PIN, STATUS_LED_ON_STATE, 0},
};
#endif

void keyboard_pre_init_kb(void) {
#ifdef COMMUNITY_MODULE_LED_STATE_MACHINE_ENABLE
    led_states_init(led_states_hardware, ARRAY_SIZE(led_states_hardware));
#endif
    keyboard_pre_init_user();
}
```

| Field          | Meaning                                                   |
|----------------|-----------------------------------------------------------|
| `pin`          | GPIO pin of the LED                                       |
| `active_state` | Pin level that lights the LED                             |
| `reserved`     | Number of slots kept for `led_states_allocate_reserved()` |

`led_states_init()` configures each pin as a push-pull output and turns the LED off. Only the first call has an effect.

Rules:

- Register in pre-init, allocate later (`keyboard_post_init_*` or any driver init). Every pre-init hook runs before
  every post-init hook, so allocations never depend on the order in which modules, the keyboard and the keymap start.
- Put LEDs with a dedicated purpose first and general-purpose LEDs last. General allocation searches from the last
  registered LED to the first.
- The module must be the only writer of a registered pin. It writes a pin only when the combined output changes, so a
  write from elsewhere is not corrected.

## Allocating tokens

```c
led_states_token_t led_states_allocate(void);
led_states_token_t led_states_allocate_reserved(uint8_t led_index);
```

`led_states_allocate()` is for indications that just have to be visible. It takes a general-purpose slot, searching
the LEDs from the last registered one to the first. On a keyboard with fewer LEDs the same code simply lands on
another LED.

`led_states_allocate_reserved()` is for indications tied to one LED, such as the one labelled CAPS. It takes a reserved
slot on the LED with the given index. General-purpose allocations never use reserved slots, so the dedicated indication
gets its LED no matter who allocated first. If there is no free reserved slot, it falls back to a general-purpose slot
on the same LED, and then to `led_states_allocate()`: an indication on another LED is better than none. An index the
keyboard does not have falls back the same way.

The reservation is a count, not ownership: with one reserved slot, the first caller asking for it gets it.

## Operations

```c
void led_states_on(led_states_token_t token);
void led_states_off(led_states_token_t token);

void led_states_flash(led_states_token_t token);
void led_states_flash_with(led_states_token_t token, uint32_t duration_ms);

void led_states_blink(led_states_token_t token, uint16_t count);
void led_states_blink_with(led_states_token_t token, uint16_t count, uint32_t on_ms, uint32_t off_ms);
```

| Operation                | Effect on the slot                                                                 |
|--------------------------|------------------------------------------------------------------------------------|
| `led_states_on()`        | Lit until another operation on the token                                           |
| `led_states_off()`       | Off                                                                                |
| `led_states_flash()`     | Lit for `LED_STATES_DEFAULT_FLASH_MS` (120 ms), then off                           |
| `led_states_flash_with()`| Lit for `duration_ms`, then off; a duration of 0 turns the slot off                |
| `led_states_blink()`     | `count` pulses of `LED_STATES_DEFAULT_BLINK_ON_MS` (80 ms) on and `LED_STATES_DEFAULT_BLINK_OFF_MS` (120 ms) off, then off; a `count` of 0 blinks until another operation |
| `led_states_blink_with()`| `count` pulses of `on_ms` / `off_ms`; a `count` of 0 blinks until another operation; `on_ms` of 0 turns the slot off |

A new operation on a token replaces the previous one on that token and never touches other tokens. A caller that needs
two independently timed indications allocates two tokens.

Example, a flash after power-on and Caps Lock on its own LED:

```c
static led_states_token_t power_on_token;
static led_states_token_t caps_lock_token;

void keyboard_post_init_user(void) {
    power_on_token  = led_states_allocate();
    caps_lock_token = led_states_allocate_reserved(1);

    led_states_flash_with(power_on_token, 1500);
}

bool led_update_user(led_t led_state) {
    if (led_state.caps_lock) {
        led_states_on(caps_lock_token);
    } else {
        led_states_off(caps_lock_token);
    }
    return false;
}
```

## Timing

Timed slots are sampled from the module's housekeeping task every `LED_STATES_TICK_MS`. Durations are therefore
rounded up to the tick, and anything shorter than one tick lasts one tick. That is plenty for the human eye and needs
no deferred executors or timers. While nothing is flashing or blinking, the module does no work.

## Suspend

While the keyboard is suspended, all LEDs are dark. The slots keep their state, so on wake-up the LEDs light up as
before and every flash or blink restarts its current phase. This also covers the short suspend that USB can report
right after power-on, which would otherwise cut a power-on flash short.

## Configuration

| Option                        | Default | Meaning                                       |
|-------------------------------|---------|-----------------------------------------------|
| `LED_STATES_MAX_LEDS`         | 3       | Maximum number of registered LEDs             |
| `LED_STATES_MAX_FSMS_PER_LED` | 8       | Slots per LED, reserved ones included         |
| `LED_STATES_TICK_MS`          | 20      | Sampling interval of timed slots              |
| `LED_STATES_DEFAULT_FLASH_MS` | 120     | Duration of `led_states_flash()`              |
| `LED_STATES_DEFAULT_BLINK_ON_MS` | 80   | On phase of `led_states_blink()`              |
| `LED_STATES_DEFAULT_BLINK_OFF_MS` | 120 | Off phase of `led_states_blink()`            |

LEDs registered beyond `LED_STATES_MAX_LEDS` are ignored.

## Debugging

There is no API to read the state back: the module is meant to light LEDs, not to report. For diagnostics, set

```c
led_states_debug_enabled = true;
```

and every allocation and operation is printed to the QMK console. This needs `CONSOLE_ENABLE`.

## Verified keyboard LEDs

Pins and levels checked on hardware:

| Keyboard              | LED          | Pin   | On level |
|-----------------------|--------------|-------|----------|
| Keychron K1 Version 6 | BT, blue     | `B15` | 0        |
| Keychron K1 Version 6 | CAPS, blue   | `A13` | 1        |
| Keychron K1 Version 6 | BT, green    | `A3`  | 0        |
| Keychron K1 Pro       | BT, blue     | `H3`  | 1        |
| Keychron K1 Pro       | CAPS, blue   | `A0`  | 1        |

The K1 Version 6 has three controllable LEDs, the K1 Pro has two. The orange (battery low) LED could not be driven on
either keyboard, with either level: `B11` on the K1 Version 6 and `A4` on the K1 Pro.

## License

Boost Software License 1.0 (`BSL-1.0`).
