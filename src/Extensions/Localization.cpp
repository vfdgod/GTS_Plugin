#include "Extensions/Localization.hpp"

#include "Config/Config.hpp"
#include "Config/Util/FileUtils.hpp"

namespace GTS::L10n {

    namespace {

        struct L10nStorage {
            absl::flat_hash_map<std::string, std::unique_ptr<std::string>> exact;
            absl::flat_hash_map<std::string, std::unique_ptr<std::string>> labelCache;
            absl::flat_hash_map<std::string, std::unique_ptr<std::string>> formatCache;
            absl::flat_hash_map<std::string, std::unique_ptr<std::string>> tooltipCache;
            std::string language;
            std::string path;
            std::string status;
        };

        std::shared_mutex g_mutex;
        std::unique_ptr<L10nStorage> g_storage = std::make_unique<L10nStorage>();
        std::vector<std::unique_ptr<L10nStorage>> g_retired;
        std::atomic<bool> g_enabled{ true };
        std::atomic<bool> g_hasEntries{ false };
        std::atomic<bool> g_initialized{ false };
        std::mutex g_languagesMutex;
        std::vector<std::string> g_availableLanguages;
        bool g_availableLanguagesInitialized = false;

        void RefreshAvailableLanguages() {
            std::vector<std::string> languages;
            const auto dir = FileUtils::_basePath / "Localization";
            std::error_code ec;
            if (std::filesystem::exists(dir, ec) && !ec && std::filesystem::is_directory(dir, ec)) {
                for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
                    if (ec) {
                        break;
                    }
                    if (entry.is_regular_file(ec) && entry.path().extension() == ".toml") {
                        languages.push_back(entry.path().stem().string());
                    }
                }
            }
            std::ranges::sort(languages);
            if (languages.empty()) {
                languages.push_back("zh_CN");
            }

            std::scoped_lock lock(g_languagesMutex);
            g_availableLanguages = std::move(languages);
            g_availableLanguagesInitialized = true;
        }

        std::string SanitizeLanguageCode(std::string_view a_lang) {
            std::string out;
            out.reserve(a_lang.size());
            for (char ch : a_lang) {
                const unsigned char uch = static_cast<unsigned char>(ch);
                if (std::isalnum(uch) || ch == '_' || ch == '-') {
                    out.push_back(ch);
                }
            }
            if (out.empty()) {
                return "zh_CN";
            }
            return out;
        }

        // Extracts normalized printf specifier signatures (ignoring literal %%).
        // Returns false if a dangerous specifier (%n) or malformed specifier is found.
        bool ExtractPrintfSpecifiers(std::string_view a_fmt, std::vector<std::string>& a_outSpecs) {
            a_outSpecs.clear();
            const size_t n = a_fmt.size();
            for (size_t i = 0; i < n; ++i) {
                if (a_fmt[i] != '%') {
                    continue;
                }
                if (i + 1 >= n) {
                    return false;
                }
                if (a_fmt[i + 1] == '%') {
                    ++i;
                    continue;
                }

                size_t j = i + 1;
                // Flags
                while (j < n && (a_fmt[j] == '-' || a_fmt[j] == '+' || a_fmt[j] == ' ' || a_fmt[j] == '#' || a_fmt[j] == '0')) {
                    ++j;
                }

                std::string spec;
                // Width
                if (j < n && a_fmt[j] == '*') {
                    spec.push_back('*');
                    ++j;
                } else {
                    while (j < n && std::isdigit(static_cast<unsigned char>(a_fmt[j]))) {
                        ++j;
                    }
                }

                // Precision
                if (j < n && a_fmt[j] == '.') {
                    ++j;
                    if (j < n && a_fmt[j] == '*') {
                        spec.append(".*");
                        ++j;
                    } else {
                        while (j < n && std::isdigit(static_cast<unsigned char>(a_fmt[j]))) {
                            ++j;
                        }
                    }
                }

                // Length modifier
                if (j < n) {
                    const char c = a_fmt[j];
                    if (c == 'h' || c == 'l') {
                        spec.push_back(c);
                        ++j;
                        if (j < n && a_fmt[j] == c) {
                            spec.push_back(c);
                            ++j;
                        }
                    } else if (c == 'j' || c == 'z' || c == 't' || c == 'L') {
                        spec.push_back(c);
                        ++j;
                    } else if (c == 'I') {
                        if (j + 2 < n && ((a_fmt[j + 1] == '6' && a_fmt[j + 2] == '4') || (a_fmt[j + 1] == '3' && a_fmt[j + 2] == '2'))) {
                            spec.append(a_fmt.substr(j, 3));
                            j += 3;
                        } else {
                            spec.push_back(c);
                            ++j;
                        }
                    }
                }

                if (j >= n) {
                    return false;
                }

                const char conv = a_fmt[j];
                switch (conv) {
                    case 'd':
                    case 'i':
                        spec.push_back('d');
                        break;
                    case 'u':
                    case 'o':
                    case 'x':
                    case 'X':
                        spec.push_back('u');
                        break;
                    case 'f':
                    case 'F':
                    case 'e':
                    case 'E':
                    case 'g':
                    case 'G':
                    case 'a':
                    case 'A':
                        spec.push_back('f');
                        break;
                    case 'c':
                    case 's':
                    case 'p':
                        spec.push_back(conv);
                        break;
                    default:
                        return false; // Reject %n and unknown conversion specifiers
                }

                a_outSpecs.push_back(std::move(spec));
                i = j;
            }
            return true;
        }

        std::string EscapePercentForPrintf(std::string_view a_text) {
            std::string out;
            out.reserve(a_text.size() + 8);
            for (char ch : a_text) {
                out.push_back(ch);
                if (ch == '%') {
                    out.push_back('%');
                }
            }
            return out;
        }

        std::string UnescapeDoublePercent(std::string_view a_text) {
            std::string out;
            out.reserve(a_text.size());
            for (size_t i = 0; i < a_text.size(); ++i) {
                if (a_text[i] == '%' && i + 1 < a_text.size() && a_text[i + 1] == '%') {
                    out.push_back('%');
                    ++i;
                } else {
                    out.push_back(a_text[i]);
                }
            }
            return out;
        }

        bool LoadIntoStorage(const std::string& a_lang) {
            const std::string cleanLang = SanitizeLanguageCode(a_lang);
            const auto filePath = FileUtils::_basePath / "Localization" / (cleanLang + ".toml");

            auto next = std::make_unique<L10nStorage>();
            next->language = cleanLang;
            next->path = filePath.string();

            std::error_code ec;
            if (!std::filesystem::exists(filePath, ec) || ec) {
                next->status = "File not found: " + filePath.string();
                logger::warn("L10n: Localization file not found: {}", filePath.string());
                std::unique_lock lock(g_mutex);
                g_retired.push_back(std::move(g_storage));
                g_storage = std::move(next);
                g_hasEntries.store(false, std::memory_order_release);
                return false;
            }

            try {
                const auto parsed = toml::parse<toml::ordered_type_config>(filePath.string());
                const toml::ordered_table* stringsTable = nullptr;
                if (parsed.is_table() && parsed.contains("strings") && parsed.at("strings").is_table()) {
                    stringsTable = &parsed.at("strings").as_table();
                } else if (parsed.is_table()) {
                    stringsTable = &parsed.as_table();
                }

                if (stringsTable) {
                    next->exact.reserve(stringsTable->size());
                    for (const auto& [k, v] : *stringsTable) {
                        if (!v.is_string()) {
                            continue;
                        }
                        const auto& valStr = v.as_string();
                        if (!k.empty() && !valStr.empty()) {
                            next->exact.emplace(k, std::make_unique<std::string>(valStr));
                        }
                    }
                }

                const size_t count = next->exact.size();
                next->status = fmt::format("Loaded {} entries", count);
                logger::info("L10n: Loaded {} entries from {}", count, filePath.string());

                std::unique_lock lock(g_mutex);
                g_retired.push_back(std::move(g_storage));
                g_storage = std::move(next);
                g_hasEntries.store(count > 0, std::memory_order_release);
                return true;
            } catch (const toml::exception& e) {
                logger::error("L10n: Failed to parse {}: {}", filePath.string(), e.what());
                next->status = std::string("Parse error: ") + e.what();
                std::unique_lock lock(g_mutex);
                g_retired.push_back(std::move(g_storage));
                g_storage = std::move(next);
                g_hasEntries.store(false, std::memory_order_release);
                return false;
            } catch (const std::exception& e) {
                logger::error("L10n: Exception loading {}: {}", filePath.string(), e.what());
                next->status = std::string("Error: ") + e.what();
                std::unique_lock lock(g_mutex);
                g_retired.push_back(std::move(g_storage));
                g_storage = std::move(next);
                g_hasEntries.store(false, std::memory_order_release);
                return false;
            }
        }

    }

    void Init() {
        g_enabled.store(Config::Extensions.Localization.bEnable, std::memory_order_release);
        g_initialized.store(true, std::memory_order_release);
        LoadIntoStorage(Config::Extensions.Localization.sLanguage);
        RefreshAvailableLanguages();
    }

    bool Reload() {
        g_enabled.store(Config::Extensions.Localization.bEnable, std::memory_order_release);
        g_initialized.store(true, std::memory_order_release);
        const bool loaded = LoadIntoStorage(Config::Extensions.Localization.sLanguage);
        RefreshAvailableLanguages();
        return loaded;
    }

    void SyncWithConfig() {
        g_enabled.store(Config::Extensions.Localization.bEnable, std::memory_order_release);
        const std::string targetLang = SanitizeLanguageCode(Config::Extensions.Localization.sLanguage);
        bool needsLoad = !g_initialized.load(std::memory_order_acquire);
        if (!needsLoad) {
            std::shared_lock lock(g_mutex);
            if (!g_storage || g_storage->language != targetLang) {
                needsLoad = true;
            }
        }
        if (needsLoad) {
            g_initialized.store(true, std::memory_order_release);
            LoadIntoStorage(targetLang);
        }
    }

    bool IsEnabled() {
        return g_enabled.load(std::memory_order_acquire) && g_hasEntries.load(std::memory_order_acquire);
    }

    size_t GetEntryCount() {
        std::shared_lock lock(g_mutex);
        return g_storage ? g_storage->exact.size() : 0;
    }

    std::string GetLoadedLanguage() {
        std::shared_lock lock(g_mutex);
        return g_storage ? g_storage->language : std::string{};
    }

    std::string GetLoadedPath() {
        std::shared_lock lock(g_mutex);
        return g_storage ? g_storage->path : std::string{};
    }

    std::string GetLastStatus() {
        std::shared_lock lock(g_mutex);
        return g_storage ? g_storage->status : std::string{};
    }

    std::vector<std::string> GetAvailableLanguages() {
        {
            std::scoped_lock lock(g_languagesMutex);
            if (g_availableLanguagesInitialized) {
                return g_availableLanguages;
            }
        }

        RefreshAvailableLanguages();

        std::scoped_lock lock(g_languagesMutex);
        return g_availableLanguages;
    }

    const std::string* FindExact(const char* a_begin, const char* a_end) {
        if (!a_begin || a_begin[0] == '\0' || !IsEnabled()) {
            return nullptr;
        }
        const std::string_view key = a_end ? std::string_view(a_begin, static_cast<size_t>(a_end - a_begin)) : std::string_view(a_begin);
        if (key.empty()) {
            return nullptr;
        }

        std::shared_lock lock(g_mutex);
        if (!g_storage) {
            return nullptr;
        }
        const auto it = g_storage->exact.find(key);
        if (it == g_storage->exact.end()) {
            return nullptr;
        }
        return it->second.get();
    }

    const char* Text(const char* a_text) {
        if (const std::string* hit = FindExact(a_text, nullptr)) {
            return hit->c_str();
        }
        return a_text;
    }

    std::string TextStr(std::string_view a_text) {
        if (a_text.empty() || !IsEnabled()) {
            return std::string(a_text);
        }
        std::shared_lock lock(g_mutex);
        if (g_storage) {
            const auto it = g_storage->exact.find(a_text);
            if (it != g_storage->exact.end()) {
                return *it->second;
            }
        }
        return std::string(a_text);
    }

    const char* Label(const char* a_label) {
        if (!a_label || a_label[0] == '\0' || !IsEnabled()) {
            return a_label;
        }
        // Hidden-only ID label like "##foo"
        if (a_label[0] == '#' && a_label[1] == '#') {
            return a_label;
        }

        const std::string_view full(a_label);
        const size_t hashPos = full.find("##");
        const std::string_view visible = (hashPos == std::string_view::npos) ? full : full.substr(0, hashPos);
        if (visible.empty()) {
            return a_label;
        }

        // Fast read path: check labelCache or exact table
        {
            std::shared_lock lock(g_mutex);
            if (!g_storage) {
                return a_label;
            }
            if (const auto cit = g_storage->labelCache.find(full); cit != g_storage->labelCache.end()) {
                return cit->second ? cit->second->c_str() : a_label;
            }
        }

        // Slow write path (once per unique translated label)
        std::unique_lock lock(g_mutex);
        if (!g_storage) {
            return a_label;
        }
        if (const auto cit = g_storage->labelCache.find(full); cit != g_storage->labelCache.end()) {
            return cit->second ? cit->second->c_str() : a_label;
        }
        if (!g_storage->exact.contains(visible) &&
            (hashPos == std::string_view::npos || !g_storage->exact.contains(full))) {
            constexpr size_t MAX_CACHED_LABELS = 4096;
            if (g_storage->labelCache.size() < MAX_CACHED_LABELS) {
                g_storage->labelCache.emplace(std::string(full), nullptr);
            }
            return a_label;
        }

        std::string built;
        if (const auto vit = g_storage->exact.find(visible); vit != g_storage->exact.end()) {
            built = *vit->second;
            if (hashPos == std::string_view::npos) {
                built.append("###");
                built.append(full);
            } else {
                const std::string_view suffix = full.substr(hashPos);
                if (suffix.starts_with("###")) {
                    built.append(suffix);
                } else {
                    // Original ID was hash of the entire "Visible##Suffix" string.
                    built.append("###");
                    built.append(full);
                }
            }
        } else if (hashPos != std::string_view::npos) {
            if (const auto fit = g_storage->exact.find(full); fit != g_storage->exact.end()) {
                built = *fit->second;
                if (built.find("###") == std::string::npos) {
                    const std::string_view suffix = full.substr(hashPos);
                    if (suffix.starts_with("###")) {
                        built.append(suffix);
                    } else {
                        built.append("###");
                        built.append(full);
                    }
                }
            } else {
                return a_label;
            }
        } else {
            return a_label;
        }

        auto [it, _] = g_storage->labelCache.emplace(std::string(full), std::make_unique<std::string>(std::move(built)));
        return it->second->c_str();
    }

    const char* Format(const char* a_fmt) {
        if (!a_fmt || a_fmt[0] == '\0' || !IsEnabled()) {
            return a_fmt;
        }

        const std::string_view key(a_fmt);

        // Fast read path
        {
            std::shared_lock lock(g_mutex);
            if (!g_storage) {
                return a_fmt;
            }
            if (const auto cit = g_storage->formatCache.find(key); cit != g_storage->formatCache.end()) {
                return cit->second ? cit->second->c_str() : a_fmt;
            }
            if (!g_storage->exact.contains(key)) {
                return a_fmt;
            }
        }

        // Slow write path (validate printf specifiers once and cache result)
        std::unique_lock lock(g_mutex);
        if (!g_storage) {
            return a_fmt;
        }
        if (const auto cit = g_storage->formatCache.find(key); cit != g_storage->formatCache.end()) {
            return cit->second ? cit->second->c_str() : a_fmt;
        }

        const auto eit = g_storage->exact.find(key);
        if (eit == g_storage->exact.end()) {
            return a_fmt;
        }

        const std::string& translated = *eit->second;
        std::vector<std::string> srcSpecs;
        const bool srcOk = ExtractPrintfSpecifiers(key, srcSpecs);

        if (!srcOk) {
            g_storage->formatCache.emplace(std::string(key), nullptr);
            return a_fmt;
        }

        if (srcSpecs.empty()) {
            // Original has no format specifiers; escape any single '%' in translation so printf never crashes.
            std::string safe = translated.find('%') == std::string::npos ? translated : EscapePercentForPrintf(translated);
            auto [it, _] = g_storage->formatCache.emplace(std::string(key), std::make_unique<std::string>(std::move(safe)));
            return it->second->c_str();
        }

        std::vector<std::string> dstSpecs;
        if (!ExtractPrintfSpecifiers(translated, dstSpecs) || srcSpecs != dstSpecs) {
            logger::warn("L10n: Printf specifier mismatch for key '{}', falling back to original.", key);
            g_storage->formatCache.emplace(std::string(key), nullptr);
            return a_fmt;
        }

        auto [it, _] = g_storage->formatCache.emplace(std::string(key), std::make_unique<std::string>(translated));
        return it->second->c_str();
    }

    const char* TooltipText(const char* a_tip) {
        if (!a_tip || a_tip[0] == '\0') {
            return a_tip;
        }

        const char* raw = Text(a_tip);
        const std::string_view sv(raw);
        if (sv.find("%%") == std::string_view::npos) {
            return raw;
        }

        {
            std::shared_lock lock(g_mutex);
            if (g_storage) {
                if (const auto cit = g_storage->tooltipCache.find(sv); cit != g_storage->tooltipCache.end()) {
                    return cit->second->c_str();
                }
            }
        }

        std::unique_lock lock(g_mutex);
        if (!g_storage) {
            return raw;
        }
        if (const auto cit = g_storage->tooltipCache.find(sv); cit != g_storage->tooltipCache.end()) {
            return cit->second->c_str();
        }
        auto [it, _] = g_storage->tooltipCache.emplace(std::string(sv), std::make_unique<std::string>(UnescapeDoublePercent(sv)));
        return it->second->c_str();
    }

}
