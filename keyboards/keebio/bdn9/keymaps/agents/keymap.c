// SPDX-License-Identifier: GPL-2.0-or-later
#include QMK_KEYBOARD_H
#include "raw_hid.h"

#define SLOT_COUNT 6
#define HOLD_MS 500
#define BLINK_HALF_PERIOD_MS 500
#define DAEMON_TIMEOUT_MS 10000
#define REPORT_SIZE 32

// Message ids and slot states are shared with the bdn9_ai_driver daemon.
enum message { MSG_STATES = 0x01, MSG_PRESS = 0x02 };
enum press { PRESS_TAP = 0, PRESS_HOLD = 1 };
enum slot_state { STATE_OFF, STATE_WORKING, STATE_YOUR_MOVE, STATE_NEEDS_YOU, STATE_UNKNOWN };

enum keycodes { SLOT_0 = SAFE_RANGE, SLOT_1, SLOT_2, SLOT_3, SLOT_4, SLOT_5 };

const uint16_t PROGMEM keymaps[][MATRIX_ROWS][MATRIX_COLS] = {
    [0] = LAYOUT(
        SLOT_0, SLOT_1,  SLOT_2,
        SLOT_3, SLOT_4,  SLOT_5,
        KC_UP,  KC_DOWN, KC_ENT
    ),
};

static const rgb_t STATE_COLORS[] = {
    [STATE_OFF]       = {0, 0, 0},
    [STATE_WORKING]   = {0, 0, 128},
    [STATE_YOUR_MOVE] = {0, 128, 0},
    [STATE_NEEDS_YOU] = {128, 0, 0},
    [STATE_UNKNOWN]   = {96, 96, 96},
};
static const rgb_t CONTROL_COLOR = {16, 16, 16};
static const rgb_t EVICT_COLOR   = {128, 0, 128};

static uint8_t  slot_states[SLOT_COUNT];
static uint8_t  underglow_state;
static uint32_t last_message_at;
static bool     heard_from_daemon;
static uint32_t pressed_at[SLOT_COUNT];
static bool     held[SLOT_COUNT];

void keyboard_post_init_user(void) {
    // Stock firmware may have saved RGB as disabled; this keymap paints every LED itself.
    rgb_matrix_enable_noeeprom();
    rgb_matrix_mode_noeeprom(RGB_MATRIX_SOLID_COLOR);
    rgb_matrix_sethsv_noeeprom(HSV_OFF);
}

void raw_hid_receive(uint8_t *data, uint8_t length) {
    if (data[0] != MSG_STATES) {
        return;
    }
    for (uint8_t slot = 0; slot < SLOT_COUNT; slot++) {
        slot_states[slot] = data[1 + slot] <= STATE_UNKNOWN ? data[1 + slot] : STATE_UNKNOWN;
    }
    underglow_state   = data[1 + SLOT_COUNT] <= STATE_UNKNOWN ? data[1 + SLOT_COUNT] : STATE_UNKNOWN;
    last_message_at   = timer_read32();
    heard_from_daemon = true;
}

static bool is_hold(uint8_t slot) {
    return timer_elapsed32(pressed_at[slot]) >= HOLD_MS;
}

bool process_record_user(uint16_t keycode, keyrecord_t *record) {
    if (keycode < SLOT_0 || keycode > SLOT_5) {
        return true;
    }
    uint8_t slot = keycode - SLOT_0;
    held[slot] = record->event.pressed;
    if (held[slot]) {
        pressed_at[slot] = timer_read32();
        return false;
    }
    uint8_t report[REPORT_SIZE] = {MSG_PRESS, slot, is_hold(slot) ? PRESS_HOLD : PRESS_TAP};
    raw_hid_send(report, sizeof(report));
    return false;
}

static bool daemon_alive(void) {
    return heard_from_daemon && timer_elapsed32(last_message_at) < DAEMON_TIMEOUT_MS;
}

static rgb_t state_color(uint8_t state) {
    bool blink_off = state == STATE_NEEDS_YOU && (timer_read32() / BLINK_HALF_PERIOD_MS) % 2;
    return daemon_alive() && !blink_off ? STATE_COLORS[state] : STATE_COLORS[STATE_OFF];
}

static void paint_key(uint8_t row, uint8_t col, rgb_t color, uint8_t led_min, uint8_t led_max) {
    uint8_t led = g_led_config.matrix_co[row][col];
    if (led != NO_LED) {
        RGB_MATRIX_INDICATOR_SET_COLOR(led, color.r, color.g, color.b);
    }
}

bool rgb_matrix_indicators_advanced_user(uint8_t led_min, uint8_t led_max) {
    for (uint8_t slot = 0; slot < SLOT_COUNT; slot++) {
        rgb_t color = held[slot] && is_hold(slot) ? EVICT_COLOR : state_color(slot_states[slot]);
        paint_key(slot / MATRIX_COLS, slot % MATRIX_COLS, color, led_min, led_max);
    }
    for (uint8_t col = 0; col < MATRIX_COLS; col++) {
        paint_key(SLOT_COUNT / MATRIX_COLS, col, CONTROL_COLOR, led_min, led_max);
    }
    rgb_t underglow = state_color(underglow_state);
    for (uint8_t led = 0; led < RGB_MATRIX_LED_COUNT; led++) {
        if (HAS_FLAGS(g_led_config.flags[led], LED_FLAG_UNDERGLOW)) {
            RGB_MATRIX_INDICATOR_SET_COLOR(led, underglow.r, underglow.g, underglow.b);
        }
    }
    return false;
}
