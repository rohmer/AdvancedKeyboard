#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "lvgl.h"

namespace espos::keyboard::detail {

// Views borrow the textarea text until it is edited. The replacement range
// uses byte offsets, while the caret uses LVGL's character index.
struct SuggestionText {
    std::string_view text;
    std::string_view prefix;
    std::string_view previous;
    std::string_view older;
    std::size_t start = 0;
    std::size_t end = 0;
    std::uint32_t caret = 0;
    bool selected = false;
};

struct WordSpan {
    std::size_t start = 0, end = 0;
    std::uint32_t first = 0, last = 0;
};
// Single forward UTF-8 scan, shared by spellchecking and caret replacement.
// Offsets are bytes and [first,last) are LVGL character indices.
bool next_word(std::string_view text, std::size_t& byte, std::uint32_t& character,
               WordSpan& result, bool hanTokens = false);
std::uint32_t next_scalar(std::string_view text, std::size_t& byte);

SuggestionText capture_suggestion_text(lv_obj_t* textarea, bool hanTokens = false);
std::size_t display_suggestion(const SuggestionText& input, std::string_view raw,
                               char* output, std::size_t capacity);
std::size_t display_suggestion(const SuggestionText& input, std::string_view raw,
                               char* output, std::size_t capacity, std::string_view preparedPrefix);
bool accept_suggestion(lv_obj_t* textarea, const SuggestionText& input, std::string_view word,
                       bool add_space = true, bool hanTokens = false);
bool can_accept_suggestion(lv_obj_t* textarea, const SuggestionText& input, std::string_view word,
                           bool add_space = true, bool hanTokens = false);

}  // namespace espos::keyboard::detail
