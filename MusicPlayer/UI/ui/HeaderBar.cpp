#include "HeaderBar.h"
#include "../UIRenderer.h"
#include "../../Core/LocalizationManager.h"
#include "../../Core/AppConstants.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <shlobj.h>
#include <commdlg.h>
#include <algorithm>

namespace {
    static inline void LockPopupNoMove() {
        if (ImGuiWindow* win = ImGui::GetCurrentWindow()) {
            win->Flags |= ImGuiWindowFlags_NoMove;
        }
    }
}

namespace Audio {

    void HeaderBar::RenderLogo(const UIContext& ctx, float size) {
        const float s = ctx.mainRenderer->GetDpiScale();
        ImVec2 logoStart = ImGui::GetCursorScreenPos();

        if (ctx.mainRenderer->m_appLogoTexture) {
            ImGui::Image((ImTextureID)ctx.mainRenderer->m_appLogoTexture, ImVec2(size, size));
        }
        else {
            ImDrawList* drawList = ImGui::GetWindowDrawList();
            ImVec2 pos = ImGui::GetCursorScreenPos();
            float radius = size * 0.45f;
            ImVec2 center = ImVec2(pos.x + size * 0.5f, pos.y + size * 0.5f);
            drawList->AddCircleFilled(center, radius, Constants::Theme::ToU32(Constants::Theme::BgRaised()), 32);
            drawList->AddCircle(center, radius, Constants::Theme::ToU32(Constants::Theme::HairlineStrong()), 32, 1.0f);
            ImGui::Dummy(ImVec2(size, size));
        }

        ImGui::SameLine(0, 8.0f * s);

        ImFont* bodyFont = Constants::GetUiFonts().SafeBody();
        float textYOffset = (size - ImGui::GetTextLineHeight()) * 0.5f;
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (std::max)(0.0f, textYOffset));
        ImGui::PushFont(bodyFont);
        ImGui::TextColored(Constants::Theme::TextPrimary(), "%s", Constants::APP_NAME);
        ImGui::PopFont();

        ImVec2 logoEnd = ImGui::GetItemRectMax();
        ImGui::SetCursorScreenPos(logoStart);
        float triggerW = (std::max)(140.0f * s, logoEnd.x - logoStart.x + 8.0f * s);
        float triggerH = size;

        if (ImGui::InvisibleButton("##LogoAboutTrigger", ImVec2(triggerW, triggerH))) {
            ctx.mainRenderer->m_showAboutModal = true;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
    }

    void HeaderBar::Render(const UIContext& ctx) {
        const float s = ctx.mainRenderer->GetDpiScale();
        const float headerH = 56.0f * s;
        const float btnH = 32.0f * s;
        const float logoSize = 32.0f * s;

        ImGui::PushStyleColor(ImGuiCol_ChildBg, Constants::Theme::BgDeepest());
        ImGui::BeginChild("HeaderPanel", ImVec2(0, headerH), true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::PopStyleColor();

        ImVec2 headerStartPos = ImGui::GetCursorScreenPos();
        float availWidth = ImGui::GetContentRegionAvail().x;
        float rowStartY = ImGui::GetCursorPosY();

        RenderLogo(ctx, logoSize);

        if (ctx.mainRenderer->m_isScanning.load(std::memory_order_relaxed)) {
            ImGui::SameLine(0, 12.0f * s);
            ImGui::SetCursorPosY(rowStartY + (btnH - ImGui::GetTextLineHeight()) * 0.5f);
            ImGui::PushFont(Constants::GetUiFonts().SafeMono());
            ImGui::TextColored(Constants::Theme::Accent(), ICON_FA_REPEAT " %d", ctx.mainRenderer->m_scanFoundCount.load(std::memory_order_relaxed));
            ImGui::PopFont();
        }

        ImGui::SameLine(0, 16.0f * s);
        ImGui::SetCursorPosY(rowStartY);

        const ImGuiStyle& hStyle = ImGui::GetStyle();
        float winBtnS = btnH;
        float winBtnGap = 4.0f * s;
        float winControlsWidth = winBtnS * 7.0f + winBtnGap * 6.0f;
        float contentRightX = ImGui::GetWindowContentRegionMax().x;
        float rightAlignX = contentRightX - winControlsWidth;

        std::string addMediaFull = std::string(ICON_FA_FOLDER_OPEN " ") + Loc::Get("UI_ADD_MEDIA") + " " ICON_FA_CARET_DOWN;
        std::string toolsFull = std::string(ICON_FA_WRENCH " ") + Loc::Get("UI_TOOLS") + " " ICON_FA_CARET_DOWN;
        if (ctx.mainRenderer->m_timerEnabled) {
            int remM = static_cast<int>(ctx.mainRenderer->m_timerRemainingSeconds) / 60;
            int remS = static_cast<int>(ctx.mainRenderer->m_timerRemainingSeconds) % 60;
            char tBuf[32];
            snprintf(tBuf, sizeof(tBuf), "%02d:%02d", remM, remS);
            toolsFull = std::string(ICON_FA_CLOCK " ") + tBuf + " " ICON_FA_CARET_DOWN;
        }
        std::string lyricsFull = std::string(ICON_FA_MUSIC " ") + Loc::Get("UI_LYRICS");
        std::string visualFull = std::string(ICON_FA_WAVE_SQUARE " ") + Loc::Get("UI_VISUAL");

        auto calcHeaderBtnW = [&](const std::string& label) {
            return ImGui::CalcTextSize(label.c_str(), nullptr, true).x + hStyle.FramePadding.x * 2.0f;
            };
        float fullToolbarW = calcHeaderBtnW(addMediaFull) + 8.0f * s + calcHeaderBtnW(toolsFull) + 8.0f * s + calcHeaderBtnW(lyricsFull) + 8.0f * s + calcHeaderBtnW(visualFull);
        bool compactToolbar = (ImGui::GetCursorPosX() + fullToolbarW + 16.0f * s > rightAlignX);

        std::string addMediaBtn = compactToolbar ? (ICON_FA_FOLDER_OPEN " " ICON_FA_CARET_DOWN "##AddMedia") : addMediaFull;
        if (ImGui::Button(addMediaBtn.c_str(), ImVec2(0, btnH))) {
            ImGui::OpenPopup("AddMediaDropdownMenu");
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Loc::Get("TT_ADD_MEDIA"));
        if (ImGui::BeginPopup("AddMediaDropdownMenu")) {
            LockPopupNoMove();
            std::string addFolderStr = std::string(ICON_FA_FOLDER_OPEN "  ") + Loc::Get("UI_MENU_ADD_FOLDER");
            if (ImGui::MenuItem(addFolderStr.c_str())) {
                BROWSEINFOW bi = { 0 };
                bi.hwndOwner = ctx.hwnd;
                bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
                PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
                if (pidl) {
                    wchar_t path[MAX_PATH];
                    if (SHGetPathFromIDListW(pidl, path)) {
                        char dirUtf8[MAX_PATH * 3];
                        WideCharToMultiByte(CP_UTF8, 0, path, -1, dirUtf8, sizeof(dirUtf8), nullptr, nullptr);
                        ctx.mainRenderer->AddMonitoredFolder(dirUtf8, ctx.db);
                    }
                    CoTaskMemFree(pidl);
                }
            }
            std::string addFilesStr = std::string(ICON_FA_FILE_AUDIO "  ") + Loc::Get("UI_MENU_ADD_FILES");
            if (ImGui::MenuItem(addFilesStr.c_str())) {
                std::vector<wchar_t> fileBuffer(32768, 0);
                OPENFILENAMEW ofn = { 0 };
                ofn.lStructSize = sizeof(ofn);
                ofn.hwndOwner = ctx.hwnd;
                ofn.lpstrFile = fileBuffer.data();
                ofn.nMaxFile = static_cast<DWORD>(fileBuffer.size());
                ofn.lpstrFilter = L"Media Files (*.mp3;*.flac;*.wav;*.m4a;*.mp4;*.mkv;...)\0*.mp3;*.flac;*.wav;*.aac;*.ogg;*.m4a;*.wma;*.opus;*.ape;*.cue;*.alac;*.aiff;*.mka;*.wv;*.tta;*.ac3;*.dts;*.mp4;*.mkv;*.avi;*.mov;*.flv;*.wmv;*.webm;*.m4v;*.ts\0All Files (*.*)\0*.*\0";
                ofn.nFilterIndex = 1;
                ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_NOCHANGEDIR;

                if (GetOpenFileNameW(&ofn)) {
                    std::vector<std::string> selectedFiles;
                    wchar_t* ptr = fileBuffer.data();
                    std::wstring dir = ptr;
                    ptr += dir.length() + 1;

                    if (*ptr == L'\0') {
                        char utf8Buf[MAX_PATH * 3];
                        WideCharToMultiByte(CP_UTF8, 0, dir.c_str(), -1, utf8Buf, sizeof(utf8Buf), nullptr, nullptr);
                        selectedFiles.push_back(utf8Buf);
                    }
                    else {
                        while (*ptr) {
                            std::wstring fullPath = dir + L"\\" + ptr;
                            char utf8Buf[MAX_PATH * 3];
                            WideCharToMultiByte(CP_UTF8, 0, fullPath.c_str(), -1, utf8Buf, sizeof(utf8Buf), nullptr, nullptr);
                            selectedFiles.push_back(utf8Buf);
                            ptr += wcslen(ptr) + 1;
                        }
                    }
                    ctx.mainRenderer->HandleDroppedFiles(selectedFiles, ctx.engine, ctx.decoder, ctx.db, ctx.device);
                }
            }
            ImGui::Separator();
            std::string addStreamStr = std::string(ICON_FA_GLOBE "  ") + Loc::Get("UI_MENU_ADD_STREAM");
            if (ImGui::MenuItem(addStreamStr.c_str())) {
                ctx.mainRenderer->m_showNetworkStreamModal = true;
            }
            ImGui::EndPopup();
        }

        ImGui::SameLine(0, 8.0f * s);

        std::string toolsLabel = toolsFull;
        if (compactToolbar && !ctx.mainRenderer->m_timerEnabled) {
            toolsLabel = ICON_FA_WRENCH " " ICON_FA_CARET_DOWN "##Tools";
        }
        if (ctx.mainRenderer->m_timerEnabled) {
            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::HighlightYellow());
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.878f, 0.635f, 0.227f, 0.55f));
        }

        if (ImGui::Button(toolsLabel.c_str(), ImVec2(0, btnH))) {
            ImGui::OpenPopup("ToolsDropdownMenu");
        }
        if (ctx.mainRenderer->m_timerEnabled) {
            ImGui::PopStyleColor(2);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Loc::Get("TT_TOOLS"));

        if (ImGui::BeginPopup("ToolsDropdownMenu")) {
            LockPopupNoMove();
            std::string dspStr = std::string(ICON_FA_SLIDERS "  ") + Loc::Get("UI_MENU_DSP");
            if (ImGui::MenuItem(dspStr.c_str())) {
                ctx.mainRenderer->m_showEqualizer = true;
            }
            std::string dlStr = std::string(ICON_FA_CLOUD "  ") + Loc::Get("UI_MENU_DOWNLOADER");
            ImGui::BeginDisabled(!ctx.mainRenderer->m_hasYtdlp || !ctx.mainRenderer->m_hasFfmpeg);
            if (ImGui::MenuItem(dlStr.c_str())) {
                ctx.mainRenderer->m_showCloudDownloader = true;
            }
            ImGui::EndDisabled();
            if ((!ctx.mainRenderer->m_hasYtdlp || !ctx.mainRenderer->m_hasFfmpeg) && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                ImGui::SetTooltip("%s", Loc::Get("UI_ERR_MISSING_TOOLS"));
            }
            std::string timerItem = std::string(ICON_FA_GAUGE_HIGH "  ") + (ctx.mainRenderer->m_timerEnabled ? Loc::Get("UI_MENU_TIMER_RUNNING") : Loc::Get("UI_MENU_TIMER"));
            if (ImGui::MenuItem(timerItem.c_str())) {
                ctx.mainRenderer->m_showTimerModal = true;
            }
            ImGui::Separator();
            std::string settingsStr = std::string(ICON_FA_WRENCH "  ") + Loc::Get("UI_MENU_SETTINGS");
            if (ImGui::MenuItem(settingsStr.c_str())) {
                ctx.mainRenderer->m_showSettingsModal = true;
            }
            ImGui::EndPopup();
        }

        ImGui::SameLine(0, 8.0f * s);

        bool isLyricsActive = ctx.mainRenderer->m_showLyrics;
        if (isLyricsActive) {
            ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::BgHover());
            ImGui::PushStyleColor(ImGuiCol_Border, Constants::Theme::AccentSoft(0.55f));
            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::Accent());
        }
        else {
            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextSecondary());
        }
        std::string lyricsBtn = compactToolbar ? (ICON_FA_MUSIC "##Lyrics") : lyricsFull;
        if (ImGui::Button(lyricsBtn.c_str(), ImVec2(0, btnH))) {
            ctx.mainRenderer->m_showLyrics = !ctx.mainRenderer->m_showLyrics;
        }
        ImGui::PopStyleColor(isLyricsActive ? 3 : 1);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Loc::Get("TT_LYRICS"));

        ImGui::SameLine(0, 8.0f * s);

        bool isVisualActive = ctx.mainRenderer->m_showVisualizer;
        if (isVisualActive) {
            ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::BgHover());
            ImGui::PushStyleColor(ImGuiCol_Border, Constants::Theme::AccentSoft(0.55f));
            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::Accent());
        }
        else {
            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextSecondary());
        }
        std::string visualBtn = compactToolbar ? (ICON_FA_WAVE_SQUARE "##Visual") : visualFull;
        if (ImGui::Button(visualBtn.c_str(), ImVec2(0, btnH))) {
            ctx.mainRenderer->m_showVisualizer = !ctx.mainRenderer->m_showVisualizer;
        }
        ImGui::PopStyleColor(isVisualActive ? 3 : 1);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Loc::Get("TT_VISUAL"));

        ImGui::SameLine(0, 8.0f * s);
        float finalRightX = (std::max)(rightAlignX, ImGui::GetCursorPosX());
        ImGui::SameLine(finalRightX);

        ImGui::BeginGroup();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextSecondary());

        if (ImGui::Button(ICON_FA_GLOBE "##Lang", ImVec2(winBtnS, winBtnS))) {
            ctx.mainRenderer->m_availableLanguages = Loc::GetAvailableLanguages();
            ImGui::OpenPopup("LanguageMenu");
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Loc::Get("UI_TT_LANG"));

        if (ImGui::BeginPopup("LanguageMenu")) {
            LockPopupNoMove();
            if (ctx.mainRenderer->m_availableLanguages.empty()) {
                ImGui::TextDisabled("%s", Loc::Get("UI_ERR_NO_LANG_PACKS"));
            }
            else {
                for (size_t i = 0; i < ctx.mainRenderer->m_availableLanguages.size(); ++i) {
                    const auto& lang = ctx.mainRenderer->m_availableLanguages[i];
                    ImGui::PushID(static_cast<int>(i));
                    bool isSelected = (lang.code == Loc::GetCurrentLanguage());
                    if (ImGui::MenuItem(lang.displayName.c_str(), nullptr, isSelected)) {
                        Loc::LoadLanguage(lang.code);
                        ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                    }
                    ImGui::PopID();
                }
            }
            ImGui::EndPopup();
        }
        ImGui::SameLine(0, winBtnGap);

        if (ImGui::Button(ICON_FA_EXPAND "##WinFullscreen", ImVec2(winBtnS, winBtnS))) {
            ctx.mainRenderer->SwitchToFullscreenMode(ctx.hwnd);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Loc::Get("UI_TT_FULLSCREEN"));

        ImGui::SameLine(0, winBtnGap);
        if (ImGui::Button(ICON_FA_COMPRESS "##WinMini", ImVec2(winBtnS, winBtnS))) {
            ctx.mainRenderer->SwitchToMiniMode(ctx.hwnd);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Loc::Get("UI_TT_MINI"));

        ImGui::SameLine(0, winBtnGap);
        if (ImGui::Button(ICON_FA_WINDOW_MINIMIZE "##WinMin", ImVec2(winBtnS, winBtnS))) {
            ShowWindow(ctx.hwnd, SW_MINIMIZE);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Loc::Get("UI_TT_MINIMIZE"));

        ImGui::SameLine(0, winBtnGap);
        bool isMaximized = (IsZoomed(ctx.hwnd) != FALSE);
        const char* maxIcon = isMaximized ? (ICON_FA_WINDOW_RESTORE "##WinMax") : (ICON_FA_WINDOW_MAXIMIZE "##WinMax");
        if (ImGui::Button(maxIcon, ImVec2(winBtnS, winBtnS))) {
            ShowWindow(ctx.hwnd, isMaximized ? SW_RESTORE : SW_MAXIMIZE);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", isMaximized ? Loc::Get("UI_TT_RESTORE") : Loc::Get("UI_TT_MAXIMIZE"));

        ImGui::SameLine(0, winBtnGap);
        if (ImGui::Button(ICON_FA_DOWNLOAD "##WinTray", ImVec2(winBtnS, winBtnS))) {
            ShowWindow(ctx.hwnd, SW_HIDE);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Loc::Get("UI_TT_TRAY"));

        ImGui::PopStyleColor(3);

        ImGui::SameLine(0, winBtnGap);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextSecondary());
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::WarningRed());
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.75f, 0.22f, 0.24f, 1.0f));
        if (ImGui::Button(ICON_FA_XMARK "##WinClose", ImVec2(winBtnS, winBtnS))) {
            PostMessage(ctx.hwnd, WM_CLOSE, 0, 0);
        }
        ImGui::PopStyleColor(5);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Loc::Get("UI_TT_CLOSE"));

        ImGui::EndGroup();

        ImVec2 mousePos = ImGui::GetMousePos();
        if (mousePos.x >= headerStartPos.x && mousePos.x <= (headerStartPos.x + availWidth) &&
            mousePos.y >= headerStartPos.y && mousePos.y <= (headerStartPos.y + headerH)) {
            if (ImGui::IsMouseClicked(0) && !ImGui::IsAnyItemHovered() && !ImGui::IsAnyItemActive()) {
                ImGuiIO& io = ImGui::GetIO();
                io.MouseDown[0] = false;
                io.ClearInputKeys();

                ReleaseCapture();
                SendMessage(ctx.hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);

                io.MouseDown[0] = false;
                io.ClearInputKeys();
            }
            if (ImGui::IsMouseDoubleClicked(0) && !ImGui::IsAnyItemHovered() && !ImGui::IsAnyItemActive()) {
                ShowWindow(ctx.hwnd, IsZoomed(ctx.hwnd) ? SW_RESTORE : SW_MAXIMIZE);
            }
        }

        ImGui::EndChild();
    }
}