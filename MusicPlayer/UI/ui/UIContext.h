#pragma once
#include <windows.h>
#include <d3d11.h>

namespace Audio {
    class AudioEngine;
    class FFmpegDecoder;
    class LibraryDatabase;
    class UIRenderer;

    struct UIContext {
        AudioEngine* engine = nullptr;
        FFmpegDecoder* decoder = nullptr;
        LibraryDatabase* db = nullptr;
        ID3D11Device* device = nullptr;
        HWND hwnd = nullptr;
        UIRenderer* mainRenderer = nullptr;
    };
}
