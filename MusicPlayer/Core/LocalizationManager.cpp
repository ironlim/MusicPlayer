#include "LocalizationManager.h"
#include "ConfigManager.h"
#include "../Utils/CommonUtils.h"
#include <fstream>
#include <filesystem>
#include <nlohmann/json.hpp>

namespace Audio {
    std::unordered_map<std::string, std::string> Loc::s_dict;
    std::string Loc::s_currentLang = "en_US";

    void Loc::LoadLanguage(const std::string& langCode) {
        s_currentLang = langCode;
        s_dict.clear();

        std::string localesDir = ConfigManager::GetAppDataDirectory() + "\\assets\\locales";
        std::filesystem::create_directories(CommonUtils::Utf8ToWide(localesDir));

        std::string langFile = localesDir + "\\" + langCode + ".json";
        std::wstring wLangFile = CommonUtils::Utf8ToWide(langFile);

        if (std::filesystem::exists(wLangFile)) {
            try {
                std::ifstream file(wLangFile);
                if (file.is_open()) {
                    nlohmann::json j;
                    file >> j;

                    for (auto& el : j.items()) {
                        if (el.value().is_string()) {    
                            s_dict[el.key()] = el.value().get<std::string>();
                        }
                    }
                }
            }
            catch (...) {
            }
        }
    }

    const char* Loc::Get(const char* key) {
        auto it = s_dict.find(key);
        if (it != s_dict.end()) {
            return it->second.c_str();
        }
        return key;
    }

    std::vector<LanguageInfo> Loc::GetAvailableLanguages() {
        std::vector<LanguageInfo> langs;
        std::string localesDir = ConfigManager::GetAppDataDirectory() + "\\assets\\locales";
        std::wstring wLocalesDir = CommonUtils::Utf8ToWide(localesDir);

        std::error_code ec;
        if (!std::filesystem::exists(wLocalesDir, ec)) return langs;

        for (const auto& entry : std::filesystem::directory_iterator(wLocalesDir, ec)) {
            if (entry.is_regular_file(ec) && entry.path().extension() == L".json") {
                std::string code = CommonUtils::WideToUtf8(entry.path().stem().wstring());
                std::string displayName = code;

                try {
                    std::ifstream file(entry.path());
                    if (file.is_open()) {
                        nlohmann::json j;
                        file >> j;
                        if (j.contains("LANGUAGE_DISPLAY_NAME") && j["LANGUAGE_DISPLAY_NAME"].is_string()) {
                            displayName = j["LANGUAGE_DISPLAY_NAME"].get<std::string>();
                        }
                    }
                }
                catch (...) {}

                langs.push_back({ code, displayName });
            }
        }
        return langs;
    }
}