#include <lv_advanced_keyboard_prediction.h>
#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <new>
#include <stdexcept>
#include <string>
#include <vector>

static std::ptrdiff_t live_allocations;
static bool fail_next_allocation;
void* operator new(std::size_t bytes)
{
    if (fail_next_allocation) { fail_next_allocation = false; throw std::bad_alloc(); }
    if (auto* value = std::malloc(bytes ? bytes : 1)) { ++live_allocations; return value; }
    throw std::bad_alloc();
}
void operator delete(void* value) noexcept { if (value) --live_allocations; std::free(value); }
void operator delete(void* value, std::size_t) noexcept { ::operator delete(value); }
void* operator new[](std::size_t bytes) { return ::operator new(bytes); }
void operator delete[](void* value) noexcept { ::operator delete(value); }
void operator delete[](void* value, std::size_t) noexcept { ::operator delete(value); }
void* operator new(std::size_t bytes, const std::nothrow_t&) noexcept { try { return ::operator new(bytes); } catch (...) { return nullptr; } }
void operator delete(void* value, const std::nothrow_t&) noexcept { ::operator delete(value); }

namespace {
void Check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
void Flush(lv_display_t* display, const lv_area_t*, uint8_t*) { lv_display_flush_ready(display); }
void Advance(unsigned milliseconds) { for (unsigned index = 0; index < milliseconds; index += 10) { lv_tick_inc(10); lv_timer_handler(); } }
lv_obj_t* Button(lv_obj_t* root, const char* text)
{
    for (uint32_t index = 0; index < lv_obj_get_child_count(root); ++index) {
        auto* child = lv_obj_get_child(root, index);
        if (lv_obj_has_class(child, &lv_button_class) && lv_obj_get_child_count(child) &&
            lv_obj_has_class(lv_obj_get_child(child, 0), &lv_label_class) &&
            !std::strcmp(lv_label_get_text(lv_obj_get_child(child, 0)), text)) return child;
        if (auto* found = Button(child, text)) return found;
    }
    return nullptr;
}
void SelectMenu(lv_obj_t* keyboard, const char* name)
{
    auto* button = lv_advanced_keyboard_get_language_button(keyboard);
    Check(button != nullptr && !lv_obj_is_hidden(button), "Multiple profiles have no visible language key");
    lv_obj_send_event(button, LV_EVENT_CLICKED, nullptr);
    auto* choice = Button(lv_layer_top(), name);
    Check(choice != nullptr, "Enabled language is missing from the language menu");
    lv_obj_send_event(choice, LV_EVENT_CLICKED, nullptr);
}
void DeleteOnSelection(lv_event_t* event) { lv_obj_delete(lv_event_get_current_target_obj(event)); }
struct StyleReentry {
    lv_obj_t* keyboard;
    const lv_font_t* authored_font;
    bool armed = true, attempted = false, accepted = false;
};
void ReenterDuringStyle(lv_event_t* event)
{
    auto& state = *static_cast<StyleReentry*>(lv_event_get_user_data(event));
    if (!state.armed || lv_obj_get_style_text_font(lv_event_get_current_target_obj(event), LV_PART_MAIN) != state.authored_font) return;
    state.armed = false; state.attempted = true;
    const lv_advanced_keyboard_language_profile_t profile{"en-US", nullptr, 0, nullptr, 0, false, false};
    state.accepted = lv_advanced_keyboard_set_language_profiles(state.keyboard, &profile, 1, "en-US");
}
void Exercise(const char* french_path)
{
    std::ifstream input(french_path, std::ios::binary);
    std::vector<uint8_t> french(std::istreambuf_iterator<char>(input), {});
    Check(!french.empty(), "Cannot load the French model fixture");
    void* french_index = nullptr; size_t french_index_size = 0;
    Check(lv_advanced_keyboard_build_trie_index(french.data(), french.size(), &french_index, &french_index_size), "Cannot index the French model fixture");
    auto* screen = lv_screen_active();
    auto* field = lv_textarea_create(screen); lv_obj_set_pos(field, 8, 8); lv_obj_set_size(field, 300, 60);
    lv_textarea_set_text(field, u8"é hello"); lv_textarea_set_cursor_pos(field, 3);
    auto* keyboard = lv_advanced_keyboard_create(screen);
    Check(keyboard != nullptr && lv_advanced_keyboard_set_textarea(keyboard, field), "Cannot create a bound keyboard");
    lv_obj_set_size(keyboard, 320, 160); lv_obj_align(keyboard, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_update_layout(screen);
    const auto before_menu = lv_obj_get_child_count(lv_layer_top());
    Check(!lv_advanced_keyboard_get_language_button(keyboard), "Ordinary single-language keyboard has a Lang key");
    std::string french_name = "fr-FR";
    lv_advanced_keyboard_language_profile_t profiles[] = {
        {"en-US", nullptr, 0, nullptr, 0, true, false},
        {french_name.c_str(), french.data(), french.size(), french_index, french_index_size, false, false},
        {"ar-SA", nullptr, 0, nullptr, 0, false, true},
        {"zh-CN", nullptr, 0, nullptr, 0, false, false}
    };
    Check(lv_advanced_keyboard_set_language_profiles(keyboard, profiles, 4, "en-US"), "Cannot install multiple language profiles");
    french_name = "xx-XX"; // Metadata must not retain the caller's temporary ID string.
    Check(lv_advanced_keyboard_get_language_profile_count(keyboard) == 4 &&
        !std::strcmp(lv_advanced_keyboard_get_language_profile_language(keyboard, 1), "fr-FR") &&
        !lv_advanced_keyboard_get_language_profile_language(keyboard, 4), "Profile metadata was not copied/canonicalized");
    profiles[1].language = "fr-FR";
    auto* original_predictor = lv_advanced_keyboard_get_predictor(keyboard);
    lv_font_t custom_font = *LV_FONT_DEFAULT;
    lv_obj_set_style_text_font(keyboard, &custom_font, LV_PART_MAIN);
    auto duplicate = profiles[0];
    lv_advanced_keyboard_language_profile_t invalid[] = {profiles[0], duplicate};
    Check(!lv_advanced_keyboard_set_language_profiles(keyboard, invalid, 2, "en-US"), "Duplicate language profiles were accepted");
    Check(!lv_advanced_keyboard_set_language_profiles(keyboard, profiles, 4, "missing"), "Unknown initial language was accepted");
    uint8_t malformed[16]{};
    auto broken_model = profiles[1]; broken_model.trie = malformed; broken_model.trie_size = sizeof malformed;
    broken_model.index = nullptr; broken_model.index_size = 0;
    lv_advanced_keyboard_language_profile_t bad_model[] = {profiles[0], broken_model};
    Check(!lv_advanced_keyboard_set_language_profiles(keyboard, bad_model, 2, "en-US"), "A malformed inactive language dictionary was accepted");
    Check(lv_advanced_keyboard_get_predictor(keyboard) == original_predictor &&
        !std::strcmp(lv_advanced_keyboard_get_language(keyboard), "en-US"), "Failed configuration mutated the active model/layout");
    StyleReentry reentry{keyboard, &custom_font};
    lv_obj_add_event_cb(lv_obj_get_child(lv_advanced_keyboard_get_keyboard(keyboard), 0),
        ReenterDuringStyle, LV_EVENT_STYLE_CHANGED, &reentry);
    const auto allocations = live_allocations;
    for (unsigned index = 0; index < 120; ++index) {
        SelectMenu(keyboard, "French");
        Check(!std::strcmp(lv_advanced_keyboard_get_language(keyboard), "fr-FR") &&
            lv_advanced_keyboard_predictor_contains_utf8(lv_advanced_keyboard_get_predictor(keyboard), "le", 2), "French layout and trie did not switch together");
        Check(lv_obj_get_style_text_font(lv_obj_get_child(lv_advanced_keyboard_get_keyboard(keyboard), 0), LV_PART_MAIN) == &custom_font &&
            lv_obj_get_style_text_font(lv_obj_get_child(lv_obj_get_child(keyboard, 0), 0), LV_PART_MAIN) == &custom_font &&
            lv_obj_get_style_text_font(lv_advanced_keyboard_get_language_button(keyboard), LV_PART_MAIN) == &custom_font,
            "Language switching lost the authored keyboard/key/suggestion font");
        Check(!Button(lv_layer_top(), "Spanish"), "Language menu contains an unsupported choice");
        SelectMenu(keyboard, "English (US)");
        Check(lv_advanced_keyboard_predictor_contains_utf8(lv_advanced_keyboard_get_predictor(keyboard), "the", 3), "Returning to English lost its trie");
        Check(lv_advanced_keyboard_get_textarea(keyboard) == field &&
            !std::strcmp(lv_textarea_get_text(field), u8"é hello") && lv_textarea_get_cursor_pos(field) == 3, "Language selection changed target/text/Unicode caret");
        Check(lv_obj_get_child_count(lv_layer_top()) == before_menu, "Language selection leaked an overlay");
    }
    Check(reentry.attempted && !reentry.accepted && lv_advanced_keyboard_get_language_profile_count(keyboard) == 4,
        "Authored-font style callbacks could replace the configuration during an unfinished language switch");
    Check(live_allocations == allocations, "Repeated switching leaked predictor or descriptor allocations");
    Check(!lv_advanced_keyboard_set_language(keyboard, "de-DE"), "An unconfigured language was selected");
    fail_next_allocation = true;
    Check(!lv_advanced_keyboard_set_language(keyboard, "fr-FR"), "An allocation-failed language switch reported success");
    Check(!std::strcmp(lv_advanced_keyboard_get_language(keyboard), "en-US") &&
        lv_advanced_keyboard_predictor_contains_utf8(lv_advanced_keyboard_get_predictor(keyboard), "the", 3), "Allocation failure lost the existing working language");
    SelectMenu(keyboard, "Arabic");
    Check(lv_advanced_keyboard_get_right_to_left(keyboard) && !lv_advanced_keyboard_get_predictor(keyboard), "Model-free RTL profile is incorrect");
    Check(lv_advanced_keyboard_set_textarea_input_mode(field, LV_ADVANCED_KEYBOARD_INPUT_NUMERIC), "Cannot choose numeric input mode");
    lv_textarea_set_text(field, "12.3"); lv_textarea_set_cursor_pos(field, 2);
    Check(lv_advanced_keyboard_get_language_button(keyboard) &&
        !lv_obj_is_visible(lv_advanced_keyboard_get_language_button(keyboard)), "Numeric mode retains a visible globe");
    Check(lv_advanced_keyboard_set_language(keyboard, "fr-FR"), "Programmatic numeric language change failed");
    Check(lv_advanced_keyboard_get_textarea_input_mode(field) == LV_ADVANCED_KEYBOARD_INPUT_NUMERIC &&
        !std::strcmp(lv_textarea_get_text(field), "12.3") && lv_textarea_get_cursor_pos(field) == 2 &&
        !lv_advanced_keyboard_get_right_to_left(keyboard), "Switching language changed numeric restrictions, text or direction");
    Check(lv_advanced_keyboard_set_textarea_input_mode(field, LV_ADVANCED_KEYBOARD_INPUT_ALPHANUMERIC), "Cannot restore unrestricted input");
    SelectMenu(keyboard, "Mandarin (Pinyin)");
    lv_obj_update_layout(screen);
    lv_area_t language_bounds{}, close_bounds{}, space_bounds{};
    lv_obj_get_coords(lv_advanced_keyboard_get_language_button(keyboard), &language_bounds);
    lv_obj_get_coords(lv_obj_get_child(lv_obj_get_child(keyboard, 0), 3), &close_bounds);
    lv_obj_get_coords(Button(lv_advanced_keyboard_get_keyboard(keyboard), "space"), &space_bounds);
    Check(language_bounds.x2 + 5 == space_bounds.x1 && language_bounds.y1 == space_bounds.y1 &&
        language_bounds.y2 == space_bounds.y2 && language_bounds.y1 > close_bounds.y2 &&
        lv_area_get_width(&language_bounds) == lv_area_get_height(&language_bounds),
        "Language globe is not a square bottom-row key beside Space in the narrow Mandarin/Pinyin layout");
    auto* lang = lv_advanced_keyboard_get_language_button(keyboard);
    lv_obj_send_event(lang, LV_EVENT_CLICKED, nullptr);
    Check(Button(lv_layer_top(), "Arabic"), "Popup was not opened before dismissal");
    lv_advanced_keyboard_close(keyboard);
    Check(lv_obj_get_child_count(lv_layer_top()) == before_menu && lv_advanced_keyboard_is_dismissed(keyboard), "Keyboard dismissal retained a language overlay");
    Check(lv_advanced_keyboard_set_textarea(keyboard, field), "Cannot reopen the keyboard");
    Check(lv_advanced_keyboard_set_language_profiles(keyboard, nullptr, 0, nullptr) &&
        !lv_advanced_keyboard_get_language_button(keyboard) && !lv_advanced_keyboard_get_predictor(keyboard), "Clearing profiles retained the selector/model");
    Check(lv_advanced_keyboard_set_language(keyboard, "de-DE") &&
        lv_obj_get_style_text_font(lv_obj_get_child(lv_advanced_keyboard_get_keyboard(keyboard), 0), LV_PART_MAIN) == &custom_font,
        "Ordinary single-language switching lost the authored font");
    profiles[1].language = "fr-FR";
    Check(lv_advanced_keyboard_set_language_profiles(keyboard, profiles + 1, 1, "fr-FR") &&
        !lv_advanced_keyboard_get_language_button(keyboard), "One language incorrectly shows a selector");
    Check(lv_advanced_keyboard_set_language_profiles(keyboard, profiles, 4, "en-US"), "Cannot restore language choices");
    lv_obj_send_event(lv_advanced_keyboard_get_language_button(keyboard), LV_EVENT_CLICKED, nullptr);
    auto* next_screen = lv_obj_create(nullptr); lv_screen_load(next_screen);
    Check(lv_obj_get_child_count(lv_layer_top()) == before_menu, "Changing screen retained the language overlay");
    lv_screen_load(screen); lv_obj_delete(next_screen);
    Check(lv_advanced_keyboard_set_textarea(keyboard, field), "Cannot restore target after screen change");
    lv_obj_add_event_cb(keyboard, DeleteOnSelection, LV_EVENT_VALUE_CHANGED, nullptr);
    SelectMenu(keyboard, "French");
    Advance(100);
    Check(lv_obj_get_child_count(lv_layer_top()) == before_menu, "Deleting the keyboard from a selection event left popup callbacks");
    lv_obj_delete(field); lv_advanced_keyboard_free_trie_index(french_index);
}
}
int main(int argc, char** argv)
{
    try {
        Check(argc == 2, "Expected the French trie fixture path");
        lv_init(); auto* display = lv_display_create(320, 240);
        std::vector<uint32_t> pixels(320 * 20);
        lv_display_set_buffers(display, pixels.data(), nullptr, static_cast<uint32_t>(pixels.size() * sizeof(uint32_t)), LV_DISPLAY_RENDER_MODE_PARTIAL);
        lv_display_set_flush_cb(display, Flush);
        Exercise(argv[1]); lv_display_delete(display); lv_deinit();
        std::cout << "Repeated profile/menu switching, model ownership, focus/caret, RTL, numeric and deletion safety passed\n";
        return 0;
    }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
