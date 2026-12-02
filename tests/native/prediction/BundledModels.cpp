#include "PredictionModel.h"
#include "PredictionPrefix.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace prediction = espos::keyboard::prediction;
namespace fs = std::filesystem;

static std::vector<std::uint8_t> Read(const fs::path& path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input) throw std::runtime_error("Cannot open bundled asset: " + path.u8string());
    const auto size = input.tellg();
    if (size < 0 || size > 16 * 1024 * 1024) throw std::runtime_error("Invalid bundled asset size");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    input.seekg(0);
    if (!bytes.empty()) input.read(reinterpret_cast<char*>(bytes.data()), bytes.size());
    if (!input) throw std::runtime_error("Cannot read bundled asset");
    return bytes;
}

static void CheckSuggestions(const prediction::Model& model, const prediction::Suggestion* words, std::size_t count) {
    if (!count || count > prediction::kSuggestionCount) throw std::runtime_error("Bundled model returned no suggestions");
    for (std::size_t i = 0; i < count; ++i) {
        if (words[i].Word().empty() || !model.ContainsWord(words[i].Word()) || !words[i].mass)
            throw std::runtime_error("Bundled model returned a word outside its vocabulary");
        for (std::size_t j = 0; j < i; ++j)
            if (words[j].Word() == words[i].Word()) throw std::runtime_error("Duplicate bundled suggestion");
    }
}

int main(int argc, char** argv) {
    try {
        if (argc != 2) throw std::runtime_error("Usage: bundled_model_runtime MODELS_DIRECTORY");
        std::vector<fs::path> files;
        for (const auto& entry : fs::directory_iterator(fs::u8path(argv[1])))
            if (entry.is_regular_file() && entry.path().extension() == ".ngtr") files.push_back(entry.path());
        std::sort(files.begin(), files.end());
        if (files.empty()) throw std::runtime_error("No bundled models found");
        std::size_t bytes = 0, scored = 0;
        for (const auto& path : files) {
            auto index_path = path;
            index_path.replace_extension(".ngix");
            const auto trie = Read(path), index = Read(index_path);
            prediction::Model model;
            if (!model.Open(trie.data(), trie.size(), index.data(), index.size()) || model.FormatVersion() != 4)
                throw std::runtime_error("Native model/index validation failed: " + path.filename().u8string());
            prediction::PrefixScratch scratch{};
            std::array<prediction::Suggestion, prediction::kSuggestionCount> initial{}, candidates{};
            auto count = prediction::Suggest(model, scratch, {}, {}, {}, initial.data());
            CheckSuggestions(model, initial.data(), count);
            if (model.HasLanguageScores()) {
                ++scored;
                const double log_probability = model.ConditionalLogProbability(initial[0].Word());
                if (!std::isfinite(log_probability) || log_probability > 0)
                    throw std::runtime_error("Invalid bundled unigram probability");
            }
            const auto word = initial[0].Word();
            const auto first = static_cast<unsigned char>(word.front());
            const std::size_t character_bytes = first < 0x80 ? 1 : first < 0xe0 ? 2 : first < 0xf0 ? 3 : 4;
            if (word.size() < character_bytes) throw std::runtime_error("Invalid UTF-8 suggestion");
            const auto prefix = word.substr(0, character_bytes);
            count = prediction::Suggest(model, scratch, prefix, {}, {}, candidates.data());
            CheckSuggestions(model, candidates.data(), count);
            for (std::size_t i = 0; i < count; ++i)
                if (candidates[i].Word().substr(0, prefix.size()) != prefix)
                    throw std::runtime_error("Bundled completion ignored its prefix");
            count = prediction::Suggest(model, scratch, {}, initial[0].Word(), initial[1].Word(), candidates.data());
            CheckSuggestions(model, candidates.data(), count);
            bytes += trie.size() + index.size();
        }
        std::cout << "Native bundled validation: " << files.size() << " model/index pairs, " << scored
                  << " scored models, " << bytes << " bytes; spelling, completion and contextual suggestions passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
