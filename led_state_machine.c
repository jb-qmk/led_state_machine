#include "quantum.h"
#include "print.h"
#include "led_state_machine.h"

ASSERT_COMMUNITY_MODULES_MIN_API_VERSION(1, 0, 0);

_Static_assert(LED_STATES_MAX_LEDS > 0, "LED_STATES_MAX_LEDS must be positive");
_Static_assert(LED_STATES_MAX_FSMS_PER_LED > 0 && LED_STATES_MAX_FSMS_PER_LED <= UINT8_MAX, "Invalid LED_STATES_MAX_FSMS_PER_LED");
_Static_assert(LED_STATES_MAX_LEDS * LED_STATES_MAX_FSMS_PER_LED < UINT16_MAX, "Too many FSMs for led_states_token_t");
_Static_assert(LED_STATES_TICK_MS > 0, "LED_STATES_TICK_MS must be positive");

#ifdef CONSOLE_ENABLE
#    define debug_print(...)              \
        do {                              \
            if (led_states_debug_enabled) \
                uprintf(__VA_ARGS__);     \
        } while (0)
#else
#    define debug_print(...) \
        do {                 \
        } while (0)
#endif

typedef struct {
    bool     output;
    bool     timed;
    bool     endless;
    uint16_t pulses_left;
    uint32_t on_ms;
    uint32_t off_ms;
    uint32_t phase_started_at;
} fsm_t;

typedef struct {
    led_states_hardware_t hardware;
    fsm_t                 fsms[LED_STATES_MAX_FSMS_PER_LED];
    uint8_t               allocated_reserved;
    uint8_t               allocated_general;
    bool                  output;
} manager_t;

bool led_states_debug_enabled = false;

static manager_t managers[LED_STATES_MAX_LEDS];
static uint8_t   manager_count;
static bool      initialized;
static bool      any_fsm_timed;
static bool      suspended;
static uint32_t  last_tick_at;

static void write_output(const manager_t *manager) {
    const bool lit = manager->output && !suspended;
    gpio_write_pin(manager->hardware.pin, lit == manager->hardware.active_state);
}

static void update_output(manager_t *manager) {
    bool output = false;
    for (uint8_t i = 0; i < LED_STATES_MAX_FSMS_PER_LED; ++i) {
        output |= manager->fsms[i].output;
    }

    if (output != manager->output) {
        manager->output = output;
        write_output(manager);
    }
}

static void set_steady(fsm_t *fsm, bool output) {
    fsm->output = output;
    fsm->timed  = false;
}

// Returns whether the FSM still needs ticks.
static bool tick_fsm(fsm_t *fsm) {
    if (!fsm->timed) {
        return false;
    }

    if (timer_elapsed32(fsm->phase_started_at) < (fsm->output ? fsm->on_ms : fsm->off_ms)) {
        return true;
    }

    if (fsm->output && !fsm->endless && --fsm->pulses_left == 0) {
        set_steady(fsm, false);
        return false;
    }

    fsm->output           = !fsm->output;
    fsm->phase_started_at = timer_read32();
    return true;
}

static led_states_token_t make_token(uint8_t manager_index, uint8_t fsm_index) {
    return 1 + manager_index * LED_STATES_MAX_FSMS_PER_LED + fsm_index;
}

static bool resolve_token(led_states_token_t token, manager_t **manager, fsm_t **fsm) {
    if (token == LED_STATES_TOKEN_NONE) {
        return false;
    }

    const uint16_t manager_index = (token - 1) / LED_STATES_MAX_FSMS_PER_LED;
    const uint8_t  fsm_index     = (token - 1) % LED_STATES_MAX_FSMS_PER_LED;
    if (manager_index >= manager_count) {
        return false;
    }

    manager_t    *candidate = &managers[manager_index];
    const uint8_t reserved  = candidate->hardware.reserved;
    const bool    allocated = fsm_index < reserved ? fsm_index < candidate->allocated_reserved : fsm_index - reserved < candidate->allocated_general;
    if (!allocated) {
        return false;
    }

    *manager = candidate;
    *fsm     = &candidate->fsms[fsm_index];
    return true;
}

static uint32_t at_least_one_tick(uint32_t duration_ms) {
    return duration_ms < LED_STATES_TICK_MS ? LED_STATES_TICK_MS : duration_ms;
}

void led_states_init(const led_states_hardware_t *hardware, uint8_t count) {
    if (initialized) {
        return;
    }
    initialized = true;

    if (!hardware) {
        count = 0;
    }
    manager_count = count < LED_STATES_MAX_LEDS ? count : LED_STATES_MAX_LEDS;

    for (uint8_t i = 0; i < manager_count; ++i) {
        manager_t *manager = &managers[i];
        manager->hardware  = hardware[i];
        if (manager->hardware.reserved > LED_STATES_MAX_FSMS_PER_LED) {
            manager->hardware.reserved = LED_STATES_MAX_FSMS_PER_LED;
        }
        gpio_set_pin_output_push_pull(manager->hardware.pin);
        write_output(manager);
    }
}

static led_states_token_t allocate_general_on(uint8_t led_index) {
    manager_t *manager = &managers[led_index];
    if (manager->hardware.reserved + manager->allocated_general >= LED_STATES_MAX_FSMS_PER_LED) {
        return LED_STATES_TOKEN_NONE;
    }

    const led_states_token_t token = make_token(led_index, manager->hardware.reserved + manager->allocated_general++);
    debug_print("led_states: allocated token %u on LED %u\n", token, led_index);
    return token;
}

led_states_token_t led_states_allocate(void) {
    for (uint8_t i = manager_count; i-- > 0;) {
        const led_states_token_t token = allocate_general_on(i);
        if (token != LED_STATES_TOKEN_NONE) {
            return token;
        }
    }

    debug_print("led_states: allocation failed\n");
    return LED_STATES_TOKEN_NONE;
}

led_states_token_t led_states_allocate_reserved(uint8_t led_index) {
    if (led_index >= manager_count) {
        return led_states_allocate();
    }

    if (managers[led_index].allocated_reserved < managers[led_index].hardware.reserved) {
        const led_states_token_t token = make_token(led_index, managers[led_index].allocated_reserved++);
        debug_print("led_states: allocated reserved token %u on LED %u\n", token, led_index);
        return token;
    }

    const led_states_token_t token = allocate_general_on(led_index);
    return token != LED_STATES_TOKEN_NONE ? token : led_states_allocate();
}

static void set_token_steady(led_states_token_t token, bool output) {
    manager_t *manager;
    fsm_t     *fsm;
    if (!resolve_token(token, &manager, &fsm)) {
        return;
    }

    debug_print("led_states: token %u %s\n", token, output ? "on" : "off");
    set_steady(fsm, output);
    update_output(manager);
}

void led_states_on(led_states_token_t token) {
    set_token_steady(token, true);
}

void led_states_off(led_states_token_t token) {
    set_token_steady(token, false);
}

static void start_pulses(led_states_token_t token, uint16_t count, uint32_t on_ms, uint32_t off_ms) {
    manager_t *manager;
    fsm_t     *fsm;
    if (!resolve_token(token, &manager, &fsm)) {
        return;
    }

    if (on_ms == 0) {
        led_states_off(token);
        return;
    }

    debug_print("led_states: token %u pulses %u, on %lu ms, off %lu ms\n", token, count, (unsigned long)on_ms, (unsigned long)off_ms);
    fsm->output           = true;
    fsm->timed            = true;
    fsm->endless          = count == 0;
    fsm->pulses_left      = count;
    fsm->on_ms            = at_least_one_tick(on_ms);
    fsm->off_ms           = at_least_one_tick(off_ms);
    fsm->phase_started_at = timer_read32();
    any_fsm_timed         = true;
    update_output(manager);
}

void led_states_flash(led_states_token_t token) {
    start_pulses(token, 1, LED_STATES_DEFAULT_FLASH_MS, 0);
}

void led_states_flash_with(led_states_token_t token, uint32_t duration_ms) {
    start_pulses(token, 1, duration_ms, 0);
}

void led_states_blink(led_states_token_t token, uint16_t count) {
    start_pulses(token, count, LED_STATES_DEFAULT_BLINK_ON_MS, LED_STATES_DEFAULT_BLINK_OFF_MS);
}

void led_states_blink_with(led_states_token_t token, uint16_t count, uint32_t on_ms, uint32_t off_ms) {
    start_pulses(token, count, on_ms, off_ms);
}

void housekeeping_task_led_state_machine(void) {
    housekeeping_task_led_state_machine_kb();

    if (!any_fsm_timed || timer_elapsed32(last_tick_at) < LED_STATES_TICK_MS) {
        return;
    }
    last_tick_at = timer_read32();

    bool still_timed = false;
    for (uint8_t i = 0; i < manager_count; ++i) {
        manager_t *manager = &managers[i];
        for (uint8_t j = 0; j < LED_STATES_MAX_FSMS_PER_LED; ++j) {
            still_timed |= tick_fsm(&manager->fsms[j]);
        }
        update_output(manager);
    }
    any_fsm_timed = still_timed;
}

// USB can report a short suspend right after power-on, so the indications are only hidden, not dropped.
void suspend_power_down_led_state_machine(void) {
    if (!suspended) {
        suspended = true;
        debug_print("led_states: suspend, LEDs dark\n");
        for (uint8_t i = 0; i < manager_count; ++i) {
            write_output(&managers[i]);
        }
    }

    suspend_power_down_led_state_machine_kb();
}

void suspend_wakeup_init_led_state_machine(void) {
    suspended = false;
    debug_print("led_states: wake-up, LEDs restored\n");
    for (uint8_t i = 0; i < manager_count; ++i) {
        manager_t *manager = &managers[i];
        for (uint8_t j = 0; j < LED_STATES_MAX_FSMS_PER_LED; ++j) {
            if (manager->fsms[j].timed) {
                manager->fsms[j].phase_started_at = timer_read32();
            }
        }
        write_output(manager);
    }

    suspend_wakeup_init_led_state_machine_kb();
}
