#include "LyricsParser.h"
#include <fstream>
#include <sstream>
#include <algorithm>
#include <filesystem>
#include <windows.h>

#define TAGLIB_STATIC
#include <taglib/fileref.h>
#include <taglib/tfile.h>
#include <taglib/tpropertymap.h>

namespace Audio {

    static std::wstring Utf8ToWide(const std::string& str) {
        if (str.empty()) return L"";
        int size = MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, nullptr, 0);
        std::wstring wstr(size, 0);
        MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, &wstr[0], size);
        if (!wstr.empty() && wstr.back() == L'\0') wstr.pop_back();
        return wstr;
    }

    std::vector<LyricLine> LyricsParser::ParseLrcString(const std::string& lrcContent) {
        std::vector<LyricLine> result;
        std::istringstream stream(lrcContent);
        std::string line;

        while (std::getline(stream, line)) {
            if (line.empty()) continue;

            size_t openBracket = 0;
            while ((openBracket = line.find('[', openBracket)) != std::string::npos) {
                size_t closeBracket = line.find(']', openBracket);
                if (closeBracket == std::string::npos) break;

                std::string tag = line.substr(openBracket + 1, closeBracket - openBracket - 1);
                size_t colon = tag.find(':');

                if (colon != std::string::npos && std::isdigit(static_cast<unsigned char>(tag[0]))) {
                    try {
                        int minutes = std::stoi(tag.substr(0, colon));
                        double seconds = std::stod(tag.substr(colon + 1));
                        double totalSec = minutes * 60.0 + seconds;

                        std::string lyricText = line.substr(line.find_last_of(']') + 1);
                        while (!lyricText.empty() && (lyricText.front() == ' ' || lyricText.front() == '\t')) {
                            lyricText.erase(lyricText.begin());
                        }
                        while (!lyricText.empty() && (lyricText.back() == '\r' || lyricText.back() == '\n' || lyricText.back() == ' ')) {
                            lyricText.pop_back();
                        }

                        if (!lyricText.empty()) {
                            LyricLine lineItem;
                            lineItem.timestampSeconds = totalSec;

                            size_t sylOpen = 0;
                            std::string plainText;
                            std::vector<Syllable> parsedSyllables;

                            while ((sylOpen = lyricText.find('<', sylOpen)) != std::string::npos) {
                                size_t sylClose = lyricText.find('>', sylOpen);
                                if (sylClose == std::string::npos) break;

                                std::string sylTag = lyricText.substr(sylOpen + 1, sylClose - sylOpen - 1);
                                size_t sylColon = sylTag.find(':');

                                if (sylColon != std::string::npos && std::isdigit(static_cast<unsigned char>(sylTag[0]))) {
                                    try {
                                        int sMin = std::stoi(sylTag.substr(0, sylColon));
                                        double sSec = std::stod(sylTag.substr(sylColon + 1));
                                        double sylTime = sMin * 60.0 + sSec;

                                        size_t nextOpen = lyricText.find('<', sylClose + 1);
                                        std::string sylWord = (nextOpen != std::string::npos) ?
                                            lyricText.substr(sylClose + 1, nextOpen - sylClose - 1) :
                                            lyricText.substr(sylClose + 1);

                                        if (!sylWord.empty()) {
                                            Syllable s;
                                            s.startTimeSeconds = sylTime;
                                            s.text = sylWord;
                                            parsedSyllables.push_back(s);
                                            plainText += sylWord;
                                        }
                                    }
                                    catch (...) {}
                                }
                                sylOpen = sylClose + 1;
                            }

                            if (!parsedSyllables.empty()) {
                                for (size_t k = 0; k < parsedSyllables.size(); ++k) {
                                    if (k + 1 < parsedSyllables.size()) {
                                        parsedSyllables[k].durationSeconds = (std::max)(0.05, parsedSyllables[k + 1].startTimeSeconds - parsedSyllables[k].startTimeSeconds);
                                    }
                                    else {
                                        parsedSyllables[k].durationSeconds = 0.5;
                                    }
                                }
                                lineItem.syllables = parsedSyllables;
                                lineItem.text = plainText;
                                lineItem.hasSyllables = true;
                            }
                            else {
                                lineItem.text = lyricText;
                                lineItem.hasSyllables = false;
                            }

                            result.push_back(lineItem);
                        }
                    }
                    catch (const std::exception& e) {
                        OutputDebugStringA((std::string("[LyricsParser::ParseLrcString] Exception: ") + e.what() + "\n").c_str());
                    }
                    catch (...) {
                        OutputDebugStringA("[LyricsParser::ParseLrcString] Unknown exception occurred.\n");
                    }
                }
                openBracket = closeBracket + 1;
            }
        }

        std::sort(result.begin(), result.end(), [](const LyricLine& a, const LyricLine& b) {
            return a.timestampSeconds < b.timestampSeconds;
            });

        for (size_t i = 0; i < result.size(); ++i) {
            if (i + 1 < result.size()) {
                result[i].durationSeconds = (std::max)(1.0, result[i + 1].timestampSeconds - result[i].timestampSeconds);
            }
            else {
                result[i].durationSeconds = 4.0;
            }
        }

        return result;
    }

    float LyricsParser::CalculateFillRatio(const LyricLine& line, double currentSeconds) {
        if (currentSeconds <= line.timestampSeconds) return 0.0f;

        if (line.hasSyllables && !line.syllables.empty()) {
            double lineEnd = line.syllables.back().startTimeSeconds + line.syllables.back().durationSeconds;
            if (currentSeconds >= lineEnd) return 1.0f;

            size_t totalChars = line.text.length();
            if (totalChars == 0) return 0.0f;

            size_t accumulatedChars = 0;
            for (const auto& syl : line.syllables) {
                double sylEnd = syl.startTimeSeconds + syl.durationSeconds;
                size_t sylLen = syl.text.length();

                if (currentSeconds < syl.startTimeSeconds) {
                    break;
                }
                else if (currentSeconds >= sylEnd) {
                    accumulatedChars += sylLen;
                }
                else {
                    double sylRatio = (syl.durationSeconds > 0.001) ? ((currentSeconds - syl.startTimeSeconds) / syl.durationSeconds) : 1.0;
                    sylRatio = (std::clamp)(sylRatio, 0.0, 1.0);
                    accumulatedChars += static_cast<size_t>(sylLen * sylRatio);
                    break;
                }
            }
            return (std::clamp)(static_cast<float>(accumulatedChars) / static_cast<float>(totalChars), 0.0f, 1.0f);
        }
        else {
            double dur = line.durationSeconds > 0.5 ? line.durationSeconds : 3.5;
            double elapsed = currentSeconds - line.timestampSeconds;
            return (std::clamp)(static_cast<float>(elapsed / dur), 0.0f, 1.0f);
        }
    }

    std::vector<LyricLine> LyricsParser::ParseLrcFile(const std::string& audioFilePath) {
        try {
            std::wstring wpath = Utf8ToWide(audioFilePath);

            TagLib::FileName fileName(wpath.c_str());
            TagLib::FileRef f(fileName);
            if (!f.isNull() && f.file()) {
                auto properties = f.file()->properties();
                if (properties.contains("LYRICS")) {
                    std::string embeddedLrc = properties["LYRICS"].front().to8Bit(true);
                    auto parsed = ParseLrcString(embeddedLrc);
                    if (!parsed.empty()) {
                        return parsed;  
                    }
                }
            }

            std::filesystem::path p(wpath);
            p.replace_extension(L".lrc");

            std::error_code ec;
            if (std::filesystem::exists(p, ec) && !ec) {
                std::ifstream file(p, std::ios::in | std::ios::binary);
                if (file.is_open()) {
                    std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
                    return ParseLrcString(content);
                }
            }
        }
        catch (const std::exception& e) {
            OutputDebugStringA((std::string("[LyricsParser::ParseLrcFile] Exception: ") + e.what() + "\n").c_str());
        }
        catch (...) {
            OutputDebugStringA("[LyricsParser::ParseLrcFile] Unknown exception occurred.\n");
        }
        return {};
    }

    int LyricsParser::GetCurrentIndex(const std::vector<LyricLine>& lyrics, double currentSeconds) {
        if (lyrics.empty()) return -1;
        int activeIdx = -1;
        for (int i = 0; i < static_cast<int>(lyrics.size()); ++i) {
            if (currentSeconds >= lyrics[i].timestampSeconds) {
                activeIdx = i;
            }
            else {
                break;
            }
        }
        return activeIdx;
    }
}