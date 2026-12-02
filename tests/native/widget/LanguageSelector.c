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
        if (lv_obj_is_visible(child) && lv_obj_has_class(child, &lv_button_class) && lv_obj_get_child_count(child) &&
            lv_obj_has_class(lv_obj_get_child(child, 0), &lv_label_class) &&
            strcmp(lv_label_get_text(lv_obj_get_child(child, 0)), caption) == 0) return child;
        found = find_button(child, caption);
        if (found) return found;
    }
    return NULL;
}

static lv_obj_t* space_button(lv_obj_t* grid)
{
    static const char* captions[] = {"space", "espacio", "espace", "Leerzeichen", "spazio", "espa\303\247o", "\316\272\316\265\316\275\317\214"};
    size_t index;
    for (index = 0; index < sizeof(captions) / sizeof(captions[0]); ++index) {
        char normalized[64];
        lv_obj_t* button = find_button(grid, captions[index]);
        if (button) return button;
        lv_advanced_keyboard_normalize_input(LV_ADVANCED_KEYBOARD_INPUT_UPPERCASE, captions[index], normalized, sizeof(normalized));
        button = find_button(grid, normalized); if (button) return button;
        lv_advanced_keyboard_normalize_input(LV_ADVANCED_KEYBOARD_INPUT_LOWERCASE, captions[index], normalized, sizeof(normalized));
        button = find_button(grid, normalized); if (button) return button;
    }
    return NULL;
}

static int grid_geometry(lv_obj_t* keyboard, bool numeric, bool constrained)
{
    lv_obj_t* grid = lv_advanced_keyboard_get_keyboard(keyboard);
    lv_obj_t* language = lv_advanced_keyboard_get_language_button(keyboard);
    lv_obj_t* neighbor;
    lv_area_t lang_area, neighbor_area, grid_area;
    uint32_t index, other_index, visible = 0;
    lv_obj_update_layout(lv_screen_active());
    neighbor = numeric ? find_button(grid, ".") : space_button(grid);
    CHECK(grid && language && neighbor);
    CHECK(lv_obj_is_visible(language) == !numeric);
    CHECK(lv_obj_get_parent(language) == grid);
    CHECK(lv_obj_has_class(language, &lv_button_class) && !strlen(lv_label_get_text(lv_obj_get_child(language, 0))));
    CHECK(!lv_obj_is_click_focusable(language) && !lv_obj_get_group(language));
    CHECK(lv_obj_get_child_count(keyboard) == 2);
    CHECK(find_button(lv_obj_get_child(keyboard, 0), "Lang") == NULL);
    lv_obj_update_layout(lv_screen_active());
    lv_obj_get_coords(language, &lang_area); lv_obj_get_coords(neighbor, &neighbor_area); lv_obj_get_coords(grid, &grid_area);
    if (!numeric) {
        CHECK(lv_area_get_width(&lang_area) == lv_area_get_height(&lang_area));
        CHECK(lang_area.x2 + 5 == neighbor_area.x1);
        if (!constrained) CHECK(lang_area.y1 == neighbor_area.y1 && lang_area.y2 == neighbor_area.y2);
        else {
            int32_t center_delta = lang_area.y1 + lang_area.y2 - neighbor_area.y1 - neighbor_area.y2;
            CHECK(center_delta >= -1 && center_delta <= 1 && lang_area.y1 >= neighbor_area.y1 && lang_area.y2 <= neighbor_area.y2);
        }
        CHECK(lv_color_eq(lv_obj_get_style_bg_color(language, LV_PART_MAIN), lv_obj_get_style_bg_color(neighbor, LV_PART_MAIN)));
        CHECK(lv_color_eq(lv_obj_get_style_text_color(language, LV_PART_MAIN), lv_obj_get_style_text_color(neighbor, LV_PART_MAIN)));
        CHECK(lv_obj_get_style_radius(language, LV_PART_MAIN) == lv_obj_get_style_radius(neighbor, LV_PART_MAIN));
        CHECK(lv_obj_get_style_text_font(language, LV_PART_MAIN) == lv_obj_get_style_text_font(neighbor, LV_PART_MAIN));
    }
    for (index = 0; index < lv_obj_get_child_count(grid); ++index) {
        lv_obj_t* key = lv_obj_get_child(grid, index);
        lv_area_t area;
        if (!lv_obj_is_visible(key)) continue;
        ++visible; lv_obj_get_coords(key, &area);
        CHECK(area.x1 >= grid_area.x1 && area.x2 <= grid_area.x2 && area.y1 >= grid_area.y1 && area.y2 <= grid_area.y2);
        if (!numeric && !constrained && key != neighbor) CHECK(lv_obj_get_width(neighbor) > lv_obj_get_width(key));
        for (other_index = index + 1; other_index < lv_obj_get_child_count(grid); ++other_index) {
            lv_obj_t* other = lv_obj_get_child(grid, other_index);
            lv_area_t other_area;
            if (!lv_obj_is_visible(other)) continue;
            lv_obj_get_coords(other, &other_area);
            CHECK(area.x2 < other_area.x1 || other_area.x2 < area.x1 || area.y2 < other_area.y1 || other_area.y2 < area.y1);
        }
    }
    if (numeric) {
        static const char* bottom_captions[] = {".", "0", LV_SYMBOL_BACKSPACE};
        CHECK(visible == 12 && !space_button(grid) && find_button(grid, LV_SYMBOL_BACKSPACE));
        for (index = 0; index < 10; ++index) { char digit[2] = {(char)('0' + index), 0}; CHECK(find_button(grid, digit)); }
        for (index = 0; index < 3; ++index) {
            char digit[2] = {(char)('1' + index), 0};
            lv_obj_t* top = find_button(grid, digit);
            lv_obj_t* bottom = find_button(grid, bottom_captions[index]);
            CHECK(top && bottom && lv_obj_get_x(top) == lv_obj_get_x(bottom) && lv_obj_get_width(top) == lv_obj_get_width(bottom));
        }
    }
    return 0;
}

static int all_layouts(lv_display_t* display, lv_obj_t* keyboard, lv_obj_t* field)
{
    lv_advanced_keyboard_language_profile_t profiles[16] = {{0}};
    size_t language_index, mode_index, width_index;
    uint32_t bar_count = lv_obj_get_child_count(lv_obj_get_child(keyboard, 0));
    lv_obj_t* language;
    CHECK(lv_advanced_keyboard_language_count() <= 16);
    for (language_index = 0; language_index < lv_advanced_keyboard_language_count(); ++language_index)
        profiles[language_index].language = lv_advanced_keyboard_language_id(language_index);
    CHECK(lv_advanced_keyboard_set_language_profiles(keyboard, profiles, lv_advanced_keyboard_language_count(), "en-US"));
    language = lv_advanced_keyboard_get_language_button(keyboard);
    for (width_index = 0; width_index < 2; ++width_index) {
        int32_t width = width_index ? 640 : 320;
        lv_display_set_resolution(display, width, width_index ? 480 : 240);
        lv_obj_set_size(keyboard, width, width_index ? 240 : 160); lv_obj_align(keyboard, LV_ALIGN_BOTTOM_MID, 0, 0);
        for (language_index = 0; language_index < lv_advanced_keyboard_language_count(); ++language_index) {
            CHECK(lv_advanced_keyboard_set_language(keyboard, profiles[language_index].language));
            for (mode_index = LV_ADVANCED_KEYBOARD_INPUT_ALPHANUMERIC; mode_index <= LV_ADVANCED_KEYBOARD_INPUT_NUMERIC; ++mode_index) {
                CHECK(lv_advanced_keyboard_set_textarea_input_mode(field, (lv_advanced_keyboard_input_mode_t)mode_index));
                lv_textarea_set_text(field, "123"); lv_textarea_set_cursor_pos(field, 2);
                CHECK(lv_advanced_keyboard_get_language_button(keyboard) == language);
                CHECK(grid_geometry(keyboard, mode_index == LV_ADVANCED_KEYBOARD_INPUT_NUMERIC, false) == 0);
                CHECK(lv_obj_get_child_count(lv_obj_get_child(keyboard, 0)) == bar_count);
                if (mode_index == LV_ADVANCED_KEYBOARD_INPUT_ALPHANUMERIC) {
                    lv_obj_t* symbols = find_button(lv_advanced_keyboard_get_keyboard(keyboard), "#@!");
                    CHECK(symbols); lv_obj_send_event(symbols, LV_EVENT_CLICKED, NULL);
                    CHECK(grid_geometry(keyboard, false, false) == 0);
                    symbols = find_button(lv_advanced_keyboard_get_keyboard(keyboard), "=\\<");
                    CHECK(symbols); lv_obj_send_event(symbols, LV_EVENT_CLICKED, NULL);
                    CHECK(grid_geometry(keyboard, false, false) == 0);
                }
                CHECK(lv_advanced_keyboard_get_textarea(keyboard) == field && !strcmp(lv_textarea_get_text(field), "123") && lv_textarea_get_cursor_pos(field) == 2);
            }
        }
    }
    /* An intentionally tall/narrow custom size must retain square bounds and
     * positive neighboring targets rather than consuming all of Space. */
    lv_display_set_resolution(display, 160, 640);
    lv_obj_set_size(keyboard, 160, 560); lv_obj_align(keyboard, LV_ALIGN_BOTTOM_MID, 0, 0);
    CHECK(lv_advanced_keyboard_set_language(keyboard, "en-US"));
    CHECK(lv_advanced_keyboard_set_textarea_input_mode(field, LV_ADVANCED_KEYBOARD_INPUT_ALPHANUMERIC));
    CHECK(grid_geometry(keyboard, false, true) == 0);
    CHECK(lv_obj_get_width(space_button(lv_advanced_keyboard_get_keyboard(keyboard))) >= 28);
    CHECK(lv_advanced_keyboard_set_textarea_input_mode(field, LV_ADVANCED_KEYBOARD_INPUT_NUMERIC));
    CHECK(grid_geometry(keyboard, true, true) == 0);
    CHECK(lv_advanced_keyboard_set_textarea_input_mode(field, LV_ADVANCED_KEYBOARD_INPUT_ALPHANUMERIC));
    return 0;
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
    uint32_t single_grid_children;
    int32_t single_space_width, suggestion_width;
    lv_init(); display = lv_display_create(320, 240); CHECK(display);
    field = lv_textarea_create(lv_screen_active());
    keyboard = lv_advanced_keyboard_create(lv_screen_active());
    CHECK(field && keyboard && lv_advanced_keyboard_set_textarea(keyboard, field));
    lv_obj_set_size(keyboard, 320, 160); lv_obj_align(keyboard, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_update_layout(lv_screen_active());
    single_space_width = lv_obj_get_width(space_button(lv_advanced_keyboard_get_keyboard(keyboard)));
    single_grid_children = lv_obj_get_child_count(lv_advanced_keyboard_get_keyboard(keyboard));
    suggestion_width = lv_obj_get_width(lv_obj_get_child(lv_obj_get_child(keyboard, 0), 0));
    lv_textarea_set_text(field, "keep this"); lv_textarea_set_cursor_pos(field, 2);
    overlays = lv_obj_get_child_count(lv_layer_top());
    CHECK(lv_advanced_keyboard_set_language_profiles(keyboard, profiles, 2, "en-US"));
    CHECK(lv_advanced_keyboard_get_language_profile_count(keyboard) == 2);
    CHECK(lv_advanced_keyboard_get_predictor(keyboard) == NULL);
    CHECK(lv_obj_get_child_count(lv_advanced_keyboard_get_keyboard(keyboard)) == single_grid_children + 1);
    CHECK(lv_obj_get_width(lv_obj_get_child(lv_obj_get_child(keyboard, 0), 0)) == suggestion_width);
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
    {
        lv_obj_t* globe = lv_advanced_keyboard_get_language_button(keyboard);
        lv_obj_t* numeric_field;
        lv_obj_send_event(globe, LV_EVENT_CLICKED, NULL);
        CHECK(find_button(lv_layer_top(), "Arabic"));
        CHECK(lv_advanced_keyboard_set_textarea_input_mode(field, LV_ADVANCED_KEYBOARD_INPUT_NUMERIC));
        CHECK(lv_obj_get_child_count(lv_layer_top()) == overlays && !lv_obj_is_visible(globe));
        lv_obj_send_event(globe, LV_EVENT_CLICKED, NULL);
        CHECK(lv_obj_get_child_count(lv_layer_top()) == overlays);
        CHECK(lv_advanced_keyboard_set_textarea_input_mode(field, LV_ADVANCED_KEYBOARD_INPUT_ALPHANUMERIC));
        CHECK(lv_advanced_keyboard_get_language_button(keyboard) == globe && lv_obj_is_visible(globe));
        numeric_field = lv_textarea_create(lv_screen_active()); CHECK(numeric_field);
        CHECK(lv_advanced_keyboard_set_textarea_input_mode(numeric_field, LV_ADVANCED_KEYBOARD_INPUT_NUMERIC));
        lv_obj_send_event(globe, LV_EVENT_CLICKED, NULL);
        CHECK(find_button(lv_layer_top(), "Arabic"));
        CHECK(lv_advanced_keyboard_set_textarea(keyboard, numeric_field));
        CHECK(lv_obj_get_child_count(lv_layer_top()) == overlays && !lv_obj_is_visible(globe));
        CHECK(lv_advanced_keyboard_set_textarea(keyboard, field));
        CHECK(lv_advanced_keyboard_get_language_button(keyboard) == globe && lv_obj_is_visible(globe));
        lv_obj_delete(numeric_field);
    }
    CHECK(all_layouts(display, keyboard, field) == 0);
    lv_display_set_resolution(display, 320, 240);
    lv_obj_set_size(keyboard, 320, 160); lv_obj_align(keyboard, LV_ALIGN_BOTTOM_MID, 0, 0);
    CHECK(lv_advanced_keyboard_set_language_profiles(keyboard, profiles, 1, "en-US"));
    CHECK(lv_advanced_keyboard_get_language_button(keyboard) == NULL);
    lv_obj_update_layout(lv_screen_active());
    CHECK(lv_obj_get_child_count(lv_advanced_keyboard_get_keyboard(keyboard)) == single_grid_children);
    CHECK(lv_obj_get_width(space_button(lv_advanced_keyboard_get_keyboard(keyboard))) == single_space_width);
    CHECK(lv_advanced_keyboard_set_language_profiles(keyboard, profiles, 2, "en-US"));
    lv_obj_send_event(lv_advanced_keyboard_get_language_button(keyboard), LV_EVENT_CLICKED, NULL);
    CHECK(find_button(lv_layer_top(), "Arabic"));
    lv_obj_delete(field); lv_tick_inc(100); lv_timer_handler();
    CHECK(lv_obj_get_child_count(lv_layer_top()) == overlays);
    lv_obj_delete(keyboard); lv_display_delete(display); lv_deinit();
    puts("Public C profiles, all language/mode/symbol bottom-row geometry at 320/640, repeated menu selection and target deletion passed");
    return 0;
}
