#pragma comment(linker, "/subsystem:windows /ENTRY:mainCRTStartup")
#include <iostream>
#include <windows.h>
#include <shellapi.h>
#include <shcore.h>
#include <shlwapi.h>
#include <shlobj.h>         
#include <Knownfolders.h>   
#pragma comment(lib, "shcore.lib")
#pragma comment(lib, "shlwapi.lib")

extern "C" {
    __declspec(dllexport) DWORD RTSSHooksCompatibility = 0x00000000;
}
#include <d3d11.h>
#include <filesystem>
#include <fstream>
#include <vector>
#include <string>
#include <chrono>
#include <thread>

#include <imgui.h>
#include <imgui_impl_win32.h>
#include <imgui_impl_dx11.h>

#include "MusicPlayer.h"
#include "../Audio/AudioEngine.h"
#include "../Audio/FFmpegDecoder.h"
#include "../Database/LibraryDatabase.h"
#include "../UI/UIRenderer.h"
#include "AppConstants.h"
#include "LocalizationManager.h"
#include <dwmapi.h>
#include <shobjidl.h>   
#include <systemmediatransportcontrolsinterop.h>
#include <ShellScalingApi.h>
#pragma comment(lib, "Shcore.lib")
#include <windows.media.h>
#include <windows.storage.streams.h>
#include <windows.foundation.h>
#include <wrl/client.h>
#include <wrl/implements.h>
#include <wrl/wrappers/corewrappers.h>
#include <roapi.h>

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "runtimeobject.lib")

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

static Audio::AudioEngine* g_EnginePtr = nullptr;
static Audio::FFmpegDecoder* g_DecoderPtr = nullptr;
static Audio::LibraryDatabase* g_DatabasePtr = nullptr;
static Audio::UIRenderer* g_UIRendererPtr = nullptr;
static ID3D11Device* g_pd3dDevice = nullptr;
static ID3D11DeviceContext* g_pd3dDeviceContext = nullptr;
static IDXGISwapChain* g_pSwapChain = nullptr;
static ID3D11RenderTargetView* g_mainRenderTargetView = nullptr;

static NOTIFYICONDATAW g_nid = { 0 };

static ITaskbarList3* g_pTaskbarList = nullptr;
static UINT g_uTaskbarButtonCreatedMsg = 0;
static HICON g_hIconPrev = nullptr;
static HICON g_hIconPlay = nullptr;
static HICON g_hIconPause = nullptr;
static HICON g_hIconNext = nullptr;
static bool g_bTaskbarButtonsAdded = false;
static bool g_lastTaskbarPlayingState = false;
static std::string g_lastPlayingTrackPath = "";
static float g_currentDpiScale = 1.0f;
static float g_pendingDpiScale = 0.0f;

static void LoadFontsForDpi(float dpiScale) {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();

    auto& uiFonts = Audio::Constants::GetUiFonts();
    uiFonts = Audio::Constants::UiFonts();

    static const ImWchar icon_ranges[] = { 0xe000, 0xf8ff, 0 };

    std::string fontDir = "C:\\Windows\\Fonts";
    PWSTR fontFolderPath = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Fonts, 0, nullptr, &fontFolderPath))) {
        char utf8FontDir[MAX_PATH * 3];
        WideCharToMultiByte(CP_UTF8, 0, fontFolderPath, -1, utf8FontDir, sizeof(utf8FontDir), nullptr, nullptr);
        fontDir = utf8FontDir;
        CoTaskMemFree(fontFolderPath);
    }

    std::string sysFontPath;
    const char* fallbackFonts[] = { "\\msyh.ttc", "\\simhei.ttf", "\\segoeui.ttf", "\\arial.ttf" };
    for (const char* f : fallbackFonts) {
        std::string candidate = fontDir + f;
        if (std::filesystem::exists(candidate)) {
            sysFontPath = candidate;
            break;
        }
    }

    std::string sysTitleFontPath = sysFontPath;
    const char* titleFonts[] = { "\\msyhbd.ttc", "\\segoeuib.ttf", "\\msyh.ttc", "\\segoeui.ttf" };
    for (const char* f : titleFonts) {
        std::string candidate = fontDir + f;
        if (std::filesystem::exists(candidate)) {
            sysTitleFontPath = candidate;
            break;
        }
    }

    std::string sysMonoFontPath;
    const char* monoFonts[] = { "\\CascadiaMono.ttf", "\\consola.ttf", "\\lucon.ttf" };
    for (const char* f : monoFonts) {
        std::string candidate = fontDir + f;
        if (std::filesystem::exists(candidate)) {
            sysMonoFontPath = candidate;
            break;
        }
    }

    std::string iconFontPath = Audio::ConfigManager::GetFontPath();
    std::wstring wIconFontPath = Audio::CommonUtils::Utf8ToWide(iconFontPath);
    bool hasIconFont = std::filesystem::exists(wIconFontPath);

    auto mergeIcons = [&](float iconSizePx) {
        if (!hasIconFont) return;
        ImFontConfig iconsCfg;
        iconsCfg.MergeMode = true;
        iconsCfg.PixelSnapH = true;
        iconsCfg.OversampleH = 2;
        iconsCfg.OversampleV = 2;
        io.Fonts->AddFontFromFileTTF(iconFontPath.c_str(), iconSizePx, &iconsCfg, icon_ranges);
        };

    ImFontConfig bodyCfg;
    bodyCfg.OversampleH = 2;
    bodyCfg.OversampleV = 1;
    bodyCfg.PixelSnapH = true;
    if (!sysFontPath.empty()) {
        uiFonts.body = io.Fonts->AddFontFromFileTTF(sysFontPath.c_str(), 16.0f * dpiScale, &bodyCfg, io.Fonts->GetGlyphRangesChineseFull());
    }
    if (!uiFonts.body) {
        uiFonts.body = io.Fonts->AddFontDefault();
    }
    mergeIcons(14.0f * dpiScale);

    ImFontConfig titleCfg;
    titleCfg.OversampleH = 1;
    titleCfg.OversampleV = 1;
    titleCfg.PixelSnapH = true;
    if (!sysTitleFontPath.empty()) {
        uiFonts.title = io.Fonts->AddFontFromFileTTF(sysTitleFontPath.c_str(), 20.0f * dpiScale, &titleCfg, io.Fonts->GetGlyphRangesChineseFull());
        mergeIcons(16.0f * dpiScale);
    }
    if (!uiFonts.title) uiFonts.title = uiFonts.body;

    ImFontConfig captionCfg;
    captionCfg.OversampleH = 1;
    captionCfg.OversampleV = 1;
    captionCfg.PixelSnapH = true;
    if (!sysFontPath.empty()) {
        uiFonts.caption = io.Fonts->AddFontFromFileTTF(sysFontPath.c_str(), 13.0f * dpiScale, &captionCfg, io.Fonts->GetGlyphRangesChineseFull());
        mergeIcons(12.0f * dpiScale);
    }
    if (!uiFonts.caption) uiFonts.caption = uiFonts.body;

    ImFontConfig monoCfg;
    monoCfg.OversampleH = 2;
    monoCfg.OversampleV = 2;
    monoCfg.PixelSnapH = true;
    if (!sysMonoFontPath.empty()) {
        uiFonts.mono = io.Fonts->AddFontFromFileTTF(sysMonoFontPath.c_str(), 14.0f * dpiScale, &monoCfg, io.Fonts->GetGlyphRangesDefault());
        mergeIcons(12.0f * dpiScale);
    }
    if (!uiFonts.mono) uiFonts.mono = uiFonts.caption;

    if (hasIconFont) {
        ImFontConfig largeIconCfg;
        largeIconCfg.OversampleH = 2;
        largeIconCfg.OversampleV = 2;
        largeIconCfg.PixelSnapH = true;
        uiFonts.iconLarge = io.Fonts->AddFontFromFileTTF(iconFontPath.c_str(), 24.0f * dpiScale, &largeIconCfg, icon_ranges);
    }
    if (!uiFonts.iconLarge) uiFonts.iconLarge = uiFonts.title;

    io.FontDefault = uiFonts.body;
    io.Fonts->Build();
}

static Microsoft::WRL::ComPtr<ABI::Windows::Media::ISystemMediaTransportControls> g_pSMTC = nullptr;
static Microsoft::WRL::ComPtr<ABI::Windows::Media::ISystemMediaTransportControlsDisplayUpdater> g_pSMTCUpdater = nullptr;
static EventRegistrationToken g_smtcButtonToken;

class SMTCButtonPressedHandler : public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
    ABI::Windows::Foundation::ITypedEventHandler<ABI::Windows::Media::SystemMediaTransportControls*, ABI::Windows::Media::SystemMediaTransportControlsButtonPressedEventArgs*>
> {
public:
    IFACEMETHODIMP Invoke(ABI::Windows::Media::ISystemMediaTransportControls* sender, ABI::Windows::Media::ISystemMediaTransportControlsButtonPressedEventArgs* args) override {
        ABI::Windows::Media::SystemMediaTransportControlsButton btn;
        if (SUCCEEDED(args->get_Button(&btn)) && g_UIRendererPtr) {
            if (btn == ABI::Windows::Media::SystemMediaTransportControlsButton_Play || btn == ABI::Windows::Media::SystemMediaTransportControlsButton_Pause) {
                g_UIRendererPtr->EnqueueCommand({ Audio::WebCommandType::TogglePlayPause, "" });
            }
            else if (btn == ABI::Windows::Media::SystemMediaTransportControlsButton_Next) {
                g_UIRendererPtr->EnqueueCommand({ Audio::WebCommandType::PlayNext, "" });
            }
            else if (btn == ABI::Windows::Media::SystemMediaTransportControlsButton_Previous) {
                g_UIRendererPtr->EnqueueCommand({ Audio::WebCommandType::PlayPrevious, "" });
            }
            else if (btn == ABI::Windows::Media::SystemMediaTransportControlsButton_Stop) {
                g_UIRendererPtr->EnqueueCommand({ Audio::WebCommandType::Stop, "" });
            }
        }
        return S_OK;
    }
};

class SMTCPositionChangeHandler : public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
    ABI::Windows::Foundation::ITypedEventHandler<ABI::Windows::Media::SystemMediaTransportControls*, ABI::Windows::Media::PlaybackPositionChangeRequestedEventArgs*>
> {
public:
    IFACEMETHODIMP Invoke(ABI::Windows::Media::ISystemMediaTransportControls* sender, ABI::Windows::Media::IPlaybackPositionChangeRequestedEventArgs* args) override {
        ABI::Windows::Foundation::TimeSpan pos;
        if (SUCCEEDED(args->get_RequestedPlaybackPosition(&pos))) {
            double targetSeconds = static_cast<double>(pos.Duration) / 10000000.0;
            if (g_UIRendererPtr) {
                g_UIRendererPtr->EnqueueCommand({ Audio::WebCommandType::Seek, "", targetSeconds });
            }
        }
        return S_OK;
    }
};

static EventRegistrationToken g_smtcPositionToken;

static Microsoft::WRL::ComPtr<ABI::Windows::Storage::Streams::IRandomAccessStreamReference> CreateStreamRefFromMemory(const std::vector<uint8_t>& bytes) {
    if (bytes.empty()) return nullptr;

    IStream* pMemStream = SHCreateMemStream(bytes.data(), static_cast<UINT>(bytes.size()));
    if (!pMemStream) return nullptr;

    Microsoft::WRL::ComPtr<ABI::Windows::Storage::Streams::IRandomAccessStream> randomStream;
    HRESULT hr = CreateRandomAccessStreamOverStream(pMemStream, BSOS_DEFAULT, IID_PPV_ARGS(&randomStream));
    pMemStream->Release();

    if (FAILED(hr) || !randomStream) return nullptr;

    Microsoft::WRL::ComPtr<ABI::Windows::Storage::Streams::IRandomAccessStreamReferenceStatics> streamRefStatics;
    hr = RoGetActivationFactory(
        Microsoft::WRL::Wrappers::HStringReference(RuntimeClass_Windows_Storage_Streams_RandomAccessStreamReference).Get(),
        IID_PPV_ARGS(&streamRefStatics)
    );
    if (FAILED(hr) || !streamRefStatics) return nullptr;

    Microsoft::WRL::ComPtr<ABI::Windows::Storage::Streams::IRandomAccessStreamReference> streamRef;
    hr = streamRefStatics->CreateFromStream(randomStream.Get(), &streamRef);
    if (FAILED(hr)) return nullptr;

    return streamRef;
}

static void UpdateSMTCPlaybackState(bool isPlaying) {
    if (g_pSMTC) {
        g_pSMTC->put_PlaybackStatus(isPlaying ? ABI::Windows::Media::MediaPlaybackStatus_Playing : ABI::Windows::Media::MediaPlaybackStatus_Paused);
    }
}

static void InitSMTC(HWND hwnd) {
    Microsoft::WRL::ComPtr<ISystemMediaTransportControlsInterop> interop;
    HRESULT hr = RoGetActivationFactory(
        Microsoft::WRL::Wrappers::HStringReference(RuntimeClass_Windows_Media_SystemMediaTransportControls).Get(),
        IID_PPV_ARGS(&interop)
    );
    if (SUCCEEDED(hr) && interop) {
        hr = interop->GetForWindow(hwnd, IID_PPV_ARGS(&g_pSMTC));
        if (SUCCEEDED(hr) && g_pSMTC) {
            g_pSMTC->put_IsEnabled(true);
            g_pSMTC->put_IsPlayEnabled(true);
            g_pSMTC->put_IsPauseEnabled(true);
            g_pSMTC->put_IsNextEnabled(true);
            g_pSMTC->put_IsPreviousEnabled(true);
            g_pSMTC->put_IsStopEnabled(true);

            auto handler = Microsoft::WRL::Make<SMTCButtonPressedHandler>();
            g_pSMTC->add_ButtonPressed(handler.Get(), &g_smtcButtonToken);

            Microsoft::WRL::ComPtr<ABI::Windows::Media::ISystemMediaTransportControls2> smtc2;
            if (SUCCEEDED(g_pSMTC.As(&smtc2))) {
                auto posHandler = Microsoft::WRL::Make<SMTCPositionChangeHandler>();
                smtc2->add_PlaybackPositionChangeRequested(posHandler.Get(), &g_smtcPositionToken);
            }

            g_pSMTC->get_DisplayUpdater(&g_pSMTCUpdater);
            if (g_pSMTCUpdater) {
                g_pSMTCUpdater->put_Type(ABI::Windows::Media::MediaPlaybackType_Music);
            }
        }
    }
}

static void UpdateSMTCTimeline(double currentPos, double duration) {
    if (!g_pSMTC || duration <= 0.0) return;

    Microsoft::WRL::ComPtr<ABI::Windows::Media::ISystemMediaTransportControls2> smtc2;
    if (FAILED(g_pSMTC.As(&smtc2))) return;

    Microsoft::WRL::ComPtr<ABI::Windows::Media::ISystemMediaTransportControlsTimelineProperties> timelineProps;
    HRESULT hr = RoActivateInstance(
        Microsoft::WRL::Wrappers::HStringReference(RuntimeClass_Windows_Media_SystemMediaTransportControlsTimelineProperties).Get(),
        &timelineProps
    );

    if (SUCCEEDED(hr) && timelineProps) {
        ABI::Windows::Foundation::TimeSpan start = { 0 };
        ABI::Windows::Foundation::TimeSpan end = { static_cast<INT64>(duration * 10000000.0) };
        ABI::Windows::Foundation::TimeSpan pos = { static_cast<INT64>((std::clamp)(currentPos, 0.0, duration) * 10000000.0) };

        timelineProps->put_StartTime(start);
        timelineProps->put_EndTime(end);
        timelineProps->put_Position(pos);
        timelineProps->put_MinSeekTime(start);
        timelineProps->put_MaxSeekTime(end);

        smtc2->UpdateTimelineProperties(timelineProps.Get());
    }
}

static void UpdateSMTCMetadata(const std::string& title, const std::string& artist, const std::string& album, const std::vector<uint8_t>& coverBytes) {
    if (g_pSMTCUpdater) {
        Microsoft::WRL::ComPtr<ABI::Windows::Media::IMusicDisplayProperties> musicProps;
        if (SUCCEEDED(g_pSMTCUpdater->get_MusicProperties(&musicProps)) && musicProps) {
            auto toWString = [](const std::string& s) -> std::wstring {
                if (s.empty()) return L"";
                int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
                std::wstring ws(len, 0);
                MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &ws[0], len);
                if (!ws.empty() && ws.back() == L'\0') ws.pop_back();
                return ws;
                };

            std::wstring wTitle = toWString(title.empty() ? Audio::Loc::Get("UI_UNKNOWN_TITLE") : title);
            std::wstring wArtist = toWString(artist.empty() ? Audio::Loc::Get("UI_UNKNOWN_ARTIST") : artist);
            std::wstring wAlbum = toWString(album.empty() ? Audio::Loc::Get("UI_UNKNOWN_ALBUM") : album);

            musicProps->put_Title(Microsoft::WRL::Wrappers::HStringReference(wTitle.c_str()).Get());
            musicProps->put_Artist(Microsoft::WRL::Wrappers::HStringReference(wArtist.c_str()).Get());
            musicProps->put_AlbumArtist(Microsoft::WRL::Wrappers::HStringReference(wAlbum.c_str()).Get());

            if (!coverBytes.empty()) {
                auto streamRef = CreateStreamRefFromMemory(coverBytes);
                g_pSMTCUpdater->put_Thumbnail(streamRef.Get());
            }
            else {
                g_pSMTCUpdater->put_Thumbnail(nullptr);
            }

            g_pSMTCUpdater->Update();
        }
    }
}

static void ShowTrackToastNotification(HWND hwnd, const std::string& title, const std::string& artist, const std::string& album) {
    NOTIFYICONDATAW nid = { sizeof(NOTIFYICONDATAW) };
    nid.hWnd = hwnd;
    nid.uID = 1;
    nid.uFlags = NIF_INFO;
    nid.dwInfoFlags = NIIF_INFO | NIIF_LARGE_ICON;
    nid.uTimeout = 3000;

    std::string infoTitle = title.empty() ? "Now Playing" : title;
    std::string infoText = artist + (album.empty() ? "" : (" - " + album));
    if (infoText.empty()) infoText = "Ironlim Music Player";

    MultiByteToWideChar(CP_UTF8, 0, infoTitle.c_str(), -1, nid.szInfoTitle, ARRAYSIZE(nid.szInfoTitle));
    MultiByteToWideChar(CP_UTF8, 0, infoText.c_str(), -1, nid.szInfo, ARRAYSIZE(nid.szInfo));

    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

static HICON CreateMediaIcon(int type) {
    int w = GetSystemMetrics(SM_CXSMICON);
    int h = GetSystemMetrics(SM_CYSMICON);
    if (w <= 0) w = 16;
    if (h <= 0) h = 16;

    HDC hdcScreen = GetDC(nullptr);
    HDC hdcMem = CreateCompatibleDC(hdcScreen);

    BITMAPINFO bi = { 0 };
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP hbmColor = CreateDIBSection(hdcMem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HBITMAP hbmMask = CreateBitmap(w, h, 1, 1, nullptr);

    HBITMAP hOldBm = (HBITMAP)SelectObject(hdcMem, hbmColor);
    HBRUSH hbg = CreateSolidBrush(RGB(20, 24, 30));
    RECT rc = { 0, 0, w, h };
    FillRect(hdcMem, &rc, hbg);
    DeleteObject(hbg);

    HBRUSH hfg = CreateSolidBrush(RGB(240, 245, 255));
    SelectObject(hdcMem, hfg);
    SelectObject(hdcMem, GetStockObject(NULL_PEN));

    if (type == 0) {
        POINT pts[3] = { {w * 6 / 16, h / 2}, {w * 13 / 16, h * 3 / 16}, {w * 13 / 16, h * 13 / 16} };
        Polygon(hdcMem, pts, 3);
        RECT bar = { w * 2 / 16, h * 3 / 16, w * 5 / 16, h * 13 / 16 };
        FillRect(hdcMem, &bar, hfg);
    }
    else if (type == 1) {
        POINT pts[3] = { {w * 4 / 16, h * 3 / 16}, {w * 13 / 16, h / 2}, {w * 4 / 16, h * 13 / 16} };
        Polygon(hdcMem, pts, 3);
    }
    else if (type == 2) {
        RECT r1 = { w * 3 / 16, h * 3 / 16, w * 6 / 16, h * 13 / 16 };
        RECT r2 = { w * 10 / 16, h * 3 / 16, w * 13 / 16, h * 13 / 16 };
        FillRect(hdcMem, &r1, hfg);
        FillRect(hdcMem, &r2, hfg);
    }
    else if (type == 3) {
        POINT pts[3] = { {w * 10 / 16, h / 2}, {w * 3 / 16, h * 3 / 16}, {w * 3 / 16, h * 13 / 16} };
        Polygon(hdcMem, pts, 3);
        RECT bar = { w * 11 / 16, h * 3 / 16, w * 14 / 16, h * 13 / 16 };
        FillRect(hdcMem, &bar, hfg);
    }

    DeleteObject(hfg);
    SelectObject(hdcMem, hOldBm);
    DeleteDC(hdcMem);
    ReleaseDC(nullptr, hdcScreen);

    ICONINFO ii = { 0 };
    ii.fIcon = TRUE;
    ii.hbmMask = hbmMask;
    ii.hbmColor = hbmColor;
    HICON hIcon = CreateIconIndirect(&ii);

    DeleteObject(hbmColor);
    DeleteObject(hbmMask);
    return hIcon;
}

static void InitTaskbarIcons() {
    g_hIconPrev = CreateMediaIcon(0);
    g_hIconPlay = CreateMediaIcon(1);
    g_hIconPause = CreateMediaIcon(2);
    g_hIconNext = CreateMediaIcon(3);
}

static void FreeTaskbarIcons() {
    if (g_hIconPrev) { DestroyIcon(g_hIconPrev); g_hIconPrev = nullptr; }
    if (g_hIconPlay) { DestroyIcon(g_hIconPlay); g_hIconPlay = nullptr; }
    if (g_hIconPause) { DestroyIcon(g_hIconPause); g_hIconPause = nullptr; }
    if (g_hIconNext) { DestroyIcon(g_hIconNext); g_hIconNext = nullptr; }
}

static void InitTaskbarToolbar(HWND hwnd) {
    if (!g_pTaskbarList) {
        CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&g_pTaskbarList));
        if (g_pTaskbarList) {
            g_pTaskbarList->HrInit();
        }
    }

    if (g_pTaskbarList && !g_bTaskbarButtonsAdded) {
        THUMBBUTTON buttons[3];
        ZeroMemory(buttons, sizeof(buttons));

        buttons[0].dwMask = static_cast<THUMBBUTTONMASK>(THB_ICON | THB_TOOLTIP | THB_FLAGS);
        buttons[0].iId = ID_THUMB_PREV;
        buttons[0].hIcon = g_hIconPrev;
        wcscpy_s(buttons[0].szTip, Audio::CommonUtils::Utf8ToWide(Audio::Loc::Get("UI_TASKBAR_PREV")).c_str());

        buttons[1].dwMask = static_cast<THUMBBUTTONMASK>(THB_ICON | THB_TOOLTIP | THB_FLAGS);
        buttons[1].iId = ID_THUMB_PLAYPAUSE;
        buttons[1].hIcon = g_lastTaskbarPlayingState ? g_hIconPause : g_hIconPlay;
        wcscpy_s(buttons[1].szTip, g_lastTaskbarPlayingState ? Audio::CommonUtils::Utf8ToWide(Audio::Loc::Get("UI_TASKBAR_PAUSE")).c_str() : Audio::CommonUtils::Utf8ToWide(Audio::Loc::Get("UI_TASKBAR_PLAY")).c_str());

        buttons[2].dwMask = static_cast<THUMBBUTTONMASK>(THB_ICON | THB_TOOLTIP | THB_FLAGS);
        buttons[2].iId = ID_THUMB_NEXT;
        buttons[2].hIcon = g_hIconNext;
        wcscpy_s(buttons[2].szTip, Audio::CommonUtils::Utf8ToWide(Audio::Loc::Get("UI_TASKBAR_NEXT")).c_str());

        HRESULT hr = g_pTaskbarList->ThumbBarAddButtons(hwnd, 3, buttons);
        if (SUCCEEDED(hr) || hr == 0x80040103) {
            g_bTaskbarButtonsAdded = true;
        }
    }
}

static void UpdateTaskbarButtons(HWND hwnd, bool isPlaying) {
    if (!g_pTaskbarList) return;
    if (!g_bTaskbarButtonsAdded) {
        InitTaskbarToolbar(hwnd);
        return;
    }

    THUMBBUTTON buttons[3];
    ZeroMemory(buttons, sizeof(buttons));

    buttons[0].dwMask = static_cast<THUMBBUTTONMASK>(THB_ICON | THB_TOOLTIP | THB_FLAGS);
    buttons[0].iId = ID_THUMB_PREV;
    buttons[0].hIcon = g_hIconPrev;
    wcscpy_s(buttons[0].szTip, Audio::CommonUtils::Utf8ToWide(Audio::Loc::Get("UI_TASKBAR_PREV")).c_str());

    buttons[1].dwMask = static_cast<THUMBBUTTONMASK>(THB_ICON | THB_TOOLTIP | THB_FLAGS);
    buttons[1].iId = ID_THUMB_PLAYPAUSE;
    buttons[1].hIcon = isPlaying ? g_hIconPause : g_hIconPlay;
    wcscpy_s(buttons[1].szTip, isPlaying ? Audio::CommonUtils::Utf8ToWide(Audio::Loc::Get("UI_TASKBAR_PAUSE")).c_str() : Audio::CommonUtils::Utf8ToWide(Audio::Loc::Get("UI_TASKBAR_PLAY")).c_str());

    buttons[2].dwMask = static_cast<THUMBBUTTONMASK>(THB_ICON | THB_TOOLTIP | THB_FLAGS);
    buttons[2].iId = ID_THUMB_NEXT;
    buttons[2].hIcon = g_hIconNext;
    wcscpy_s(buttons[2].szTip, Audio::CommonUtils::Utf8ToWide(Audio::Loc::Get("UI_TASKBAR_NEXT")).c_str());

    HRESULT hr = g_pTaskbarList->ThumbBarUpdateButtons(hwnd, 3, buttons);
    if (FAILED(hr)) {
        g_bTaskbarButtonsAdded = false;
        InitTaskbarToolbar(hwnd);
    }
}

static void UpdateTaskbarProgress(HWND hwnd, double curPos, double duration, Audio::EngineState state) {
    if (!g_pTaskbarList) return;
    if (state == Audio::EngineState::Stopped || duration <= 0.0) {
        g_pTaskbarList->SetProgressState(hwnd, TBPF_NOPROGRESS);
        return;
    }
    if (state == Audio::EngineState::Paused) {
        g_pTaskbarList->SetProgressState(hwnd, TBPF_PAUSED);  
    }
    else {
        g_pTaskbarList->SetProgressState(hwnd, TBPF_NORMAL);  
    }
    ULONGLONG completed = static_cast<ULONGLONG>((std::clamp)(curPos, 0.0, duration) * 1000.0);
    ULONGLONG total = static_cast<ULONGLONG>(duration * 1000.0);
    g_pTaskbarList->SetProgressValue(hwnd, completed, total);
}

void CreateRenderTarget() {
    ID3D11Texture2D* pBackBuffer;
    g_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&pBackBuffer));
    g_pd3dDevice->CreateRenderTargetView(pBackBuffer, nullptr, &g_mainRenderTargetView);
    pBackBuffer->Release();
}

void CleanupRenderTarget() {
    if (g_mainRenderTargetView) {
        g_mainRenderTargetView->Release();
        g_mainRenderTargetView = nullptr;
    }
}

bool CreateDeviceD3D(HWND hWnd) {
    DXGI_SWAP_CHAIN_DESC sd;
    ZeroMemory(&sd, sizeof(sd));
    sd.BufferCount = 2;
    sd.BufferDesc.Width = 0;
    sd.BufferDesc.Height = 0;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hWnd;
    sd.SampleDesc.Count = 1;
    sd.SampleDesc.Quality = 0;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    UINT createDeviceFlags = 0;
    D3D_FEATURE_LEVEL featureLevel;
    const D3D_FEATURE_LEVEL featureLevelArray[2] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };
    if (D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, createDeviceFlags, featureLevelArray, 2, D3D11_SDK_VERSION, &sd, &g_pSwapChain, &g_pd3dDevice, &featureLevel, &g_pd3dDeviceContext) != S_OK)
        return false;

    CreateRenderTarget();
    return true;
}

void CleanupDeviceD3D() {
    CleanupRenderTarget();
    if (g_pSwapChain) { g_pSwapChain->Release(); g_pSwapChain = nullptr; }
    if (g_pd3dDeviceContext) { g_pd3dDeviceContext->Release(); g_pd3dDeviceContext = nullptr; }
    if (g_pd3dDevice) { g_pd3dDevice->Release(); g_pd3dDevice = nullptr; }
}

static HICON CreateAppLogoIcon(int size = 16) {
    HDC hdcScreen = GetDC(nullptr);
    HDC hdcMem = CreateCompatibleDC(hdcScreen);
    HBITMAP hbmColor = CreateCompatibleBitmap(hdcScreen, size, size);
    HBITMAP hbmMask = CreateBitmap(size, size, 1, 1, nullptr);

    HBITMAP hOldBm = (HBITMAP)SelectObject(hdcMem, hbmColor);
    HBRUSH hbg = CreateSolidBrush(RGB(15, 15, 16));
    RECT rc = { 0, 0, size, size };
    FillRect(hdcMem, &rc, hbg);
    DeleteObject(hbg);

    HBRUSH hCircle = CreateSolidBrush(RGB(25, 25, 27));
    HPEN hPen = CreatePen(PS_SOLID, 1, RGB(59, 174, 219));
    SelectObject(hdcMem, hCircle);
    SelectObject(hdcMem, hPen);
    Ellipse(hdcMem, 0, 0, size, size);
    DeleteObject(hCircle);
    DeleteObject(hPen);

    HBRUSH hBar = CreateSolidBrush(RGB(59, 174, 219));
    SelectObject(hdcMem, hBar);
    SelectObject(hdcMem, GetStockObject(NULL_PEN));

    float barHeights[5] = { 0.35f, 0.70f, 1.0f, 0.65f, 0.40f };
    int barW = (std::max)(1, size / 8);
    int gap = (std::max)(1, size / 16);
    int totalW = 5 * barW + 4 * gap;
    int startX = (size - totalW) / 2;
    int centerY = size / 2;

    for (int i = 0; i < 5; ++i) {
        int bh = (std::max)(2, static_cast<int>((size * 0.60f) * barHeights[i]));
        int bx = startX + i * (barW + gap);
        int by1 = centerY - bh / 2;
        int by2 = centerY + bh / 2;
        RECT rBar = { bx, by1, bx + barW, by2 };
        FillRect(hdcMem, &rBar, hBar);
    }
    DeleteObject(hBar);

    SelectObject(hdcMem, hOldBm);
    DeleteDC(hdcMem);
    ReleaseDC(nullptr, hdcScreen);

    HDC hdcMask = CreateCompatibleDC(nullptr);
    HBITMAP hOldMask = (HBITMAP)SelectObject(hdcMask, hbmMask);
    HBRUSH hMaskBg = CreateSolidBrush(RGB(255, 255, 255));
    HBRUSH hMaskFg = CreateSolidBrush(RGB(0, 0, 0));
    FillRect(hdcMask, &rc, hMaskBg);
    SelectObject(hdcMask, hMaskFg);
    SelectObject(hdcMask, GetStockObject(NULL_PEN));
    Ellipse(hdcMask, 0, 0, size, size);
    DeleteObject(hMaskBg);
    DeleteObject(hMaskFg);
    SelectObject(hdcMask, hOldMask);
    DeleteDC(hdcMask);

    ICONINFO ii = { 0 };
    ii.fIcon = TRUE;
    ii.hbmMask = hbmMask;
    ii.hbmColor = hbmColor;
    HICON hIcon = CreateIconIndirect(&ii);

    DeleteObject(hbmColor);
    DeleteObject(hbmMask);
    return hIcon;
}

void SetupTrayIcon(HWND hwnd) {
    g_nid.cbSize = sizeof(NOTIFYICONDATAW);
    g_nid.hWnd = hwnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAYICON;

    HICON hAppIcon = (HICON)LoadImageW(GetModuleHandle(nullptr), MAKEINTRESOURCEW(107), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
    if (!hAppIcon) {
        hAppIcon = (HICON)LoadImageW(GetModuleHandle(nullptr), MAKEINTRESOURCEW(108), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
    }
    if (!hAppIcon) {
        hAppIcon = CreateMediaIcon(1);
    }
    g_nid.hIcon = hAppIcon;
    wcscpy_s(g_nid.szTip, L"Ironlim Music Player");
    Shell_NotifyIconW(NIM_ADD, &g_nid);
}

void RemoveTrayIcon() {
    Shell_NotifyIconW(NIM_DELETE, &g_nid);
    if (g_nid.hIcon) {
        DestroyIcon(g_nid.hIcon);
        g_nid.hIcon = nullptr;
    }
}

void ShowTrayContextMenu(HWND hwnd) {
    POINT pt;
    GetCursorPos(&pt);
    HMENU hMenu = CreatePopupMenu();
    if (hMenu) {
        InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, ID_TRAY_PLAYPAUSE, Audio::CommonUtils::Utf8ToWide(Audio::Loc::Get("UI_TRAY_PLAY_PAUSE")).c_str());
        InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, ID_TRAY_PREV, Audio::CommonUtils::Utf8ToWide(Audio::Loc::Get("UI_TRAY_PREV")).c_str());
        InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, ID_TRAY_NEXT, Audio::CommonUtils::Utf8ToWide(Audio::Loc::Get("UI_TRAY_NEXT")).c_str());
        InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_SEPARATOR, 0, nullptr);
        InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, ID_TRAY_SHOW, Audio::CommonUtils::Utf8ToWide(Audio::Loc::Get("UI_TRAY_OPEN")).c_str());
        InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, ID_TRAY_EXIT, Audio::CommonUtils::Utf8ToWide(Audio::Loc::Get("UI_TRAY_EXIT")).c_str());

        SetForegroundWindow(hwnd);
        TrackPopupMenu(hMenu, TPM_BOTTOMALIGN | TPM_LEFTALIGN, pt.x, pt.y, 0, hwnd, nullptr);
        DestroyMenu(hMenu);
    }
}

LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam))
        return true;

    if (g_uTaskbarButtonCreatedMsg != 0 && msg == g_uTaskbarButtonCreatedMsg) {
        g_bTaskbarButtonsAdded = false;
        InitTaskbarToolbar(hWnd);
        UpdateTaskbarButtons(hWnd, g_lastTaskbarPlayingState);
        return 0;
    }

    switch (msg) {
    case WM_DPICHANGED: {
        UINT newDpi = HIWORD(wParam);
        if (newDpi > 0) {
            g_pendingDpiScale = static_cast<float>(newDpi) / 96.0f;
        }
        RECT* const prcNewWindow = (RECT*)lParam;
        SetWindowPos(hWnd, nullptr,
            prcNewWindow->left,
            prcNewWindow->top,
            prcNewWindow->right - prcNewWindow->left,
            prcNewWindow->bottom - prcNewWindow->top,
            SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }

    case WM_NCCALCSIZE:
        if (wParam == TRUE) return 0;
        break;

    case WM_COPYDATA: {
        PCOPYDATASTRUCT pcds = (PCOPYDATASTRUCT)lParam;
        if (pcds && pcds->dwData == 0x1234 && pcds->lpData && pcds->cbData > 0) {
            const wchar_t* wPath = (const wchar_t*)pcds->lpData;
            char utf8Path[MAX_PATH * 3] = { 0 };
            WideCharToMultiByte(CP_UTF8, 0, wPath, -1, utf8Path, sizeof(utf8Path), nullptr, nullptr);
            if (g_UIRendererPtr && g_EnginePtr && g_DecoderPtr && g_DatabasePtr && g_pd3dDevice) {
                g_UIRendererPtr->PlayFileFromExternal(utf8Path, g_EnginePtr, g_DecoderPtr, g_DatabasePtr, g_pd3dDevice);
            }
        }
        return TRUE;
    }

    case WM_EXITSIZEMOVE:
        ImGui::GetIO().MouseDown[0] = false;
        ImGui::GetIO().ClearInputKeys();
        return 0;

    case WM_SIZE:
        if (g_pd3dDevice != nullptr && wParam != SIZE_MINIMIZED) {
            CleanupRenderTarget();
            g_pSwapChain->ResizeBuffers(0, (UINT)LOWORD(lParam), (UINT)HIWORD(lParam), DXGI_FORMAT_UNKNOWN, 0);
            CreateRenderTarget();
        }
        return 0;

    case WM_TRAYICON:
        if (lParam == WM_LBUTTONDBLCLK) {
            ShowWindow(hWnd, SW_SHOW);
            ShowWindow(hWnd, SW_RESTORE);
            SetForegroundWindow(hWnd);
        }
        else if (lParam == WM_RBUTTONUP) {
            ShowTrayContextMenu(hWnd);
        }
        return 0;

    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case ID_TRAY_PLAYPAUSE:
            if (g_UIRendererPtr && g_EnginePtr && g_DecoderPtr && g_pd3dDevice) {
                g_UIRendererPtr->TogglePlayPause(g_EnginePtr, g_DecoderPtr, g_pd3dDevice);
            }
            break;
        case ID_TRAY_NEXT:
            if (g_UIRendererPtr && g_EnginePtr && g_DecoderPtr && g_pd3dDevice) {
                g_UIRendererPtr->PlayNext(g_EnginePtr, g_DecoderPtr, g_pd3dDevice);
            }
            break;
        case ID_TRAY_PREV:
            if (g_UIRendererPtr && g_EnginePtr && g_DecoderPtr && g_pd3dDevice) {
                g_UIRendererPtr->PlayPrevious(g_EnginePtr, g_DecoderPtr, g_pd3dDevice);
            }
            break;
        case ID_TRAY_SHOW:
            ShowWindow(hWnd, SW_RESTORE);
            SetForegroundWindow(hWnd);
            break;
        case ID_TRAY_EXIT:
            PostQuitMessage(0);
            break;
        case ID_THUMB_PLAYPAUSE:
            if (g_UIRendererPtr && g_EnginePtr && g_DecoderPtr && g_pd3dDevice) {
                g_UIRendererPtr->TogglePlayPause(g_EnginePtr, g_DecoderPtr, g_pd3dDevice);
            }
            break;
        case ID_THUMB_NEXT:
            if (g_UIRendererPtr && g_EnginePtr && g_DecoderPtr && g_pd3dDevice) {
                g_UIRendererPtr->PlayNext(g_EnginePtr, g_DecoderPtr, g_pd3dDevice);
            }
            break;
        case ID_THUMB_PREV:
            if (g_UIRendererPtr && g_EnginePtr && g_DecoderPtr && g_pd3dDevice) {
                g_UIRendererPtr->PlayPrevious(g_EnginePtr, g_DecoderPtr, g_pd3dDevice);
            }
            break;
        }
        return 0;

    case WM_HOTKEY:
        if (wParam == HOTKEY_ID_PLAYPAUSE && g_UIRendererPtr && g_EnginePtr && g_DecoderPtr && g_pd3dDevice) {
            g_UIRendererPtr->TogglePlayPause(g_EnginePtr, g_DecoderPtr, g_pd3dDevice);
        }
        else if (wParam == HOTKEY_ID_NEXT && g_UIRendererPtr && g_EnginePtr && g_DecoderPtr && g_pd3dDevice) {
            g_UIRendererPtr->PlayNext(g_EnginePtr, g_DecoderPtr, g_pd3dDevice);
        }
        else if (wParam == HOTKEY_ID_PREV && g_UIRendererPtr && g_EnginePtr && g_DecoderPtr && g_pd3dDevice) {
            g_UIRendererPtr->PlayPrevious(g_EnginePtr, g_DecoderPtr, g_pd3dDevice);
        }
        else if (wParam == HOTKEY_ID_VOLUP && g_EnginePtr) {
            float maxV = (g_UIRendererPtr && g_UIRendererPtr->IsVolumeBoostEnabled()) ? 2.0f : 1.0f;
            g_EnginePtr->SetMasterVolume((std::min)(maxV, g_EnginePtr->GetMasterVolume() + 0.05f));
        }
        else if (wParam == HOTKEY_ID_VOLDOWN && g_EnginePtr) {
            g_EnginePtr->SetMasterVolume(g_EnginePtr->GetMasterVolume() - 0.05f);
        }
        return 0;

    case WM_DROPFILES: {
        HDROP hDrop = (HDROP)wParam;
        UINT count = DragQueryFileW(hDrop, 0xFFFFFFFF, nullptr, 0);
        std::vector<std::string> droppedFiles;

        for (UINT i = 0; i < count; ++i) {
            wchar_t filePathW[MAX_PATH];
            if (DragQueryFileW(hDrop, i, filePathW, MAX_PATH)) {
                char filePathUtf8[MAX_PATH * 3];
                WideCharToMultiByte(CP_UTF8, 0, filePathW, -1, filePathUtf8, sizeof(filePathUtf8), nullptr, nullptr);
                droppedFiles.push_back(filePathUtf8);
            }
        }
        DragFinish(hDrop);

        if (g_UIRendererPtr && g_EnginePtr && g_DecoderPtr && g_DatabasePtr && g_pd3dDevice && !droppedFiles.empty()) {
            g_UIRendererPtr->HandleDroppedFiles(droppedFiles, g_EnginePtr, g_DecoderPtr, g_DatabasePtr, g_pd3dDevice);
        }
        return 0;
    }

    case WM_APPCOMMAND: {
        int cmd = GET_APPCOMMAND_LPARAM(lParam);
        if (g_EnginePtr) {
            if (cmd == APPCOMMAND_MEDIA_PLAY_PAUSE) {
                if (g_UIRendererPtr && g_DecoderPtr && g_pd3dDevice) {
                    g_UIRendererPtr->TogglePlayPause(g_EnginePtr, g_DecoderPtr, g_pd3dDevice);
                }
                return 1;
            }
            else if (cmd == APPCOMMAND_MEDIA_STOP) {
                g_EnginePtr->Stop();
                if (g_DecoderPtr) g_DecoderPtr->StopDecoding();
                return 1;
            }
            else if (cmd == APPCOMMAND_MEDIA_NEXTTRACK) {
                if (g_UIRendererPtr && g_DecoderPtr && g_pd3dDevice) g_UIRendererPtr->PlayNext(g_EnginePtr, g_DecoderPtr, g_pd3dDevice);
                return 1;
            }
            else if (cmd == APPCOMMAND_MEDIA_PREVIOUSTRACK) {
                if (g_UIRendererPtr && g_DecoderPtr && g_pd3dDevice) g_UIRendererPtr->PlayPrevious(g_EnginePtr, g_DecoderPtr, g_pd3dDevice);
                return 1;
            }
        }
        break;
    }

    case WM_SYSCOMMAND:
        if ((wParam & 0xfff0) == SC_KEYMENU) return 0;
        break;
    case WM_CLOSE:
        DestroyWindow(hWnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(hWnd, msg, wParam, lParam);
}

int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    int numArgs = 0;
    LPWSTR* szArglist = CommandLineToArgvW(GetCommandLineW(), &numArgs);
    std::wstring launchFilePathW = (numArgs > 1) ? szArglist[1] : L"";
    LocalFree(szArglist);

    HANDLE hSingleMutex = CreateMutexW(nullptr, TRUE, Audio::Constants::APP_MUTEX_NAME);
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existingHwnd = FindWindowW(Audio::Constants::MAIN_WINDOW_CLASS, nullptr);
        if (existingHwnd) {
            if (IsIconic(existingHwnd)) {
                ShowWindow(existingHwnd, SW_RESTORE);
            }
            else {
                ShowWindow(existingHwnd, SW_SHOW);
            }
            SetForegroundWindow(existingHwnd);

            if (!launchFilePathW.empty()) {
                COPYDATASTRUCT cds;
                cds.dwData = 0x1234;
                cds.cbData = static_cast<DWORD>((launchFilePathW.length() + 1) * sizeof(wchar_t));
                cds.lpData = (PVOID)launchFilePathW.c_str();
                SendMessageW(existingHwnd, WM_COPYDATA, (WPARAM)nullptr, (LPARAM)&cds);
            }
        }
        if (hSingleMutex) {
            CloseHandle(hSingleMutex);
        }
        return 0;  
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    Audio::AppConfig initCfg;
    Audio::ConfigManager::Load(initCfg);

    std::string appDataDir = Audio::ConfigManager::GetAppDataDirectory();
    std::string toolsDir = Audio::ConfigManager::GetToolsDirectory();
    std::error_code ec;

    bool missingLocales = Audio::Loc::GetAvailableLanguages().empty();
    bool missingFaFont = !std::filesystem::exists(Audio::CommonUtils::Utf8ToWide(appDataDir + "\\assets\\fonts\\fa-solid-900.ttf"), ec) && !std::filesystem::exists(L"fa-solid-900.ttf", ec);
    bool missingLyricsFont = !std::filesystem::exists(Audio::CommonUtils::Utf8ToWide(appDataDir + "\\assets\\fonts\\lyrics.ttf"), ec) && !std::filesystem::exists(L"lyrics.ttf", ec);
    bool missingYtdlp = !std::filesystem::exists(Audio::CommonUtils::Utf8ToWide(toolsDir + "\\yt-dlp.exe"), ec);
    bool missingFfmpeg = !std::filesystem::exists(Audio::CommonUtils::Utf8ToWide(toolsDir + "\\ffmpeg.exe"), ec);
    bool missingDemucs = !std::filesystem::exists(Audio::CommonUtils::Utf8ToWide(toolsDir + "\\Kim_Vocal_2.onnx"), ec);

    if (missingLocales || missingFaFont || missingLyricsFont || missingYtdlp || missingFfmpeg || missingDemucs) {
        std::wstring warnMsg = L"The following essential files are missing:\n\n";
        if (missingLocales) warnMsg += L"- Language packs (*.json) in 'assets/locales'\n";
        if (missingFaFont) warnMsg += L"- Icon font 'fa-solid-900.ttf' in 'assets/fonts'\n";
        if (missingLyricsFont) warnMsg += L"- Lyrics font 'lyrics.ttf' in 'assets/fonts'\n";
        if (missingYtdlp) warnMsg += L"- Downloader tool 'yt-dlp.exe' in 'tools'\n";
        if (missingFfmpeg) warnMsg += L"- Media tool 'ffmpeg.exe' in 'tools'\n";
        if (missingDemucs) warnMsg += L"- AI Vocal Model 'Kim_Vocal_2.onnx' in 'tools'\n";

        warnMsg += L"\nSome features (like UI icons, Desktop Lyrics, Format Converter or Cloud Downloader) may not work correctly.\nPlease ensure all assets are placed correctly.";

        MessageBoxW(nullptr, warnMsg.c_str(), L"Ironlim Music Player - Missing Assets", MB_OK | MB_ICONWARNING);
    }

    Audio::Loc::LoadLanguage(initCfg.language.empty() ? "en_US" : initCfg.language);

    Audio::AudioEngine engine;
    engine.Initialize(48000);
    Audio::FFmpegDecoder decoder;
    Audio::LibraryDatabase db;
    db.Initialize(Audio::ConfigManager::GetDatabasePath());

    g_EnginePtr = &engine;
    g_DecoderPtr = &decoder;
    g_DatabasePtr = &db;

    HICON hAppIconBig = (HICON)LoadImageW(GetModuleHandle(nullptr), MAKEINTRESOURCEW(107), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR);
    if (!hAppIconBig) hAppIconBig = CreateAppLogoIcon(32);

    HICON hAppIconSmall = (HICON)LoadImageW(GetModuleHandle(nullptr), MAKEINTRESOURCEW(107), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR);
    if (!hAppIconSmall) hAppIconSmall = CreateAppLogoIcon(16);

    WNDCLASSEXW wc = { sizeof(wc), CS_CLASSDC, WndProc, 0L, 0L, GetModuleHandle(nullptr), hAppIconBig, nullptr, nullptr, nullptr, Audio::Constants::MAIN_WINDOW_CLASS, hAppIconSmall };
    RegisterClassExW(&wc);

    UINT initDpi = GetDpiForSystem();
    float initDpiScale = (initDpi > 0) ? (static_cast<float>(initDpi) / 96.0f) : 1.0f;
    int initialW = static_cast<int>(Audio::Constants::DEFAULT_WINDOW_WIDTH * initDpiScale);
    int initialH = static_cast<int>(Audio::Constants::DEFAULT_WINDOW_HEIGHT * initDpiScale);

    HWND hwnd = CreateWindowW(wc.lpszClassName, L"Ironlim Music Player", WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU, 100, 100, initialW, initialH, nullptr, nullptr, wc.hInstance, nullptr);

    SendMessageW(hwnd, WM_SETICON, ICON_BIG, (LPARAM)hAppIconBig);
    SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)hAppIconSmall);

    BOOL darkMode = TRUE;
    DwmSetWindowAttribute(hwnd, 20, &darkMode, sizeof(darkMode));
    COLORREF darkBorder = RGB(20, 20, 21);
    DwmSetWindowAttribute(hwnd, 34, &darkBorder, sizeof(darkBorder));

    DWORD cornerPref = 2;
    DwmSetWindowAttribute(hwnd, 33, &cornerPref, sizeof(cornerPref));
    MARGINS margins = { 0, 0, 1, 0 };
    DwmExtendFrameIntoClientArea(hwnd, &margins);

    DragAcceptFiles(hwnd, TRUE);
    SetupTrayIcon(hwnd);

    g_uTaskbarButtonCreatedMsg = RegisterWindowMessageW(L"TaskbarButtonCreated");
    InitTaskbarIcons();
    InitSMTC(hwnd);

    RegisterHotKey(hwnd, HOTKEY_ID_PLAYPAUSE, MOD_CONTROL | MOD_ALT, VK_SPACE);
    RegisterHotKey(hwnd, HOTKEY_ID_NEXT, MOD_CONTROL | MOD_ALT, VK_RIGHT);
    RegisterHotKey(hwnd, HOTKEY_ID_PREV, MOD_CONTROL | MOD_ALT, VK_LEFT);
    RegisterHotKey(hwnd, HOTKEY_ID_VOLUP, MOD_CONTROL | MOD_ALT, VK_UP);
    RegisterHotKey(hwnd, HOTKEY_ID_VOLDOWN, MOD_CONTROL | MOD_ALT, VK_DOWN);

    if (!CreateDeviceD3D(hwnd)) {
        CleanupDeviceD3D();
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        CoUninitialize();
        return 1;
    }

    ShowWindow(hwnd, SW_SHOWDEFAULT);
    UpdateWindow(hwnd);
    InitTaskbarToolbar(hwnd);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    ImGui::StyleColorsDark();

    UINT windowDpi = GetDpiForWindow(hwnd);
    g_currentDpiScale = (windowDpi > 0) ? (static_cast<float>(windowDpi) / 96.0f) : 1.0f;
    LoadFontsForDpi(g_currentDpiScale);

    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(g_pd3dDevice, g_pd3dDeviceContext);

    Audio::UIRenderer ui;
    ui.Initialize(&db, g_pd3dDevice, &engine, &decoder);
    ui.ApplyDpiScale(g_currentDpiScale);
    g_UIRendererPtr = &ui;

    if (!launchFilePathW.empty()) {
        char utf8LaunchPath[MAX_PATH * 3] = { 0 };
        WideCharToMultiByte(CP_UTF8, 0, launchFilePathW.c_str(), -1, utf8LaunchPath, sizeof(utf8LaunchPath), nullptr, nullptr);
        ui.PlayFileFromExternal(utf8LaunchPath, &engine, &decoder, &db, g_pd3dDevice);
    }

    bool done = false;
    while (!done) {
        MSG msg;
        while (PeekMessage(&msg, nullptr, 0U, 0U, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
            if (msg.message == WM_QUIT) done = true;
        }
        if (done) break;

        ui.Update(&engine, &decoder, &db, g_pd3dDevice);

        bool isCurrentlyPlaying = (engine.GetState() == Audio::EngineState::Playing);
        double currentPos = decoder.GetCurrentPositionInSeconds();
        double currentDur = decoder.GetDurationInSeconds();

        bool trackChanged = (ui.GetCurrentPlayingFilePath() != g_lastPlayingTrackPath);
        bool justStartedPlaying = (isCurrentlyPlaying && !g_lastTaskbarPlayingState);

        if (isCurrentlyPlaying != g_lastTaskbarPlayingState) {
            g_lastTaskbarPlayingState = isCurrentlyPlaying;
            UpdateTaskbarButtons(hwnd, isCurrentlyPlaying);
            UpdateSMTCPlaybackState(isCurrentlyPlaying);
            UpdateSMTCTimeline(currentPos, currentDur);
        }

        static auto lastTimelineUpdate = std::chrono::steady_clock::now();
        auto now = std::chrono::steady_clock::now();
        if (std::chrono::duration_cast<std::chrono::milliseconds>(now - lastTimelineUpdate).count() > 1000) {
            UpdateSMTCTimeline(currentPos, currentDur);
            lastTimelineUpdate = now;
        }

        UpdateTaskbarProgress(hwnd, currentPos, currentDur, engine.GetState());

        if (trackChanged || justStartedPlaying) {
            g_lastPlayingTrackPath = ui.GetCurrentPlayingFilePath();
            const auto& curTrack = ui.GetCurrentPlayingTrack();
            bool isAutoTrackChange = ui.ConsumeAutoTrackChangeFlag();

            if (!curTrack.filepath.empty()) {
                std::string actualTrackPath = curTrack.filepath;
                size_t cuePos = actualTrackPath.find("?cue_start=");
                if (cuePos != std::string::npos) actualTrackPath = actualTrackPath.substr(0, cuePos);

                auto artData = Audio::MetadataReader::ExtractAlbumArt(actualTrackPath);

                if (artData.empty()) {
                    try {
                        std::filesystem::path trackP(Audio::CommonUtils::Utf8ToWide(actualTrackPath));
                        auto parentDir = trackP.parent_path();
                        const char* fallbacks[] = { "cover.jpg", "folder.jpg", "cover.png", "front.jpg" };
                        for (const char* name : fallbacks) {
                            auto p = parentDir / name;
                            if (std::filesystem::exists(p)) {
                                std::ifstream f(p, std::ios::binary | std::ios::ate);
                                if (f.is_open()) {
                                    std::streamsize size = f.tellg();
                                    f.seekg(0, std::ios::beg);
                                    artData.resize(static_cast<size_t>(size));
                                    f.read(reinterpret_cast<char*>(artData.data()), size);
                                    break;
                                }
                            }
                        }
                    }
                    catch (...) {}
                }

                UpdateSMTCMetadata(curTrack.title, curTrack.artist, curTrack.album, artData);
                UpdateSMTCTimeline(currentPos, currentDur);

                if (ui.IsToastNotificationEnabled() && isAutoTrackChange) {
                    ShowTrackToastNotification(hwnd, curTrack.title, curTrack.artist, curTrack.album);
                }
            }
        }

        bool isHiddenOrMinimized = IsIconic(hwnd) || !IsWindowVisible(hwnd);

        DWORD waitTime = 0;
        if (isHiddenOrMinimized) {
            waitTime = 30;
        }
        else if (!isCurrentlyPlaying && !ImGui::GetIO().WantSetMousePos && GetQueueStatus(QS_ALLEVENTS) == 0) {
            waitTime = 16;
        }

        if (waitTime > 0) {
            MsgWaitForMultipleObjects(0, nullptr, FALSE, waitTime, QS_ALLINPUT);
            if (isHiddenOrMinimized) continue;
        }

        if (g_pendingDpiScale > 0.0f && std::abs(g_pendingDpiScale - g_currentDpiScale) > 0.02f) {
            g_currentDpiScale = g_pendingDpiScale;
            g_pendingDpiScale = 0.0f;
            LoadFontsForDpi(g_currentDpiScale);
            ImGui_ImplDX11_InvalidateDeviceObjects();
            ImGui_ImplDX11_CreateDeviceObjects();
            ui.ApplyDpiScale(g_currentDpiScale);
        }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        ui.RenderFrame(&engine, &decoder, &db, hwnd, g_pd3dDevice);

        ImGui::Render();
        const float clear_color[4] = { 0.059f, 0.059f, 0.063f, 1.0f };
        g_pd3dDeviceContext->OMSetRenderTargets(1, &g_mainRenderTargetView, nullptr);
        g_pd3dDeviceContext->ClearRenderTargetView(g_mainRenderTargetView, clear_color);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

        g_pSwapChain->Present(1, 0);
    }

    if (g_pTaskbarList) {
        g_pTaskbarList->SetProgressState(hwnd, TBPF_NOPROGRESS);
        g_pTaskbarList->Release();
        g_pTaskbarList = nullptr;
    }
    FreeTaskbarIcons();

    UnregisterHotKey(hwnd, HOTKEY_ID_PLAYPAUSE);
    UnregisterHotKey(hwnd, HOTKEY_ID_NEXT);
    UnregisterHotKey(hwnd, HOTKEY_ID_PREV);
    UnregisterHotKey(hwnd, HOTKEY_ID_VOLUP);
    UnregisterHotKey(hwnd, HOTKEY_ID_VOLDOWN);
    RemoveTrayIcon();

    ui.SaveConfig(&engine, &decoder);

    engine.Stop();
    decoder.StopDecoding();

    ui.Shutdown();
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    CleanupDeviceD3D();
    DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);

    engine.Shutdown();
    db.Close();

    g_EnginePtr = nullptr;
    g_DecoderPtr = nullptr;
    g_DatabasePtr = nullptr;
    g_UIRendererPtr = nullptr;

    if (g_pSMTC) {
        g_pSMTC->remove_ButtonPressed(g_smtcButtonToken);
        Microsoft::WRL::ComPtr<ABI::Windows::Media::ISystemMediaTransportControls2> smtc2;
        if (SUCCEEDED(g_pSMTC.As(&smtc2))) {
            smtc2->remove_PlaybackPositionChangeRequested(g_smtcPositionToken);
        }
        g_pSMTC->put_IsEnabled(false);
    }
    g_pSMTCUpdater.Reset();
    g_pSMTC.Reset();

    if (hSingleMutex) {
        ReleaseMutex(hSingleMutex);
        CloseHandle(hSingleMutex);
    }

    CoUninitialize();
    return 0;
}