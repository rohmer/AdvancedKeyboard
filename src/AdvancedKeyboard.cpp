#include "lv_advanced_keyboard.h"
#include "lv_advanced_keyboard_prediction.h"
#include "espos_keyboard/AdvancedTypingView.h"
#include "espos_keyboard/Keyboard.h"
#include "SuggestionText.h"
#include "Utf8Fold.h"
#include "KeyboardVisibility.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <cmath>
#include <new>
#include <memory>
#include <vector>

extern "C" { LV_FONT_DECLARE(espos_keyboard_font) }
namespace {
struct Visibility;
struct Viewport {
    Visibility* owner = nullptr;
    Viewport* next = nullptr;
    lv_obj_t* object = nullptr;
    lv_point_t scroll{};
    int32_t height = 0;
};
struct Visibility {
    unsigned references = 1;
    Visibility* next = nullptr;
    lv_obj_t* root = nullptr;
    lv_obj_t* anchor = nullptr;
    lv_obj_t* common = nullptr;
    Viewport* viewports = nullptr;
    lv_point_t anchor_scroll{};
    bool floating = false, local_x = false, local_y = false;
    lv_style_value_t translate_x{}, translate_y{};
};
Visibility* visible_views = nullptr;
bool InTree(lv_obj_t* object) { return object && lv_obj_is_in_widget_tree(object); }
void ViewportEvent(lv_event_t* event)
{
    auto* viewport = static_cast<Viewport*>(lv_event_get_user_data(event));
    if (lv_event_get_code(event) == LV_EVENT_DELETE) viewport->object = nullptr;
    else if (lv_event_get_code(event) == LV_EVENT_GET_SELF_SIZE) {
        auto* size = static_cast<lv_point_t*>(lv_event_get_param(event));
        size->y = (std::max)(size->y, viewport->height);
    }
}
void AnchorEvent(lv_event_t* event)
{
    static_cast<Visibility*>(lv_event_get_user_data(event))->anchor = nullptr;
}
void ReleaseView(Visibility* view)
{
    if (!view || --view->references) return;
    for (auto* viewport = view->viewports; viewport; viewport = viewport->next)
        if (InTree(viewport->object)) lv_obj_remove_event_cb_with_user_data(viewport->object, ViewportEvent, viewport);
    if (InTree(view->anchor)) {
        auto* anchor = view->anchor;
        lv_obj_remove_event_cb_with_user_data(anchor, AnchorEvent, view);
        if (view->local_x) lv_obj_set_local_style_prop(anchor, LV_STYLE_TRANSLATE_X, view->translate_x, LV_PART_MAIN);
        else lv_obj_remove_local_style_prop(anchor, LV_STYLE_TRANSLATE_X, LV_PART_MAIN);
        if (InTree(anchor)) {
            if (view->local_y) lv_obj_set_local_style_prop(anchor, LV_STYLE_TRANSLATE_Y, view->translate_y, LV_PART_MAIN);
            else lv_obj_remove_local_style_prop(anchor, LV_STYLE_TRANSLATE_Y, LV_PART_MAIN);
        }
        if (InTree(anchor)) lv_obj_set_floating(anchor, view->floating);
    }
    for (auto* viewport = view->viewports; viewport; viewport = viewport->next) {
        auto* object = viewport->object;
        if (InTree(object)) lv_obj_scroll_by(object, lv_obj_get_scroll_x(object) - viewport->scroll.x,
            lv_obj_get_scroll_y(object) - viewport->scroll.y, LV_ANIM_OFF);
    }
    auto** link = &visible_views;
    while (*link && *link != view) link = &(*link)->next;
    if (*link) *link = view->next;
    while (view->viewports) { auto* item = view->viewports; view->viewports = item->next; delete item; }
    delete view;
}
struct ViewGuard {
    Visibility* view;
    explicit ViewGuard(Visibility* value) : view(value) { ++view->references; }
    ~ViewGuard() { ReleaseView(view); }
};
bool Within(lv_obj_t* object, lv_obj_t* ancestor)
{
    for (; object; object = lv_obj_get_parent(object)) if (object == ancestor) return true;
    return false;
}
void Reveal(Visibility& view, lv_obj_t* field)
{
    ViewGuard guard(&view);
    if (!InTree(view.root) || !InTree(field)) return;
    lv_obj_update_layout(view.root);
    if (!view.root || !InTree(field)) return;
    // Focus scrolling uses the full page; cancel it before reserving the
    // keyboard's smaller viewport. It must not animate over this correction.
    for (auto* parent = lv_obj_get_parent(field); parent;) {
        auto* next = lv_obj_get_parent(parent);
        lv_obj_stop_scroll_anim(parent);
        if (!view.root || !InTree(field) || (next && !InTree(next))) return;
        parent = next;
    }
    if (!view.common) {
        auto* common = lv_obj_get_parent(field);
        while (common && !Within(view.root, common)) common = lv_obj_get_parent(common);
        if (!common || common == view.root) return;
        view.common = common;
        auto* anchor = view.root;
        while (lv_obj_get_parent(anchor) != common) anchor = lv_obj_get_parent(anchor);
        view.anchor = anchor;
        view.floating = lv_obj_is_floating(anchor);
        view.anchor_scroll = {lv_obj_get_scroll_x(common), lv_obj_get_scroll_y(common)};
        view.local_x = lv_obj_get_local_style_prop(anchor, LV_STYLE_TRANSLATE_X, &view.translate_x, LV_PART_MAIN) == LV_STYLE_RES_FOUND;
        view.local_y = lv_obj_get_local_style_prop(anchor, LV_STYLE_TRANSLATE_Y, &view.translate_y, LV_PART_MAIN) == LV_STYLE_RES_FOUND;
        if (!lv_obj_add_event_cb(anchor, AnchorEvent, LV_EVENT_DELETE, &view)) { view.anchor = nullptr; return; }
        lv_area_t before{}; lv_obj_get_coords(anchor, &before);
        lv_obj_set_floating(anchor, true);
        lv_obj_update_layout(anchor);
        if (!view.root || !InTree(view.anchor) || !InTree(field)) return;
        lv_area_t after{}; lv_obj_get_coords(anchor, &after);
        auto tx = lv_obj_get_style_translate_x(anchor, LV_PART_MAIN);
        auto ty = lv_obj_get_style_translate_y(anchor, LV_PART_MAIN);
        if (LV_COORD_IS_PCT(tx)) tx = lv_obj_get_width(anchor) * LV_COORD_GET_PCT(tx) / 100;
        if (LV_COORD_IS_PCT(ty)) ty = lv_obj_get_height(anchor) * LV_COORD_GET_PCT(ty) / 100;
        lv_obj_set_style_translate_x(anchor, tx + before.x1 - after.x1, LV_PART_MAIN);
        lv_obj_set_style_translate_y(anchor, ty + before.y1 - after.y1, LV_PART_MAIN);
        lv_obj_update_layout(anchor);
        if (!view.root || !InTree(field)) return;
        Viewport** tail = &view.viewports;
        for (auto* parent = lv_obj_get_parent(field); parent; parent = lv_obj_get_parent(parent)) {
            if (parent == common || (lv_obj_is_scrollable(parent) && (lv_obj_get_scroll_dir(parent) & LV_DIR_VER))) {
                const auto bottom = lv_obj_get_scroll_bottom(parent);
                if (!view.root || !InTree(field) || !InTree(parent)) return;
                const auto content = lv_obj_get_content_height(parent);
                const auto scroll = lv_obj_get_scroll_y(parent);
                if (!view.root || !InTree(field) || !InTree(parent)) return;
                auto* viewport = new(std::nothrow) Viewport;
                if (!viewport) return;
                viewport->owner = &view; viewport->object = parent;
                viewport->scroll = {lv_obj_get_scroll_x(parent), scroll};
                viewport->height = content + (std::max)(int32_t{0}, scroll + bottom) + lv_obj_get_height(view.root) + 8;
                if (!lv_obj_add_event_cb(parent, ViewportEvent, LV_EVENT_ALL, viewport)) { delete viewport; return; }
                *tail = viewport; tail = &viewport->next;
            }
            if (parent == common) break;
        }
    }
    // A second pass handles a nested form whose viewport itself started below
    // the keyboard and was moved into view by its outer container.
    for (unsigned pass = 0; pass < 2; ++pass) for (auto* viewport = view.viewports; viewport; viewport = viewport->next) {
        auto* parent = viewport->object;
        if (!view.root || !InTree(field) || !InTree(parent)) return;
        lv_obj_update_layout(parent);
        if (!view.root || !InTree(field) || !InTree(parent)) return;
        lv_area_t visible{}, bounds{}, keyboard{};
        lv_obj_get_content_coords(parent, &visible);
        lv_obj_get_coords(field, &bounds); lv_obj_get_coords(view.root, &keyboard);
        for (auto* clip = lv_obj_get_parent(parent); clip; clip = lv_obj_get_parent(clip)) {
            if (!lv_obj_is_overflow_visible(clip)) {
                lv_area_t area{}; lv_obj_get_content_coords(clip, &area);
                visible.y1 = (std::max)(visible.y1, area.y1); visible.y2 = (std::min)(visible.y2, area.y2);
            }
        }
        visible.y1 = (std::max)(visible.y1, int32_t{0});
        visible.y2 = (std::min)(visible.y2, lv_display_get_vertical_resolution(lv_obj_get_display(parent)) - 1);
        if (bounds.x1 <= keyboard.x2 && bounds.x2 >= keyboard.x1) visible.y2 = (std::min)(visible.y2, keyboard.y1 - 9);
        if (visible.y2 < visible.y1) continue;
        const auto height = bounds.y2 - bounds.y1 + 1;
        int32_t dy = 0;
        if (height > visible.y2 - visible.y1 + 1 || bounds.y1 < visible.y1) dy = visible.y1 - bounds.y1;
        else if (bounds.y2 > visible.y2) dy = visible.y2 - bounds.y2;
        if (dy) lv_obj_scroll_by_bounded(parent, 0, dy, LV_ANIM_OFF);
        if (!view.root) return;
    }
}
struct SpellField;
struct State {
    uint64_t instance = 0;
    lv_obj_t* root = nullptr;
    lv_obj_t* target = nullptr;
    lv_timer_t* focus_timer = nullptr;
    Visibility* visibility = nullptr;
    std::vector<lv_obj_t*> fields;
    std::vector<SpellField*> spelling;
    std::vector<lv_advanced_keyboard_language_profile_t> languages;
    size_t active_language = SIZE_MAX;
    lv_obj_t* language_menu = nullptr;
    lv_obj_t* language_status = nullptr;
    lv_obj_t* language_screen = nullptr;
    lv_timer_t* language_timer = nullptr;
    bool changing_language = false;
    bool hide_on_defocus = false;
    bool dismissed = false;
    bool target_focused = false;
    bool keyboard_focused = false;
    lv_advanced_keyboard_predictor_t* predictor = nullptr;
    lv_advanced_keyboard_predictor_t* owned_predictor = nullptr;
    bool autocorrect = true;
    bool spellcheck = false;
    double autocorrect_threshold = 0.9;
    lv_color_t background = lv_color_white();
    lv_color_t foreground = lv_color_black();
    int32_t radius = 6;
    lv_advanced_keyboard_lookup_t lookup = nullptr;
    void* context = nullptr;
    const lv_font_t* styled_font = nullptr;
    lv_color_t styled_background{};
    lv_color_t styled_foreground{};
    int32_t styled_radius = -1;
};
uint64_t next_state = 0;
void FieldEvent(lv_event_t* event);
void ClearSpelling(State& state, lv_obj_t* field = nullptr);
void AttachSpelling(State& state, lv_obj_t* field);
void InvalidateSpelling(State& state);
void CloseLanguageMenu(State& state);
void OpenLanguageMenu(void* context);
void RestoreView(State& state)
{
    auto* view = state.visibility;
    state.visibility = nullptr;
    if (view) { view->root = nullptr; ReleaseView(view); }
}
void Destroy(lv_event_t* event)
{
    auto* state = static_cast<State*>(lv_event_get_user_data(event));
    CloseLanguageMenu(*state);
    if (state->visibility && state->visibility->anchor == state->root) state->visibility->anchor = nullptr;
    RestoreView(*state);
    if (state->focus_timer) lv_timer_delete(state->focus_timer);
    ClearSpelling(*state);
    for (auto* field : state->fields)
        lv_obj_remove_event_cb_with_user_data(field, FieldEvent, state);
#if LVSERIAL_USE_ADVANCED_KEYBOARD_PREDICTION
    lv_advanced_keyboard_predictor_destroy(state->owned_predictor);
#endif
    delete state;
}
State* Data(lv_obj_t* object)
{
    if (!object) return nullptr;
    for (uint32_t i=0;i<lv_obj_get_event_count(object);++i) {
        auto* descriptor=lv_obj_get_event_dsc(object,i);
        if (lv_event_dsc_get_cb(descriptor)==Destroy) return static_cast<State*>(lv_event_dsc_get_user_data(descriptor));
    }
    return nullptr;
}
bool Alive(lv_obj_t* root, uint64_t instance)
{
    auto* current = InTree(root) ? Data(root) : nullptr;
    return current && current->instance == instance;
}

// A small bit per character caches dictionary results without retaining text or
// model copies. Longer documents remain fully checked: visible words beyond the
// fixed cache are queried on demand. All storage disappears when disabled.
struct SpellField {
    struct Segment { int32_t left, right, y; };
    State* owner = nullptr;
    lv_obj_t* field = nullptr;
    lv_obj_t* label = nullptr;
    std::array<uint8_t, 512> misspelled{};
    uint32_t characters = 0;
    bool dirty = true;
    bool geometry_valid = false, geometry_overflow = false;
    lv_area_t geometry_label{}, geometry_viewport{};
    const lv_font_t* geometry_font = nullptr;
    int32_t geometry_letter_space = 0, geometry_line_space = 0;
    lv_text_align_t geometry_align = LV_TEXT_ALIGN_AUTO;
    lv_base_dir_t geometry_direction = LV_BASE_DIR_AUTO;
    lv_text_leading_trim_t geometry_trim = LV_TEXT_LEADING_TRIM_NONE;
    std::vector<Segment> geometry;
};
constexpr uint32_t spell_cache_characters = 512 * 8;
bool SpellWord(State& state, std::string_view word)
{
#if LVSERIAL_USE_ADVANCED_KEYBOARD_PREDICTION
    if (!state.predictor || word.empty()) return false;
    // Digits are deliberate input rather than dictionary spelling mistakes.
    if (std::all_of(word.begin(), word.end(), [](unsigned char value) { return value >= '0' && value <= '9'; })) return false;
    std::array<char, LV_ADVANCED_KEYBOARD_SUGGESTION_BYTES + 1> storage{};
    std::string_view folded;
    const auto* language = espos::keyboard::keyboard_language(espos::keyboard::view::typing_view_keyboard(state.root));
    if (!espos::keyboard::prediction::PrepareKeyboardQuery(word, storage.data(), storage.size(), folded, language, true)) return false;
    return !folded.empty() && !lv_advanced_keyboard_predictor_contains_folded(state.predictor, folded.data(), folded.size());
#else
    (void)state; (void)word; return false;
#endif
}
void RebuildSpelling(SpellField& field)
{
    field.misspelled.fill(0);
    const std::string_view text = lv_textarea_get_text(field.field);
    std::size_t byte = 0; uint32_t character = 0;
    espos::keyboard::detail::WordSpan word;
    const bool han = !std::strcmp(lv_advanced_keyboard_get_language(field.owner->root), "zh-CN");
    while (espos::keyboard::detail::next_word(text, byte, character, word, han)) {
        if (word.first >= spell_cache_characters) continue;
        if (!SpellWord(*field.owner, text.substr(word.start, word.end - word.start))) continue;
        for (auto index = word.first; index < (std::min)(word.last, spell_cache_characters); ++index)
            field.misspelled[index / 8] |= uint8_t(1u << (index % 8));
    }
    field.characters = character;
    field.dirty = false;
    field.geometry_valid = false;
}
void Squiggle(lv_layer_t* layer, lv_obj_t* owner, const lv_area_t& clip, int32_t left, int32_t right, int32_t baseline)
{
    if (right < clip.x1 || left > clip.x2 || baseline + 1 < clip.y1 || baseline - 1 > clip.y2) return;
    left = (std::max)(left, clip.x1); right = (std::min)(right, clip.x2);
    lv_draw_line_dsc_t line; lv_draw_line_dsc_init(&line);
    line.base.obj = owner; line.base.part = LV_PART_MAIN;
    line.color = lv_color_hex(0xe53935); line.width = 1; line.opa = LV_OPA_COVER;
    // Absolute phase keeps adjacent glyph segments joined and scrolls with text.
    for (auto x = left; x < right;) {
        const auto next = (std::min)(right, x + 2);
        const auto y1 = baseline + ((x / 2) % 2 ? 1 : -1);
        const auto y2 = baseline + ((next / 2) % 2 ? 1 : -1);
        line.p1 = {lv_value_precise_t(x), lv_value_precise_t(y1)};
        line.p2 = {lv_value_precise_t(next), lv_value_precise_t(y2)};
        lv_draw_line(layer, &line); x = next;
    }
}
void SpellDraw(lv_event_t* event)
{
    auto& field = *static_cast<SpellField*>(lv_event_get_user_data(event));
    auto& state = *field.owner;
    if (lv_event_get_code(event) == LV_EVENT_DELETE) { field.label = nullptr; return; }
    if (!state.spellcheck || !state.predictor || !field.field || !field.label ||
        lv_textarea_get_password_mode(field.field) ||
        lv_advanced_keyboard_input_mode_is_numeric(lv_advanced_keyboard_get_textarea_input_mode(field.field))) return;
    if (field.dirty) RebuildSpelling(field);
    if (!field.characters) return;
    auto* layer = lv_event_get_layer(event);
    if (!layer) return;
    lv_area_t viewport{}, label{}; lv_obj_get_content_coords(field.field, &viewport); lv_obj_get_content_coords(field.label, &label);
    for (auto* parent = lv_obj_get_parent(field.field); parent; parent = lv_obj_get_parent(parent)) if (!lv_obj_is_overflow_visible(parent)) {
        lv_area_t bounds{}; lv_obj_get_content_coords(parent, &bounds);
        viewport.x1 = (std::max)(viewport.x1, bounds.x1); viewport.y1 = (std::max)(viewport.y1, bounds.y1);
        viewport.x2 = (std::min)(viewport.x2, bounds.x2); viewport.y2 = (std::min)(viewport.y2, bounds.y2);
    }
    auto* display = lv_obj_get_display(field.field);
    viewport.x1 = (std::max)(viewport.x1, int32_t{0}); viewport.y1 = (std::max)(viewport.y1, int32_t{0});
    viewport.x2 = (std::min)(viewport.x2, lv_display_get_horizontal_resolution(display) - 1);
    viewport.y2 = (std::min)(viewport.y2, lv_display_get_vertical_resolution(display) - 1);
    auto clip = viewport;
    clip.x1 = (std::max)(clip.x1, layer->_clip_area.x1); clip.y1 = (std::max)(clip.y1, layer->_clip_area.y1);
    clip.x2 = (std::min)(clip.x2, layer->_clip_area.x2); clip.y2 = (std::min)(clip.y2, layer->_clip_area.y2);
    if (clip.x1 > clip.x2 || clip.y1 > clip.y2) return;
    const auto* font = lv_obj_get_style_text_font(field.label, LV_PART_MAIN);
    const auto height = lv_font_get_line_height(font);
    const auto letter_space = lv_obj_get_style_text_letter_space(field.label, LV_PART_MAIN);
    const auto line_space = lv_obj_get_style_text_line_space(field.label, LV_PART_MAIN);
    const auto align = lv_obj_get_style_text_align(field.label, LV_PART_MAIN);
    const auto direction = lv_obj_get_style_base_dir(field.label, LV_PART_MAIN);
    const auto trim = lv_obj_get_style_text_leading_trim(field.label, LV_PART_MAIN);
    const auto same_area = [](const lv_area_t& first, const lv_area_t& second) {
        return first.x1 == second.x1 && first.y1 == second.y1 && first.x2 == second.x2 && first.y2 == second.y2;
    };
    if (field.geometry_valid && same_area(field.geometry_label, label) && same_area(field.geometry_viewport, viewport) &&
        field.geometry_font == font && field.geometry_letter_space == letter_space && field.geometry_line_space == line_space &&
        field.geometry_align == align && field.geometry_direction == direction && field.geometry_trim == trim) {
        for (const auto& run : field.geometry) Squiggle(layer, field.label, clip, run.left, run.right, run.y);
        return;
    }
    field.geometry.clear(); field.geometry_overflow = false;
    const auto render_run = [&](int32_t left, int32_t right, int32_t y) {
        // The common small-field case is cached across cursor blink/redraws.
        // Bounding the optional geometry cache never suppresses visible errors.
        if (field.geometry.size() < 256 && !field.geometry_overflow) {
            try { field.geometry.push_back({left, right, y}); }
            catch (...) { field.geometry_overflow = true; }
        }
        else field.geometry_overflow = true;
        Squiggle(layer, field.label, clip, left, right, y);
    };
    // Find logical bounds of the visible edge lines. Expanding both bounds to
    // the entire line also handles mixed bidirectional lines whose visual edge
    // letters are logically in the middle of the source string.
    const auto letter_on = [&](int32_t x, int32_t y) {
        lv_point_t point{x - label.x1, y - label.y1};
        return (std::min)(field.characters, lv_label_get_letter_on(field.label, &point, true));
    };
    uint32_t first = (std::min)(letter_on(label.x1, viewport.y1), letter_on(label.x2, viewport.y1));
    uint32_t last = (std::max)(letter_on(label.x1, viewport.y2), letter_on(label.x2, viewport.y2));
    lv_point_t edge{}; lv_label_get_letter_pos(field.label, first, &edge);
    while (first) {
        lv_point_t previous{}; lv_label_get_letter_pos(field.label, first - 1, &previous);
        if (previous.y != edge.y) break;
        --first;
    }
    lv_label_get_letter_pos(field.label, last, &edge);
    while (last < field.characters) {
        lv_point_t next{}; lv_label_get_letter_pos(field.label, last + 1, &next);
        if (next.y != edge.y) break;
        ++last;
    }
    last = (std::min)(field.characters, last + 1);
    const std::string_view text = lv_textarea_get_text(field.field);
    std::size_t byte = 0; uint32_t character = 0;
    espos::keyboard::detail::WordSpan word;
    const bool han = !std::strcmp(lv_advanced_keyboard_get_language(state.root), "zh-CN");
    while (espos::keyboard::detail::next_word(text, byte, character, word, han)) {
        if (word.last <= first) continue;
        if (word.first >= last) break;
        const bool uncached = word.last > spell_cache_characters && SpellWord(state, text.substr(word.start, word.end - word.start));
        int32_t run_left = 0, run_right = -1, run_y = 0;
        std::size_t glyph_byte = word.start;
        for (auto index = word.first; index < (std::max)(first, word.first); ++index)
            espos::keyboard::detail::next_scalar(text, glyph_byte);
        for (auto index = (std::max)(first, word.first); index < (std::min)(last, word.last); ++index) {
            const auto rune = espos::keyboard::detail::next_scalar(text, glyph_byte);
            if (index < spell_cache_characters ? !(field.misspelled[index / 8] & (1u << (index % 8))) : !uncached) continue;
            lv_point_t position{}, next{};
            lv_label_get_letter_pos(field.label, index, &position);
            const auto y = label.y1 + position.y + height - 2;
            if (y + 1 < viewport.y1 || y - 1 > viewport.y2) continue;
            lv_label_get_letter_pos(field.label, index + 1, &next);
            int32_t left = position.x, right = next.x;
            auto at = glyph_byte;
            const auto after = espos::keyboard::detail::next_scalar(text, at);
            const auto width = lv_font_get_glyph_width(font, rune, after);
            if (position.y != next.y || left == right || std::abs(right - left) > int32_t(width) + std::abs(letter_space) + 2) {
                // A wrap has no adjacent caret on this row. Reuse the glyph's
                // advance and the preceding caret direction for this one edge.
                lv_point_t previous{};
                if (index) lv_label_get_letter_pos(field.label, index - 1, &previous);
                const bool rtl = position.y == next.y && left != right ? right < left
                    : index && previous.y == position.y && previous.x > position.x;
                right = left + (rtl ? -int32_t(width) : int32_t(width));
            }
            if (left > right) std::swap(left, right);
            left += label.x1; right += label.x1;
            if (run_right >= run_left && y == run_y && left <= run_right + 1 && right >= run_left - 1) {
                run_left = (std::min)(run_left, left); run_right = (std::max)(run_right, right);
            }
            else {
                if (run_right >= run_left) render_run(run_left, run_right, run_y);
                run_left = left; run_right = right; run_y = y;
            }
        }
        if (run_right >= run_left) render_run(run_left, run_right, run_y);
    }
    field.geometry_valid = !field.geometry_overflow;
    field.geometry_label = label; field.geometry_viewport = viewport; field.geometry_font = font;
    field.geometry_letter_space = letter_space; field.geometry_line_space = line_space;
    field.geometry_align = align; field.geometry_direction = direction; field.geometry_trim = trim;
}
void ClearSpelling(State& state, lv_obj_t* field)
{
    auto& entries = state.spelling;
    for (auto iterator = entries.begin(); iterator != entries.end();) {
        auto* entry = *iterator;
        if (field && field != entry->field) { ++iterator; continue; }
        if (InTree(entry->label)) {
            lv_obj_remove_event_cb_with_user_data(entry->label, SpellDraw, entry);
            lv_obj_invalidate(entry->label);
        }
        delete entry; iterator = entries.erase(iterator);
    }
}
void AttachSpelling(State& state, lv_obj_t* field)
{
    if (!state.spellcheck || !state.predictor || !field) return;
    if (std::any_of(state.spelling.begin(), state.spelling.end(), [field](const auto* entry) { return entry->field == field; })) return;
    auto* entry = new(std::nothrow) SpellField;
    if (!entry) return;
    entry->owner = &state; entry->field = field; entry->label = lv_textarea_get_label(field);
    try { state.spelling.push_back(entry); } catch (...) { delete entry; return; }
    if (!lv_obj_add_event_cb(entry->label, SpellDraw, LV_EVENT_DRAW_POST, entry) ||
        !lv_obj_add_event_cb(entry->label, SpellDraw, LV_EVENT_DELETE, entry)) {
        ClearSpelling(state, field); return;
    }
    lv_obj_invalidate(entry->label);
}
void InvalidateSpelling(State& state)
{
    if (!state.spellcheck || !state.predictor) { ClearSpelling(state); return; }
    for (auto* field : state.fields) AttachSpelling(state, field);
    for (auto* entry : state.spelling) {
        entry->dirty = true;
        if (InTree(entry->label)) lv_obj_invalidate(entry->label);
    }
}
const lv_font_t* Font(State& state)
{
    const auto* font=lv_obj_get_style_text_font(state.root,LV_PART_MAIN);
    return !font || font==LV_FONT_DEFAULT ? espos::keyboard::keyboard_language_font(espos::keyboard::keyboard_language(espos::keyboard::view::typing_view_keyboard(state.root))) : font;
}
void Style(State& state)
{
    auto* keyboard=espos::keyboard::view::typing_view_keyboard(state.root);
    const auto* font=Font(state);
    if (state.styled_font==font && state.styled_radius==state.radius &&
        lv_color_eq(state.background,state.styled_background) && lv_color_eq(state.foreground,state.styled_foreground)) return;
    state.styled_font=font;state.styled_radius=state.radius;
    state.styled_background=state.background;state.styled_foreground=state.foreground;
    constexpr lv_style_selector_t normal=LV_PART_MAIN;
    constexpr lv_style_selector_t pressed=normal | LV_STATE_PRESSED;
    for (uint32_t i=0;keyboard && i<lv_obj_get_child_count(keyboard);++i) {
        auto* button=lv_obj_get_child(keyboard,i);
        lv_obj_set_style_bg_color(button,state.background,normal);
        lv_obj_set_style_bg_color(button,state.foreground,pressed);
        lv_obj_set_style_text_color(button,state.foreground,normal);
        lv_obj_set_style_text_color(button,state.background,pressed);
        lv_obj_set_style_radius(button,state.radius,normal);
        lv_obj_set_style_text_font(button,font,normal);
    }
    auto* bar=lv_obj_get_child(state.root,0);
    for (uint32_t i=0;bar && i<lv_obj_get_child_count(bar);++i) {
        auto* button=lv_obj_get_child(bar,i);
        lv_obj_set_style_text_font(button,font,normal);
        if (auto* label=lv_obj_get_child(button,0)) lv_obj_set_height(label,lv_font_get_line_height(font));
    }
}
void CheckFocus(lv_timer_t* timer)
{
    auto* state = static_cast<State*>(lv_timer_get_user_data(timer));
    lv_timer_pause(timer);
    if (state->hide_on_defocus && !state->target_focused && !state->keyboard_focused && !state->language_menu)
        lv_obj_set_hidden(state->root, true);
}
void DeferHide(State& state)
{
    if (state.hide_on_defocus) {
        lv_timer_reset(state.focus_timer);
        lv_timer_resume(state.focus_timer);
    }
}
bool Activate(State& state, lv_obj_t* field, bool focused)
{
    auto* root = state.root;
    const auto instance = state.instance;
    if(state.target && state.target != field) {
        lv_advanced_keyboard_commit_textarea_numeric(state.target);
        if(!Alive(root, instance)) return false;
    }
    if(field && !InTree(field)) return false;
    if (field && lv_obj_has_state(field, LV_STATE_DISABLED)) return false;
    if (state.target != field || !field) CloseLanguageMenu(state);
    if (!espos::keyboard::view::set_typing_view_editor(state.root, field)) return false;
    if (!Alive(root, instance)) return false;
    if (state.target != field || !field) RestoreView(state);
    if (!Alive(root, instance)) return false;
    state.target = field;
    if (field) state.dismissed = false;
    state.target_focused = focused;
    state.keyboard_focused = false;
    lv_timer_pause(state.focus_timer);
    lv_obj_set_hidden(state.root, field == nullptr);
    if (!Alive(root, instance)) return false;
    if (field) {
        if (!state.visibility) {
            state.visibility = new(std::nothrow) Visibility;
            if (state.visibility) {
                state.visibility->root = state.root;
                state.visibility->next = visible_views; visible_views = state.visibility;
            }
        }
        if (state.visibility) Reveal(*state.visibility, field);
    }
    return true;
}
void Dismiss(void* context)
{
    auto& state = *static_cast<State*>(context);
    state.dismissed = true;
    Activate(state, nullptr, false);
}
void FieldEvent(lv_event_t* event)
{
    auto& state = *static_cast<State*>(lv_event_get_user_data(event));
    auto* field = lv_event_get_target_obj(event);
    const auto code = lv_event_get_code(event);
    if (code == LV_EVENT_DELETE) {
        ClearSpelling(state, field);
        state.fields.erase(std::remove(state.fields.begin(), state.fields.end(), field), state.fields.end());
        if (state.target == field) Activate(state, nullptr, false);
    }
    else if (code == LV_EVENT_FOCUSED || code == LV_EVENT_CLICKED) Activate(state, field, true);
    else if (code == LV_EVENT_DEFOCUSED && state.target == field) {
        state.target_focused = false;
        DeferHide(state);
    }
    else if (code == LV_EVENT_VALUE_CHANGED) {
        if (state.target == field && state.language_menu &&
            lv_advanced_keyboard_input_mode_is_numeric(lv_advanced_keyboard_get_textarea_input_mode(field))) {
            auto* root = state.root; const auto instance = state.instance;
            CloseLanguageMenu(state);
            if (!Alive(root, instance)) return;
        }
        for (auto* entry : state.spelling) if (entry->field == field) {
            entry->dirty = true;
            if (InTree(entry->label)) lv_obj_invalidate(entry->label);
        }
    }
}
void KeyFocus(lv_event_t* event)
{
    auto& state = *static_cast<State*>(lv_event_get_user_data(event));
    if (lv_event_get_code(event) == LV_EVENT_FOCUSED) {
        state.keyboard_focused = true;
        if (state.target) lv_obj_set_hidden(state.root, false);
    }
    else if (lv_event_get_code(event) == LV_EVENT_DEFOCUSED) {
        state.keyboard_focused = false;
        DeferHide(state);
    }
}
void StyleChanged(lv_event_t* event)
{
    auto* state=static_cast<State*>(lv_event_get_user_data(event));
    if (lv_event_get_target_obj(event)==state->root) Style(*state);
}
bool ValidSuggestion(const lv_advanced_keyboard_suggestion_t& suggestion)
{
    const auto length=suggestion.length;
    if (length>LV_ADVANCED_KEYBOARD_SUGGESTION_BYTES) return false;
    // Callback output is a length-delimited UTF-8 view. Reject embedded NUL,
    // overlong encodings, surrogates and partial code points before LVGL reads it.
    const auto* bytes=reinterpret_cast<const unsigned char*>(suggestion.text);
    for (size_t i=0;i<length;) {
        const auto lead=bytes[i++];
        if (!lead) return false;
        if (lead<0x80) continue;
        unsigned count=0;
        uint32_t code=0;
        uint32_t minimum=0;
        if (lead>=0xc2 && lead<=0xdf) {count=1;code=lead&0x1f;minimum=0x80;}
        else if (lead>=0xe0 && lead<=0xef) {count=2;code=lead&0x0f;minimum=0x800;}
        else if (lead>=0xf0 && lead<=0xf4) {count=3;code=lead&0x07;minimum=0x10000;}
        else return false;
        if (count>length-i) return false;
        while (count--) {
            const auto next=bytes[i++];
            if ((next&0xc0)!=0x80) return false;
            code=(code<<6)|(next&0x3f);
        }
        if (code<minimum || code>0x10ffff || (code>=0xd800 && code<=0xdfff)) return false;
    }
    return true;
}
size_t PrefixBytes(const char* text,uint32_t characters)
{
    size_t bytes=0;
    for (uint32_t count=0;count<characters && text[bytes];++count) {
        ++bytes;
        while ((static_cast<unsigned char>(text[bytes])&0xc0)==0x80) ++bytes;
    }
    return bytes;
}
char* CopyPrefix(const char* text,size_t bytes)
{
    auto* copy=static_cast<char*>(lv_malloc(bytes+1));
    LV_ASSERT_MALLOC(copy);
    if (copy) { std::memcpy(copy,text,bytes);copy[bytes]='\0'; }
    return copy;
}
std::size_t Lookup(void* context,std::string_view prefix,std::string_view previous,std::string_view older,
                   espos::keyboard::prediction::Suggestion* output) noexcept
{
    auto* state=static_cast<State*>(context);
    std::array<lv_advanced_keyboard_suggestion_t,LV_ADVANCED_KEYBOARD_SUGGESTION_COUNT> candidates{};
    size_t count = 0;
    if (state->lookup)
        count=std::min(state->lookup(state->context,prefix.data(),prefix.size(),previous.data(),previous.size(),
            older.data(),older.size(),candidates.data(),candidates.size()),candidates.size());
#if LVSERIAL_USE_ADVANCED_KEYBOARD_PREDICTION
    else if (state->predictor) {
        count = lv_advanced_keyboard_predictor_suggest_folded(state->predictor, prefix.data(), prefix.size(),
            previous.data(), previous.size(), older.data(), older.size(), candidates.data(), candidates.size());
    }
#endif
    for (std::size_t i=0;i<count;++i) {
        if (!ValidSuggestion(candidates[i])) { output[i]={};continue; }
        output[i].length=candidates[i].length;
        output[i].mass=candidates[i].mass;
        std::memcpy(output[i].text.data(),candidates[i].text,candidates[i].length);
    }
    return count;
}
std::size_t Corrections(void* context, std::string_view word, std::string_view previous, std::string_view older,
                        espos::keyboard::prediction::Suggestion* output, bool& preferred) noexcept
{
    preferred = false;
#if LVSERIAL_USE_ADVANCED_KEYBOARD_PREDICTION
    auto& state = *static_cast<State*>(context);
    if (!state.predictor || state.lookup || word.empty()) return 0;
    std::array<lv_advanced_keyboard_suggestion_t, LV_ADVANCED_KEYBOARD_SUGGESTION_COUNT> candidates{};
    auto count = lv_advanced_keyboard_predictor_correct_folded(state.predictor, word.data(), word.size(),
        previous.data(), previous.size(), older.data(), older.size(), candidates.data(), candidates.size());
    lv_advanced_keyboard_suggestion_t accepted{}; double probability = 0;
    if (state.autocorrect && lv_advanced_keyboard_predictor_autocorrect_folded(state.predictor, word.data(), word.size(),
        previous.data(), previous.size(), older.data(), older.size(), state.autocorrect_threshold, &accepted, &probability)) {
        const auto* language = lv_advanced_keyboard_get_language(state.root);
        const bool han = !std::strcmp(language, "zh-CN");
        auto* editor = espos::keyboard::view::typing_view_editor(state.root);
        const auto input = espos::keyboard::detail::capture_suggestion_text(editor, han);
        std::array<char, LV_ADVANCED_KEYBOARD_SUGGESTION_BYTES + 1> display{};
        const bool listed = !std::strcmp(language, "fr-FR") || !std::strcmp(language, "de-DE") || !std::strcmp(language, "el-GR");
        const auto length = listed ? espos::keyboard::detail::display_suggestion(input,
            {accepted.text, accepted.length}, display.data(), display.size(), word)
            : espos::keyboard::detail::display_suggestion(input, {accepted.text, accepted.length}, display.data(), display.size());
        preferred = length && espos::keyboard::detail::can_accept_suggestion(editor, input, {display.data(), length}, false, han);
        if (!preferred) {
            for (std::size_t i = 0; i < count; ++i) {
                if (!ValidSuggestion(candidates[i])) { output[i] = {}; continue; }
                output[i].length = candidates[i].length; output[i].mass = candidates[i].mass;
                std::memcpy(output[i].text.data(), candidates[i].text, candidates[i].length);
            }
            return count;
        }
        auto match = count;
        for (std::size_t i = 0; i < count; ++i) if (candidates[i].length == accepted.length &&
            !std::memcmp(candidates[i].text, accepted.text, accepted.length)) { match = i; break; }
        if (match == count) count = (std::min)(count + 1, candidates.size());
        for (auto i = (std::min)(match, count - 1); i; --i) candidates[i] = candidates[i - 1];
        candidates[0] = accepted;
    }
    for (std::size_t i = 0; i < count; ++i) {
        if (!ValidSuggestion(candidates[i])) { output[i] = {}; continue; }
        output[i].length = candidates[i].length; output[i].mass = candidates[i].mass;
        std::memcpy(output[i].text.data(), candidates[i].text, candidates[i].length);
    }
    return count;
#else
    (void)context; (void)word; (void)previous; (void)older; (void)output;
    return 0;
#endif
}
void UpdateLookup(State& state)
{
    espos::keyboard::view::set_typing_view_correction_lookup(state.root, state.predictor ? Corrections : nullptr, &state);
    espos::keyboard::view::set_typing_view_lookup(state.root, (state.lookup || state.predictor) ? Lookup : nullptr, &state);
}
void CorrectBoundary(void* context, lv_obj_t* editor)
{
#if LVSERIAL_USE_ADVANCED_KEYBOARD_PREDICTION
    auto& state = *static_cast<State*>(context);
    if (!state.autocorrect || !state.predictor || state.lookup || !editor ||
        lv_advanced_keyboard_input_mode_is_numeric(lv_advanced_keyboard_get_textarea_input_mode(editor))) return;
    const auto* language = espos::keyboard::keyboard_language(espos::keyboard::view::typing_view_keyboard(state.root));
    const bool han = !std::strcmp(language, "zh-CN");
    const auto input = espos::keyboard::detail::capture_suggestion_text(editor, han);
    if (input.selected || input.prefix.empty() || input.prefix.size() != input.end - input.start) return;
    auto prefix = input.prefix, previous = input.previous, older = input.older;
    std::array<char, LV_ADVANCED_KEYBOARD_SUGGESTION_BYTES + 1> prefix_buffer{}, previous_buffer{}, older_buffer{};
    if (!espos::keyboard::prediction::PrepareKeyboardQuery(input.prefix, prefix_buffer.data(), prefix_buffer.size(), prefix, language, true)) return;
    if (!espos::keyboard::prediction::PrepareKeyboardQuery(input.previous, previous_buffer.data(), previous_buffer.size(), previous, language, true)) previous = {};
    if (!espos::keyboard::prediction::PrepareKeyboardQuery(input.older, older_buffer.data(), older_buffer.size(), older, language, true)) older = {};
    lv_advanced_keyboard_suggestion_t correction{};
    double probability = 0;
    if (!lv_advanced_keyboard_predictor_autocorrect_folded(state.predictor, prefix.data(), prefix.size(),
        previous.data(), previous.size(), older.data(), older.size(),
        state.autocorrect_threshold, &correction, &probability)) return;
    std::array<char, LV_ADVANCED_KEYBOARD_SUGGESTION_BYTES + 1> text{};
    const bool listed = !std::strcmp(language,"fr-FR") || !std::strcmp(language,"de-DE") || !std::strcmp(language,"el-GR");
    const auto length = listed ? espos::keyboard::detail::display_suggestion(input,
        {correction.text, correction.length}, text.data(), text.size(), prefix)
        : espos::keyboard::detail::display_suggestion(input,{correction.text,correction.length},text.data(),text.size());
    if (length) espos::keyboard::detail::accept_suggestion(editor, input, {text.data(), length}, false, han);
#else
    (void)context; (void)editor;
#endif
}

struct PredictorDeleter {
    void operator()(lv_advanced_keyboard_predictor_t* value) const {
#if LVSERIAL_USE_ADVANCED_KEYBOARD_PREDICTION
        lv_advanced_keyboard_predictor_destroy(value);
#else
        (void)value;
#endif
    }
};
using PredictorOwner = std::unique_ptr<lv_advanced_keyboard_predictor_t, PredictorDeleter>;

const char* CanonicalLanguage(const char* id)
{
    if (!id) return nullptr;
    for (size_t index = 0; index < espos::keyboard::keyboard_language_count(); ++index) {
        const auto* known = espos::keyboard::keyboard_language_id(index);
        if (!std::strcmp(known, id)) return known;
    }
    return nullptr;
}
bool SameProfile(const lv_advanced_keyboard_language_profile_t& first,
                 const lv_advanced_keyboard_language_profile_t& second)
{
    return first.language == second.language && first.trie == second.trie && first.trie_size == second.trie_size &&
        first.index == second.index && first.index_size == second.index_size &&
        first.use_builtin_trie == second.use_builtin_trie && first.right_to_left == second.right_to_left;
}
bool ValidProfileModel(const lv_advanced_keyboard_language_profile_t& profile)
{
    if (profile.use_builtin_trie) {
        if (profile.trie || profile.trie_size || profile.index || profile.index_size) return false;
#if LVSERIAL_USE_ADVANCED_KEYBOARD_PREDICTION
        const void* trie = nullptr; const void* index = nullptr; size_t trie_size = 0, index_size = 0;
        return lv_advanced_keyboard_get_builtin_trie(&trie, &trie_size, &index, &index_size);
#else
        return false;
#endif
    }
    if ((profile.trie == nullptr) != (profile.trie_size == 0) ||
        (profile.index == nullptr) != (profile.index_size == 0) || (!profile.trie && profile.index)) return false;
    if (!profile.trie) return true;
#if LVSERIAL_USE_ADVANCED_KEYBOARD_PREDICTION
    return lv_advanced_keyboard_validate_trie(profile.trie, profile.trie_size, profile.index, profile.index_size);
#else
    return false;
#endif
}
PredictorOwner CreateProfilePredictor(const lv_advanced_keyboard_language_profile_t& profile)
{
#if LVSERIAL_USE_ADVANCED_KEYBOARD_PREDICTION
    if (profile.use_builtin_trie) return PredictorOwner(lv_advanced_keyboard_predictor_create_builtin());
    if (profile.trie) return PredictorOwner(lv_advanced_keyboard_predictor_create_borrowed(
        profile.trie, profile.trie_size, profile.index, profile.index_size));
#else
    (void)profile;
#endif
    return PredictorOwner(nullptr);
}

void LanguageScreenChanged(lv_event_t* event);
void RemoveLanguageWatchers(State& state)
{
    auto* screen = state.language_screen; state.language_screen = nullptr;
    if (InTree(screen)) lv_obj_remove_event_cb_with_user_data(screen, LanguageScreenChanged, &state);
    auto* timer = state.language_timer; state.language_timer = nullptr;
    if (timer) lv_timer_delete(timer);
}
void LanguageMenuDeleted(lv_event_t* event)
{
    auto& state = *static_cast<State*>(lv_event_get_user_data(event));
    state.language_menu = nullptr; state.language_status = nullptr;
    RemoveLanguageWatchers(state);
}
void CloseLanguageMenu(State& state)
{
    auto* menu = state.language_menu;
    state.language_menu = nullptr; state.language_status = nullptr;
    RemoveLanguageWatchers(state);
    if (InTree(menu)) lv_obj_delete(menu);
}
void LanguageScreenChanged(lv_event_t* event)
{ CloseLanguageMenu(*static_cast<State*>(lv_event_get_user_data(event))); }
void CheckLanguageMenu(lv_timer_t* timer)
{
    auto& state = *static_cast<State*>(lv_timer_get_user_data(timer));
    if (!InTree(state.root) || !lv_obj_is_visible(state.root) || !state.target || state.languages.size() < 2 ||
        lv_advanced_keyboard_input_mode_is_numeric(lv_advanced_keyboard_get_textarea_input_mode(state.target)))
        CloseLanguageMenu(state);
}
void OutsideLanguageMenu(lv_event_t* event)
{
    if (lv_event_get_target_obj(event) == lv_event_get_current_target_obj(event))
        CloseLanguageMenu(*static_cast<State*>(lv_event_get_user_data(event)));
}
void CancelLanguageMenu(lv_event_t* event)
{
    CloseLanguageMenu(*static_cast<State*>(lv_event_get_user_data(event)));
}
void ChooseLanguage(lv_event_t* event)
{
    auto& state = *static_cast<State*>(lv_event_get_user_data(event));
    auto* root = state.root; const auto instance = state.instance;
    const auto index = lv_obj_get_index(lv_event_get_current_target_obj(event));
    if (index < 0 || static_cast<size_t>(index) >= state.languages.size()) return;
    const auto* language = state.languages[static_cast<size_t>(index)].language;
    if (lv_advanced_keyboard_set_language(root, language)) {
        if (Alive(root, instance)) {
            CloseLanguageMenu(*Data(root));
            lv_obj_send_event(root, LV_EVENT_VALUE_CHANGED, const_cast<char*>(language));
        }
    }
    else if (Alive(root, instance) && state.language_status)
        lv_label_set_text(state.language_status, "Could not load this language. Please try again.");
}
void NoMenuFocus(lv_obj_t* object)
{
    lv_obj_set_click_focusable(object, false); lv_obj_set_scroll_on_focus(object, false);
    lv_group_remove_obj(object);
}
void OpenLanguageMenu(void* context)
{
    auto& state = *static_cast<State*>(context);
    if (state.languages.size() < 2 || state.changing_language || lv_obj_is_hidden(state.root) || !state.target ||
        lv_advanced_keyboard_input_mode_is_numeric(lv_advanced_keyboard_get_textarea_input_mode(state.target))) return;
    if (state.language_menu) { CloseLanguageMenu(state); return; }
    auto* display = lv_obj_get_display(state.root);
    if (!display) return;
    auto* menu = lv_obj_create(lv_display_get_layer_top(display));
    if (!menu) return;
    state.language_menu = menu;
    if (!lv_obj_add_event_cb(menu, LanguageMenuDeleted, LV_EVENT_DELETE, &state) ||
        !lv_obj_add_event_cb(menu, OutsideLanguageMenu, LV_EVENT_CLICKED, &state)) {
        CloseLanguageMenu(state); return;
    }
    state.language_screen = lv_obj_get_screen(state.root);
    if (!lv_obj_add_event_cb(state.language_screen, LanguageScreenChanged, LV_EVENT_SCREEN_UNLOAD_START, &state) ||
        !lv_obj_add_event_cb(state.language_screen, LanguageScreenChanged, LV_EVENT_DELETE, &state)) {
        CloseLanguageMenu(state); return;
    }
    state.language_timer = lv_timer_create(CheckLanguageMenu, 50, &state);
    if (!state.language_timer) { CloseLanguageMenu(state); return; }
    lv_obj_remove_style_all(menu); lv_obj_set_size(menu, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(menu, lv_color_black(), 0); lv_obj_set_style_bg_opa(menu, LV_OPA_40, 0);
    lv_obj_set_scrollable(menu, false); NoMenuFocus(menu);
    lv_obj_set_style_base_dir(menu, LV_BASE_DIR_LTR, 0);
    const auto width = (std::max)(int32_t{1}, (std::min)(int32_t{340}, lv_display_get_horizontal_resolution(display) - 16));
    const auto height = (std::max)(int32_t{1}, lv_display_get_vertical_resolution(display) - 16);
    auto* panel = lv_obj_create(menu);
    if (!panel) { CloseLanguageMenu(state); return; }
    const auto rows_height = static_cast<int32_t>(state.languages.size()) * 46 - 4;
    const auto inner_width = (std::max)(int32_t{1}, width - 26);
    lv_obj_set_size(panel, width, (std::min)(height, rows_height + 96));
    lv_obj_set_style_pad_all(panel, 12, 0); lv_obj_set_style_pad_row(panel, 8, 0);
    lv_obj_set_style_bg_color(panel, lv_color_hex(0xf6f8fc), 0); lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(panel, 1, 0); lv_obj_set_style_radius(panel, 10, 0);
    lv_obj_set_scroll_dir(panel, LV_DIR_VER); NoMenuFocus(panel);
    lv_obj_set_style_text_font(panel, &espos_keyboard_font, 0); lv_obj_set_style_text_color(panel, lv_color_hex(0x1e2c41), 0);
    auto* header = lv_obj_create(panel);
    if (!header) { CloseLanguageMenu(state); return; }
    lv_obj_remove_style_all(header); lv_obj_set_pos(header, 0, 0); lv_obj_set_size(header, inner_width, 34);
    lv_obj_set_scrollable(header, false); NoMenuFocus(header);
    auto* title = lv_label_create(header);
    const espos::keyboard::KeyStyle style{lv_color_hex(0xd7e0ed), lv_color_hex(0x1e2c41), 4, &espos_keyboard_font};
    auto* close = espos::keyboard::create_key(header, "X", 32, 32, style);
    if (!title || !close || !lv_obj_add_event_cb(close, CancelLanguageMenu, LV_EVENT_CLICKED, &state)) {
        CloseLanguageMenu(state); return;
    }
    lv_label_set_text_static(title, "Keyboard language"); lv_obj_set_pos(title, 0, 5);
    lv_obj_set_size(title, (std::max)(int32_t{1}, inner_width - 36), 28);
    lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_DOTS); lv_obj_set_pos(close, inner_width - 32, 0);
    auto* rows = lv_obj_create(panel);
    if (!rows) { CloseLanguageMenu(state); return; }
    lv_obj_remove_style_all(rows); lv_obj_set_pos(rows, 0, 42); lv_obj_set_size(rows, inner_width, rows_height);
    lv_obj_set_scrollable(rows, false); NoMenuFocus(rows);
    int32_t row_y = 0;
    for (const auto& profile : state.languages) {
        const char* name = profile.language;
        for (size_t index = 0; index < espos::keyboard::keyboard_language_count(); ++index)
            if (espos::keyboard::keyboard_language_id(index) == profile.language)
                name = espos::keyboard::keyboard_language_name(index);
        auto* choice = espos::keyboard::create_key(rows, name, width - 24, 42, style);
        if (!choice || !lv_obj_add_event_cb(choice, ChooseLanguage, LV_EVENT_CLICKED, &state)) {
            CloseLanguageMenu(state); return;
        }
        lv_obj_set_pos(choice, 0, row_y); lv_obj_set_width(choice, inner_width); row_y += 46;
        if (!std::strcmp(profile.language, lv_advanced_keyboard_get_language(state.root))) {
            lv_obj_set_style_border_width(choice, 2, 0); lv_obj_set_style_border_color(choice, lv_color_hex(0x4674b5), 0);
        }
    }
    state.language_status = lv_label_create(panel);
    if (!state.language_status) { CloseLanguageMenu(state); return; }
    lv_obj_set_pos(state.language_status, 0, 42 + rows_height + 8);
    lv_obj_set_width(state.language_status, LV_PCT(100)); lv_label_set_long_mode(state.language_status, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_color(state.language_status, lv_color_hex(0xc62828), 0); lv_label_set_text_static(state.language_status, "");
    lv_obj_center(panel); lv_obj_update_layout(menu);
}

bool ApplyProfile(State& state, const lv_advanced_keyboard_language_profile_t& profile, size_t index,
                  PredictorOwner next)
{
    auto* root = state.root; const auto instance = state.instance;
    const auto* previous_language = lv_advanced_keyboard_get_language(root);
    const bool previous_direction = lv_advanced_keyboard_get_right_to_left(root);
    auto* previous_predictor = state.predictor;
    PredictorOwner previous_owner(state.owned_predictor);
    state.owned_predictor = next.release(); state.predictor = state.owned_predictor;
    state.changing_language = true;
    // Layout refresh can ask for suggestions synchronously, so the matching
    // dictionary is installed first. The previous workspace remains alive until
    // the layout/direction update succeeds, allowing a safe rollback on failure.
    const bool changed = espos::keyboard::view::set_typing_view_language(root, profile.language);
    if (!Alive(root, instance)) return false;
    if (!changed) {
        PredictorOwner failed(state.owned_predictor);
        state.owned_predictor = previous_owner.release(); state.predictor = previous_predictor;
        espos::keyboard::view::set_typing_view_language(root, previous_language);
        if (!Alive(root, instance)) return false;
        espos::keyboard::view::set_typing_view_right_to_left(root, previous_direction);
        if (!Alive(root, instance)) return false;
        state.styled_font = nullptr; Style(state);
        if (Alive(root, instance)) state.changing_language = false;
        return false;
    }
    espos::keyboard::view::set_typing_view_right_to_left(root, profile.right_to_left);
    if (!Alive(root, instance)) return false;
    state.active_language = index;
    // The low-level layout refresh resets private key/suggestion fonts. Force
    // the authored root font back even when its cached pointer did not change.
    state.styled_font = nullptr;
    Style(state); if (!Alive(root, instance)) return false;
    InvalidateSpelling(state); UpdateLookup(state);
    if (!Alive(root, instance)) return false;
    state.changing_language = false;
    return true;
}
bool SelectProfile(State& state, size_t index)
{
    if (state.changing_language || index >= state.languages.size()) return false;
    if (state.active_language == index) { CloseLanguageMenu(state); return true; }
    const auto profile = state.languages[index];
    auto predictor = CreateProfilePredictor(profile);
    if ((profile.use_builtin_trie || profile.trie) && !predictor) return false;
    if (!ApplyProfile(state, profile, index, std::move(predictor))) return false;
    CloseLanguageMenu(state); return true;
}
bool SetProfiles(State& state, const lv_advanced_keyboard_language_profile_t* input, size_t count,
                 const char* initial)
{
    if (state.changing_language || count > espos::keyboard::keyboard_language_count() || (count && !input)) return false;
    auto* root = state.root; const auto instance = state.instance;
    if (!count) {
        CloseLanguageMenu(state);
        if (!espos::keyboard::view::set_typing_view_language_button(root, nullptr, nullptr) || !Alive(root, instance)) return false;
        if (!state.languages.empty()) {
            state.languages.clear(); state.active_language = SIZE_MAX;
            PredictorOwner previous(state.owned_predictor);
            state.owned_predictor = nullptr; state.predictor = nullptr;
            InvalidateSpelling(state); UpdateLookup(state);
        }
        return Alive(root, instance);
    }
    std::vector<lv_advanced_keyboard_language_profile_t> profiles;
    try {
        profiles.reserve(count);
        for (size_t index = 0; index < count; ++index) {
            auto profile = input[index]; profile.language = CanonicalLanguage(profile.language);
            if (!profile.language || std::any_of(profiles.begin(), profiles.end(), [&](const auto& known) {
                return known.language == profile.language;
            })) return false;
            profiles.push_back(profile);
        }
    }
    catch (...) { return false; }
    const auto* selected = initial ? initial : lv_advanced_keyboard_get_language(root);
    size_t active = SIZE_MAX;
    for (size_t index = 0; index < profiles.size(); ++index)
        if (!std::strcmp(profiles[index].language, selected)) { active = index; break; }
    if (active == SIZE_MAX) { if (initial) return false; active = 0; }
    if (active == state.active_language && profiles.size() == state.languages.size() &&
        std::equal(profiles.begin(), profiles.end(), state.languages.begin(), SameProfile)) return true;
    for (const auto& profile : profiles) if (!ValidProfileModel(profile)) return false;
    auto predictor = CreateProfilePredictor(profiles[active]);
    if ((profiles[active].use_builtin_trie || profiles[active].trie) && !predictor) return false;
    const bool had_button = espos::keyboard::view::typing_view_language_button(root) != nullptr;
    if (count > 1 && !espos::keyboard::view::set_typing_view_language_button(root, OpenLanguageMenu, &state)) return false;
    if (!Alive(root, instance)) return false;
    CloseLanguageMenu(state);
    auto previous = std::move(state.languages); const auto previous_active = state.active_language;
    state.languages = std::move(profiles);
    if (!ApplyProfile(state, state.languages[active], active, std::move(predictor))) {
        if (Alive(root, instance)) {
            state.languages = std::move(previous); state.active_language = previous_active;
            if (!had_button) espos::keyboard::view::set_typing_view_language_button(root, nullptr, nullptr);
        }
        return false;
    }
    if (count == 1) espos::keyboard::view::set_typing_view_language_button(root, nullptr, nullptr);
    return Alive(root, instance);
}
}
namespace espos::keyboard {
void ReadAuthoredKeyboardView(lv_obj_t* object, lv_point_t& position, lv_point_t& scroll, bool& floating)
{
    for (auto* view = visible_views; view; view = view->next) {
        if (view->anchor == object) {
            auto* parent = lv_obj_get_parent(object);
            if (parent) {
                position.x -= lv_obj_get_scroll_x(parent) - view->anchor_scroll.x;
                position.y -= lv_obj_get_scroll_y(parent) - view->anchor_scroll.y;
            }
            floating = view->floating;
        }
        for (auto* viewport = view->viewports; viewport; viewport = viewport->next)
            if (viewport->object == object) scroll = viewport->scroll;
    }
}
bool ReadAuthoredKeyboardStyle(lv_obj_t* object, lv_style_prop_t property, bool& exists, lv_style_value_t& value)
{
    if (espos::keyboard::view::authored_typing_view_style(object, property, exists, value)) return true;
    if (property != LV_STYLE_TRANSLATE_X && property != LV_STYLE_TRANSLATE_Y) return false;
    for (auto* view = visible_views; view; view = view->next) if (view->anchor == object) {
        exists = property == LV_STYLE_TRANSLATE_X ? view->local_x : view->local_y;
        value = property == LV_STYLE_TRANSLATE_X ? view->translate_x : view->translate_y;
        return true;
    }
    return false;
}
}
extern "C" {
lv_obj_t* lv_advanced_keyboard_create(lv_obj_t* parent)
{
    espos::keyboard::keyboard_view_query = espos::keyboard::ReadAuthoredKeyboardView;
    espos::keyboard::keyboard_style_query = espos::keyboard::ReadAuthoredKeyboardStyle;
    auto* root=espos::keyboard::view::create_en_us_typing_view(parent,600,240,nullptr,nullptr);
    if (!root) return nullptr;
    auto* state=new(std::nothrow) State;
    if (!state) { lv_obj_delete(root);return nullptr; }
    state->root=root;
    state->instance=++next_state;
    if (!lv_obj_add_event_cb(root,Destroy,LV_EVENT_DELETE,state)) { delete state;lv_obj_delete(root);return nullptr; }
    state->focus_timer = lv_timer_create(CheckFocus, 1, state);
    if (!state->focus_timer || !lv_obj_add_event_cb(root,StyleChanged,LV_EVENT_STYLE_CHANGED,state)) {
        lv_obj_delete(root);return nullptr;
    }
    lv_timer_pause(state->focus_timer);
    for (auto* container : {lv_obj_get_child(root, 0), lv_obj_get_child(root, 1)})
        for (uint32_t i = 0; i < lv_obj_get_child_count(container); ++i)
            if (!lv_obj_add_event_cb(lv_obj_get_child(container, i), KeyFocus, LV_EVENT_ALL, state)) {
                lv_obj_delete(root); return nullptr;
            }
#if LVSERIAL_USE_ADVANCED_KEYBOARD_PREDICTION && LVSERIAL_USE_ADVANCED_KEYBOARD_BUILTIN_TRIE
    state->owned_predictor = lv_advanced_keyboard_predictor_create_builtin();
    if (!state->owned_predictor) { lv_obj_delete(root); return nullptr; }
    state->predictor = state->owned_predictor;
#endif
    espos::keyboard::view::set_typing_view_word_boundary_handler(root, CorrectBoundary, state);
    espos::keyboard::view::set_typing_view_dismiss_handler(root, Dismiss, state);
    UpdateLookup(*state);
    Style(*state);
    lv_obj_set_hidden(root, true);
    return root;
}
bool lv_advanced_keyboard_is_instance(lv_obj_t* object) { return Data(object)!=nullptr; }
lv_obj_t* lv_advanced_keyboard_get_textarea(lv_obj_t* object) { return Data(object) ? espos::keyboard::view::typing_view_editor(object) : nullptr; }
lv_obj_t* lv_advanced_keyboard_get_keyboard(lv_obj_t* object) { return Data(object) ? espos::keyboard::view::typing_view_keyboard(object) : nullptr; }
bool lv_advanced_keyboard_set_language(lv_obj_t* object, const char* language) {
    auto* state = Data(object);
    if (!state || !language || state->changing_language) return false;
    if (!state->languages.empty()) {
        for (size_t index = 0; index < state->languages.size(); ++index)
            if (!std::strcmp(state->languages[index].language, language)) return SelectProfile(*state, index);
        return false;
    }
    const auto instance = state->instance;
    if (!espos::keyboard::view::set_typing_view_language(object, language) || !Alive(object, instance)) return false;
    state->styled_font = nullptr;
    Style(*state); if (!Alive(object, instance)) return false;
    InvalidateSpelling(*state); return Alive(object, instance);
}
const char* lv_advanced_keyboard_get_language(lv_obj_t* object) { return Data(object) ? espos::keyboard::keyboard_language(espos::keyboard::view::typing_view_keyboard(object)) : ""; }
size_t lv_advanced_keyboard_language_count(void) { return espos::keyboard::keyboard_language_count(); }
const char* lv_advanced_keyboard_language_id(size_t index) { return espos::keyboard::keyboard_language_id(index); }
const char* lv_advanced_keyboard_language_name(size_t index) { return espos::keyboard::keyboard_language_name(index); }
bool lv_advanced_keyboard_set_language_profiles(lv_obj_t* object,
    const lv_advanced_keyboard_language_profile_t* profiles, size_t count, const char* initial_language)
{
    auto* state = Data(object); return state && SetProfiles(*state, profiles, count, initial_language);
}
size_t lv_advanced_keyboard_get_language_profile_count(lv_obj_t* object)
{ const auto* state = Data(object); return state ? state->languages.size() : 0; }
const char* lv_advanced_keyboard_get_language_profile_language(lv_obj_t* object, size_t index)
{ const auto* state = Data(object); return state && index < state->languages.size() ? state->languages[index].language : nullptr; }
lv_obj_t* lv_advanced_keyboard_get_language_button(lv_obj_t* object)
{ return Data(object) ? espos::keyboard::view::typing_view_language_button(object) : nullptr; }
void lv_advanced_keyboard_set_right_to_left(lv_obj_t* object, bool enabled) { if (Data(object)) espos::keyboard::view::set_typing_view_right_to_left(object, enabled); }
bool lv_advanced_keyboard_get_right_to_left(lv_obj_t* object) { return Data(object) && espos::keyboard::view::typing_view_right_to_left(object); }
bool lv_advanced_keyboard_bind_textarea(lv_obj_t* object, lv_obj_t* field)
{
    auto* state = Data(object);
    if (!state || !field || !lv_obj_has_class(field, &lv_textarea_class)) return false;
    if (std::find(state->fields.begin(), state->fields.end(), field) != state->fields.end()) return true;
    try { state->fields.push_back(field); } catch (...) { return false; }
    if (!lv_obj_add_event_cb(field, FieldEvent, LV_EVENT_ALL, state)) {
        state->fields.pop_back(); return false;
    }
    AttachSpelling(*state, field);
    return true;
}
bool lv_advanced_keyboard_set_textarea(lv_obj_t* object, lv_obj_t* field)
{
    auto* state = Data(object);
    if (!state || (field && !lv_advanced_keyboard_bind_textarea(object, field))) return false;
    return Activate(*state, field, field && lv_obj_has_state(field, LV_STATE_FOCUSED));
}
void lv_advanced_keyboard_close(lv_obj_t* object) { if (auto* state = Data(object)) Dismiss(state); }
bool lv_advanced_keyboard_is_dismissed(lv_obj_t* object) { auto* state = Data(object); return state && state->dismissed; }
void lv_advanced_keyboard_unbind_textarea(lv_obj_t* object, lv_obj_t* field)
{
    auto* state = Data(object);
    if (!state || !field) return;
    if (state->target == field && !Activate(*state, nullptr, false)) return;
    lv_obj_remove_event_cb_with_user_data(field, FieldEvent, state);
    ClearSpelling(*state, field);
    state->fields.erase(std::remove(state->fields.begin(), state->fields.end(), field), state->fields.end());
}
void lv_advanced_keyboard_unbind_all(lv_obj_t* object)
{
    auto* state = Data(object);
    if (!state) return;
    if (!Activate(*state, nullptr, false)) return;
    for (auto* field : state->fields) lv_obj_remove_event_cb_with_user_data(field, FieldEvent, state);
    ClearSpelling(*state);
    state->fields.clear();
}
size_t lv_advanced_keyboard_bound_textarea_count(lv_obj_t* object) { auto* state = Data(object); return state ? state->fields.size() : 0; }
lv_obj_t* lv_advanced_keyboard_bound_textarea(lv_obj_t* object, size_t index) { auto* state = Data(object); return state && index < state->fields.size() ? state->fields[index] : nullptr; }
void lv_advanced_keyboard_set_hide_on_defocus(lv_obj_t* object, bool enabled)
{
    if (auto* state = Data(object)) {
        state->hide_on_defocus = enabled;
        if (!enabled) lv_timer_pause(state->focus_timer);
    }
}
bool lv_advanced_keyboard_get_hide_on_defocus(lv_obj_t* object) { auto* state = Data(object); return state && state->hide_on_defocus; }
void lv_advanced_keyboard_set_predictor(lv_obj_t* object, lv_advanced_keyboard_predictor_t* predictor)
{
    if (auto* state = Data(object)) {
        if (state->changing_language || (!state->languages.empty() && predictor && predictor == state->predictor)) return;
        const auto instance = state->instance;
        CloseLanguageMenu(*state);
        if (!espos::keyboard::view::set_typing_view_language_button(object, nullptr, nullptr) || !Alive(object, instance)) return;
        state->languages.clear(); state->active_language = SIZE_MAX;
#if LVSERIAL_USE_ADVANCED_KEYBOARD_PREDICTION
        if (state->owned_predictor && state->owned_predictor != predictor) {
            lv_advanced_keyboard_predictor_destroy(state->owned_predictor);
            state->owned_predictor = nullptr;
        }
#endif
        state->predictor = predictor;
        InvalidateSpelling(*state);
        UpdateLookup(*state);
    }
}
lv_advanced_keyboard_predictor_t* lv_advanced_keyboard_get_predictor(lv_obj_t* object) { auto* state = Data(object); return state ? state->predictor : nullptr; }
void lv_advanced_keyboard_set_autocorrect(lv_obj_t* object, bool enabled) { if (auto* state = Data(object)) { state->autocorrect = enabled; UpdateLookup(*state); } }
bool lv_advanced_keyboard_get_autocorrect(lv_obj_t* object) { auto* state = Data(object); return state && state->autocorrect; }
void lv_advanced_keyboard_set_spellcheck(lv_obj_t* object, bool enabled) { if (auto* state = Data(object)) { state->spellcheck = enabled; InvalidateSpelling(*state); } }
bool lv_advanced_keyboard_get_spellcheck(lv_obj_t* object) { auto* state = Data(object); return state && state->spellcheck; }
void lv_advanced_keyboard_set_autocorrect_threshold(lv_obj_t* object, double value) { if (auto* state = Data(object)) if (std::isfinite(value) && value >= 0 && value <= 1) { state->autocorrect_threshold = value; UpdateLookup(*state); } }
double lv_advanced_keyboard_get_autocorrect_threshold(lv_obj_t* object) { auto* state = Data(object); return state ? state->autocorrect_threshold : 0.9; }
void lv_advanced_keyboard_set_text(lv_obj_t* object,const char* text)
{
    auto* entry=lv_advanced_keyboard_get_textarea(object);
    if (!entry) return;
    if (!text) text="";
    const auto limit=lv_textarea_get_max_length(entry);
    const auto bytes=limit?PrefixBytes(text,limit):0;
    if (limit && text[bytes]) {
        // Pre-limit the source as well as the label. Native textarea password
        // storage must receive the same bounded string that is displayed.
        if (auto* prefix=CopyPrefix(text,bytes)) { lv_textarea_set_text(entry,prefix);lv_free(prefix); }
    }
    else lv_textarea_set_text(entry,text);
}
const char* lv_advanced_keyboard_get_text(lv_obj_t* object) { auto* entry=lv_advanced_keyboard_get_textarea(object);return entry?lv_textarea_get_text(entry):""; }
void lv_advanced_keyboard_set_placeholder(lv_obj_t* object,const char* text) { if(auto* entry=lv_advanced_keyboard_get_textarea(object))lv_textarea_set_placeholder_text(entry,text?text:""); }
const char* lv_advanced_keyboard_get_placeholder(lv_obj_t* object) { auto* entry=lv_advanced_keyboard_get_textarea(object);const auto* text=entry?lv_textarea_get_placeholder_text(entry):nullptr;return text?text:""; }
void lv_advanced_keyboard_set_password(lv_obj_t* object,bool enabled) { if(auto* entry=lv_advanced_keyboard_get_textarea(object)){espos::keyboard::view::reset_typing_view_composition(object);lv_textarea_set_password_mode(entry,enabled);} }
bool lv_advanced_keyboard_get_password(lv_obj_t* object) { auto* entry=lv_advanced_keyboard_get_textarea(object);return entry && lv_textarea_get_password_mode(entry); }
void lv_advanced_keyboard_set_max_length(lv_obj_t* object,uint32_t length)
{
    auto* entry=lv_advanced_keyboard_get_textarea(object);
    if (!entry) return;
    const auto* text=lv_textarea_get_text(entry);
    const auto bytes=length?PrefixBytes(text,length):0;
    char* prefix=nullptr;
    if (length && text[bytes]) {
        // Allocate only the retained UTF-8 prefix, once; shrinking a large
        // document never needs a full-text copy or repeated character deletes.
        prefix=CopyPrefix(text,bytes);
        if (!prefix) return;
    }
    lv_textarea_set_max_length(entry,length);
    if (prefix) { lv_textarea_set_text(entry,prefix);lv_free(prefix); }
}
uint32_t lv_advanced_keyboard_get_max_length(lv_obj_t* object) { auto* entry=lv_advanced_keyboard_get_textarea(object);return entry?lv_textarea_get_max_length(entry):0; }
void lv_advanced_keyboard_set_key_background(lv_obj_t* object,lv_color_t color) { if(auto* state=Data(object)){state->background=color;Style(*state);} }
lv_color_t lv_advanced_keyboard_get_key_background(lv_obj_t* object) { auto* state=Data(object);return state?state->background:lv_color_white(); }
void lv_advanced_keyboard_set_key_foreground(lv_obj_t* object,lv_color_t color) { if(auto* state=Data(object)){state->foreground=color;Style(*state);} }
lv_color_t lv_advanced_keyboard_get_key_foreground(lv_obj_t* object) { auto* state=Data(object);return state?state->foreground:lv_color_black(); }
void lv_advanced_keyboard_set_key_radius(lv_obj_t* object,int32_t radius) { if(auto* state=Data(object)){state->radius=std::clamp<int32_t>(radius,0,32767);Style(*state);} }
int32_t lv_advanced_keyboard_get_key_radius(lv_obj_t* object) { auto* state=Data(object);return state?state->radius:6; }
void lv_advanced_keyboard_set_suggestion_lookup(lv_obj_t* object,lv_advanced_keyboard_lookup_t lookup,void* context)
{
    if(auto* state=Data(object)) {
        state->lookup=lookup;state->context=context;
        UpdateLookup(*state);
    }
}
}
