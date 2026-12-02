#include <lv_advanced_keyboard.h>
#include <stdio.h>
#include <string.h>

#define CHECK(value) do { if (!(value)) { fprintf(stderr, "Language selector C test line %d: %s\n", __LINE__, #value); return 1; } } while (0)

static lv_obj_t* find_button(lv_obj_t* root, const char* caption)
{
    uint32_t index;
    for (index = 0; index < lv_obj_get_child_count(root); ++index) {
        lv_obj_t* child = lv_obj_get_child(root, index);
        lv_obj_t* found;
        if (lv_obj_has_class(child, &lv_button_class) && lv_obj_get_child_count(child) &&
            lv_obj_has_class(lv_obj_get_child(child, 0), &lv_label_class) &&
            strcmp(lv_label_get_text(lv_obj_get_child(child, 0)), caption) == 0) return child;
        found = find_button(child, caption);
        if (found) return found;
    }
    return NULL;
}

int main(void)
{
    static const lv_advanced_keyboard_language_profile_t profiles[] = {
        {"en-US", NULL, 0, NULL, 0, false, false},
        {"ar-SA", NULL, 0, NULL, 0, false, true}
    };
    unsigned cycle;
    lv_display_t* display;
    lv_obj_t* field;
    lv_obj_t* keyboard;
    lv_obj_t* row;
    uint32_t overlays;
    lv_init(); display = lv_display_create(320, 240); CHECK(display);
    field = lv_textarea_create(lv_screen_active());
    keyboard = lv_advanced_keyboard_create(lv_screen_active());
    CHECK(field && keyboard && lv_advanced_keyboard_set_textarea(keyboard, field));
    lv_obj_set_size(keyboard, 320, 160); lv_obj_align(keyboard, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_textarea_set_text(field, "keep this"); lv_textarea_set_cursor_pos(field, 2);
    overlays = lv_obj_get_child_count(lv_layer_top());
    CHECK(lv_advanced_keyboard_set_language_profiles(keyboard, profiles, 2, "en-US"));
    CHECK(lv_advanced_keyboard_get_language_profile_count(keyboard) == 2);
    CHECK(lv_advanced_keyboard_get_predictor(keyboard) == NULL);
    for (cycle = 0; cycle < 40; ++cycle) {
        CHECK(lv_advanced_keyboard_get_language_button(keyboard));
        lv_obj_send_event(lv_advanced_keyboard_get_language_button(keyboard), LV_EVENT_CLICKED, NULL);
        row = find_button(lv_layer_top(), "Arabic"); CHECK(row);
        lv_obj_send_event(row, LV_EVENT_CLICKED, NULL);
        CHECK(strcmp(lv_advanced_keyboard_get_language(keyboard), "ar-SA") == 0);
        CHECK(lv_advanced_keyboard_get_right_to_left(keyboard));
        CHECK(lv_advanced_keyboard_set_language(keyboard, "en-US"));
        CHECK(!lv_advanced_keyboard_get_right_to_left(keyboard));
        CHECK(strcmp(lv_textarea_get_text(field), "keep this") == 0 && lv_textarea_get_cursor_pos(field) == 2);
        CHECK(lv_advanced_keyboard_get_textarea(keyboard) == field);
        CHECK(lv_obj_get_child_count(lv_layer_top()) == overlays);
    }
    CHECK(lv_advanced_keyboard_set_language_profiles(keyboard, profiles, 1, "en-US"));
    CHECK(lv_advanced_keyboard_get_language_button(keyboard) == NULL);
    CHECK(lv_advanced_keyboard_set_language_profiles(keyboard, profiles, 2, "en-US"));
    lv_obj_send_event(lv_advanced_keyboard_get_language_button(keyboard), LV_EVENT_CLICKED, NULL);
    CHECK(find_button(lv_layer_top(), "Arabic"));
    lv_obj_delete(field); lv_tick_inc(100); lv_timer_handler();
    CHECK(lv_obj_get_child_count(lv_layer_top()) == overlays);
    lv_obj_delete(keyboard); lv_display_delete(display); lv_deinit();
    puts("Public C model-free language profiles, repeated menu selection and target deletion passed");
    return 0;
}
