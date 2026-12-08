#ifndef LV_TEXTAREA_INPUT_MODE_H
#define LV_TEXTAREA_INPUT_MODE_H
#include <lvgl.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Alpha Numeric is intentionally unrestricted, including Unicode/punctuation.
 * Legacy Numeric accepts ASCII 0-9 and at most one decimal point; no sign/exponent.
 * Integer and Float add an optional leading minus (Float also allows one '.').
 * Case conversion uses Unicode mappings and preserves accents and scripts. */
typedef enum {
    LV_ADVANCED_KEYBOARD_INPUT_ALPHANUMERIC = 0,
    LV_ADVANCED_KEYBOARD_INPUT_UPPERCASE = 1,
    LV_ADVANCED_KEYBOARD_INPUT_LOWERCASE = 2,
    LV_ADVANCED_KEYBOARD_INPUT_NUMERIC = 3,
    LV_ADVANCED_KEYBOARD_INPUT_INTEGER = 4,
    LV_ADVANCED_KEYBOARD_INPUT_FLOAT = 5
} lv_advanced_keyboard_input_mode_t;

/* Range-constrained native textareas. Integers use the exact double range
 * +/-9007199254740991. Floats use finite double values. No exponent notation,
 * thousands separators or locale-specific decimal separators are accepted.
 * A minus sign is available only when minimum < 0. Calls run on the LVGL thread. */
typedef struct {
    bool integer;
    double minimum;
    double maximum;
} lv_advanced_keyboard_numeric_config_t;
/* Atomically validates the range and initial value, installs the restriction,
 * and sets its committed value. Invalid configurations leave the field intact.
 * Existing LVGL accepted_chars/max_length constraints remain in effect. */
bool lv_advanced_keyboard_configure_textarea_numeric(lv_obj_t* textarea,
    const lv_advanced_keyboard_numeric_config_t* config, double initial_value);
bool lv_advanced_keyboard_get_textarea_numeric_config(const lv_obj_t* textarea,
    lv_advanced_keyboard_numeric_config_t* config);
bool lv_advanced_keyboard_set_textarea_numeric_value(lv_obj_t* textarea, double value);
/* Returns the last committed number, independent of an incomplete editing draft. */
bool lv_advanced_keyboard_get_textarea_numeric_value(const lv_obj_t* textarea, double* value);
/* READY/DEFOCUSED commit automatically. Empty/incomplete/out-of-range drafts
 * restore the previous committed value and return false; no implicit clamping.
 * Enter and programmatic dismissal use the same validation. */
bool lv_advanced_keyboard_commit_textarea_numeric(lv_obj_t* textarea);
/* Includes the legacy unsigned decimal mode, integer and float modes. */
bool lv_advanced_keyboard_input_mode_is_numeric(lv_advanced_keyboard_input_mode_t mode);
/* Finite double as portable editable ASCII decimal, without scientific
 * notation. A buffer of 384 bytes covers every finite double. False for
 * invalid values, insufficient capacity or NULL output. */
bool lv_advanced_keyboard_format_numeric_value(double value, char* output, size_t capacity);
/* Complete portable ASCII decimal (optional leading '-', digits, one '.').
 * Requires at least one digit; no whitespace, plus, exponent, comma or Unicode
 * digits. Accepts finite double values including subnormals without changing
 * the process locale. Overflow and nonzero underflow to zero fail. The output
 * value is left unchanged on failure. Independent of field mode/range. */
bool lv_advanced_keyboard_parse_numeric_value(const char* text, double* value);

/* Works independently of a keyboard. The textarea owns its mode until deletion.
 * Existing accepted_chars/max_length filters still apply. Normalizes existing
 * content; typing, pastes and programmatic changes use the same restriction.
 * VALUE_CHANGED is emitted when the mode/content changes. LVGL thread only.
 * Returns false for invalid objects/modes or allocation failure. */
bool lv_advanced_keyboard_set_textarea_input_mode(lv_obj_t* textarea,
    lv_advanced_keyboard_input_mode_t mode);
lv_advanced_keyboard_input_mode_t lv_advanced_keyboard_get_textarea_input_mode(const lv_obj_t* textarea);

/* Returns required UTF-8 bytes excluding NUL. A buffer of required+1 bytes
 * receives the entire result. Short buffers receive a complete-codepoint prefix
 * and NUL when capacity>0. Input/output buffers must not overlap. Numeric
 * normalization keeps the first decimal point. Invalid UTF-8 is omitted in
 * restricted modes; unrestricted input is copied verbatim. */
size_t lv_advanced_keyboard_normalize_input(lv_advanced_keyboard_input_mode_t mode,
    const char* input, char* output, size_t capacity);
#ifdef __cplusplus
}
#endif
#endif
