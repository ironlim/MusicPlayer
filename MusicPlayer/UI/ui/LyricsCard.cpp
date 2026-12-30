#include "LyricsCard.h"
#include "../UIRenderer.h"
#include "../DesktopLyrics.h"
#include "../../Core/LocalizationManager.h"
#include "../../Utils/LyricsParser.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <cmath>
#include <algorithm>

namespace {
    static inline void LockPopupNoMove() {
        if (ImGuiWindow* win = ImGui::GetCurrentWindow()) {
            win->Flags |= ImGuiWindowFlags_NoMove;
        }
    }
}

namespace Audio {

    void LyricsCard::Render(const UIContext& ctx, ImVec2 size) {
        if (!ctx.mainRenderer->m_showLyrics) return;

        const float s = ctx.mainRenderer->GetDpiScale();
        ImGui::BeginChild("LyricsCard", size, true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

        std::string snapFilePath;
        TrackMetadata snapTrack;
        ctx.mainRenderer->GetCurrentTrackSnapshot(snapFilePath, snapTrack);
        auto lyricsSnap = ctx.mainRenderer->GetCurrentLyrics();

        double curSec = ctx.decoder->GetCurrentPositionInSeconds();
        int activeIdx = LyricsParser::GetCurrentIndex(lyricsSnap, curSec);

        bool isNet = (!snapFilePath.empty() && (snapFilePath.rfind("http://", 0) == 0 || snapFilePath.rfind("https://", 0) == 0 || snapFilePath.rfind("rtsp://", 0) == 0 || snapFilePath.rfind("rtmp://", 0) == 0));
        bool isLiveStream = isNet && (snapTrack.durationSeconds <= 0 || snapTrack.album == Constants::ALBUM_WEB_STREAM || snapTrack.album == Constants::ALBUM_INTERNET_STREAM);

        ImDrawList* drawList = ImGui::GetWindowDrawList();
        ImVec2 cardPos = ImGui::GetCursorScreenPos();
        float cardWidth = ImGui::GetContentRegionAvail().x;
        float cardHeight = ImGui::GetContentRegionAvail().y;
        ImFont* monoFont = Constants::GetUiFonts().SafeMono();

        if (isLiveStream) {
            const char* liveLyricText = Loc::Get("UI_LYRICS_LIVE");
            float textW = ImGui::CalcTextSize(liveLyricText).x;
            ImVec2 centerTextPos = ImVec2(cardPos.x + (cardWidth - textW) * 0.5f, cardPos.y + (cardHeight - ImGui::GetTextLineHeight()) * 0.5f);
            drawList->AddText(centerTextPos, Constants::Theme::ToU32(Constants::Theme::TextMuted()), liveLyricText);
        }
        else if (lyricsSnap.empty()) {
            const char* noLyricText = Loc::Get("UI_LYRICS_NONE");
            float textW = ImGui::CalcTextSize(noLyricText).x;
            ImVec2 centerTextPos = ImVec2(cardPos.x + (cardWidth - textW) * 0.5f, cardPos.y + (cardHeight - ImGui::GetTextLineHeight()) * 0.5f);
            drawList->AddText(centerTextPos, Constants::Theme::ToU32(Constants::Theme::TextMuted()), noLyricText);
        }
        else {
            const float lineHeight = 32.0f * s;
            float dt = ImGui::GetIO().DeltaTime;

            ImVec2 mousePos = ImGui::GetMousePos();
            bool isMouseInCard = (mousePos.x >= cardPos.x && mousePos.x <= cardPos.x + cardWidth &&
                mousePos.y >= cardPos.y && mousePos.y <= cardPos.y + cardHeight);

            if (activeIdx != ctx.mainRenderer->m_lastActiveLyricIdx) {
                ctx.mainRenderer->m_lastActiveLyricIdx = activeIdx;
                ctx.mainRenderer->m_lyricsManualScrollOffset = 0.0f;
            }

            if (isMouseInCard && ImGui::GetIO().MouseWheel != 0.0f) {
                ctx.mainRenderer->m_lyricsManualScrollOffset -= ImGui::GetIO().MouseWheel * 40.0f * s;
            }

            float targetScroll = (activeIdx >= 0) ? (static_cast<float>(activeIdx) * lineHeight) : 0.0f;
            targetScroll += ctx.mainRenderer->m_lyricsManualScrollOffset;

            float maxScroll = (std::max)(0.0f, static_cast<float>(lyricsSnap.size()) * lineHeight - cardHeight * 0.5f);
            targetScroll = (std::clamp)(targetScroll, -cardHeight * 0.5f, maxScroll);

            float lerpFactor = Constants::Theme::DampFactor(dt, 10.0f);
            ctx.mainRenderer->m_smoothLyricsScrollY += (targetScroll - ctx.mainRenderer->m_smoothLyricsScrollY) * lerpFactor;

            bool anyPopupOpen = ImGui::IsPopupOpen((const char*)nullptr, ImGuiPopupFlags_AnyPopupId);
            int seekTargetIdx = -1;
            const float innerPadX = 16.0f * s;
            const float innerMaxW = (std::max)(40.0f * s, cardWidth - innerPadX * 2.0f);

            drawList->PushClipRect(ImVec2(cardPos.x + 4.0f * s, cardPos.y), ImVec2(cardPos.x + cardWidth - 4.0f * s, cardPos.y + cardHeight), true);

            for (int i = 0; i < static_cast<int>(lyricsSnap.size()); ++i) {
                float lineY = cardPos.y + (cardHeight * 0.5f) - (lineHeight * 0.5f) + (static_cast<float>(i) * lineHeight) - ctx.mainRenderer->m_smoothLyricsScrollY;

                if (lineY < (cardPos.y - lineHeight) || lineY >(cardPos.y + cardHeight + lineHeight)) {
                    continue;
                }

                int dist = std::abs(i - activeIdx);
                bool isActive = (i == activeIdx);

                float textW = ImGui::CalcTextSize(lyricsSnap[i].text.c_str()).x;
                float textY = lineY + (lineHeight - ImGui::GetTextLineHeight()) * 0.5f;
                bool isHovered = isMouseInCard && (mousePos.y >= lineY && mousePos.y < (lineY + lineHeight));

                float fillRatio = isActive ? LyricsParser::CalculateFillRatio(lyricsSnap[i], curSec) : 0.0f;
                float filledWidth = textW * fillRatio;

                float textX = cardPos.x + (cardWidth - textW) * 0.5f;
                if (textW > innerMaxW) {
                    if (isActive) {
                        float scrollX = (std::clamp)(filledWidth - innerMaxW * 0.5f, 0.0f, textW - innerMaxW);
                        textX = cardPos.x + innerPadX - scrollX;
                    }
                    else {
                        textX = cardPos.x + innerPadX;
                    }
                }

                if (isActive) {
                    ImVec2 rowMin(cardPos.x + 8.0f * s, lineY + 2.0f * s);
                    ImVec2 rowMax(cardPos.x + cardWidth - 8.0f * s, lineY + lineHeight - 2.0f * s);
                    drawList->AddRectFilled(rowMin, rowMax, Constants::Theme::ToU32(Constants::Theme::BgRaised(), 0.72f), 6.0f * s);
                    drawList->AddRectFilled(ImVec2(rowMin.x + 4.0f * s, rowMin.y + 6.0f * s), ImVec2(rowMin.x + 6.0f * s, rowMax.y - 6.0f * s), Constants::Theme::ToU32(Constants::Theme::Accent()), 1.0f);
                }
                else if (isHovered && !anyPopupOpen) {
                    drawList->AddRectFilled(ImVec2(cardPos.x + 8.0f * s, lineY + 2.0f * s), ImVec2(cardPos.x + cardWidth - 8.0f * s, lineY + lineHeight - 2.0f * s), Constants::Theme::ToU32(Constants::Theme::BgHover(), 0.55f), 6.0f * s);

                    char timeBuf[24];
                    int m = static_cast<int>(lyricsSnap[i].timestampSeconds) / 60;
                    int sec = static_cast<int>(lyricsSnap[i].timestampSeconds) % 60;
                    snprintf(timeBuf, sizeof(timeBuf), "%02d:%02d", m, sec);
                    ImGui::PushFont(monoFont);
                    float timeY = lineY + (lineHeight - ImGui::GetFontSize()) * 0.5f;
                    drawList->AddText(ImVec2(cardPos.x + 16.0f * s, timeY), Constants::Theme::ToU32(Constants::Theme::Accent()), timeBuf);
                    float timeBadgeEnd = cardPos.x + 24.0f * s + ImGui::CalcTextSize(timeBuf).x;
                    ImGui::PopFont();
                    if (textX < timeBadgeEnd) textX = timeBadgeEnd;

                    if (ImGui::IsMouseClicked(0)) {
                        seekTargetIdx = i;
                    }
                }

                drawList->PushClipRect(ImVec2(cardPos.x + innerPadX, lineY), ImVec2(cardPos.x + cardWidth - innerPadX, lineY + lineHeight), true);

                if (isActive) {
                    drawList->AddText(ImVec2(textX, textY), Constants::Theme::ToU32(Constants::Theme::TextMuted(), 0.85f), lyricsSnap[i].text.c_str());

                    if (filledWidth > 0.0f) {
                        drawList->PushClipRect(ImVec2(textX - 1.0f, lineY), ImVec2(textX + filledWidth, lineY + lineHeight), true);
                        drawList->AddText(ImVec2(textX, textY), Constants::Theme::ToU32(Constants::Theme::TextPrimary()), lyricsSnap[i].text.c_str());
                        drawList->PopClipRect();
                    }
                }
                else {
                    ImU32 textCol;
                    if (isHovered && !anyPopupOpen) {
                        textCol = Constants::Theme::ToU32(Constants::Theme::TextPrimary(), 0.92f);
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

                    drawList->AddText(ImVec2(textX, textY), textCol, lyricsSnap[i].text.c_str());
                }

                drawList->PopClipRect();
            }

            drawList->PopClipRect();

            if (seekTargetIdx >= 0 && seekTargetIdx < static_cast<int>(lyricsSnap.size())) {
                ctx.decoder->Seek(lyricsSnap[seekTargetIdx].timestampSeconds);
            }

            const ImU32 fadeSolid = Constants::Theme::ToU32(Constants::Theme::BgCard(), 1.0f);
            const ImU32 fadeClear = Constants::Theme::ToU32(Constants::Theme::BgCard(), 0.0f);
            const float fadeH = (std::min)(28.0f * s, cardHeight * 0.28f);

            drawList->AddRectFilledMultiColor(
                cardPos,
                ImVec2(cardPos.x + cardWidth, cardPos.y + fadeH),
                fadeSolid, fadeSolid, fadeClear, fadeClear
            );

            drawList->AddRectFilledMultiColor(
                ImVec2(cardPos.x, cardPos.y + cardHeight - fadeH),
                ImVec2(cardPos.x + cardWidth, cardPos.y + cardHeight),
                fadeClear, fadeClear, fadeSolid, fadeSolid
            );
        }

        ImGui::SetCursorScreenPos(cardPos);
        ImGui::InvisibleButton("##LyricsInteractHitbox", ImVec2(cardWidth, cardHeight));

        if (ImGui::BeginPopupContextItem("LyricsSettingsMenu", ImGuiPopupFlags_MouseButtonRight)) {
            LockPopupNoMove();
            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_LYRICS_SETTINGS_TITLE"));
            ImGui::Separator();

            if (ImGui::Checkbox(Loc::Get("UI_LYRICS_ENABLE_DESKTOP"), &ctx.mainRenderer->m_showDesktopLyrics)) {
                DesktopLyrics::Instance().SetVisible(ctx.mainRenderer->m_showDesktopLyrics);
            }

            if (ctx.mainRenderer->m_showDesktopLyrics) {
                ImGui::Spacing();
                ImGui::Indent(15.0f);

                bool configChanged = false;

                float bgPct = ctx.mainRenderer->m_desktopLyricsBgAlpha * 100.0f;
                ImGui::SetNextItemWidth(140.0f);
                if (ImGui::SliderFloat(Loc::Get("UI_LYRICS_BG_OPACITY"), &bgPct, 0.0f, 100.0f, "%.0f%%")) {
                    ctx.mainRenderer->m_desktopLyricsBgAlpha = bgPct / 100.0f;
                    configChanged = true;
                }

                ImGui::SetNextItemWidth(140.0f);
                if (ImGui::SliderInt(Loc::Get("UI_LYRICS_FONT_SIZE"), &ctx.mainRenderer->m_desktopLyricsFontSize, 20, 36, "%d px")) {
                    configChanged = true;
                }

                const char* dlThemes[] = { Loc::Get("UI_LYRICS_THEME_0"), Loc::Get("UI_LYRICS_THEME_1"), Loc::Get("UI_LYRICS_THEME_2"), Loc::Get("UI_LYRICS_THEME_3"), Loc::Get("UI_LYRICS_THEME_4") };
                ImGui::SetNextItemWidth(140.0f);
                if (ImGui::Combo(Loc::Get("UI_LYRICS_COLOR"), &ctx.mainRenderer->m_desktopLyricsColorTheme, dlThemes, IM_ARRAYSIZE(dlThemes))) {
                    configChanged = true;
                }

                if (ImGui::Checkbox(Loc::Get("UI_LYRICS_SHOW_NEXT"), &ctx.mainRenderer->m_desktopLyricsShowNext)) {
                    configChanged = true;
                }

                if (ImGui::Checkbox(Loc::Get("UI_LYRICS_LOCK"), &ctx.mainRenderer->m_desktopLyricsClickThrough)) {
                    configChanged = true;
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s", Loc::Get("UI_TT_LYRICS_LOCK"));
                }

                if (ImGui::Checkbox(Loc::Get("UI_LYRICS_HIDE_FS"), &ctx.mainRenderer->m_desktopLyricsHideOnFullscreen)) {
                    configChanged = true;
                }

                if (configChanged) {
                    DesktopLyrics::Instance().SetVisualConfig(
                        ctx.mainRenderer->m_desktopLyricsBgAlpha,
                        ctx.mainRenderer->m_desktopLyricsFontSize,
                        ctx.mainRenderer->m_desktopLyricsColorTheme,
                        ctx.mainRenderer->m_showDesktopLyrics ? ctx.mainRenderer->m_desktopLyricsShowNext : false,
                        ctx.mainRenderer->m_desktopLyricsClickThrough
                    );
                }

                ImGui::Unindent(15.0f);
            }

            ImGui::EndPopup();
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", Loc::Get("UI_TT_LYRICS_ACTION"));
        }

        ImGui::EndChild();
    }
}