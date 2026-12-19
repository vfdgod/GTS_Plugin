#pragma once

namespace GTS::L10n {

    void Init();
    bool Reload();
    void SyncWithConfig();

    bool IsEnabled();
    size_t GetEntryCount();
    std::string GetLoadedLanguage();
    std::string GetLoadedPath();
    std::string GetLastStatus();
    std::vector<std::string> GetAvailableLanguages();

    // Direct exact translation (no ImGui ## ID processing).
    const char* Text(const char* a_text);
    std::string TextStr(std::string_view a_text);

    // Exact lookup returning pointer to stable translated string, or nullptr if not translated.
    const std::string* FindExact(const char* a_begin, const char* a_end = nullptr);

    // ImGui widget label translation preserving ## / ### widget IDs.
    const char* Label(const char* a_label);

    // Printf format-string translation with strict conversion-specifier validation.
    const char* Format(const char* a_fmt);

    // Tooltip translation returning a literal-safe string (unescapes %% -> %) for SetTooltip("%s", ...).
    const char* TooltipText(const char* a_tip);

}
