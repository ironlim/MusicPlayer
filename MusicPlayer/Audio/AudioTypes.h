#pragma once
#include <cstdint>

#define ICON_FA_PLAY "\xef\x81\x8b"
#define ICON_FA_PAUSE "\xef\x81\x8c"
#define ICON_FA_STOP "\xef\x81\x8d"
#define ICON_FA_BACKWARD_STEP "\xef\x81\x88"
#define ICON_FA_FORWARD_STEP "\xef\x81\x91"
#define ICON_FA_REPEAT "\xef\x80\x9e"
#define ICON_FA_SHUFFLE "\xef\x80\xb4"
#define ICON_FA_VOLUME_HIGH "\xef\x80\xa8"
#define ICON_FA_VOLUME_LOW "\xef\x80\xa7"
#define ICON_FA_VOLUME_XMARK "\xef\x9a\xa9"
#define ICON_FA_FOLDER_OPEN "\xef\x81\xbc"
#define ICON_FA_MUSIC "\xef\x80\x81"
#define ICON_FA_SEARCH "\xef\x80\x82"
#define ICON_FA_SLIDERS "\xef\x87\x9e"
#define ICON_FA_TRASH_CAN "\xef\x8b\xad"
#define ICON_FA_COMPACT_DISC "\xef\x94\x9f"
#define ICON_FA_FILE_AUDIO "\xef\x87\x87"
#define ICON_FA_HEADPHONES "\xef\x80\xa5"
#define ICON_FA_WAVE_SQUARE "\xef\xa0\xbe"
#define ICON_FA_BOLT "\xef\x83\xa7"
#define ICON_FA_GAUGE_HIGH "\xef\x98\xa5"
#define ICON_FA_ARROWS_LEFT_RIGHT "\xef\x81\xbe"
#define ICON_FA_HEART "\xef\x80\x84"
#define ICON_FA_BOOKMARK "\xef\x80\xab" 
#define ICON_FA_WINDOW_MAXIMIZE "\xef\x8b\x90"
#define ICON_FA_WINDOW_RESTORE  "\xef\x8b\x92"
#define ICON_FA_WINDOW_MINIMIZE "\xef\x8b\x91"
#define ICON_FA_XMARK           "\xef\x80\x8d"
#define ICON_FA_COMPRESS        "\xef\x81\xa6"
#define ICON_FA_EXPAND          "\xef\x81\xa5"
#define ICON_FA_CLOUD           "\xef\x83\x82"
#define ICON_FA_GLOBE           "\xef\x82\xac"
#define ICON_FA_CHECK           "\xef\x80\x8c"
#define ICON_FA_CARET_DOWN      "\xef\x83\x97"
#define ICON_FA_CARET_UP        "\xef\x83\x98"
#define ICON_FA_WRENCH          "\xef\x82\xad"
#define ICON_FA_PLUS            "\xef\x81\xa7"
#define ICON_FA_DOWNLOAD        "\xef\x80\x99"
#define ICON_FA_CLOCK           "\xef\x80\x97"
#define ICON_FA_SIGNAL          "\xef\x80\x92"
#define ICON_FA_LINK            "\xef\x83\x81"
#define ICON_FA_USERS "\xef\x83\x80"
#define ICON_FA_USER "\xef\x80\x87"
#define ICON_FA_IMAGE           "\xef\x80\xbe"

namespace Audio {
    constexpr uint32_t DEFAULT_SAMPLE_RATE = 48000;
    constexpr uint32_t DEFAULT_CHANNELS = 2;
    constexpr size_t FFT_SIZE = 2048;       
    constexpr size_t SPECTRUM_BANDS = 64;
    constexpr size_t LOOKAHEAD_SAMPLES = 240;

    struct alignas(8) Frame {
        float left{ 0.0f };
        float right{ 0.0f };
    };

    enum class EngineState {
        Stopped,
        Playing,
        Paused
    };

    enum class PlayMode {
        Sequential,
        RepeatAll,
        RepeatOne,
        Shuffle
    };

    enum SpecialTabId : int {
        TabAllTracks = 0,
        TabFavorites = -1,
        TabHistory = -2,
        TabQueue = -3,
        TabRecent = -4,
        TabHiRes = -6,
        TabMonitoredFolderBase = -100
    };
}