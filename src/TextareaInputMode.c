#include "include/lv_textarea_input_mode.h"
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include <locale.h>
#include <errno.h>

typedef struct { uint32_t first, last; int32_t delta; uint8_t step; } case_range_t;
typedef struct { uint32_t scalar, values[3]; uint8_t count; } case_expansion_t;
#include "UnicodeCase.inc"
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#if LVGL_VERSION_MAJOR < 9
#define mode_malloc lv_mem_alloc
#define mode_free lv_mem_free
#define mode_send(obj, code) lv_event_send((obj), (code), NULL)
#else
#define mode_malloc lv_malloc
#define mode_free lv_free
#define mode_send(obj, code) lv_obj_send_event((obj), (code), NULL)
#endif

bool lv_advanced_keyboard_input_mode_is_numeric(lv_advanced_keyboard_input_mode_t mode)
{ return mode == LV_ADVANCED_KEYBOARD_INPUT_NUMERIC || mode == LV_ADVANCED_KEYBOARD_INPUT_INTEGER || mode == LV_ADVANCED_KEYBOARD_INPUT_FLOAT; }
static bool signed_numeric(lv_advanced_keyboard_input_mode_t mode)
{ return mode == LV_ADVANCED_KEYBOARD_INPUT_INTEGER || mode == LV_ADVANCED_KEYBOARD_INPUT_FLOAT; }
static bool numeric_character(lv_advanced_keyboard_input_mode_t mode, uint32_t scalar,
    bool* decimal, size_t used, bool allow_sign)
{
    if(scalar >= '0' && scalar <= '9') return true;
    if(scalar == '.' && mode != LV_ADVANCED_KEYBOARD_INPUT_INTEGER && !*decimal) { *decimal = true; return true; }
    return scalar == '-' && signed_numeric(mode) && allow_sign && !used;
}

static size_t decode(const char* input, uint32_t* scalar)
{
    const unsigned char* bytes = (const unsigned char*)input;
    uint32_t value = bytes[0];
    size_t width, i;
    if(value < 0x80) { *scalar = value; return 1; }
    if(value < 0xC2 || value > 0xF4) return 0;
    width = value < 0xE0 ? 2 : value < 0xF0 ? 3 : 4;
    value &= 0x7F >> width;
    for(i = 1; i < width; ++i) {
        if(!bytes[i] || (bytes[i] & 0xC0) != 0x80) return 0;
        if(i == 1 && ((bytes[0] == 0xE0 && bytes[i] < 0xA0) ||
            (bytes[0] == 0xED && bytes[i] >= 0xA0) ||
            (bytes[0] == 0xF0 && bytes[i] < 0x90) ||
            (bytes[0] == 0xF4 && bytes[i] > 0x8F))) return 0;
        value = (value << 6) | (bytes[i] & 0x3F);
    }
    *scalar = value;
    return width;
}
static void append(uint32_t scalar, char* output, size_t capacity, size_t* used, bool* full)
{
    const size_t width = scalar < 0x80 ? 1 : scalar < 0x800 ? 2 : scalar < 0x10000 ? 3 : 4;
    size_t i;
    if(output && !*full && *used < capacity && width < capacity - *used) {
        if(width == 1) output[*used] = (char)scalar;
        else {
            uint32_t rest = scalar;
            for(i = width - 1; i; --i) { output[*used + i] = (char)(0x80 | (rest & 0x3F)); rest >>= 6; }
            output[*used] = (char)((0xFFu << (8 - width)) | rest);
        }
        output[*used + width] = '\0';
    }
    else *full = true;
    *used += width;
}
static uint32_t map_range(uint32_t scalar, const case_range_t* ranges, size_t count)
{
    size_t begin = 0, end = count;
    while(begin < end) {
        size_t middle = begin + (end - begin) / 2;
        if(ranges[middle].last < scalar) begin = middle + 1;
        else end = middle;
    }
    if(begin < count && scalar >= ranges[begin].first &&
        (scalar - ranges[begin].first) % ranges[begin].step == 0)
        return (uint32_t)((int32_t)scalar + ranges[begin].delta);
    return scalar;
}
static const case_expansion_t* expansion(uint32_t scalar, const case_expansion_t* entries, size_t count)
{
    size_t begin = 0, end = count;
    while(begin < end) {
        size_t middle = begin + (end - begin) / 2;
        if(entries[middle].scalar < scalar) begin = middle + 1;
        else end = middle;
    }
    return begin < count && entries[begin].scalar == scalar ? &entries[begin] : NULL;
}
static size_t normalize(lv_advanced_keyboard_input_mode_t mode, const char* input,
    char* output, size_t capacity, bool decimal)
{
    size_t used = 0;
    bool full = false;
    if(output && capacity) output[0] = '\0';
    if(!input) return 0;
    if(mode == LV_ADVANCED_KEYBOARD_INPUT_ALPHANUMERIC) {
        used = strlen(input);
        if(output && capacity) {
            size_t copy = used < capacity ? used : capacity - 1;
            if(copy < used) while(copy && ((unsigned char)input[copy] & 0xC0) == 0x80) --copy;
            memcpy(output, input, copy); output[copy] = '\0';
        }
        return used;
    }
    while(*input) {
        uint32_t scalar;
        size_t width = decode(input, &scalar), i;
        const case_expansion_t* expanded = NULL;
        if(!width) { ++input; continue; }
        input += width;
        if(lv_advanced_keyboard_input_mode_is_numeric(mode)) {
            if(!numeric_character(mode, scalar, &decimal, used, true)) continue;
        }
        else if(mode == LV_ADVANCED_KEYBOARD_INPUT_UPPERCASE) {
            expanded = expansion(scalar, kUpperExpansions, COUNT(kUpperExpansions));
            if(!expanded) scalar = map_range(scalar, kUpperRanges, COUNT(kUpperRanges));
        }
        else if(mode == LV_ADVANCED_KEYBOARD_INPUT_LOWERCASE) {
            expanded = expansion(scalar, kLowerExpansions, COUNT(kLowerExpansions));
            if(!expanded) scalar = map_range(scalar, kLowerRanges, COUNT(kLowerRanges));
        }
        if(expanded) for(i = 0; i < expanded->count; ++i) append(expanded->values[i], output, capacity, &used, &full);
        else append(scalar, output, capacity, &used, &full);
    }
    return used;
}
size_t lv_advanced_keyboard_normalize_input(lv_advanced_keyboard_input_mode_t mode,
    const char* input, char* output, size_t capacity)
{
    return normalize(mode, input, output, capacity, false);
}

#if LV_USE_TEXTAREA
typedef struct input_mode_state {
    struct input_mode_state* next;
    lv_obj_t* field;
    char* replacement;
    size_t capacity;
    unsigned references;
    lv_advanced_keyboard_input_mode_t mode;
    lv_advanced_keyboard_numeric_config_t numeric;
    double committed_value;
    bool numeric_enabled;
    bool busy, deleted;
} input_mode_state;
static input_mode_state* fields;
static input_mode_state* find(const lv_obj_t* field)
{
    input_mode_state* state;
    for(state = fields; state; state = state->next) if(state->field == field) return state;
    return NULL;
}
static void release(input_mode_state* state)
{
    if(--state->references) return;
    mode_free(state->replacement);
    mode_free(state);
}
static bool reserve(input_mode_state* state, size_t size)
{
    char* bytes;
    if(size <= state->capacity) return true;
    bytes = (char*)mode_malloc(size);
    if(!bytes) return false;
    mode_free(state->replacement);
    state->replacement = bytes; state->capacity = size;
    return true;
}
static size_t normalized_cursor(lv_advanced_keyboard_input_mode_t mode, const char* text, size_t cursor)
{
    size_t count = 0, index = 0;
    bool decimal = false;
    while(*text && index++ < cursor) {
        uint32_t scalar;
        const size_t width = decode(text, &scalar);
        const case_expansion_t* mapped = NULL;
        if(!width) { ++text; continue; }
        text += width;
        if(lv_advanced_keyboard_input_mode_is_numeric(mode)) {
            if(!numeric_character(mode, scalar, &decimal, count, true)) continue;
        }
        else if(mode == LV_ADVANCED_KEYBOARD_INPUT_UPPERCASE) mapped = expansion(scalar, kUpperExpansions, COUNT(kUpperExpansions));
        else if(mode == LV_ADVANCED_KEYBOARD_INPUT_LOWERCASE) mapped = expansion(scalar, kLowerExpansions, COUNT(kLowerExpansions));
        count += mapped ? mapped->count : 1;
    }
    return count;
}
static bool already_normalized(lv_advanced_keyboard_input_mode_t mode, const char* text, bool decimal)
{
    if(mode == LV_ADVANCED_KEYBOARD_INPUT_ALPHANUMERIC) return true;
    size_t used = 0;
    while(*text) {
        uint32_t scalar;
        const size_t width = decode(text, &scalar);
        if(!width) return false;
        text += width;
        if(lv_advanced_keyboard_input_mode_is_numeric(mode)) {
            if(!numeric_character(mode, scalar, &decimal, used, true)) return false;
        }
        else if(mode == LV_ADVANCED_KEYBOARD_INPUT_UPPERCASE) {
            if(expansion(scalar, kUpperExpansions, COUNT(kUpperExpansions)) ||
                map_range(scalar, kUpperRanges, COUNT(kUpperRanges)) != scalar) return false;
        }
        else if(mode == LV_ADVANCED_KEYBOARD_INPUT_LOWERCASE) {
            if(expansion(scalar, kLowerExpansions, COUNT(kLowerExpansions)) ||
                map_range(scalar, kLowerRanges, COUNT(kLowerRanges)) != scalar) return false;
        }
        ++used;
    }
    return true;
}
/* Returns true when an actual content change was made. The state is retained
 * by the caller because VALUE_CHANGED handlers may delete the field. */
static int normalize_field(input_mode_state* state)
{
    const char* text = lv_textarea_get_text(state->field);
    const bool strip_sign = state->numeric_enabled && state->numeric.minimum >= 0 && text[0] == '-';
    size_t required;
    size_t mapped_cursor;
    /* Normal typing is already normalized by INSERT. Avoid whole-field scratch
     * allocation and avoid resizing a replacement LVGL is still consuming. */
    if(!strip_sign && already_normalized(state->mode, text, false)) return false;
    if(strip_sign) ++text;
    required = normalize(state->mode, text, NULL, 0, false);
    if(!reserve(state, required + 1)) return -1;
    normalize(state->mode, text, state->replacement, state->capacity, false);
    if(!strip_sign && !strcmp(text, state->replacement)) return false;
    /* Normalization can expand letters (sharp S) or remove numeric characters. */
    mapped_cursor = normalized_cursor(state->mode, text, lv_textarea_get_cursor_pos(state->field) -
        (strip_sign && lv_textarea_get_cursor_pos(state->field) > 0 ? 1 : 0));
    state->busy = true;
    lv_textarea_set_text(state->field, state->replacement);
    if(!state->deleted) {
        state->busy = false;
        lv_textarea_set_cursor_pos(state->field, (int32_t)mapped_cursor);
    }
    return true;
}
/* INSERT is a fragment, so a sign is legal only at the beginning of the
 * resulting field, and a decimal must account for the existing suffix too. */
static void numeric_insertion(input_mode_state* state, const char* input)
{
    const char* current = lv_textarea_get_text(state->field);
    const size_t cursor = lv_textarea_get_cursor_pos(state->field);
    bool decimal = strchr(current, '.') != NULL;
    bool sign = strchr(current, '-') != NULL;
    const bool allow_sign = signed_numeric(state->mode) &&
        (!state->numeric_enabled || state->numeric.minimum < 0);
    size_t used = 0;
    const char* next;
    bool changed = false;
    if(!input[1]) {
        const char ch = input[0];
        const bool accepted = (ch >= '0' && ch <= '9' && !(cursor == 0 && current[0] == '-')) ||
            (ch == '.' && state->mode != LV_ADVANCED_KEYBOARD_INPUT_INTEGER && !decimal && !(cursor == 0 && current[0] == '-')) ||
            (ch == '-' && allow_sign && !sign && cursor == 0);
        if(!accepted) lv_textarea_set_insert_replace(state->field, "");
        return;
    }
    /* The overwhelmingly common single-digit path needs no scratch storage. */
    for(next = input; *next; ++next) {
        const char ch = *next;
        if(ch >= '0' && ch <= '9' && !(cursor == 0 && current[0] == '-')) continue;
        changed = true; break;
    }
    if(!changed) return;
    if(!reserve(state, strlen(input) + 1)) { lv_textarea_set_insert_replace(state->field, ""); return; }
    for(next = input; *next; ++next) {
        const char ch = *next;
        if(ch >= '0' && ch <= '9') {
            if(cursor == 0 && current[0] == '-' && !used) continue;
        }
        else if(ch == '.' && state->mode != LV_ADVANCED_KEYBOARD_INPUT_INTEGER && !decimal &&
            !(cursor == 0 && current[0] == '-')) decimal = true;
        else if(ch == '-' && allow_sign && !sign && cursor == 0 && used == 0) sign = true;
        else continue;
        state->replacement[used++] = ch;
    }
    state->replacement[used] = '\0';
    if(strcmp(input, state->replacement)) lv_textarea_set_insert_replace(state->field, state->replacement);
}
static void on_field(lv_event_t* event)
{
    input_mode_state* state = (input_mode_state*)lv_event_get_user_data(event);
    lv_event_code_t code = lv_event_get_code(event);
    ++state->references;
    if(code == LV_EVENT_DELETE) {
        input_mode_state** link = &fields;
        while(*link && *link != state) link = &(*link)->next;
        if(*link) *link = state->next;
        state->deleted = true;
        release(state);
    }
    else if(!state->busy && state->mode != LV_ADVANCED_KEYBOARD_INPUT_ALPHANUMERIC) {
        if(code == LV_EVENT_INSERT) {
            const char* input = (const char*)lv_event_get_param(event);
            /* LVGL sends a delete marker through INSERT before backspace. */
            if(input && *input && input != state->replacement && !(input[0] == LV_KEY_DEL && !input[1])) {
                bool decimal = state->mode == LV_ADVANCED_KEYBOARD_INPUT_NUMERIC &&
                    strchr(lv_textarea_get_text(state->field), '.') != NULL;
                /* With accepted_chars/max_length LVGL consumes a replacement
                 * one character at a time, recursively emitting INSERT. Those
                 * already-normalized characters must not overwrite the source
                 * buffer (e.g. truncate the outer sharp-S expansion "SS"). */
                if(signed_numeric(state->mode)) numeric_insertion(state, input);
                else if(!already_normalized(state->mode, input, decimal)) {
                    size_t size = normalize(state->mode, input, NULL, 0, decimal);
                    if(!reserve(state, size + 1)) lv_textarea_set_insert_replace(state->field, "");
                    else {
                        normalize(state->mode, input, state->replacement, state->capacity, decimal);
                        if(strcmp(input, state->replacement)) lv_textarea_set_insert_replace(state->field, state->replacement);
                    }
                }
            }
        }
        else if(code == LV_EVENT_VALUE_CHANGED && normalize_field(state) > 0) {
            /* The nested normalized event already notified consumers. */
            lv_event_stop_processing(event);
        }
        else if(state->numeric_enabled && (code == LV_EVENT_READY || code == LV_EVENT_DEFOCUSED))
            lv_advanced_keyboard_commit_textarea_numeric(state->field);
    }
    release(state);
}
static input_mode_state* ensure_state(lv_obj_t* field)
{
    input_mode_state* state;
    if(!field) return NULL;
#if LVGL_VERSION_MAJOR < 9
    if(!lv_obj_check_type(field, &lv_textarea_class)) return NULL;
#else
    if(!lv_obj_has_class(field, &lv_textarea_class)) return NULL;
#endif
    state = find(field);
    if(!state) {
        state = (input_mode_state*)mode_malloc(sizeof(*state));
        if(!state) return NULL;
        memset(state, 0, sizeof(*state)); state->field = field; state->references = 1;
        /* LVGL 8 stores the filter in an 8-bit enum bit-field. MSVC sign
         * extends its 0x80 PREPROCESS bit, so the dispatcher never matches it.
         * Ordinary INSERT callbacks still run before accepted_chars/length
         * checks; use those on this toolchain and retain preprocessing elsewhere. */
#if LVGL_VERSION_MAJOR < 9 && defined(_MSC_VER)
        if(!lv_obj_add_event_cb(field, on_field, LV_EVENT_ALL, state)) {
#else
        if(!lv_obj_add_event_cb(field, on_field, (lv_event_code_t)(LV_EVENT_ALL | LV_EVENT_PREPROCESS), state)) {
#endif
            mode_free(state); return NULL;
        }
        state->next = fields; fields = state;
    }
    return state;
}
bool lv_advanced_keyboard_set_textarea_input_mode(lv_obj_t* field, lv_advanced_keyboard_input_mode_t mode)
{
    input_mode_state* state;
    bool changed;
    int normalized;
    lv_advanced_keyboard_input_mode_t previous;
    bool previous_numeric;
    if(mode < LV_ADVANCED_KEYBOARD_INPUT_ALPHANUMERIC || mode > LV_ADVANCED_KEYBOARD_INPUT_FLOAT) return false;
    if(mode == LV_ADVANCED_KEYBOARD_INPUT_ALPHANUMERIC && !find(field)) {
        if(!field) return false;
#if LVGL_VERSION_MAJOR < 9
        return lv_obj_check_type(field, &lv_textarea_class);
#else
        return lv_obj_has_class(field, &lv_textarea_class);
#endif
    }
    state = ensure_state(field);
    if(!state) return false;
    ++state->references;
    previous = state->mode;
    previous_numeric = state->numeric_enabled;
    changed = state->mode != mode;
    state->mode = mode;
    if(changed) state->numeric_enabled = false;
    normalized = mode == LV_ADVANCED_KEYBOARD_INPUT_ALPHANUMERIC ? 0 : normalize_field(state);
    if(normalized < 0) { state->mode = previous; state->numeric_enabled = previous_numeric; release(state); return false; }
    if(changed && !normalized && !state->deleted) mode_send(field, LV_EVENT_VALUE_CHANGED);
    changed = !state->deleted;
    release(state);
    return changed;
}
lv_advanced_keyboard_input_mode_t lv_advanced_keyboard_get_textarea_input_mode(const lv_obj_t* field)
{
    const input_mode_state* state = find(field);
    return state ? state->mode : LV_ADVANCED_KEYBOARD_INPUT_ALPHANUMERIC;
}
static bool valid_number(const lv_advanced_keyboard_numeric_config_t* config, double value)
{
    return isfinite(value) && value >= config->minimum && value <= config->maximum &&
        (!config->integer || (value >= -9007199254740991.0 && value <= 9007199254740991.0 && (double)(int64_t)value == value));
}
/* At most 17 significant digits round-trip every double. Prefer the shortest
 * round-tripping precision, then expand scientific notation so text is
 * always editable by the same decimal-only filter. Maximum double needs 309
 * integer digits; a subnormal's 17 significant digits can need 340 fractional
 * places. */
bool lv_advanced_keyboard_format_numeric_value(double value, char* output, size_t capacity)
{
    char raw[64], digits[32];
    const char* next;
    size_t count = 0, before = 0, used = 0, i;
    bool after_point = false;
    int point, precision;
    if(!output || !capacity || !isfinite(value)) return false;
    output[0] = '\0';
    if(value == 0) value = 0; /* Canonicalize negative zero. */
    for(precision = 1; precision <= 17; ++precision) {
        char* end;
        if(snprintf(raw, sizeof raw, "%.*g", precision, value) < 0) return false;
        if(strtod(raw, &end) == value && !*end) break;
    }
    next = raw;
    if(*next == '-') { if(used + 1 >= capacity) return false; output[used++] = *next++; }
    for(; *next && *next != 'e' && *next != 'E'; ++next) {
        if(*next >= '0' && *next <= '9') {
            if(count >= sizeof digits) return false;
            digits[count++] = *next;
            if(!after_point) ++before;
        }
        else after_point = true; /* locale decimal separator, emitted as '.' below */
    }
    point = (int)before + (*next ? atoi(next + 1) : 0);
#define NUMBER_PUT(ch) do { if(used + 1 >= capacity) return false; output[used++] = (ch); } while(0)
    if(point <= 0) {
        NUMBER_PUT('0'); NUMBER_PUT('.');
        for(i = 0; i < (size_t)-point; ++i) NUMBER_PUT('0');
        for(i = 0; i < count; ++i) NUMBER_PUT(digits[i]);
    }
    else {
        for(i = 0; i < count || i < (size_t)point; ++i) {
            if(i == (size_t)point) NUMBER_PUT('.');
            NUMBER_PUT(i < count ? digits[i] : '0');
        }
    }
    output[used] = '\0';
#undef NUMBER_PUT
    return true;
}
bool lv_advanced_keyboard_parse_numeric_value(const char* text, double* value)
{
    const char* next = text;
    const char* point = NULL;
    bool digit = false, nonzero = false;
    char* end;
    double number;
    const char* decimal;
    char* localized = NULL;
    if(!text || !value) return false;
    if(*next == '-') ++next;
    for(; *next; ++next) {
        if(*next >= '0' && *next <= '9') { digit = true; if(*next != '0') nonzero = true; }
        else if(*next == '.' && !point) point = next;
        else return false;
    }
    if(!digit) return false;
    decimal = localeconv()->decimal_point;
    /* Do not change the process locale. A comma-decimal host can still edit
     * the portable ASCII format, with an allocation only in that uncommon case. */
    if(point && decimal && strcmp(decimal, ".")) {
        const size_t size = strlen(text), prefix = (size_t)(point - text), width = strlen(decimal);
        localized = (char*)mode_malloc(size + width + 1);
        if(!localized) return false;
        memcpy(localized, text, prefix); memcpy(localized + prefix, decimal, width);
        memcpy(localized + prefix + width, point + 1, size - prefix);
    }
    errno = 0;
    number = strtod(localized ? localized : text, &end);
    if(*end || (errno == ERANGE && number == 0 && nonzero) || !isfinite(number)) {
        mode_free(localized); return false;
    }
    mode_free(localized); *value = number; return true;
}
static bool parse_number(const input_mode_state* state, const char* text, double* value)
{
    double number;
    if((text[0] == '-' && state->numeric.minimum >= 0) || (state->numeric.integer && strchr(text, '.')) ||
        !lv_advanced_keyboard_parse_numeric_value(text, &number) || !valid_number(&state->numeric, number)) return false;
    *value = number; return true;
}
static bool text_fits(lv_obj_t* field, const char* text)
{
    const char* accepted = lv_textarea_get_accepted_chars(field);
    const uint32_t limit = lv_textarea_get_max_length(field);
    if(limit && strlen(text) > limit) return false;
    if(accepted && *accepted) for(; *text; ++text) if(!strchr(accepted, *text)) return false;
    return true;
}
static bool assign_number(input_mode_state* state, double value)
{
    char text[384];
    bool alive;
    if(!valid_number(&state->numeric, value) || !lv_advanced_keyboard_format_numeric_value(value, text, sizeof text) || !text_fits(state->field, text)) return false;
    ++state->references;
    state->committed_value = value;
    state->busy = true;
    lv_textarea_set_text(state->field, text);
    if(!state->deleted) {
        state->busy = false;
    }
    alive = !state->deleted;
    release(state); return alive;
}
bool lv_advanced_keyboard_configure_textarea_numeric(lv_obj_t* field,
    const lv_advanced_keyboard_numeric_config_t* config, double value)
{
    input_mode_state* state;
    char text[384];
    if(!config || !isfinite(config->minimum) || !isfinite(config->maximum) || config->minimum > config->maximum ||
        !valid_number(config, config->minimum) || !valid_number(config, config->maximum) || !valid_number(config, value) ||
        !lv_advanced_keyboard_format_numeric_value(value, text, sizeof text) || !field) return false;
    state = ensure_state(field);
    if(!state || !text_fits(field, text)) return false;
    state->numeric = *config; state->numeric_enabled = true;
    state->mode = config->integer ? LV_ADVANCED_KEYBOARD_INPUT_INTEGER : LV_ADVANCED_KEYBOARD_INPUT_FLOAT;
    return assign_number(state, value);
}
bool lv_advanced_keyboard_get_textarea_numeric_config(const lv_obj_t* field,
    lv_advanced_keyboard_numeric_config_t* config)
{
    const input_mode_state* state = find(field);
    if(!state || !state->numeric_enabled || !config) return false;
    *config = state->numeric; return true;
}
bool lv_advanced_keyboard_set_textarea_numeric_value(lv_obj_t* field, double value)
{
    input_mode_state* state = find(field);
    return state && state->numeric_enabled && assign_number(state, value);
}
bool lv_advanced_keyboard_get_textarea_numeric_value(const lv_obj_t* field, double* value)
{
    const input_mode_state* state = find(field);
    if(!state || !state->numeric_enabled || !value) return false;
    *value = state->committed_value; return true;
}
bool lv_advanced_keyboard_commit_textarea_numeric(lv_obj_t* field)
{
    input_mode_state* state = find(field);
    double value;
    bool valid, alive;
    if(!state || !state->numeric_enabled || state->busy) return false;
    ++state->references;
    valid = parse_number(state, lv_textarea_get_text(field), &value);
    /* Keep valid authored decimal spelling, including useful trailing zeros. */
    if(valid) {
        const bool changed = state->committed_value != value;
        state->committed_value = value;
        if(changed) mode_send(field, LV_EVENT_VALUE_CHANGED);
    }
    else assign_number(state, state->committed_value);
    alive = !state->deleted;
    release(state); return valid && alive;
}
#else
bool lv_advanced_keyboard_set_textarea_input_mode(lv_obj_t* field, lv_advanced_keyboard_input_mode_t mode)
{ (void)field; (void)mode; return false; }
lv_advanced_keyboard_input_mode_t lv_advanced_keyboard_get_textarea_input_mode(const lv_obj_t* field)
{ (void)field; return LV_ADVANCED_KEYBOARD_INPUT_ALPHANUMERIC; }
bool lv_advanced_keyboard_configure_textarea_numeric(lv_obj_t* field, const lv_advanced_keyboard_numeric_config_t* config, double value)
{ (void)field; (void)config; (void)value; return false; }
bool lv_advanced_keyboard_get_textarea_numeric_config(const lv_obj_t* field, lv_advanced_keyboard_numeric_config_t* config)
{ (void)field; (void)config; return false; }
bool lv_advanced_keyboard_set_textarea_numeric_value(lv_obj_t* field, double value)
{ (void)field; (void)value; return false; }
bool lv_advanced_keyboard_get_textarea_numeric_value(const lv_obj_t* field, double* value)
{ (void)field; (void)value; return false; }
bool lv_advanced_keyboard_commit_textarea_numeric(lv_obj_t* field)
{ (void)field; return false; }
bool lv_advanced_keyboard_format_numeric_value(double value, char* output, size_t capacity)
{ (void)value; (void)output; (void)capacity; return false; }
bool lv_advanced_keyboard_parse_numeric_value(const char* text, double* value)
{ (void)text; (void)value; return false; }
#endif
