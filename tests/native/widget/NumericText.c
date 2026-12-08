#include <lv_advanced_keyboard.h>
#include <math.h>
#include <float.h>
#include <stdio.h>
#include <string.h>
#include <locale.h>

#define CHECK(value) do { if(!(value)) { fprintf(stderr, "Numeric text C test line %d: %s (text='%s')\n", __LINE__, #value, lv_textarea_get_text(field)); return 1; } } while(0)
static lv_obj_t* button(lv_obj_t* root, const char* caption)
{
    uint32_t index;
    for(index = 0; index < lv_obj_get_child_count(root); ++index) {
        lv_obj_t* child = lv_obj_get_child(root, index);
        lv_obj_t* nested;
        if(lv_obj_is_visible(child) && lv_obj_has_class(child, &lv_button_class) && lv_obj_get_child_count(child) &&
            lv_obj_has_class(lv_obj_get_child(child, 0), &lv_label_class) &&
            !strcmp(lv_label_get_text(lv_obj_get_child(child, 0)), caption)) return child;
        nested = button(child, caption); if(nested) return nested;
    }
    return NULL;
}
static double value(lv_obj_t* field)
{ double number = NAN; lv_advanced_keyboard_get_textarea_numeric_value(field, &number); return number; }
static void delete_on_change(lv_event_t* event)
{ lv_obj_delete(lv_event_get_target_obj(event)); }
int main(void)
{
    lv_obj_t* field;
    lv_obj_t* second;
    lv_obj_t* keyboard;
    lv_obj_t* grid;
    lv_display_t* display;
    lv_advanced_keyboard_numeric_config_t config = {true, -100, 100}, read;
    char normalized[32];
    double parsed = 123;
    size_t index;
    char decimal[512];
    static const char* invalid[] = {"", "+1", " 1", "1 ", "1e2", "1,2", "NaN", "inf", "-", "-.", ".", "1.2.3", "1-2", "0x1", "\xd9\xa1"};
    lv_init(); display = lv_display_create(480, 320);
    field = lv_textarea_create(lv_screen_active()); lv_textarea_set_one_line(field, true);
    CHECK(lv_advanced_keyboard_parse_numeric_value("0.1", &parsed) && parsed == 0.1);
    CHECK(lv_advanced_keyboard_parse_numeric_value("-42", &parsed) && parsed == -42);
    CHECK(lv_advanced_keyboard_parse_numeric_value(".5", &parsed) && parsed == .5);
    CHECK(lv_advanced_keyboard_parse_numeric_value("1.", &parsed) && parsed == 1);
    for(index = 0; index < sizeof invalid / sizeof invalid[0]; ++index) {
        parsed = 123;
        CHECK(!lv_advanced_keyboard_parse_numeric_value(invalid[index], &parsed) && parsed == 123);
    }
    CHECK(!lv_advanced_keyboard_parse_numeric_value(NULL, &parsed));
    CHECK(!lv_advanced_keyboard_parse_numeric_value("1", NULL));
    memset(decimal, '9', sizeof decimal - 1); decimal[sizeof decimal - 1] = '\0';
    CHECK(!lv_advanced_keyboard_parse_numeric_value(decimal, &parsed));
    memset(decimal, '0', sizeof decimal - 1); decimal[1] = '.'; decimal[sizeof decimal - 2] = '1';
    CHECK(!lv_advanced_keyboard_parse_numeric_value(decimal, &parsed));
    CHECK(lv_advanced_keyboard_format_numeric_value(DBL_MAX, decimal, sizeof decimal));
    CHECK(lv_advanced_keyboard_parse_numeric_value(decimal, &parsed) && parsed == DBL_MAX);
    CHECK(lv_advanced_keyboard_format_numeric_value(nextafter(0.0, 1.0), decimal, sizeof decimal));
    CHECK(lv_advanced_keyboard_parse_numeric_value(decimal, &parsed) && parsed == nextafter(0.0, 1.0));
    CHECK(lv_advanced_keyboard_configure_textarea_numeric(field, &config, -10));
    CHECK(value(field) == -10 && !strcmp(lv_textarea_get_text(field), "-10"));
    CHECK(lv_advanced_keyboard_get_textarea_numeric_config(field, &read) && read.integer && read.minimum == -100 && read.maximum == 100);
    lv_textarea_set_text(field, ""); lv_textarea_add_text(field, "-a12.3--");
    CHECK(!strcmp(lv_textarea_get_text(field), "-123"));
    CHECK(value(field) == -10 && !lv_advanced_keyboard_commit_textarea_numeric(field));
    CHECK(value(field) == -10 && !strcmp(lv_textarea_get_text(field), "-10"));
    lv_textarea_set_text(field, "42"); CHECK(value(field) == -10);
    lv_obj_send_event(field, LV_EVENT_READY, NULL); CHECK(value(field) == 42);
    lv_textarea_set_text(field, "-"); lv_obj_send_event(field, LV_EVENT_DEFOCUSED, NULL);
    CHECK(value(field) == 42 && !strcmp(lv_textarea_get_text(field), "42"));
    CHECK(!lv_advanced_keyboard_set_textarea_numeric_value(field, 4.5));
    CHECK(!lv_advanced_keyboard_set_textarea_numeric_value(field, 101));
    CHECK(!lv_advanced_keyboard_set_textarea_numeric_value(field, NAN));
    config.minimum = 2; config.maximum = 1;
    CHECK(!lv_advanced_keyboard_configure_textarea_numeric(field, &config, 1) && value(field) == 42);
    config.minimum = -9007199254740992.0; config.maximum = 100;
    CHECK(!lv_advanced_keyboard_configure_textarea_numeric(field, &config, 0));
    config.minimum = -9007199254740991.0; config.maximum = 9007199254740991.0;
    CHECK(lv_advanced_keyboard_configure_textarea_numeric(field, &config, config.maximum));
    lv_textarea_set_text(field, "9007199254740992"); CHECK(!lv_advanced_keyboard_commit_textarea_numeric(field));
    CHECK(value(field) == config.maximum);

    config.integer = false; config.minimum = -100; config.maximum = 100;
    CHECK(lv_advanced_keyboard_configure_textarea_numeric(field, &config, 1.25));
    lv_textarea_set_text(field, ""); lv_textarea_add_text(field, "-a12.3.4--");
    CHECK(!strcmp(lv_textarea_get_text(field), "-12.34") && lv_advanced_keyboard_commit_textarea_numeric(field) && value(field) == -12.34);
    lv_textarea_set_text(field, "-."); CHECK(!lv_advanced_keyboard_commit_textarea_numeric(field) && value(field) == -12.34);
    lv_textarea_set_text(field, "12.34"); lv_textarea_set_cursor_pos(field, 2); lv_textarea_add_text(field, ".");
    CHECK(!strcmp(lv_textarea_get_text(field), "12.34"));
    lv_textarea_set_cursor_pos(field, 2); lv_textarea_add_text(field, "-"); CHECK(!strcmp(lv_textarea_get_text(field), "12.34"));
    lv_textarea_set_cursor_pos(field, 0); lv_textarea_add_text(field, "-"); CHECK(!strcmp(lv_textarea_get_text(field), "-12.34"));
    lv_textarea_set_cursor_pos(field, 0); lv_textarea_add_text(field, "9"); CHECK(!strcmp(lv_textarea_get_text(field), "-12.34"));
    lv_textarea_set_accepted_chars(field, "0123456789-."); lv_textarea_set_text(field, "");
    lv_textarea_add_text(field, "-a12.3.4--"); CHECK(!strcmp(lv_textarea_get_text(field), "-12.34"));
    lv_textarea_set_accepted_chars(field, NULL);

    keyboard = lv_advanced_keyboard_create(lv_screen_active());
    lv_obj_set_size(keyboard, 480, 240); CHECK(lv_advanced_keyboard_set_textarea(keyboard, field));
    grid = lv_advanced_keyboard_get_keyboard(keyboard); lv_obj_update_layout(lv_screen_active());
    CHECK(button(grid, "-") && button(grid, ".") && button(grid, "0") && button(grid, "Del") && !button(grid, LV_SYMBOL_BACKSPACE));
    lv_textarea_set_cursor_pos(field, LV_TEXTAREA_CURSOR_LAST);
    lv_obj_send_event(button(grid, "Del"), LV_EVENT_CLICKED, NULL);
    CHECK(!strcmp(lv_textarea_get_text(field), "-12.3"));
    CHECK(lv_advanced_keyboard_set_textarea_numeric_value(field, -15.5));
    lv_textarea_set_cursor_pos(field, LV_TEXTAREA_CURSOR_LAST);
    lv_obj_send_event(button(grid, "-"), LV_EVENT_CLICKED, NULL);
    CHECK(!strcmp(lv_textarea_get_text(field), "15.5"));
    lv_obj_send_event(button(grid, "-"), LV_EVENT_CLICKED, NULL);
    CHECK(!strcmp(lv_textarea_get_text(field), "-15.5"));
    config.integer = true; CHECK(lv_advanced_keyboard_configure_textarea_numeric(field, &config, 0));
    lv_obj_update_layout(lv_screen_active()); CHECK(button(grid, "-") && !button(grid, ".") && button(grid, "Del"));
    second = lv_textarea_create(lv_screen_active()); config.minimum = 0;
    CHECK(lv_advanced_keyboard_configure_textarea_numeric(second, &config, 0));
    CHECK(lv_advanced_keyboard_bind_textarea(keyboard, second));
    lv_textarea_set_text(field, "25"); lv_obj_send_event(second, LV_EVENT_CLICKED, NULL);
    CHECK(value(field) == 25 && lv_advanced_keyboard_get_textarea(keyboard) == second);
    lv_obj_update_layout(lv_screen_active()); CHECK(!button(grid, "-") && !button(grid, ".") && button(grid, "Del"));
    lv_textarea_set_text(second, "999"); lv_advanced_keyboard_close(keyboard);
    CHECK(value(second) == 0 && !strcmp(lv_textarea_get_text(second), "0") && lv_obj_is_hidden(keyboard));
    config.integer = false;
    CHECK(lv_advanced_keyboard_configure_textarea_numeric(second, &config, 12.5));
    CHECK(lv_advanced_keyboard_set_textarea(keyboard, second)); lv_obj_update_layout(lv_screen_active());
    CHECK(!button(grid, "-") && button(grid, ".") && button(grid, "Del") && !button(grid, LV_SYMBOL_BACKSPACE));
    lv_textarea_set_cursor_pos(second, LV_TEXTAREA_CURSOR_LAST);
    lv_obj_send_event(button(grid, "Del"), LV_EVENT_CLICKED, NULL);
    CHECK(!strcmp(lv_textarea_get_text(second), "12."));
    lv_obj_delete(second); lv_obj_delete(keyboard);

    config.integer = false; config.minimum = -DBL_MAX; config.maximum = DBL_MAX;
    CHECK(lv_advanced_keyboard_configure_textarea_numeric(field, &config, DBL_MIN));
    CHECK(!strchr(lv_textarea_get_text(field), 'e') && !strchr(lv_textarea_get_text(field), 'E'));
    CHECK(lv_advanced_keyboard_commit_textarea_numeric(field) && value(field) == DBL_MIN);
    CHECK(lv_advanced_keyboard_set_textarea_numeric_value(field, nextafter(0.0, 1.0)));
    CHECK(lv_advanced_keyboard_commit_textarea_numeric(field) && value(field) == nextafter(0.0, 1.0));
    CHECK(lv_advanced_keyboard_set_textarea_numeric_value(field, DBL_MAX));
    CHECK(lv_advanced_keyboard_commit_textarea_numeric(field) && value(field) == DBL_MAX);
    CHECK(lv_advanced_keyboard_set_textarea_numeric_value(field, 0.1));
    CHECK(!strcmp(lv_textarea_get_text(field), "0.1") && lv_advanced_keyboard_commit_textarea_numeric(field) && value(field) == 0.1);
    CHECK(lv_advanced_keyboard_set_textarea_numeric_value(field, -0.1));
    CHECK(!strcmp(lv_textarea_get_text(field), "-0.1") && lv_advanced_keyboard_commit_textarea_numeric(field) && value(field) == -0.1);
    CHECK(!lv_advanced_keyboard_set_textarea_numeric_value(field, INFINITY));
    /* Decimal parsing never changes the process locale and still accepts '.'. */
    if(setlocale(LC_NUMERIC, "German_Germany.1252") || setlocale(LC_NUMERIC, "de_DE.UTF-8")) {
        CHECK(lv_advanced_keyboard_set_textarea_numeric_value(field, 12.5));
        CHECK(!strcmp(lv_textarea_get_text(field), "12.5"));
        CHECK(lv_advanced_keyboard_commit_textarea_numeric(field) && value(field) == 12.5);
        CHECK(lv_advanced_keyboard_parse_numeric_value("-0.125", &parsed) && parsed == -0.125);
        CHECK(!lv_advanced_keyboard_parse_numeric_value("12,5", &parsed));
        CHECK(lv_advanced_keyboard_format_numeric_value(nextafter(0.0, 1.0), decimal, sizeof decimal));
        CHECK(lv_advanced_keyboard_parse_numeric_value(decimal, &parsed) && parsed == nextafter(0.0, 1.0));
    }
    setlocale(LC_NUMERIC, "C");
    CHECK(lv_advanced_keyboard_set_textarea_input_mode(field, LV_ADVANCED_KEYBOARD_INPUT_NUMERIC));
    CHECK(!lv_advanced_keyboard_get_textarea_numeric_config(field, &read));
    lv_textarea_set_text(field, "-12.3.4"); CHECK(!strcmp(lv_textarea_get_text(field), "12.34"));
    lv_advanced_keyboard_normalize_input(LV_ADVANCED_KEYBOARD_INPUT_INTEGER, "-12.3--", normalized, sizeof normalized);
    CHECK(!strcmp(normalized, "-123"));

    config.integer = true; config.minimum = 0; config.maximum = 100;
    CHECK(lv_advanced_keyboard_configure_textarea_numeric(field, &config, 0));
    lv_textarea_set_text(field, "23"); lv_obj_add_event_cb(field, delete_on_change, LV_EVENT_VALUE_CHANGED, NULL);
    CHECK(!lv_advanced_keyboard_commit_textarea_numeric(field)); /* callback deletion is safe */
    field = lv_textarea_create(lv_screen_active()); CHECK(lv_advanced_keyboard_set_textarea_input_mode(field, LV_ADVANCED_KEYBOARD_INPUT_ALPHANUMERIC));
    lv_obj_delete(field); lv_display_delete(display); lv_deinit();
    puts("Numeric integer/float restrictions, commit ranges, layouts, switching and lifetimes passed");
    return 0;
}
