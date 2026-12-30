#include "MiniPlayerView.h"
#include "../UIRenderer.h"
#include "../../Core/LocalizationManager.h"
#include "../../Core/AppConstants.h"
#include "../../Utils/CommonUtils.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <cmath>
#include <algorithm>

namespace Audio {

    void MiniPlayerView::Render(const UIContext& ctx) {
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->WorkPos);
        ImGui::SetNextWindowSize(viewport->WorkSize);

        const float s = ctx.mainRenderer->GetDpiScale();
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f * s, 12.0f * s));
        ImGui::Begin("MiniPlayerWindow", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings);
        ImGui::PopStyleVar(2);

        std::string snapFilePath;
        TrackMetadata snapTrack;
        ctx.mainRenderer->GetCurrentTrackSnapshot(snapFilePath, snapTrack);

        ImFont* monoFont = Constants::GetUiFonts().SafeMono();
        ctx.mainRenderer->m_playerCardMarqueeTimer += ImGui::GetIO().DeltaTime;

        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 2.0f * s);
        ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_MINI_PLAYER"));

        ImGui::SameLine(ImGui::GetWindowWidth() - 72.0f * s);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextSecondary());
        if (ImGui::Button(ICON_FA_EXPAND "##RestoreFromMini", ImVec2(28.0f * s, 24.0f * s))) {
            ctx.mainRenderer->SwitchToNormalMode(ctx.hwnd);
        }
        ImGui::PopStyleColor(3);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Loc::Get("UI_TT_RESTORE_NORMAL"));

        ImGui::SameLine(0, 4.0f * s);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextSecondary());
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::WarningRed());
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.75f, 0.22f, 0.24f, 1.0f));
        if (ImGui::Button(ICON_FA_XMARK "##CloseMini", ImVec2(28.0f * s, 24.0f * s))) {
            PostMessage(ctx.hwnd, WM_CLOSE, 0, 0);
        }
        ImGui::PopStyleColor(5);

        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4.0f * s);

        float artSize = 64.0f * s;
        float artRadius = 8.0f * s;
        ImVec2 artPos = ImGui::GetCursorScreenPos();
        ImDrawList* drawList = ImGui::GetWindowDrawList();

        if (ctx.mainRenderer->m_albumArtTexture) {
            drawList->AddImageRounded((ImTextureID)ctx.mainRenderer->m_albumArtTexture, artPos, ImVec2(artPos.x + artSize, artPos.y + artSize), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, artRadius);
            drawList->AddRect(artPos, ImVec2(artPos.x + artSize, artPos.y + artSize), Constants::Theme::ToU32(Constants::Theme::HairlineStrong()), artRadius, 0, 1.0f);
            ImGui::Dummy(ImVec2(artSize, artSize));
        }
        else {
            drawList->AddRectFilled(artPos, ImVec2(artPos.x + artSize, artPos.y + artSize), Constants::Theme::ToU32(Constants::Theme::BgRaised()), artRadius);
            drawList->AddRect(artPos, ImVec2(artPos.x + artSize, artPos.y + artSize), Constants::Theme::ToU32(Constants::Theme::Hairline()), artRadius, 0, 1.0f);
            ImVec2 center(artPos.x + artSize * 0.5f, artPos.y + artSize * 0.5f);
            drawList->AddCircleFilled(center, artSize * 0.30f, Constants::Theme::ToU32(Constants::Theme::BgCard()), 20);
            drawList->AddCircleFilled(center, artSize * 0.08f, Constants::Theme::ToU32(Constants::Theme::TextMuted()), 16);
            ImGui::Dummy(ImVec2(artSize, artSize));
        }

        ImGui::SameLine(0, 12.0f * s);

        std::string curTitle = Loc::Get("UI_NO_TRACK_PLAYING");
        std::string curArtist = Constants::APP_NAME;
        if (!snapFilePath.empty()) {
            curTitle = snapTrack.title.empty() ? Loc::Get("UI_UNKNOWN_TITLE") : snapTrack.title;
            curArtist = snapTrack.artist;
        }

        float textMaxW = (std::max)(40.0f * s, ImGui::GetContentRegionAvail().x);

        ImGui::BeginGroup();
        ctx.mainRenderer->RenderMarqueeText(curTitle.c_str(), Constants::Theme::TextPrimary(), textMaxW, 35.0f);
        ctx.mainRenderer->RenderMarqueeText(curArtist.c_str(), Constants::Theme::TextSecondary(), textMaxW, 25.0f);

        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4.0f * s);

        bool isNetStream = (!snapFilePath.empty() && (snapFilePath.rfind("http://", 0) == 0 || snapFilePath.rfind("https://", 0) == 0 || snapFilePath.rfind("rtsp://", 0) == 0 || snapFilePath.rfind("rtmp://", 0) == 0));
        bool isLiveStream = isNetStream && (snapTrack.durationSeconds <= 0 || snapTrack.album == Constants::ALBUM_WEB_STREAM || snapTrack.album == Constants::ALBUM_INTERNET_STREAM);

        ImGui::BeginDisabled(isLiveStream);
        if (ImGui::Button(ICON_FA_BACKWARD_STEP "##MiniPrev", ImVec2(32.0f * s, 28.0f * s))) {
            ctx.mainRenderer->PlayPrevious(ctx.engine, ctx.decoder, ctx.device);
        }
        ImGui::EndDisabled();

        ImGui::SameLine(0, 8.0f * s);

        bool isPlaying = (ctx.engine->GetState() == EngineState::Playing);
        std::string miniPlayBtn = std::string(isPlaying ? ICON_FA_PAUSE : ICON_FA_PLAY) + "##MiniPlayPause";
        ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::Accent());
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::AccentHover());
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, Constants::Theme::AccentActive());
        ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextOnAccent());
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        if (ImGui::Button(miniPlayBtn.c_str(), ImVec2(44.0f * s, 28.0f * s))) {
            ctx.mainRenderer->TogglePlayPause(ctx.engine, ctx.decoder, ctx.device);
        }
        ImGui::PopStyleColor(5);

        ImGui::SameLine(0, 8.0f * s);

        ImGui::BeginDisabled(isLiveStream);
        if (ImGui::Button(ICON_FA_FORWARD_STEP "##MiniNext", ImVec2(32.0f * s, 28.0f * s))) {
            ctx.mainRenderer->PlayNext(ctx.engine, ctx.decoder, ctx.device);
        }
        ImGui::EndDisabled();

        ImGui::EndGroup();

        double currentPos = ctx.decoder->GetCurrentPositionInSeconds();
        double duration = ctx.decoder->GetDurationInSeconds();
        if (duration <= 0.0 && snapTrack.durationSeconds > 0) {
            duration = static_cast<double>(snapTrack.durationSeconds);
        }
        bool isMiniLive = isNetStream && (duration <= 0.0 || snapTrack.album == Constants::ALBUM_WEB_STREAM || snapTrack.album == Constants::ALBUM_INTERNET_STREAM);

        static bool s_isDraggingMini = false;
        static float s_dragProgressMini = 0.0f;

        float progress = 0.0f;
        if (s_isDraggingMini) {
            progress = s_dragProgressMini;
            currentPos = s_dragProgressMini * duration;
        }
        else {
            progress = static_cast<float>(!isMiniLive && duration > 0.0 ? currentPos / duration : 0.0);
        }
        progress = (std::clamp)(progress, 0.0f, 1.0f);

        ImGui::SetCursorPosY(ImGui::GetWindowHeight() - 44.0f * s);

        if (isMiniLive) {
            ImVec2 dotPos = ImGui::GetCursorScreenPos();
            drawList->AddCircleFilled(ImVec2(dotPos.x + 4.0f * s, dotPos.y + ImGui::GetTextLineHeight() * 0.5f), 3.0f * s, Constants::Theme::ToU32(Constants::Theme::WarningRed()), 12);
            ImGui::Dummy(ImVec2(10.0f * s, ImGui::GetTextLineHeight()));
            ImGui::SameLine(0, 4.0f * s);
            ImGui::PushFont(monoFont);
            ImGui::TextColored(Constants::Theme::TextPrimary(), "LIVE");
            ImGui::PopFont();

            const char* radioTag = Loc::Get("UI_ONLINE_RADIO_TAG");
            ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::CalcTextSize(radioTag).x - 12.0f * s);
            ImGui::TextColored(Constants::Theme::TextMuted(), "%s", radioTag);
        }
        else {
            std::string curTimeStr = CommonUtils::FormatTime(currentPos);
            std::string totalTimeStr = CommonUtils::FormatTime(duration);

            ImGui::PushFont(monoFont);
            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", curTimeStr.c_str());
            float totW = ImGui::CalcTextSize(totalTimeStr.c_str()).x;
            ImGui::SameLine(ImGui::GetWindowWidth() - totW - 12.0f * s);
            ImGui::TextColored(Constants::Theme::TextMuted(), "%s", totalTimeStr.c_str());
            ImGui::PopFont();
        }

        ImGui::SetCursorPosY(ImGui::GetWindowHeight() - 20.0f * s);

        ImVec2 barPos = ImGui::GetCursorScreenPos();
        float barWidth = ImGui::GetContentRegionAvail().x;
        float barHeight = 4.0f * s;

        drawList->AddRectFilled(barPos, ImVec2(barPos.x + barWidth, barPos.y + barHeight), Constants::Theme::ToU32(Constants::Theme::BgRaised()), 2.0f * s);

        if (isMiniLive) {
            float curTime = static_cast<float>(ImGui::GetTime());
            int liveSegments = 24;
            float segW = barWidth / static_cast<float>(liveSegments);
            for (int i = 0; i < liveSegments; ++i) {
                float waveAlpha = 0.25f + 0.55f * (0.5f + 0.5f * std::sin(curTime * 2.4f + i * 0.35f));
                ImU32 segCol = Constants::Theme::ToU32(Constants::Theme::Accent(), waveAlpha);
                drawList->AddRectFilled(ImVec2(barPos.x + i * segW + 1.0f, barPos.y), ImVec2(barPos.x + (i + 1) * segW - 1.0f, barPos.y + barHeight), segCol, 1.0f);
            }
            ImGui::Dummy(ImVec2(barWidth, barHeight + 8.0f * s));
        }
        else {
            if (progress > 0.0f) {
                float cutX = barPos.x + barWidth * progress;
                drawList->AddRectFilled(barPos, ImVec2(cutX, barPos.y + barHeight), Constants::Theme::ToU32(Constants::Theme::Accent()), 2.0f * s);
                drawList->AddRectFilled(ImVec2(cutX - 1.0f, barPos.y - 3.0f * s), ImVec2(cutX + 1.0f, barPos.y + barHeight + 3.0f * s), Constants::Theme::ToU32(Constants::Theme::TextPrimary()), 1.0f);
            }

            ImGui::InvisibleButton("##MiniSeekInteract", ImVec2(barWidth, barHeight + 8.0f * s));
            if (ImGui::IsItemActive()) {
                s_isDraggingMini = true;
                ImVec2 mousePos = ImGui::GetIO().MousePos;
                s_dragProgressMini = (mousePos.x - barPos.x) / barWidth;
                s_dragProgressMini = (std::clamp)(s_dragProgressMini, 0.0f, 1.0f);
            }
            if (ImGui::IsItemDeactivated()) {
                s_isDraggingMini = false;
                if (duration > 0.0) {
                    if (ctx.engine) ctx.engine->CancelCrossfade();
                    ctx.mainRenderer->m_crossfadeTriggered = false;
                    ctx.decoder->Seek(static_cast<double>(s_dragProgressMini * duration));
                }
            }
        }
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
            ctx.mainRenderer->SwitchToNormalMode(ctx.hwnd);
        }

        if (ImGui::IsKeyPressed(ImGuiKey_Space) && !ImGui::IsAnyItemActive()) {
            ctx.mainRenderer->TogglePlayPause(ctx.engine, ctx.decoder, ctx.device);
        }

        ImGui::End();
    }
}