#pragma once
#include <string>
#include <vector>

namespace Audio {
    struct Syllable {
        double startTimeSeconds{ 0.0 };
        double durationSeconds{ 0.0 };
        std::string text;
    };

    struct LyricLine {
        double timestampSeconds{ 0.0 };
        double durationSeconds{ 0.0 };
        std::string text;
        std::vector<Syllable> syllables;
        bool hasSyllables{ false };
    };

    class LyricsParser {
    public:
        static std::vector<LyricLine> ParseLrcFile(const std::string& audioFilePath);
        static std::vector<LyricLine> ParseLrcString(const std::string& lrcContent);
        static int GetCurrentIndex(const std::vector<LyricLine>& lyrics, double currentSeconds);
        static float CalculateFillRatio(const LyricLine& line, double currentSeconds);
    };
}