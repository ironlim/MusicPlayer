#include "FullscreenView.h"
#include "../UIRenderer.h"
#include "../../Core/LocalizationManager.h"
#include "../../Core/AppConstants.h"
#include "../../Utils/LyricsParser.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <cmath>
#include <algorithm>

namespace Audio {

    void FullscreenView::Render(const UIContext& ctx) {
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->WorkPos);
        ImGui::SetNextWindowSize(viewport->WorkSize);

        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::Begin("FullscreenPlayerView", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings);
        ImGui::PopStyleVar(2);

        const float s = ctx.mainRenderer->GetDpiScale();
        ImFont* titleFont = Constants::GetUiFonts().SafeTitle();
        ImFont* monoFont = Constants::GetUiFonts().SafeMono();

        std::string snapFilePath;
        TrackMetadata snapTrack;
        ctx.mainRenderer->GetCurrentTrackSnapshot(snapFilePath, snapTrack);
        auto lyricsSnap = ctx.mainRenderer->GetCurrentLyrics();

        float screenW = viewport->WorkSize.x;
        float screenH = viewport->WorkSize.y;
        float dt = ImGui::GetIO().DeltaTime;
        ctx.mainRenderer->m_playerCardMarqueeTimer += dt;

        double currentPos = ctx.decoder ? ctx.decoder->GetCurrentPositionInSeconds() : 0.0;
        double duration = ctx.decoder ? ctx.decoder->GetDurationInSeconds() : 0.0;
        if (duration <= 0.0 && snapTrack.durationSeconds > 0) {
            duration = static_cast<double>(snapTrack.durationSeconds);
        }
        bool isNetFull = (!snapFilePath.empty() && (snapFilePath.rfind("http://", 0) == 0 || snapFilePath.rfind("https://", 0) == 0 || snapFilePath.rfind("rtsp://", 0) == 0 || snapFilePath.rfind("rtmp://", 0) == 0));
        bool isFullLive = isNetFull && (duration <= 0.0 || snapTrack.album == Constants::ALBUM_WEB_STREAM || snapTrack.album == Constants::ALBUM_INTERNET_STREAM);

        ImVec2 currentMousePos = ImGui::GetMousePos();
        if (std::abs(currentMousePos.x - ctx.mainRenderer->m_lastFullscreenMousePos.x) > 2.0f || std::abs(currentMousePos.y - ctx.mainRenderer->m_lastFullscreenMousePos.y) > 2.0f) {
            ctx.mainRenderer->m_fullscreenMouseIdleTimer = 0.0f;
            ctx.mainRenderer->m_lastFullscreenMousePos = currentMousePos;
        }
        else {
            ctx.mainRenderer->m_fullscreenMouseIdleTimer += (std::clamp)(dt, 0.0f, 0.1f);
        }

        float targetAlpha = (ctx.mainRenderer->m_fullscreenMouseIdleTimer > 3.0f) ? 0.0f : 1.0f;
        ctx.mainRenderer->m_fullscreenControlsAlpha += (targetAlpha - ctx.mainRenderer->m_fullscreenControlsAlpha) * Constants::Theme::DampFactor(dt, 8.0f);

        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            ctx.mainRenderer->SwitchFromFullscreenMode(ctx.hwnd);
        }

        if (ImGui::IsMouseDoubleClicked(0) && !ImGui::IsAnyItemHovered() && !ImGui::IsAnyItemActive()) {
            ctx.mainRenderer->SwitchFromFullscreenMode(ctx.hwnd);
        }

        ImDrawList* drawList = ImGui::GetWindowDrawList();
        ImVec2 basePos = viewport->WorkPos;

        const ImU32 bgCol = Constants::Theme::ToU32(Constants::Theme::BgDeepest());
        drawList->AddRectFilled(basePos, ImVec2(basePos.x + screenW, basePos.y + screenH), bgCol);

        bool hasLyrics = (!lyricsSnap.empty() && !isFullLive);
        float leftWidth = hasLyrics ? (screenW * 0.44f) : screenW;
        float bottomBarReserve = 128.0f * s;
        float topMargin = 48.0f * s;
        float mainContentHeight = (std::max)(220.0f * s, screenH - bottomBarReserve - topMargin);
        float metaBlockH = 92.0f * s;

        float artSize = (std::min)(leftWidth * 0.62f, mainContentHeight - metaBlockH - 24.0f * s);
        artSize = (std::clamp)(artSize, 160.0f * s, 420.0f * s);

        float artX = basePos.x + (leftWidth - artSize) * 0.5f;
        float artY = basePos.y + topMargin + (std::max)(0.0f, (mainContentHeight - (artSize + metaBlockH)) * 0.5f);
        float artRadius = 12.0f * s;

        if (ctx.mainRenderer->m_albumArtTexture) {
            drawList->AddImageRounded((ImTextureID)ctx.mainRenderer->m_albumArtTexture, ImVec2(artX, artY), ImVec2(artX + artSize, artY + artSize), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, artRadius);
        }
        else {
            drawList->AddRectFilled(ImVec2(artX, artY), ImVec2(artX + artSize, artY + artSize), Constants::Theme::ToU32(Constants::Theme::BgCard()), artRadius);
            ImVec2 center(artX + artSize * 0.5f, artY + artSize * 0.5f);
            drawList->AddCircleFilled(center, artSize * 0.32f, Constants::Theme::ToU32(Constants::Theme::BgRaised()), 36);
            drawList->AddCircleFilled(center, artSize * 0.08f, Constants::Theme::ToU32(Constants::Theme::TextMuted()), 20);
        }
        drawList->AddRect(ImVec2(artX, artY), ImVec2(artX + artSize, artY + artSize), Constants::Theme::ToU32(Constants::Theme::HairlineStrong()), artRadius, 0, 1.0f);

        std::string curTitle = Loc::Get("UI_NO_TRACK");
        std::string curArtist = Loc::Get("UI_SELECT_TRACK");
        if (!snapFilePath.empty()) {
            curTitle = snapTrack.title.empty() ? Loc::Get("UI_UNKNOWN_TITLE") : snapTrack.title;
            curArtist = snapTrack.artist + " - " + snapTrack.album;
        }

        float textStartX = artX;
        float textW = artSize;

        ImGui::SetCursorScreenPos(ImVec2(textStartX, artY + artSize + 20.0f * s));
        ImGui::BeginGroup();
        ImGui::PushFont(titleFont);
        ctx.mainRenderer->RenderMarqueeText(curTitle.c_str(), Constants::Theme::TextPrimary(), textW, 40.0f);
        ImGui::PopFont();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4.0f * s);
        ctx.mainRenderer->RenderMarqueeText(curArtist.c_str(), Constants::Theme::TextSecondary(), textW, 28.0f);

        float stableBPM = ctx.mainRenderer->m_waveformGen.GetBPM();
        if (stableBPM > 0.0f) {
            float curSpeed = ctx.decoder ? ctx.decoder->GetPlaybackSpeed() : 1.0f;
            float effectiveBPM = stableBPM * curSpeed;
            ImVec4 bpmCol = (curSpeed > 1.005f) ? Constants::Theme::WarningRed()
                : ((curSpeed < 0.995f) ? Constants::Theme::Accent() : Constants::Theme::TextMuted());
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4.0f * s);
            ImGui::PushFont(monoFont);
            ImGui::TextColored(bpmCol, "%.0f BPM", effectiveBPM);
            ImGui::PopFont();
        }
        ImGui::EndGroup();

        if (hasLyrics) {
            float lyricsX = basePos.x + leftWidth + 24.0f * s;
            float lyricsW = (std::max)(120.0f * s, screenW - leftWidth - 72.0f * s);
            float lyricsY = basePos.y + topMargin;
            float lyricsH = mainContentHeight;

            double curSec = ctx.decoder ? ctx.decoder->GetCurrentPositionInSeconds() : 0.0;
            int activeIdx = LyricsParser::GetCurrentIndex(lyricsSnap, curSec);

            const float fLineH = 44.0f * s;

            if (activeIdx != ctx.mainRenderer->m_lastActiveLyricIdxFull) {
                ctx.mainRenderer->m_lastActiveLyricIdxFull = activeIdx;
                ctx.mainRenderer->m_lyricsManualScrollOffsetFull = 0.0f;
            }

            bool isMouseInLyrics = (currentMousePos.x >= lyricsX && currentMousePos.x <= lyricsX + lyricsW &&
                currentMousePos.y >= lyricsY && currentMousePos.y <= lyricsY + lyricsH);

            if (isMouseInLyrics && ImGui::GetIO().MouseWheel != 0.0f) {
                ctx.mainRenderer->m_lyricsManualScrollOffsetFull -= ImGui::GetIO().MouseWheel * 56.0f * s;
            }

            float targetScroll = (activeIdx >= 0) ? (static_cast<float>(activeIdx) * fLineH) : 0.0f;
            targetScroll += ctx.mainRenderer->m_lyricsManualScrollOffsetFull;

            float maxScroll = (std::max)(0.0f, static_cast<float>(lyricsSnap.size()) * fLineH - lyricsH * 0.5f);
            targetScroll = (std::clamp)(targetScroll, -lyricsH * 0.5f, maxScroll);

            ctx.mainRenderer->m_smoothLyricsScrollY += (targetScroll - ctx.mainRenderer->m_smoothLyricsScrollY) * Constants::Theme::DampFactor(dt, 10.0f);

            drawList->PushClipRect(ImVec2(lyricsX, lyricsY), ImVec2(lyricsX + lyricsW, lyricsY + lyricsH), true);

            bool anyPopupOpen = ImGui::IsPopupOpen((const char*)nullptr, ImGuiPopupFlags_AnyPopupId);
            int seekTargetIdx = -1;

            for (int i = 0; i < static_cast<int>(lyricsSnap.size()); ++i) {
                float lineY = lyricsY + (lyricsH * 0.5f) - (fLineH * 0.5f) + (static_cast<float>(i) * fLineH) - ctx.mainRenderer->m_smoothLyricsScrollY;
                if (lineY < lyricsY - fLineH || lineY > lyricsY + lyricsH + fLineH) continue;

                bool isActive = (i == activeIdx);
                int dist = std::abs(i - activeIdx);
                bool isHovered = isMouseInLyrics && (currentMousePos.y >= lineY && currentMousePos.y < (lineY + fLineH));

                if (isActive) {
                    ImGui::PushFont(titleFont);
                    float maxTextW = (std::max)(60.0f * s, lyricsW - 36.0f * s);
                    float textW = ImGui::CalcTextSize(lyricsSnap[i].text.c_str()).x;
                    float fillRatio = LyricsParser::CalculateFillRatio(lyricsSnap[i], curSec);
                    float filledWidth = textW * fillRatio;
                    float scrollX = (textW > maxTextW) ? (std::clamp)(filledWidth - maxTextW * 0.5f, 0.0f, textW - maxTextW) : 0.0f;
                    float textDrawX = lyricsX + 20.0f * s - scrollX;
                    float textY = lineY + (fLineH - ImGui::GetFontSize()) * 0.5f;

                    drawList->AddRectFilled(ImVec2(lyricsX, lineY + 2.0f * s), ImVec2(lyricsX + lyricsW, lineY + fLineH - 2.0f * s), Constants::Theme::ToU32(Constants::Theme::BgCard()), 8.0f * s);
                    drawList->AddRectFilled(ImVec2(lyricsX + 6.0f * s, lineY + 10.0f * s), ImVec2(lyricsX + 8.0f * s, lineY + fLineH - 10.0f * s), Constants::Theme::ToU32(Constants::Theme::Accent()), 1.0f);

                    drawList->PushClipRect(ImVec2(lyricsX + 16.0f * s, lineY), ImVec2(lyricsX + lyricsW - 16.0f * s, lineY + fLineH), true);
                    drawList->AddText(ImVec2(textDrawX, textY), Constants::Theme::ToU32(Constants::Theme::TextMuted(), 0.80f), lyricsSnap[i].text.c_str());

                    if (filledWidth > 0.0f) {
                        drawList->PushClipRect(ImVec2(textDrawX - 1.0f, lineY), ImVec2(textDrawX + filledWidth, lineY + fLineH), true);
                        drawList->AddText(ImVec2(textDrawX, textY), Constants::Theme::ToU32(Constants::Theme::TextPrimary()), lyricsSnap[i].text.c_str());
                        drawList->PopClipRect();
                    }
                    drawList->PopClipRect();
                    ImGui::PopFont();
                }
                else {
                    ImU32 textCol;
                    float textClipRightX = lyricsX + lyricsW - 16.0f * s;
                    if (isHovered && !anyPopupOpen) {
                        drawList->AddRectFilled(ImVec2(lyricsX, lineY + 2.0f * s), ImVec2(lyricsX + lyricsW, lineY + fLineH - 2.0f * s), Constants::Theme::ToU32(Constants::Theme::BgRaised(), 0.70f), 8.0f * s);

                        char timeBuf[24];
                        int m = static_cast<int>(lyricsSnap[i].timestampSeconds) / 60;
                        int sec = static_cast<int>(lyricsSnap[i].timestampSeconds) % 60;
                        snprintf(timeBuf, sizeof(timeBuf), "%02d:%02d", m, sec);

                        ImGui::PushFont(monoFont);
                        float timeBufW = ImGui::CalcTextSize(timeBuf).x;
                        drawList->AddText(ImVec2(lyricsX + lyricsW - timeBufW - 16.0f * s, lineY + (fLineH - ImGui::GetFontSize()) * 0.5f), Constants::Theme::ToU32(Constants::Theme::Accent()), timeBuf);
                        ImGui::PopFont();
                        textClipRightX = lyricsX + lyricsW - timeBufW - 28.0f * s;

                        textCol = Constants::Theme::ToU32(Constants::Theme::TextPrimary(), 0.92f);

                        if (ImGui::IsMouseClicked(0)) {
                            seekTargetIdx = i;
                        }
                    }
                    else if (dist == 1) {
                        textCol = Constants::Theme::ToU32(Constants::Theme::TextSecondary(), 0.72f);
                    }
                    else if (dist == 2) {
                        textCol = Constants::Theme::ToU32(Constants::Theme::TextMuted(), 0.45f);
                    }
                    else {
                        textCol = Constants::Theme::ToU32(Constants::Theme::TextMuted(), 0.22f);
                    }

                    drawList->PushClipRect(ImVec2(lyricsX + 16.0f * s, lineY), ImVec2((std::max)(lyricsX + 16.0f * s, textClipRightX), lineY + fLineH), true);
                    drawList->AddText(ImVec2(lyricsX + 20.0f * s, lineY + (fLineH - ImGui::GetTextLineHeight()) * 0.5f), textCol, lyricsSnap[i].text.c_str());
                    drawList->PopClipRect();
                }
            }

            drawList->PopClipRect();

            if (seekTargetIdx >= 0 && seekTargetIdx < static_cast<int>(lyricsSnap.size())) {
                ctx.decoder->Seek(lyricsSnap[seekTargetIdx].timestampSeconds);
            }

            const ImU32 bgFadeTop = Constants::Theme::ToU32(Constants::Theme::BgDeepest(), 1.0f);
            const ImU32 bgFadeBot = Constants::Theme::ToU32(Constants::Theme::BgDeepest(), 0.0f);
            const float fadeH = 56.0f * s;

            drawList->AddRectFilledMultiColor(ImVec2(lyricsX, lyricsY), ImVec2(lyricsX + lyricsW, lyricsY + fadeH), bgFadeTop, bgFadeTop, bgFadeBot, bgFadeBot);
            drawList->AddRectFilledMultiColor(ImVec2(lyricsX, lyricsY + lyricsH - fadeH), ImVec2(lyricsX + lyricsW, lyricsY + lyricsH), bgFadeBot, bgFadeBot, bgFadeTop, bgFadeTop);
        }

        if (ctx.mainRenderer->m_fullscreenControlsAlpha > 0.02f) {
            float alpha = (std::clamp)(ctx.mainRenderer->m_fullscreenControlsAlpha, 0.0f, 1.0f);

            ImGui::SetCursorScreenPos(ImVec2(basePos.x + screenW - 56.0f * s, basePos.y + 20.0f * s));
            ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::ToU32(Constants::Theme::BgRaised(), 0.85f * alpha));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::ToU32(Constants::Theme::BgHover(), alpha));
            ImGui::PushStyleColor(ImGuiCol_Border, Constants::Theme::ToU32(Constants::Theme::Hairline(), alpha));
            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::ToU32(Constants::Theme::TextSecondary(), alpha));
            if (ImGui::Button(ICON_FA_COMPRESS "##ExitFullscreenTop", ImVec2(36.0f * s, 32.0f * s))) {
                ctx.mainRenderer->SwitchFromFullscreenMode(ctx.hwnd);
            }
            ImGui::PopStyleColor(4);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Loc::Get("UI_TT_EXIT_FULLSCREEN"));

            float barY = basePos.y + screenH - 104.0f * s;
            drawList->AddRectFilledMultiColor(
                ImVec2(basePos.x, barY - 24.0f * s),
                ImVec2(basePos.x + screenW, basePos.y + screenH),
                Constants::Theme::ToU32(Constants::Theme::BgDeepest(), 0.0f),
                Constants::Theme::ToU32(Constants::Theme::BgDeepest(), 0.0f),
                Constants::Theme::ToU32(Constants::Theme::BgDeepest(), 0.96f * alpha),
                Constants::Theme::ToU32(Constants::Theme::BgDeepest(), 0.96f * alpha));

            static bool s_isDraggingFull = false;
            static float s_dragProgressFull = 0.0f;

            float progress = 0.0f;
            if (s_isDraggingFull) {
                progress = s_dragProgressFull;
                currentPos = s_dragProgressFull * duration;
            }
            else {
                progress = static_cast<float>(!isFullLive && duration > 0.0 ? currentPos / duration : 0.0);
            }
            progress = (std::clamp)(progress, 0.0f, 1.0f);

            float seekPadX = 64.0f * s;
            float seekWidth = (std::max)(120.0f * s, screenW - seekPadX * 2.0f);
            float seekH = 4.0f * s;
            ImVec2 seekPos = ImVec2(basePos.x + seekPadX, barY);

            drawList->AddRectFilled(seekPos, ImVec2(seekPos.x + seekWidth, seekPos.y + seekH), Constants::Theme::ToU32(Constants::Theme::BgRaised(), alpha), 2.0f * s);

            if (isFullLive) {
                float curTime = static_cast<float>(ImGui::GetTime());
                int liveBars = 64;
                float segW = seekWidth / static_cast<float>(liveBars);
                for (int i = 0; i < liveBars; ++i) {
                    float waveAlpha = (0.25f + 0.55f * (0.5f + 0.5f * std::sin(curTime * 2.4f + i * 0.24f))) * alpha;
                    drawList->AddRectFilled(ImVec2(seekPos.x + i * segW + 1.0f, seekPos.y), ImVec2(seekPos.x + (i + 1) * segW - 1.0f, seekPos.y + seekH), Constants::Theme::ToU32(Constants::Theme::Accent(), waveAlpha), 1.0f);
                }
                ImGui::SetCursorScreenPos(ImVec2(seekPos.x, seekPos.y - 6.0f * s));
                ImGui::Dummy(ImVec2(seekWidth, 16.0f * s));
            }
            else {
                if (progress > 0.0f) {
                    float cutX = seekPos.x + seekWidth * progress;
                    drawList->AddRectFilled(seekPos, ImVec2(cutX, seekPos.y + seekH), Constants::Theme::ToU32(Constants::Theme::Accent(), alpha), 2.0f * s);
                    drawList->AddRectFilled(ImVec2(cutX - 1.0f, seekPos.y - 4.0f * s), ImVec2(cutX + 1.0f, seekPos.y + seekH + 4.0f * s), Constants::Theme::ToU32(Constants::Theme::TextPrimary(), alpha), 1.0f);
                }

                ImGui::SetCursorScreenPos(ImVec2(seekPos.x, seekPos.y - 6.0f * s));
                ImGui::InvisibleButton("##FullscreenSeekInteract", ImVec2(seekWidth, 16.0f * s));
                if (ImGui::IsItemActive()) {
                    s_isDraggingFull = true;
                    ImVec2 mPos = ImGui::GetIO().MousePos;
                    s_dragProgressFull = (mPos.x - seekPos.x) / seekWidth;
                    s_dragProgressFull = (std::clamp)(s_dragProgressFull, 0.0f, 1.0f);
                }
                if (ImGui::IsItemDeactivated()) {
                    s_isDraggingFull = false;
                    if (duration > 0.0) {
                        if (ctx.engine) ctx.engine->CancelCrossfade();
                        ctx.mainRenderer->m_crossfadeTriggered = false;
                        ctx.decoder->Seek(static_cast<double>(s_dragProgressFull * duration));
                    }
                }
            }

            float ctrlCenterY = barY + 24.0f * s;
            float ctrlCenterX = basePos.x + screenW * 0.5f;
            float btnH = 36.0f * s;
            float gap = 8.0f * s;
            float wShuf = 36.0f * s, wPrev = 36.0f * s, wSkip = 44.0f * s, wPlay = 52.0f * s, wMode = 44.0f * s;
            float totalCtrlW = wShuf + wPrev + wSkip + wPlay + wSkip + wPrev + wMode + 6.0f * gap;

            ImGui::SetCursorScreenPos(ImVec2(ctrlCenterX - totalCtrlW * 0.5f, ctrlCenterY));
            ImGui::BeginGroup();
            ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::ToU32(Constants::Theme::BgRaised(), 0.90f * alpha));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::ToU32(Constants::Theme::BgHover(), alpha));
            ImGui::PushStyleColor(ImGuiCol_Border, Constants::Theme::ToU32(Constants::Theme::Hairline(), alpha));
            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::ToU32(Constants::Theme::TextPrimary(), alpha));

            bool isShuffle = (ctx.mainRenderer->m_playMode == PlayMode::Shuffle);

            ImGui::BeginDisabled(isFullLive);
            if (isShuffle) {
                ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::ToU32(Constants::Theme::Accent(), alpha));
                ImGui::PushStyleColor(ImGuiCol_Border, Constants::Theme::ToU32(Constants::Theme::AccentSoft(0.55f), alpha));
            }
            else {
                ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::ToU32(Constants::Theme::TextMuted(), alpha));
            }
            if (ImGui::Button(ICON_FA_SHUFFLE "##FShuffle", ImVec2(wShuf, btnH))) {
                ctx.mainRenderer->m_playMode = isShuffle ? PlayMode::RepeatAll : PlayMode::Shuffle;
            }
            ImGui::PopStyleColor(isShuffle ? 2 : 1);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(Loc::Get("UI_TT_SHUFFLE_STATE"), isShuffle ? Loc::Get("UI_ON") : Loc::Get("UI_OFF"));

            ImGui::SameLine(0, gap);

            if (ImGui::Button(ICON_FA_BACKWARD_STEP "##FPrev", ImVec2(wPrev, btnH))) {
                ctx.mainRenderer->PlayPrevious(ctx.engine, ctx.decoder, ctx.device);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Loc::Get("UI_PREV_TRACK"));

            ImGui::SameLine(0, gap);

            ImGui::PushFont(monoFont);
            if (ImGui::Button("-10s##FRev10", ImVec2(wSkip, btnH))) {
                double cPos = ctx.decoder->GetCurrentPositionInSeconds();
                ctx.decoder->Seek((std::max)(0.0, cPos - 10.0));
            }
            ImGui::PopFont();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Loc::Get("UI_TT_REWIND_10S"));
            ImGui::EndDisabled();

            ImGui::SameLine(0, gap);

            bool isPlaying = (ctx.engine->GetState() == EngineState::Playing);
            std::string fullPlayBtn = std::string(isPlaying ? ICON_FA_PAUSE : ICON_FA_PLAY) + "##FullPlayPause";
            ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::ToU32(Constants::Theme::Accent(), alpha));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::ToU32(Constants::Theme::AccentHover(), alpha));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, Constants::Theme::ToU32(Constants::Theme::AccentActive(), alpha));
            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::ToU32(Constants::Theme::TextOnAccent(), alpha));
            ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(0, 0, 0, 0));
            if (ImGui::Button(fullPlayBtn.c_str(), ImVec2(wPlay, btnH))) {
                ctx.mainRenderer->TogglePlayPause(ctx.engine, ctx.decoder, ctx.device);
            }
            ImGui::PopStyleColor(5);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", isPlaying ? Loc::Get("UI_PAUSE") : Loc::Get("UI_PLAY"));

            ImGui::SameLine(0, gap);

            ImGui::BeginDisabled(isFullLive);
            ImGui::PushFont(monoFont);
            if (ImGui::Button("+30s##FFwd30", ImVec2(wSkip, btnH))) {
                double cPos = ctx.decoder->GetCurrentPositionInSeconds();
                double dur = ctx.decoder->GetDurationInSeconds();
                if (dur > 0.0) {
                    ctx.decoder->Seek((std::min)(dur, cPos + 30.0));
                }
            }
            ImGui::PopFont();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Loc::Get("UI_TT_SKIP_30S"));

            ImGui::SameLine(0, gap);

            if (ImGui::Button(ICON_FA_FORWARD_STEP "##FNext", ImVec2(wPrev, btnH))) {
                ctx.mainRenderer->PlayNext(ctx.engine, ctx.decoder, ctx.device);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Loc::Get("UI_NEXT_TRACK"));

            ImGui::SameLine(0, gap);

            const char* modeIcon = ICON_FA_REPEAT;
            const char* modeTooltip = Loc::Get("UI_MODE_REPEAT_ALL");
            if (ctx.mainRenderer->m_playMode == PlayMode::Sequential) { modeIcon = ICON_FA_REPEAT; modeTooltip = Loc::Get("UI_MODE_SEQ"); }
            else if (ctx.mainRenderer->m_playMode == PlayMode::RepeatAll) { modeIcon = ICON_FA_REPEAT; modeTooltip = Loc::Get("UI_MODE_REPEAT_ALL"); }
            else if (ctx.mainRenderer->m_playMode == PlayMode::RepeatOne) { modeIcon = ICON_FA_REPEAT " 1"; modeTooltip = Loc::Get("UI_MODE_REPEAT_ONE"); }
            else if (ctx.mainRenderer->m_playMode == PlayMode::Shuffle) { modeIcon = ICON_FA_SHUFFLE; modeTooltip = Loc::Get("UI_MODE_SHUFFLE"); }

            std::string fullModeBtn = std::string(modeIcon) + "##FullPlayMode";
            bool isModeHL = (ctx.mainRenderer->m_playMode != PlayMode::Sequential);
            if (isModeHL) {
                ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::ToU32(Constants::Theme::Accent(), alpha));
                ImGui::PushStyleColor(ImGuiCol_Border, Constants::Theme::ToU32(Constants::Theme::AccentSoft(0.55f), alpha));
            }
            else {
                ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::ToU32(Constants::Theme::TextMuted(), alpha));
            }
            if (ImGui::Button(fullModeBtn.c_str(), ImVec2(wMode, btnH))) {
                if (ctx.mainRenderer->m_playMode == PlayMode::RepeatAll) ctx.mainRenderer->m_playMode = PlayMode::RepeatOne;
                else if (ctx.mainRenderer->m_playMode == PlayMode::RepeatOne) ctx.mainRenderer->m_playMode = PlayMode::Sequential;
                else ctx.mainRenderer->m_playMode = PlayMode::RepeatAll;
            }
            ImGui::PopStyleColor(isModeHL ? 2 : 1);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(Loc::Get("UI_TT_MODE_STATE"), modeTooltip);
            ImGui::EndDisabled();
            ImGui::PopStyleColor(4);
            ImGui::EndGroup();

            ImGui::SetCursorScreenPos(ImVec2(basePos.x + seekPadX, ctrlCenterY + (btnH - ImGui::GetTextLineHeight()) * 0.5f));
            if (isFullLive) {
                ImVec2 dotPos = ImGui::GetCursorScreenPos();
                drawList->AddCircleFilled(ImVec2(dotPos.x + 4.0f * s, dotPos.y + ImGui::GetTextLineHeight() * 0.5f), 3.5f * s, Constants::Theme::ToU32(Constants::Theme::WarningRed(), alpha), 12);
                ImGui::Dummy(ImVec2(12.0f * s, ImGui::GetTextLineHeight()));
                ImGui::SameLine(0, 4.0f * s);
                ImGui::PushFont(monoFont);
                ImGui::TextColored(ImVec4(Constants::Theme::TextPrimary().x, Constants::Theme::TextPrimary().y, Constants::Theme::TextPrimary().z, alpha), "LIVE");
                ImGui::PopFont();

                ImGui::SameLine(0, 8.0f * s);
                ImGui::TextColored(ImVec4(Constants::Theme::TextMuted().x, Constants::Theme::TextMuted().y, Constants::Theme::TextMuted().z, alpha), "%s", Loc::Get("UI_ONLINE_RADIO_TAG"));
            }
            else {
                std::string timeStr = CommonUtils::FormatTime(currentPos) + " / " + CommonUtils::FormatTime(duration);
                ImGui::PushFont(monoFont);
                ImGui::TextColored(ImVec4(Constants::Theme::TextSecondary().x, Constants::Theme::TextSecondary().y, Constants::Theme::TextSecondary().z, alpha), "%s", timeStr.c_str());
                ImGui::PopFont();
            }

            float currentVol = ctx.engine->GetMasterVolume();
            float volPct = currentVol * 100.0f;
            float fSliderW = (screenW < 1000.0f * s) ? 84.0f * s : 120.0f * s;
            float fRightGroupW = 24.0f * s + 8.0f * s + fSliderW;
            float fRightX = (std::max)(ctrlCenterX + totalCtrlW * 0.5f + 16.0f * s, basePos.x + screenW - fRightGroupW - seekPadX);

            float volScreenCenterY = ctrlCenterY + btnH * 0.5f;
            ImVec4 volIconCol = (volPct > 100.0f) ? Constants::Theme::HighlightYellow() : Constants::Theme::TextSecondary();
            ImGui::SetCursorScreenPos(ImVec2(fRightX, volScreenCenterY - ImGui::GetTextLineHeight() * 0.5f));
            ImGui::TextColored(ImVec4(volIconCol.x, volIconCol.y, volIconCol.z, alpha), "%s", currentVol <= 0.001f ? ICON_FA_VOLUME_XMARK : ICON_FA_VOLUME_HIGH);

            ImGui::PushFont(monoFont);
            float fSliderH = ImGui::GetFrameHeight();
            ImGui::SetCursorScreenPos(ImVec2(fRightX + 24.0f * s + 8.0f * s, volScreenCenterY - fSliderH * 0.5f));
            ImGui::SetNextItemWidth(fSliderW);
            float maxVolF = ctx.mainRenderer->m_volumeBoostEnabled ? 200.0f : 100.0f;

            ImGui::PushStyleColor(ImGuiCol_FrameBg, Constants::Theme::ToU32(Constants::Theme::BgRaised(), 0.90f * alpha));
            ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, Constants::Theme::ToU32(Constants::Theme::BgHover(), alpha));
            ImGui::PushStyleColor(ImGuiCol_FrameBgActive, Constants::Theme::ToU32(Constants::Theme::BgHover(), alpha));
            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::ToU32(Constants::Theme::TextPrimary(), alpha));

            if (volPct > 100.0f) {
                ImGui::PushStyleColor(ImGuiCol_SliderGrab, Constants::Theme::ToU32(Constants::Theme::HighlightYellow(), alpha));
                ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, Constants::Theme::ToU32(Constants::Theme::HighlightYellow(), alpha));
            }
            else {
                ImGui::PushStyleColor(ImGuiCol_SliderGrab, Constants::Theme::ToU32(Constants::Theme::Accent(), alpha));
                ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, Constants::Theme::ToU32(Constants::Theme::AccentHover(), alpha));
            }

            if (ImGui::SliderFloat("##FVolume", &volPct, 0.0f, maxVolF, "%.0f%%")) {
                ctx.engine->SetMasterVolume(volPct / 100.0f);
            }

            ImGui::PopStyleColor(6);
            ImGui::PopFont();
        }

        if (ImGui::IsKeyPressed(ImGuiKey_Space) && !ImGui::IsAnyItemActive()) {
            ctx.mainRenderer->TogglePlayPause(ctx.engine, ctx.decoder, ctx.device);
        }

        ImGui::End();
    }
}