#include "SuggestionText.h"
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
namespace Text = espos::keyboard::detail;
void Check(bool condition, const char* message)
{ if (!condition) throw std::runtime_error(message); }
void Set(lv_obj_t* field, const char* text, int32_t caret)
{ lv_textarea_set_text(field, text); lv_textarea_set_cursor_pos(field, caret); }
void Limits(lv_obj_t* field)
{
    Set(field, "helo world", 2);
    lv_textarea_set_max_length(field, 10);
    auto input = Text::capture_suggestion_text(field);
    Check(!Text::can_accept_suggestion(field, input, "hello", false), "An oversized corrected word was advertised as acceptable");
    Check(!Text::accept_suggestion(field, input, "hello", false) && std::string(lv_textarea_get_text(field)) == "helo world" &&
        lv_textarea_get_cursor_pos(field) == 2, "A correction truncated a neighboring word at max_length");
    lv_textarea_set_max_length(field, 5);
    Set(field, "helo", 4); input = Text::capture_suggestion_text(field);
    Check(Text::can_accept_suggestion(field, input, "hello") && Text::accept_suggestion(field, input, "hello") &&
        std::string(lv_textarea_get_text(field)) == "hello" && lv_textarea_get_cursor_pos(field) == 5,
        "An optional trailing space prevented a word that exactly fits max_length");
    lv_textarea_set_max_length(field, 0);
    Set(field, "helo", 4);
    lv_textarea_set_accepted_chars(field, "abcdefghijklmnopqrstuvwxyz"); input = Text::capture_suggestion_text(field);
    Check(Text::accept_suggestion(field, input, "hello") && std::string(lv_textarea_get_text(field)) == "hello",
        "An alphabet-only field rejected a valid word because its optional space is forbidden");
    lv_textarea_set_accepted_chars(field, nullptr);
    Set(field, "helo world", 2);
    lv_textarea_set_accepted_chars(field, "abcdefghijklmnopqrstuvwxyz"); input = Text::capture_suggestion_text(field);
    Check(!Text::accept_suggestion(field, input, "hello", false) && std::string(lv_textarea_get_text(field)) == "helo world",
        "Replacing a word stripped existing surrounding characters through accepted_chars");
    lv_textarea_set_accepted_chars(field, "");
    Set(field, "helo", 2); input = Text::capture_suggestion_text(field);
    Check(Text::accept_suggestion(field, input, "hello", false) && std::string(lv_textarea_get_text(field)) == "hello",
        "An empty accepted_chars setting did not remain unrestricted");
}
void WholeWords(lv_obj_t* field)
{
    Set(field, u8"é helo café", 4);
    auto input = Text::capture_suggestion_text(field);
    Check(input.prefix == "he" && input.text.substr(input.start, input.end - input.start) == "helo", "Caret did not capture the whole misspelled word");
    Check(Text::accept_suggestion(field, input, "hello", false) && std::string(lv_textarea_get_text(field)) == u8"é hello café" &&
        lv_textarea_get_cursor_pos(field) == 7, "Whole-word replacement lost UTF-8 neighbors or used byte caret positions");
    Set(field, "teh,  next", 1); input = Text::capture_suggestion_text(field);
    Check(Text::accept_suggestion(field, input, "the", false) && std::string(lv_textarea_get_text(field)) == "the,  next" &&
        lv_textarea_get_cursor_pos(field) == 3, "Correction changed punctuation or multiple existing spaces");
    Set(field, "teh", 0); input = Text::capture_suggestion_text(field);
    Check(input.prefix.empty() && input.start == 0 && input.end == 3 && Text::accept_suggestion(field, input, "the", false) &&
        std::string(lv_textarea_get_text(field)) == "the", "A cursor at word start failed to replace its entire word");
    std::size_t byte = 0; uint32_t character = 0; Text::WordSpan span;
    const std::string text = u8"é l’heure क्‍ष 你好";
    unsigned words = 0;
    while (Text::next_word(text, byte, character, span, true)) {
        Check(span.start < span.end && span.first < span.last, "Word scanning returned an empty range"); ++words;
    }
    Check(words == 5, "Spellcheck word scanning lost apostrophes, Indic joiners, or Han token boundaries");
}
}

int main()
{
    try {
        lv_init(); auto* display = lv_display_create(320, 240);
        Check(display != nullptr, "Cannot create a test display");
        auto* field = lv_textarea_create(lv_screen_active());
        Limits(field); WholeWords(field);
        lv_obj_delete(field); lv_display_delete(display); lv_deinit();
        std::cout << "Whole-word UTF-8 replacement, target constraints and non-mutating fit checks passed\n";
        return 0;
    }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
