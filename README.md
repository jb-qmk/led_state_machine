# LED State Machine

**Make more of the status LEDs your keyboard already has.**

A QMK Community Module that allows independent firmware features to share physical status LEDs through lightweight,
token-driven state machines.

Even a keyboard with just two status LEDs can communicate much more than Caps Lock and Bluetooth connectivity. Think of
power-on feedback, macro recording, layer changes, mode switching, configuration changes or custom keyboard actions.

Each feature controls its own virtual LED. The module takes care of combining these virtual LEDs into physical outputs.

## Key features

- **Shared LEDs** — multiple independent firmware features can use the same physical LED.
- **Simple token-based API** — allocate a token once, then use it without managing GPIO pins or timers.
- **Flexible lighting patterns** — steady on, off, single flashes and configurable sequences of blinks.
- **Dedicated and general-purpose allocations** — preserve dedicated indicators while making spare LED capacity
  available to other features.
- **Hardware independence** — the same feature code can run on keyboards with different numbers of LEDs, GPIO
  assignments and polarities.
- **Suspend-aware** — LED outputs are disabled during suspend, while their logical states are preserved.

## How it works

Each physical LED is managed by a group of independent finite state machines (FSMs). Every allocated token identifies
one of these state machines.

```
 Operations on a token:
 - on
 - off
 - flash: once, then off
 - blink: n pulses, then off

                     +----------------------------------------------------------+
                     |  BT LED                                                  |
                     |         +-------+                                        |
 token: Bluetooth ---|-------->|  FSM  |---+                                    |
                     |         +-------+   |                                    |
                     |         +-------+   |       +------+                     |
 token: macro -------|-------->|  FSM  |---+------>|  OR  |---------------------|----->  (*) BT
                     |         +-------+   |       +------+                     |
                     |         +-------+   |                                    |
 token: power-on ----|-------->|  FSM  |---+                                    |
                     |         +-------+   |                                    |
                     |         +-------+   |                                    |
                     |         |  FSM  |---+                                    |
                     |         +-------+                                        |
                     +----------------------------------------------------------+

                     +----------------------------------------------------------+
 tokens ------------>|  CAPS LED      [FSM] [FSM] [FSM] ...  --->  OR           |----->  (*) CAPS
                     +----------------------------------------------------------+
                     +----------------------------------------------------------+
 tokens ------------>|  status LED    [FSM] [FSM] [FSM] ...  --->  OR           |----->  (*) status
                     +----------------------------------------------------------+
```

All state machines behave identically, independently executing the most recent operation received through their
respective tokens.

The physical LED is lit whenever at least one of its state machines is lit. When a flash or blink sequence finishes, it
affects only its own state machine.

For example, a macro recording indicator and a power-on flash can share an LED without either feature knowing about the
other.

A steady-on indication takes precedence over flashes and blinks on the same LED. This is intentional: an active status
indication remains visible.

By default, the module supports three physical LEDs with eight independent state machines per LED. Both limits are
configurable.

Tokens are allocated once and remain valid throughout the firmware's lifetime. If no slot is available, the returned
`LED_STATES_TOKEN_NONE` token can safely be used with any LED operation.

## Installation

Requires QMK with Community Modules (API 1.0.0 or newer).

Add the module to your QMK firmware repository or External Userspace:

```bash
git submodule add https://github.com/jb-qmk/led_state_machine.git modules/jbanaszczyk/led_state_machine
```

Enable it in `keyboard.json`, `info.json` or `keymap.json`:

```json
{
  "modules": [
    "jbanaszczyk/led_state_machine"
  ]
}
```

Register your keyboard's physical status LEDs, allocate tokens for your features, and start using them.

## Hardware integration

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

## LED operations

```c
void led_states_on(led_states_token_t token);
void led_states_off(led_states_token_t token);

void led_states_flash(led_states_token_t token);
void led_states_flash_with(led_states_token_t token, uint32_t duration_ms);

void led_states_blink(led_states_token_t token, uint16_t count);
void led_states_blink_with(led_states_token_t token, uint16_t count, uint32_t on_ms, uint32_t off_ms);
```

| Operation                 | Effect on the slot                                                                                                                                     |
|---------------------------|--------------------------------------------------------------------------------------------------------------------------------------------------------|
| `led_states_on()`         | Lit until another operation on the token                                                                                                               |
| `led_states_off()`        | Off                                                                                                                                                    |
| `led_states_flash()`      | Lit for `LED_STATES_DEFAULT_FLASH_MS` (120 ms), then off                                                                                               |
| `led_states_flash_with()` | Lit for `duration_ms`, then off; a duration of 0 turns the slot off                                                                                    |
| `led_states_blink()`      | `count` pulses of `LED_STATES_DEFAULT_BLINK_ON_MS` (80 ms) on and `LED_STATES_DEFAULT_BLINK_OFF_MS` (120 ms) off, then off; a `count` of 0 counts as 1 |
| `led_states_blink_with()` | `count` pulses of `on_ms` / `off_ms`; a `count` of 0 counts as 1; `on_ms` of 0 turns the slot off                                                      |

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

| Option                            | Default | Meaning                               |
|-----------------------------------|---------|---------------------------------------|
| `LED_STATES_MAX_LEDS`             | 3       | Maximum number of registered LEDs     |
| `LED_STATES_MAX_FSMS_PER_LED`     | 8       | Slots per LED, reserved ones included |
| `LED_STATES_TICK_MS`              | 20      | Sampling interval of timed slots      |
| `LED_STATES_DEFAULT_FLASH_MS`     | 120     | Duration of `led_states_flash()`      |
| `LED_STATES_DEFAULT_BLINK_ON_MS`  | 80      | On phase of `led_states_blink()`      |
| `LED_STATES_DEFAULT_BLINK_OFF_MS` | 120     | Off phase of `led_states_blink()`     |

LEDs registered beyond `LED_STATES_MAX_LEDS` are ignored.

## Debugging

There is no API to read the state back: the module is meant to light LEDs, not to report. For diagnostics, set

```c
led_states_debug_enabled = true;
```

and every allocation and operation is printed to the QMK console. This needs `CONSOLE_ENABLE`.

## Tested hardware

Pins and levels checked on hardware:

| Keyboard              | LED        | Pin   | On level |
|-----------------------|------------|-------|----------|
| Keychron K1 Version 6 | BT, blue   | `B15` | 0        |
| Keychron K1 Version 6 | CAPS, blue | `A13` | 1        |
| Keychron K1 Version 6 | BT, green  | `A3`  | 0        |
| Keychron K1 Pro       | BT, blue   | `H3`  | 1        |
| Keychron K1 Pro       | CAPS, blue | `A0`  | 1        |

The K1 Version 6 has three controllable LEDs, the K1 Pro has two. The orange (battery low) LED could not be driven on
either keyboard, with either level: `B11` on the K1 Version 6 and `A4` on the K1 Pro.

## License

Boost Software License 1.0 (`BSL-1.0`).
