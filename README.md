# LED State Machine

**More virtual LEDs. Same physical hardware.**

A QMK Community Module that lets multiple virtual LEDs share the same physical status LED.

Most keyboards have only a few status LEDs, typically Caps Lock, Num Lock, Scroll Lock or Bluetooth indicators. What if
you also want visual feedback for macro recording, layer locking, password entry, mode switching or your own custom
features?

With LED State Machine, each feature gets its own virtual LED. It can turn it on or off, flash it, or run its own
blinking pattern independently of other features.

You can add new visual indications to your firmware without having to modify or coordinate with existing ones.

## Key features

- **Virtual LEDs** — multiple independent virtual LEDs mapped to a single physical LED (`OR`ed).
- **Independent animations** — steady on, off, flashes and configurable blinking patterns.
- **Token-based API** — allocate a virtual LED once and control it whenever needed.
- **Reserved virtual LEDs** — keep capacity available for existing keyboard indicators (assign particular virtual LED to
  required feature).
- **Automatic allocation** — add indications without hardcoding physical LED assignments.
- **Hardware independence** — reuse the same feature code on keyboards with different physical LEDs and GPIO
  configurations.
- **Suspend support** — physical LED outputs are disabled while the keyboard is suspended.

## How it works

Each virtual LED is implemented as an independent finite state machine (FSM), identified by a token.

The physical LED is on whenever at least one of its virtual LEDs is on. Turning off one virtual LED does not turn off
the others. Starting a new animation replaces only the previous animation on that particular virtual LED.

The animations are combined using logical OR. A continuously lit virtual LED may therefore mask a blinking one, but
neither interferes with the other's state.

By default, the module supports three physical LEDs with eight virtual LEDs per physical LED. Both limits are
configurable.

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

## Integration guide

Integrating the module into a keyboard involves four steps:

1. Register the physical LEDs.
2. Redirect existing LED indications to virtual LEDs.
3. Allocate virtual LEDs for new features.
4. Control your virtual LEDs.

The first two steps are specific to your keyboard hardware. The remaining steps are the same regardless of the keyboard.

### Step 1: Register physical LEDs

Decide which physical LEDs you want the module to manage, how many virtual LEDs each physical LED should support, and
how many slots should be reserved for specific purposes.

For example, consider a keyboard with three physical LEDs:

| Index | Physical LED | Reserved slots | General-purpose slots |
|-------|--------------|---------------:|----------------------:|
| 0     | Bluetooth    |              2 |                     6 |
| 1     | Caps Lock    |              2 |                     6 |
| 2     | Status       |              0 |                     8 |

This example uses the default limit of eight virtual LEDs per physical LED.

Register the hardware in `keyboard_pre_init_kb()`:

```c
#include "led_state_machine.h"

static const led_states_hardware_t led_states_hardware[] = {
    {BT_LED_PIN, BT_LED_ON_STATE, 2},
    {LED_CAPS_LOCK_PIN, LED_PIN_ON_STATE, 2},
    {STATUS_LED_PIN, STATUS_LED_ON_STATE, 0},
};

void keyboard_pre_init_kb(void) {
    led_states_init(led_states_hardware, ARRAY_SIZE(led_states_hardware));
    keyboard_pre_init_user();
}
```

Each entry specifies:

- GPIO pin.
- Active GPIO level.
- Number of reserved virtual LED slots.

Use the GPIO pin definitions and polarities appropriate for your keyboard.

The module configures the registered GPIO pins as outputs and initially turns the LEDs off.

Place LEDs with dedicated purposes first in the array and general-purpose LEDs last. General-purpose allocation starts
from the end of the array.

If your keyboard has only one physical status LED, all features can share it. The allocation mechanism is particularly
useful when there are several physical LEDs available.

### Step 2: Redirect existing LED indications

Once a physical LED is registered, the module must be the only component writing to its GPIO pin.

Look for existing code controlling the registered LEDs. Typical examples include:

- Caps Lock, Num Lock and Scroll Lock indicators.
- Bluetooth connection and pairing indicators.
- Power and battery status indicators.

Replace direct GPIO operations with operations on virtual LEDs.

For example, on a keyboard where Caps Lock is the only lock indicator, allocate a reserved virtual LED immediately after
hardware initialization:

```c
static led_states_token_t caps_lock_token;

void keyboard_pre_init_kb(void) {
    led_states_init(led_states_hardware, ARRAY_SIZE(led_states_hardware));
    caps_lock_token = led_states_allocate_reserved(1);
    keyboard_pre_init_user();
}
```

Redirect the standard QMK LED handling:

```c
void led_init_ports(void) {}

void led_update_ports(led_t led_state) {
    if (led_state.caps_lock) {
        led_states_on(caps_lock_token);
    } else {
        led_states_off(caps_lock_token);
    }
}
```

The empty `led_init_ports()` prevents QMK from initializing the same GPIO pin again.

If your keyboard has additional lock indicators, redirect those as well or retain their original handling for pins not
managed by the module.

Apply the same approach to Bluetooth indicators and any other existing code controlling the registered pins.

See a real hardware integration example:

https://github.com/jb-qmk/qmk/blob/main/keyboards/jbanaszczyk/k1_version_6/k1_version_6.c

### Step 3: Allocate virtual LEDs for new features

Once the hardware is integrated, adding another visual indication no longer requires hardware-specific code.

Allocate a token during feature initialization:

```c
static led_states_token_t feature_token;

void keyboard_post_init_user(void) {
    feature_token = led_states_allocate();
}
```

Two allocation functions are available:

| Function                              | Purpose                                                     |
|---------------------------------------|-------------------------------------------------------------|
| `led_states_allocate()`               | Allocate a virtual LED on any available physical LED.       |
| `led_states_allocate_reserved(index)` | Prefer a reserved virtual LED on a particular physical LED. |

General-purpose allocation never consumes reserved slots.

Reserved allocation prefers a reserved slot on the requested LED, then a general-purpose slot on that LED, and finally
any available general-purpose slot on another LED.

Reservations guarantee capacity, not ownership by a particular caller.

Allocate one token per independent indication. Tokens remain valid throughout the firmware's lifetime and are never
released.

If no slot is available, allocation returns `LED_STATES_TOKEN_NONE`. Operations on this token have no effect.

### Step 4: Control your virtual LEDs

Once allocated, a virtual LED can be controlled using the following API:

| Operation                                            | Effect                                                  |
|------------------------------------------------------|---------------------------------------------------------|
| `led_states_on(token)`                               | Turn on.                                                |
| `led_states_off(token)`                              | Turn off.                                               |
| `led_states_flash(token)`                            | Flash once using the default duration.                  |
| `led_states_flash_with(token, duration_ms)`          | Flash once using a custom duration.                     |
| `led_states_blink(token, count)`                     | Blink a specified number of times using default timing. |
| `led_states_blink_with(token, count, on_ms, off_ms)` | Blink a specified number of times using custom timing.  |

All durations are in milliseconds.

Each operation replaces the previous operation on that virtual LED without affecting any other virtual LED.

### Long-running animations

Some indications represent events, such as a keypress or the completion of a macro. Others represent ongoing states,
such as a locked layer or an active mode.

Use `LED_STATES_MAX_COUNT` for long-running blinking patterns:

```c
led_states_blink_with(feature_token, LED_STATES_MAX_COUNT, 80, 120);
```

This represents 65,535 pulses, not an infinite animation. With the default blink timing, it lasts approximately three
hours and 38 minutes, unless replaced by another operation.

Stop it when the indicated state ends:

```c
led_states_off(feature_token);
```

Start or replace animations when the feature state changes, rather than repeatedly restarting them on every keyboard
scan.

### Real-world example: mouse layer and drag lock

In my personal keymap, the keyboard provides mouse buttons for use with a trackball.

A virtual LED indicates three different states:

| State                                   | Animation     |
|-----------------------------------------|---------------|
| Mouse layer unlocked                    | Off           |
| Mouse layer locked                      | Slow blinking |
| Mouse layer locked, left button latched | Fast blinking |

Both blinking patterns use `LED_STATES_MAX_COUNT`.

The animation changes only when the corresponding feature state changes. The same physical LED is also used by other
firmware features, each controlling its own virtual LED.

See the complete implementation:

https://github.com/jb-qmk/qmk/blob/main/layouts/tkl_ansi/jbanaszczyk/keymap_states.c

This is the intended integration model: once the hardware is registered and existing indicators are redirected, adding
another visual indication is simply a matter of allocating a token and selecting the appropriate animation.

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
