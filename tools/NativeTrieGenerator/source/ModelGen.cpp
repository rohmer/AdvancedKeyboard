#include "Generator.h"
#include <chrono>
#include <csignal>
#include <fstream>
#include <iostream>
#include <string>
#include "../Utils/ExecutablePaths.h"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <poll.h>
#include <unistd.h>
#endif

namespace {
std::atomic_bool cancelled{false};
void Stop(int) { cancelled.store(true, std::memory_order_relaxed); }
class InputCancellation {
    std::atomic_bool done{false};
    std::thread worker;
public:
    InputCancellation() : worker([this] {
        std::string pending;
        while (!done.load(std::memory_order_relaxed)) {
            char bytes[128]; std::size_t count = 0;
#ifdef _WIN32
            const auto input = GetStdHandle(STD_INPUT_HANDLE); DWORD available = 0, received = 0;
            if (GetFileType(input) != FILE_TYPE_PIPE || !PeekNamedPipe(input, nullptr, 0, nullptr, &available, nullptr)) break;
            if (available && ReadFile(input, bytes, (std::min)(DWORD(sizeof bytes), available), &received, nullptr)) count = received;
#else
            pollfd input{STDIN_FILENO, POLLIN, 0};
            if (poll(&input, 1, 20) > 0) {
                if (input.revents & POLLIN) { const auto received = read(STDIN_FILENO, bytes, sizeof bytes); if (received <= 0) break; count = std::size_t(received); }
                else if (input.revents & (POLLHUP | POLLERR | POLLNVAL)) break;
            }
#endif
            for (std::size_t i = 0; i < count; ++i) {
                if (bytes[i] == '\n') { if (pending == "cancel" || pending == "cancel\r") cancelled = true; pending.clear(); }
                else if (pending.size() < 128) pending += bytes[i];
            }
            if (!count) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }) {}
    ~InputCancellation() { done = true; if (worker.joinable()) worker.join(); }
};
std::uint64_t Number(const std::string& value, const std::string& flag) {
    if (value.empty() || value.front() == '-') throw std::invalid_argument("Invalid " + flag);
    if (value.empty() || value.find_first_not_of("0123456789") != std::string::npos) throw std::invalid_argument(flag + " requires an unsigned integer");
    std::size_t used = 0; const auto result = std::stoull(value, &used); if (used != value.size()) throw std::invalid_argument("Invalid " + flag); return result;
}
}
int ModelGenMain(int argc, char** argv) {
    try {
        namespace fs = std::filesystem;
        LanguageModels::Options options;
        // Match Corpus Workbench's CLI: omitted budget is unlimited, --compact
        // and --low-memory select v3 and external counting explicitly.
        options.maximumBytes.reset(); options.compact = false; options.lowMemory = false;
        const auto directory = ApplicationPaths::ExecutableDirectory();
        std::vector<fs::path> candidates = {directory / "language-models/wordlists", directory / "wordlists", directory.parent_path() / "wordlists"};
#ifdef __APPLE__
        // Installed CLI tools live in Contents/MacOS, while their data belongs
        // in Contents/Resources. Keep the standalone build's fallbacks too.
        if (directory.filename() == "MacOS" && directory.parent_path().filename() == "Contents")
            candidates.insert(candidates.begin(), directory.parent_path() / "Resources/language-models/wordlists");
#endif
        for (const auto& candidate : candidates)
            if (fs::is_directory(candidate)) { options.wordListDirectory = candidate; break; }
        std::vector<fs::path> offensiveCandidates = {directory / "language-models/offensive", directory / "offensive"};
#ifdef __APPLE__
        if (directory.filename() == "MacOS" && directory.parent_path().filename() == "Contents")
            offensiveCandidates.insert(offensiveCandidates.begin(), directory.parent_path() / "Resources/language-models/offensive");
#endif
        for (const auto& candidate : offensiveCandidates)
            if (fs::is_directory(candidate)) { options.offensiveWordListDirectory = candidate; break; }
        bool inputs = false;
        for (int index = 1; index < argc; ++index) {
            const std::string flag = argv[index];
            if (inputs || flag.empty() || flag.front() != '-') { options.inputs.push_back(fs::u8path(flag)); continue; }
            if (flag == "--") { inputs = true; continue; }
            if (flag == "--capabilities") {
                std::cout << "{\"version\":1,\"formats\":[\"legacy\",\"compact\",\"radix\"],\"smoothing\":[\"counts\",\"modified-kn\"],\"languages\":[\"en\",\"es\",\"pt\",\"fr\",\"de\",\"el\",\"ar\",\"hi\",\"zh\",\"bn\",\"id\",\"ur\",\"ru\"],\"memoryBudget\":true,\"batchProfiles\":true,\"offensiveFiltering\":true}\n";
                return 0;
            }
            if (flag == "--help" || flag == "-h") {
                std::cout << "UICreatorModelGen --trie-output FILE [--language en|es|pt|fr|de|el|ar|hi|zh|bn|id|ur|ru] [--trie-size BYTES] [--workers N] [--memory-mib N] [--format radix|compact|legacy] [--smoothing modified-kn|counts] [--profile-sizes BYTES,BYTES] [--low-memory] [--compact] [--no-cache] [--keep-offensive-words] [--offensive-wordlists DIR] -- CORPUS...\n"; return 0;
            }
            if (flag == "--no-subdirectories") { options.recursive = false; continue; }
            if (flag == "--keep-offensive-words") { options.removeOffensiveWords = false; continue; }
            if (flag == "--no-cache") { options.useCache = false; continue; }
            if (flag == "--no-training-cache") { options.useTrainingCache = false; continue; }
            if (flag == "--no-wordlist" || flag == "--no-word-list") { options.useWordList = false; continue; }
            if (flag == "--low-memory") { options.lowMemory = true; continue; }
            if (flag == "--compact") { options.compact = true; options.format = LanguageModels::ModelFormat::Compatibility; continue; }
            if (index + 1 >= argc) throw std::invalid_argument("Missing value for " + flag);
            const std::string value = argv[++index];
            if (flag == "--trie-output") options.trieOutput = fs::u8path(value);
            else if (flag == "--file" || flag == "-f") options.inputs.push_back(fs::u8path(value));
            else if (flag == "--json-output" || flag == "--output" || flag == "-o") options.jsonOutput = fs::u8path(value);
            else if (flag == "--language") options.language = value;
            else if (flag == "--workers") { const auto count = Number(value, flag); if (count > 1024) throw std::invalid_argument("Worker count exceeds 1024"); options.workers = static_cast<unsigned>(count); }
            else if (flag == "--memory-mib") { const auto count = Number(value, flag); if (count > UINT64_MAX / (1024 * 1024)) throw std::invalid_argument("Memory budget is too large"); options.memoryBytes = count * 1024 * 1024; }
            else if (flag == "--format") {
                if (value == "radix") { options.format = LanguageModels::ModelFormat::Radix; options.compact = true; }
                else if (value == "compact" || value == "legacy") { options.format = LanguageModels::ModelFormat::Compatibility; options.compact = value == "compact"; }
                else throw std::invalid_argument("Format must be radix, compact or legacy");
            }
            else if (flag == "--smoothing") {
                if (value == "modified-kn") options.smoothing = LanguageModels::Smoothing::ModifiedKneserNey;
                else if (value == "counts") options.smoothing = LanguageModels::Smoothing::Counts;
                else throw std::invalid_argument("Smoothing must be modified-kn or counts");
            }
            else if (flag == "--profile-sizes") {
                std::size_t start = 0;
                for (;;) { const auto end = value.find(',', start); const auto item = value.substr(start, end == std::string::npos ? end : end - start); options.profileSizes.push_back(Number(item, flag)); if (end == std::string::npos) break; start = end + 1; }
            }
            else if (flag == "--trie-size") options.maximumBytes = Number(value, flag);
            else if (flag == "--unigrams") options.limits[0] = Number(value, flag);
            else if (flag == "--bigrams") options.limits[1] = Number(value, flag);
            else if (flag == "--trigrams") options.limits[2] = Number(value, flag);
            else if (flag == "--chunk-entries") { const auto count = Number(value, flag); if (count > SIZE_MAX) throw std::invalid_argument("Count chunk exceeds this platform's address space"); options.chunkEntries = std::size_t(count); }
            else if (flag == "--offensive-wordlists") options.offensiveWordListDirectory = fs::u8path(value);
            else if (flag == "--wordlist-dir") options.wordListDirectory = fs::u8path(value);
            else if (flag == "--word-list" || flag == "--wordlist") options.wordListPath = fs::u8path(value);
            else if (flag == "--cache-directory" || flag == "--cache-dir") options.cacheDirectory = fs::u8path(value);
            else if (flag == "--scratch-directory") options.scratchDirectory = fs::u8path(value);
            else throw std::invalid_argument("Unknown option " + flag);
        }
        std::signal(SIGINT, Stop); std::signal(SIGTERM, Stop); InputCancellation cancellation;
        const auto result = LanguageModels::Generate(options, [](const auto& progress) {
            std::cout << "@progress\t" << progress.percent << '\t' << progress.stage << std::endl;
        }, &cancelled);
        std::cout << "@result\t" << result.counts[0] << '\t' << result.counts[1] << '\t' << result.counts[2] << '\t' << result.trieBytes << std::endl;
        std::cout << "@metrics\tworkers\t" << result.effectiveWorkers << "\ttrainingCacheHit\t" << result.trainingCacheHit
                  << "\tindexBytes\t" << result.indexBytes << "\tlogicalNodes\t" << result.logicalNodes << "\tphysicalNodes\t" << result.physicalNodes << std::endl;
        for (const auto& path : result.profileOutputs) std::cout << "@profile\t" << path.u8string() << std::endl;
        return 0;
    } catch (const LanguageModels::Cancelled& error) { std::cerr << error.what() << '\n'; return 130; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
    std::vector<std::string> strings; strings.reserve(argc);
    for (int index = 0; index < argc; ++index) {
        const auto size = WideCharToMultiByte(CP_UTF8, 0, argv[index], -1, nullptr, 0, nullptr, nullptr);
        if (!size) return 1;
        std::string value(static_cast<std::size_t>(size), '\0');
        WideCharToMultiByte(CP_UTF8, 0, argv[index], -1, value.data(), size, nullptr, nullptr); value.pop_back(); strings.push_back(std::move(value));
    }
    std::vector<char*> arguments; arguments.reserve(argc); for (auto& value : strings) arguments.push_back(value.data());
    return ModelGenMain(argc, arguments.data());
}
#else
int main(int argc, char** argv) { return ModelGenMain(argc, argv); }
#endif
