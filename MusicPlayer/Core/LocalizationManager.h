#pragma once
#include <string>
#include <unordered_map>
#include <vector>

namespace Audio {
    struct LanguageInfo {
        std::string code;
        std::string displayName;
    };

    class Loc {
    public:
        static void LoadLanguage(const std::string& langCode);

        static const char* Get(const char* key);

        static std::string GetCurrentLanguage() { return s_currentLang; }

        static std::vector<LanguageInfo> GetAvailableLanguages();

    private:
        static std::unordered_map<std::string, std::string> s_dict;
        static std::string s_currentLang;
    };
}