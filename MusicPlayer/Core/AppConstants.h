#pragma once
#include <string>
#include <cmath>
#include <algorithm>
#include <imgui.h>

namespace Audio {
    namespace Constants {
        constexpr const char* APP_NAME = "Ironlim Music Player";
        constexpr const char* APP_VERSION = "Build 2026.10036";
        constexpr const char* ALBUM_WEB_STREAM = "Web Live Stream";
        constexpr const char* ALBUM_INTERNET_STREAM = "Internet Stream";
        constexpr const wchar_t* APP_MUTEX_NAME = L"IronlimMusicPlayerSingleInstanceMutex";
        constexpr const wchar_t* MAIN_WINDOW_CLASS = L"IronlimMusicPlayerClass";
        constexpr const wchar_t* LYRICS_WINDOW_CLASS = L"IronlimDesktopLyricsClass";
        constexpr const wchar_t* APP_DATA_FOLDER_NAME = L"IRONMUSICPLAYER";

        constexpr float DEFAULT_WINDOW_WIDTH = 1280.0f;    
        constexpr float DEFAULT_WINDOW_HEIGHT = 880.0f;    
        constexpr int LYRICS_WINDOW_WIDTH = 880;
        constexpr int LYRICS_WINDOW_HEIGHT = 78;

        constexpr double EQ_FREQUENCIES[10] = { 31.5, 63.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 16000.0 };
        constexpr const char* EQ_PRESET_NAMES[9] = { "Flat (Default)", "Bass Booster", "Extreme Bass", "Treble Booster", "Vocal Booster", "Electronic", "Rock", "Acoustic", "Pop" };
        constexpr float EQ_PRESETS[9][10] = {
            { 0.0f,  0.0f,  0.0f,  0.0f,  0.0f,  0.0f,  0.0f,  0.0f,  0.0f,  0.0f  },
            { 6.0f,  5.0f,  3.5f,  1.5f,  0.0f, -0.5f, -1.0f, -1.0f,  0.0f,  0.0f  },
            { 9.5f,  8.0f,  5.5f,  2.5f, -1.0f, -2.0f, -2.5f, -2.0f, -1.0f,  0.0f  },
            { 0.0f,  0.0f,  0.0f,  0.0f, -1.0f,  1.0f,  3.0f,  5.0f,  6.0f,  7.0f  },
            {-2.0f, -1.0f,  0.0f,  2.0f,  4.0f,  4.0f,  2.0f,  0.0f, -1.0f, -2.0f  },
            { 6.0f,  4.0f,  1.0f, -2.0f, -4.0f, -2.0f,  1.0f,  4.0f,  5.0f,  6.0f  },
            { 5.0f,  4.0f,  2.0f, -1.0f, -2.0f, -1.0f,  2.0f,  3.0f,  4.0f,  5.0f  },
            { 3.0f,  3.0f,  2.0f,  1.0f,  2.0f,  2.0f,  3.0f,  4.0f,  3.0f,  2.0f  },
            {-1.0f, -1.0f,  0.0f,  2.0f,  4.0f,  4.0f,  2.0f,  0.0f, -1.0f, -2.0f  }
        };

        struct UiFonts {
            ImFont* body{ nullptr };
            ImFont* title{ nullptr };
            ImFont* caption{ nullptr };
            ImFont* mono{ nullptr };
            ImFont* iconLarge{ nullptr };

            ImFont* SafeBody() const { return body ? body : ImGui::GetFont(); }
            ImFont* SafeTitle() const { return title ? title : SafeBody(); }
            ImFont* SafeCaption() const { return caption ? caption : SafeBody(); }
            ImFont* SafeMono() const { return mono ? mono : SafeBody(); }
            ImFont* SafeIconLarge() const { return iconLarge ? iconLarge : SafeTitle(); }
        };

        inline UiFonts& GetUiFonts() {
            static UiFonts s_fonts;
            return s_fonts;
        }

        struct Theme {

            static constexpr ImVec4 BgDeepest() { return ImVec4(0.059f, 0.059f, 0.063f, 1.0f); }
            static constexpr ImVec4 BgPage() { return ImVec4(0.078f, 0.078f, 0.082f, 1.0f); }
            static constexpr ImVec4 BgCard() { return ImVec4(0.098f, 0.098f, 0.106f, 1.0f); }
            static constexpr ImVec4 BgRaised() { return ImVec4(0.137f, 0.137f, 0.145f, 1.0f); }
            static constexpr ImVec4 BgHover() { return ImVec4(0.169f, 0.169f, 0.180f, 1.0f); }

            static constexpr ImVec4 Hairline() { return ImVec4(0.929f, 0.929f, 0.929f, 0.08f); }
            static constexpr ImVec4 HairlineStrong() { return ImVec4(0.929f, 0.929f, 0.929f, 0.14f); }

            static constexpr ImVec4 TextPrimary() { return ImVec4(0.929f, 0.929f, 0.929f, 1.0f); }
            static constexpr ImVec4 TextSecondary() { return ImVec4(0.631f, 0.631f, 0.651f, 1.0f); }
            static constexpr ImVec4 TextMuted() { return ImVec4(0.522f, 0.522f, 0.545f, 1.0f); }

            static constexpr ImVec4 Accent() { return ImVec4(0.231f, 0.682f, 0.859f, 1.0f); }
            static constexpr ImVec4 AccentHover() { return ImVec4(0.310f, 0.741f, 0.910f, 1.0f); }
            static constexpr ImVec4 AccentActive() { return ImVec4(0.176f, 0.576f, 0.737f, 1.0f); }
            static constexpr ImVec4 AccentSoft(float alpha) { return ImVec4(0.231f, 0.682f, 0.859f, alpha); }
            static constexpr ImVec4 TextOnAccent() { return ImVec4(0.059f, 0.059f, 0.063f, 1.0f); }

            static constexpr ImVec4 PrimaryCyan() { return Accent(); }
            static constexpr ImVec4 WarningRed() { return ImVec4(0.898f, 0.282f, 0.302f, 1.0f); }
            static constexpr ImVec4 SuccessGreen() { return ImVec4(0.298f, 0.765f, 0.541f, 1.0f); }
            static constexpr ImVec4 HighlightYellow() { return ImVec4(0.878f, 0.635f, 0.227f, 1.0f); }

            static ImVec4 SignalThemeColor(int themeIdx) {
                switch (themeIdx) {
                case 1:  return ImVec4(0.878f, 0.635f, 0.227f, 1.0f);
                case 2:  return ImVec4(0.298f, 0.765f, 0.541f, 1.0f);
                case 3:  return ImVec4(0.753f, 0.769f, 0.800f, 1.0f);
                case 4:  return ImVec4(0.851f, 0.420f, 0.322f, 1.0f);
                default: return Accent();
                }
            }

            static ImU32 ToU32(const ImVec4& c, float alphaMul = 1.0f) {
                float a = (std::clamp)(c.w * alphaMul, 0.0f, 1.0f);
                return IM_COL32(
                    static_cast<int>(c.x * 255.0f + 0.5f),
                    static_cast<int>(c.y * 255.0f + 0.5f),
                    static_cast<int>(c.z * 255.0f + 0.5f),
                    static_cast<int>(a * 255.0f + 0.5f)
                );
            }

            static float DampFactor(float dt, float lambda) {
                float safeDt = (std::clamp)(dt, 0.0f, 0.1f);
                return (std::clamp)(1.0f - std::exp(-lambda * safeDt), 0.0f, 1.0f);
            }

            static float EaseOutQuint(float t) {
                float x = (std::clamp)(t, 0.0f, 1.0f);
                float inv = 1.0f - x;
                return 1.0f - inv * inv * inv * inv;
            }
        };

        constexpr uint32_t MARKER_COLORS[6] = { 0xFF3AA2E0, 0xFFDBAE3B, 0xFF526BD9, 0xFF8AC34C, 0xFF4D48E5, 0xFFD47B9D };
        constexpr const char* MARKER_COLOR_NAMES[6] = { "Gold", "Cyan", "Orange", "Emerald", "Red", "Purple" };

        struct RadioPreset {
            std::string category;
            std::string name;
            std::string artist;
            std::string url;
        };

        constexpr const char* YTDLP_BASE_ARGS = "--encoding utf-8 --no-warnings --no-color";
        constexpr const char* YTDLP_UPDATE_ARGS = "--update-to nightly";

        constexpr const char* FFMPEG_ARGS_MP3_320 = "-b:a 320k";
        constexpr const char* FFMPEG_ARGS_MP3_256 = "-b:a 256k";
        constexpr const char* FFMPEG_ARGS_MP3_192 = "-b:a 192k";
        constexpr const char* FFMPEG_ARGS_MP3_V0 = "-q:a 0";
        constexpr const char* FFMPEG_ARGS_FLAC = "-c:a flac -compression_level 8";
        constexpr const char* FFMPEG_ARGS_WAV = "-c:a pcm_s16le";
        constexpr const wchar_t* CUSTOM_LYRICS_FONT_FILE = L"lyrics.ttf";

        constexpr const wchar_t* CUSTOM_LYRICS_FONT_NAME = L"ironmusic";

        constexpr size_t WAVEFORM_POINTS = 140;
    }
}