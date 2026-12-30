#include "PlayerCard.h"
#include "../UIRenderer.h"
#include "../../Core/LocalizationManager.h"
#include "../../Core/AppConstants.h"
#include "../../Utils/CommonUtils.h"
#include "../../Utils/AlbumArtLoader.h"
#include "../../Utils/MetadataReader.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <cmath>

namespace {
    static inline void LockPopupNoMove() {
        if (ImGuiWindow* win = ImGui::GetCurrentWindow()) {
            win->Flags |= ImGuiWindowFlags_NoMove;
        }
    }
}

namespace Audio {

    void PlayerCard::RenderWaveformSeeker(const UIContext& ctx) {
        auto formatTime = CommonUtils::FormatTime;
        const float sWave = ctx.mainRenderer->GetDpiScale();
        ImFont* monoFont = Constants::GetUiFonts().SafeMono();

        std::string curFilePath;
        TrackMetadata curTrack;
        ctx.mainRenderer->GetCurrentTrackSnapshot(curFilePath, curTrack);

        double currentPos = ctx.decoder->GetCurrentPositionInSeconds();
        double duration = ctx.decoder->GetDurationInSeconds();
        if (duration <= 0.0 && curTrack.durationSeconds > 0) {
            duration = static_cast<double>(curTrack.durationSeconds);
        }

        bool isNet = (!curFilePath.empty() && curFilePath.rfind("http", 0) == 0);
        bool isLive = isNet && (curTrack.durationSeconds <= 0 || curTrack.album == Constants::ALBUM_WEB_STREAM || curTrack.album == Constants::ALBUM_INTERNET_STREAM);

        static bool s_isDraggingNormal = false;
        static float s_dragProgressNormal = 0.0f;

        float progress = 0.0f;
        if (s_isDraggingNormal) {
            progress = s_dragProgressNormal;
            currentPos = s_dragProgressNormal * duration;
        }
        else {
            progress = static_cast<float>(!isLive && duration > 0.0 ? currentPos / duration : 0.0);
        }
        progress = (std::clamp)(progress, 0.0f, 1.0f);

        ImGui::PushFont(monoFont);
        std::string totalStr = "/ " + formatTime(duration);
        std::string sampleTimeStr = (duration >= 3600.0) ? "0:00:00" : "00:00";
        float timeInputW = (std::max)(64.0f * sWave, ImGui::CalcTextSize(sampleTimeStr.c_str()).x + ImGui::GetStyle().FramePadding.x * 2.0f + 4.0f * sWave);
        float liveTagW = ImGui::CalcTextSize("LIVE").x;
        float totalTextW = ImGui::CalcTextSize(totalStr.c_str()).x;
        ImGui::PopFont();

        float rightAreaW = 0.0f;
        if (isLive) {
            rightAreaW = 12.0f * sWave + 10.0f * sWave + liveTagW + 8.0f * sWave + ImGui::CalcTextSize(Loc::Get("UI_ONLINE_RADIO_TAG")).x + 4.0f * sWave;
        }
        else {
            rightAreaW = 12.0f * sWave + timeInputW + 8.0f * sWave + totalTextW + 4.0f * sWave;
        }

        ImDrawList* drawList = ImGui::GetWindowDrawList();
        ImVec2 canvasPos = ImGui::GetCursorScreenPos();
        float canvasWidth = (std::max)(80.0f * sWave, ImGui::GetContentRegionAvail().x - rightAreaW);
        float canvasHeight = 28.0f * sWave;

        const ImU32 trackBgU32 = Constants::Theme::ToU32(Constants::Theme::BgRaised());
        const ImU32 unplayedBarU32 = IM_COL32(62, 62, 68, 255);
        const ImU32 accentU32 = Constants::Theme::ToU32(Constants::Theme::Accent());
        const ImU32 playheadU32 = Constants::Theme::ToU32(Constants::Theme::TextPrimary());

        if (isLive) {
            float curTime = static_cast<float>(ImGui::GetTime());
            bool isBuffering = ctx.mainRenderer->m_isStreamBuffering.load(std::memory_order_relaxed);

            drawList->AddRectFilled(canvasPos, ImVec2(canvasPos.x + canvasWidth, canvasPos.y + canvasHeight), Constants::Theme::ToU32(Constants::Theme::BgDeepest()), 4.0f * sWave);
            drawList->AddRect(canvasPos, ImVec2(canvasPos.x + canvasWidth, canvasPos.y + canvasHeight), Constants::Theme::ToU32(Constants::Theme::Hairline()), 4.0f * sWave, 0, 1.0f);

            if (isBuffering) {
                float barW = (std::min)(96.0f * sWave, canvasWidth * 0.35f);
                float scanX = canvasPos.x + fmodf(curTime * 220.0f * sWave, canvasWidth + barW) - barW;
                drawList->PushClipRect(canvasPos, ImVec2(canvasPos.x + canvasWidth, canvasPos.y + canvasHeight), true);
                drawList->AddRectFilled(ImVec2(scanX, canvasPos.y), ImVec2(scanX + barW, canvasPos.y + canvasHeight), Constants::Theme::ToU32(Constants::Theme::AccentSoft(0.22f)), 4.0f * sWave);
                drawList->PopClipRect();

                const char* bufMsg = Loc::Get("UI_WAVE_BUFFERING");
                float bTxtW = ImGui::CalcTextSize(bufMsg).x;
                ImVec2 bTxtPos = ImVec2(canvasPos.x + (canvasWidth - bTxtW) * 0.5f, canvasPos.y + (canvasHeight - ImGui::GetTextLineHeight()) * 0.5f);
                drawList->AddText(bTxtPos, Constants::Theme::ToU32(Constants::Theme::TextSecondary()), bufMsg);
            }
            else {
                int barCount = 48;
                float spacing = 2.0f * sWave;
                float barW = (std::max)(1.0f, (canvasWidth - 16.0f * sWave - (barCount - 1) * spacing) / static_cast<float>(barCount));

                for (int i = 0; i < barCount; ++i) {
                    float waveH = 4.0f * sWave + 12.0f * sWave * (0.5f + 0.5f * std::sin(curTime * 2.4f + i * 0.28f));
                    float bx = canvasPos.x + 8.0f * sWave + i * (barW + spacing);
                    float by = canvasPos.y + (canvasHeight - waveH) * 0.5f;
                    drawList->AddRectFilled(ImVec2(bx, by), ImVec2(bx + barW, by + waveH), Constants::Theme::ToU32(Constants::Theme::AccentSoft(0.45f)), 1.0f);
                }

                const char* liveBadge = Loc::Get("UI_WAVE_LIVE_BADGE");
                float txtW = ImGui::CalcTextSize(liveBadge).x;
                ImVec2 txtPos = ImVec2(canvasPos.x + (canvasWidth - txtW) * 0.5f, canvasPos.y + (canvasHeight - ImGui::GetTextLineHeight()) * 0.5f);
                drawList->AddRectFilled(ImVec2(txtPos.x - 8.0f * sWave, canvasPos.y + 4.0f * sWave), ImVec2(txtPos.x + txtW + 8.0f * sWave, canvasPos.y + canvasHeight - 4.0f * sWave), Constants::Theme::ToU32(Constants::Theme::BgCard(), 0.92f), 4.0f * sWave);
                drawList->AddText(txtPos, Constants::Theme::ToU32(Constants::Theme::TextSecondary()), liveBadge);
            }
        }
        else {
            if (ctx.mainRenderer->m_abLoopEnabled && ctx.mainRenderer->m_loopPointB > ctx.mainRenderer->m_loopPointA && duration > 0.0) {
                float startNorm = (std::clamp)(static_cast<float>(ctx.mainRenderer->m_loopPointA / duration), 0.0f, 1.0f);
                float endNorm = (std::clamp)(static_cast<float>(ctx.mainRenderer->m_loopPointB / duration), 0.0f, 1.0f);
                float xA = canvasPos.x + startNorm * canvasWidth;
                float xB = canvasPos.x + endNorm * canvasWidth;

                drawList->AddRectFilled(ImVec2(xA, canvasPos.y), ImVec2(xB, canvasPos.y + canvasHeight), Constants::Theme::ToU32(Constants::Theme::AccentSoft(0.14f)));
                drawList->AddLine(ImVec2(xA, canvasPos.y), ImVec2(xA, canvasPos.y + canvasHeight), accentU32, 1.5f);
                drawList->AddLine(ImVec2(xB, canvasPos.y), ImVec2(xB, canvasPos.y + canvasHeight), Constants::Theme::ToU32(Constants::Theme::WarningRed()), 1.5f);
            }

            int style = ctx.mainRenderer->m_seekerStyle;
            float cutX = canvasPos.x + canvasWidth * progress;

            if (style == 0) {
                float barH = 4.0f * sWave;
                float barY = canvasPos.y + (canvasHeight - barH) * 0.5f;
                drawList->AddRectFilled(ImVec2(canvasPos.x, barY), ImVec2(canvasPos.x + canvasWidth, barY + barH), trackBgU32, 2.0f * sWave);
                if (progress > 0.0f) {
                    drawList->AddRectFilled(ImVec2(canvasPos.x, barY), ImVec2(cutX, barY + barH), accentU32, 2.0f * sWave);
                    drawList->AddRectFilled(ImVec2(cutX - 1.0f, canvasPos.y + 6.0f * sWave), ImVec2(cutX + 1.0f, canvasPos.y + canvasHeight - 6.0f * sWave), playheadU32, 1.0f);
                }
            }
            else if (style == 2) {
                const int numSegs = 72;
                float segGap = 2.0f * sWave;
                float segW = (std::max)(1.0f, (canvasWidth - (numSegs - 1) * segGap) / static_cast<float>(numSegs));
                float segH = 12.0f * sWave;
                float segY = canvasPos.y + (canvasHeight - segH) * 0.5f;

                for (int seg = 0; seg < numSegs; ++seg) {
                    float sx = canvasPos.x + seg * (segW + segGap);
                    drawList->AddRectFilled(ImVec2(sx, segY), ImVec2(sx + segW, segY + segH), trackBgU32, 1.0f);
                }

                if (progress > 0.0f) {
                    drawList->PushClipRect(canvasPos, ImVec2(cutX, canvasPos.y + canvasHeight), true);
                    for (int seg = 0; seg < numSegs; ++seg) {
                        float sx = canvasPos.x + seg * (segW + segGap);
                        drawList->AddRectFilled(ImVec2(sx, segY), ImVec2(sx + segW, segY + segH), accentU32, 1.0f);
                    }
                    drawList->PopClipRect();
                    drawList->AddRectFilled(ImVec2(cutX - 1.0f, segY - 2.0f * sWave), ImVec2(cutX + 1.0f, segY + segH + 2.0f * sWave), playheadU32, 1.0f);
                }
            }
            else {
                auto waveform = ctx.mainRenderer->m_waveformGen.GetWaveformPoints();
                size_t count = waveform.size();
                if (count > 0) {
                    float spacing = 2.0f * sWave;
                    float barW = (std::max)(1.0f, (canvasWidth - (count - 1) * spacing) / static_cast<float>(count));

                    for (size_t i = 0; i < count; ++i) {
                        float h = (std::max)(2.0f * sWave, waveform[i] * (canvasHeight - 4.0f * sWave));
                        float x0 = canvasPos.x + i * (barW + spacing);
                        float y0 = canvasPos.y + (canvasHeight - h) * 0.5f;
                        drawList->AddRectFilled(ImVec2(x0, y0), ImVec2(x0 + barW, y0 + h), unplayedBarU32, 1.0f);
                    }

                    if (progress > 0.0f) {
                        drawList->PushClipRect(canvasPos, ImVec2(cutX, canvasPos.y + canvasHeight), true);
                        for (size_t i = 0; i < count; ++i) {
                            float h = (std::max)(2.0f * sWave, waveform[i] * (canvasHeight - 4.0f * sWave));
                            float x0 = canvasPos.x + i * (barW + spacing);
                            float y0 = canvasPos.y + (canvasHeight - h) * 0.5f;
                            drawList->AddRectFilled(ImVec2(x0, y0), ImVec2(x0 + barW, y0 + h), accentU32, 1.0f);
                        }
                        drawList->PopClipRect();

                        drawList->AddRectFilled(ImVec2(cutX - 1.0f, canvasPos.y + 2.0f * sWave), ImVec2(cutX + 1.0f, canvasPos.y + canvasHeight - 2.0f * sWave), playheadU32, 1.0f);
                    }
                }
                else if (duration > 0.0) {
                    float barH = 4.0f * sWave;
                    float barY = canvasPos.y + (canvasHeight - barH) * 0.5f;
                    drawList->AddRectFilled(ImVec2(canvasPos.x, barY), ImVec2(canvasPos.x + canvasWidth, barY + barH), trackBgU32, 2.0f * sWave);
                    if (progress > 0.0f) {
                        drawList->AddRectFilled(ImVec2(canvasPos.x, barY), ImVec2(cutX, barY + barH), accentU32, 2.0f * sWave);
                        drawList->AddRectFilled(ImVec2(cutX - 1.0f, canvasPos.y + 6.0f * sWave), ImVec2(cutX + 1.0f, canvasPos.y + canvasHeight - 6.0f * sWave), playheadU32, 1.0f);
                    }
                }
            }

            std::string sig = ctx.mainRenderer->GetCurrentTrackSignature();
            if (!sig.empty() && ctx.mainRenderer->m_bookmarksMap.find(sig) != ctx.mainRenderer->m_bookmarksMap.end() && duration > 0.0) {
                const auto& bms = ctx.mainRenderer->m_bookmarksMap[sig];
                ImVec2 mousePos = ImGui::GetMousePos();
                bool anyPopupOpen = ImGui::IsPopupOpen((const char*)nullptr, ImGuiPopupFlags_AnyPopupId);

                for (size_t b = 0; b < bms.size(); ++b) {
                    const auto& bm = bms[b];
                    float normX = (std::clamp)(static_cast<float>(bm.timestamp / duration), 0.0f, 1.0f);
                    float markX = canvasPos.x + normX * canvasWidth;

                    drawList->AddLine(ImVec2(markX, canvasPos.y + 4.0f * sWave), ImVec2(markX, canvasPos.y + canvasHeight - 2.0f * sWave), bm.color, 1.5f);
                    drawList->AddCircleFilled(ImVec2(markX, canvasPos.y + 3.0f * sWave), 3.0f * sWave, bm.color, 12);

                    if (!anyPopupOpen && std::abs(mousePos.x - markX) <= 6.0f * sWave && mousePos.y >= canvasPos.y - 4.0f && mousePos.y <= canvasPos.y + canvasHeight + 4.0f) {
                        drawList->AddCircle(ImVec2(markX, canvasPos.y + 3.0f * sWave), 5.0f * sWave, playheadU32, 12, 1.2f);
                        ImGui::BeginTooltip();
                        ImGui::TextColored(Constants::Theme::TextPrimary(), "%s", bm.label.c_str());
                        ImGui::PushFont(monoFont);
                        ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", formatTime(bm.timestamp).c_str());
                        ImGui::PopFont();
                        ImGui::TextDisabled("%s", Loc::Get("UI_WAVE_BM_TIP"));
                        ImGui::EndTooltip();
                        if (ImGui::IsMouseClicked(0)) {
                            if (ctx.engine) ctx.engine->CancelCrossfade();
                            ctx.mainRenderer->m_crossfadeTriggered = false;
                            ctx.decoder->Seek(bm.timestamp);
                        }
                    }
                }
            }
        }

        ImGui::InvisibleButton("##WaveformInteract", ImVec2(canvasWidth, canvasHeight));

        if (ImGui::BeginPopupContextItem("SeekerStyleContextMenu", ImGuiPopupFlags_MouseButtonRight)) {
            LockPopupNoMove();
            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_SEEKER_STYLE_TITLE"));
            ImGui::Separator();

            if (ImGui::MenuItem(Loc::Get("UI_SEEKER_STYLE_LINE"), nullptr, ctx.mainRenderer->m_seekerStyle == 0)) {
                ctx.mainRenderer->m_seekerStyle = 0;
                ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
            }
            if (ImGui::MenuItem(Loc::Get("UI_SEEKER_STYLE_WAVE"), nullptr, ctx.mainRenderer->m_seekerStyle == 1)) {
                ctx.mainRenderer->m_seekerStyle = 1;
                ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
            }
            if (ImGui::MenuItem(Loc::Get("UI_SEEKER_STYLE_BLOCKS"), nullptr, ctx.mainRenderer->m_seekerStyle == 2)) {
                ctx.mainRenderer->m_seekerStyle = 2;
                ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
            }
            ImGui::EndPopup();
        }

        if (!isLive) {
            if (ImGui::IsItemActive()) {
                s_isDraggingNormal = true;
                ImVec2 mousePos = ImGui::GetIO().MousePos;
                s_dragProgressNormal = (mousePos.x - canvasPos.x) / canvasWidth;
                s_dragProgressNormal = (std::clamp)(s_dragProgressNormal, 0.0f, 1.0f);
            }
            if (ImGui::IsItemDeactivated()) {
                s_isDraggingNormal = false;
                if (duration > 0.0) {
                    double targetSec = static_cast<double>(s_dragProgressNormal * duration);

                    if (ctx.engine) ctx.engine->CancelCrossfade();
                    ctx.mainRenderer->m_crossfadeTriggered = false;
                    if (ctx.mainRenderer->m_abLoopEnabled && ctx.mainRenderer->m_loopPointB > ctx.mainRenderer->m_loopPointA) {
                        if (targetSec >= ctx.mainRenderer->m_loopPointA && targetSec <= ctx.mainRenderer->m_loopPointB) {
                            ctx.decoder->Seek(targetSec);
                        }
                    }
                    else {
                        ctx.decoder->Seek(targetSec);
                    }
                }
            }
        }

        float seekerRowStartY = canvasPos.y - ImGui::GetWindowPos().y + ImGui::GetScrollY();

        if (isLive) {
            ImGui::SameLine(0, 12.0f * sWave);
            ImVec2 dotPos = ImGui::GetCursorScreenPos();
            float cy = canvasPos.y + canvasHeight * 0.5f;
            drawList->AddCircleFilled(ImVec2(dotPos.x + 4.0f * sWave, cy), 3.5f * sWave, Constants::Theme::ToU32(Constants::Theme::WarningRed()), 12);
            ImGui::Dummy(ImVec2(10.0f * sWave, canvasHeight));

            ImGui::SameLine(0, 4.0f * sWave);
            ImGui::PushFont(monoFont);
            ImGui::SetCursorPosY(seekerRowStartY + (canvasHeight - ImGui::GetTextLineHeight()) * 0.5f);
            ImGui::TextColored(Constants::Theme::TextPrimary(), "LIVE");
            ImGui::PopFont();

            ImGui::SameLine(0, 8.0f * sWave);
            ImGui::SetCursorPosY(seekerRowStartY + (canvasHeight - ImGui::GetTextLineHeight()) * 0.5f);
            ImGui::TextColored(Constants::Theme::TextMuted(), "%s", Loc::Get("UI_ONLINE_RADIO_TAG"));
        }
        else {
            ImGui::SameLine(0, 12.0f * sWave);
            ImGui::PushFont(monoFont);
            char timeInputBuf[32];
            snprintf(timeInputBuf, sizeof(timeInputBuf), "%s", formatTime(currentPos).c_str());
            float inputY = seekerRowStartY + (canvasHeight - ImGui::GetFrameHeight()) * 0.5f;
            ImGui::SetCursorPosY(inputY);
            ImGui::SetNextItemWidth(timeInputW);
            if (ImGui::InputText("##DirectSeekInput", timeInputBuf, sizeof(timeInputBuf), ImGuiInputTextFlags_EnterReturnsTrue)) {
                std::string s = timeInputBuf;
                std::string cnColon = "\xef\xbc\x9a";
                size_t cPos = 0;
                while ((cPos = s.find(cnColon, cPos)) != std::string::npos) {
                    s.replace(cPos, cnColon.length(), ":");
                    cPos += 1;
                }

                double target = 0.0;
                int colons = 0;
                for (char ch : s) if (ch == ':') colons++;

                if (colons == 0) {
                    try { target = std::stod(s); }
                    catch (...) {}
                }
                else if (colons == 1) {
                    size_t p = s.find(':');
                    try {
                        double minVal = std::stod(s.substr(0, p));
                        double secVal = std::stod(s.substr(p + 1));
                        target = minVal * 60.0 + secVal;
                    }
                    catch (...) {}
                }
                else if (colons == 2) {
                    size_t p1 = s.find(':');
                    size_t p2 = s.find(':', p1 + 1);
                    try {
                        double v1 = std::stod(s.substr(0, p1));
                        double v2 = std::stod(s.substr(p1 + 1, p2 - p1 - 1));
                        double v3 = std::stod(s.substr(p2 + 1));

                        if (v1 == 0 && s.find('.') == std::string::npos && (s.length() - p2 - 1) <= 2) {
                            target = v2 * 60.0 + (v3 >= 10.0 ? (v3 / 100.0) : (v3 / 10.0));
                        }
                        else {
                            target = v1 * 3600.0 + v2 * 60.0 + v3;
                        }
                    }
                    catch (...) {}
                }

                if (duration > 0.0) {
                    target = (std::clamp)(target, 0.0, duration);
                    if (ctx.engine) ctx.engine->CancelCrossfade();
                    ctx.mainRenderer->m_crossfadeTriggered = false;
                    if (ctx.mainRenderer->m_abLoopEnabled && ctx.mainRenderer->m_loopPointB > ctx.mainRenderer->m_loopPointA) {
                        if (target >= ctx.mainRenderer->m_loopPointA && target <= ctx.mainRenderer->m_loopPointB) {
                            ctx.decoder->Seek(target);
                        }
                    }
                    else {
                        ctx.decoder->Seek(target);
                    }
                }
            }
            ImGui::SameLine(0, 8.0f * sWave);
            ImGui::SetCursorPosY(seekerRowStartY + (canvasHeight - ImGui::GetTextLineHeight()) * 0.5f);
            ImGui::TextColored(Constants::Theme::TextMuted(), "%s", totalStr.c_str());
            ImGui::PopFont();
        }
    }
    void PlayerCard::Render(const UIContext& ctx) {
        auto formatTimeShort = [](double totalSec) -> std::string {
            if (totalSec < 0.0) totalSec = 0.0;
            int totalS = static_cast<int>(totalSec);
            int h = totalS / 3600;
            int m = (totalS % 3600) / 60;
            int s = totalS % 60;
            char buf[32];
            if (h > 0) snprintf(buf, sizeof(buf), "%d:%02d:%02d", h, m, s);
            else snprintf(buf, sizeof(buf), "%02d:%02d", m, s);
            return std::string(buf);
            };

        const float s = ctx.mainRenderer->GetDpiScale();
        const ImGuiStyle& style = ImGui::GetStyle();
        const float outerAvailW = ImGui::GetContentRegionAvail().x;
        const float innerPanelW = (std::max)(200.0f * s, outerAvailW - style.WindowPadding.x * 2.0f - style.ChildBorderSize * 2.0f);

        std::string snapFilePath;
        TrackMetadata snapTrack;
        ctx.mainRenderer->GetCurrentTrackSnapshot(snapFilePath, snapTrack);

        const float btnH = (std::max)(28.0f * s, ImGui::GetTextLineHeight() + 8.0f * s);
        const float rowGap = 4.0f * s;
        const float actionGap = 8.0f * s;
        const float chipGapX = 8.0f * s;

        const float favBtnW = 32.0f * s;
        const std::string markBtnLabel = std::string(ICON_FA_BOOKMARK " ") + Loc::Get("UI_MARK");
        const float markBtnW = (std::max)(76.0f * s, ImGui::CalcTextSize(markBtnLabel.c_str(), nullptr, true).x + style.FramePadding.x * 2.0f);

        const std::string trackSig = ctx.mainRenderer->GetCurrentTrackSignature();
        const bool isNetPre = (!snapFilePath.empty() && snapFilePath.rfind("http", 0) == 0);
        const bool isLiveStreamPre = isNetPre && (snapTrack.durationSeconds <= 0 || snapTrack.album == Constants::ALBUM_WEB_STREAM || snapTrack.album == Constants::ALBUM_INTERNET_STREAM);

        float leftControlsW = favBtnW + actionGap + markBtnW + actionGap;
        if (isLiveStreamPre) {
            double recSecPre = ctx.engine ? ctx.engine->GetLiveStreamRecordedSeconds() : 0.0;
            int recMPre = static_cast<int>(recSecPre) / 60;
            int recSPre = static_cast<int>(recSecPre) % 60;
            char dvrPreBuf[128];
            snprintf(dvrPreBuf, sizeof(dvrPreBuf), ICON_FA_CLOCK " %s %02d:%02d", Loc::Get("UI_DVR_BTN_LABEL"), recMPre, recSPre);
            float dvrW = ImGui::CalcTextSize(dvrPreBuf, nullptr, true).x + style.FramePadding.x * 2.0f;
            leftControlsW += dvrW + actionGap;
        }

        const float bookmarksAreaW = (std::max)(120.0f * s, innerPanelW - leftControlsW);

        auto truncateUtf8Label = [&](const std::string& text, float maxTextW) -> std::pair<std::string, bool> {
            if (ImGui::CalcTextSize(text.c_str(), nullptr, true).x <= maxTextW) {
                return { text, false };
            }
            const std::string ellipsis = "...";
            float ellipsisW = ImGui::CalcTextSize(ellipsis.c_str(), nullptr, false).x;
            float targetW = (std::max)(0.0f, maxTextW - ellipsisW);
            size_t len = text.size();
            size_t bestLen = 0;
            size_t i = 0;
            while (i < len) {
                unsigned char c = static_cast<unsigned char>(text[i]);
                size_t charLen = 1;
                if ((c & 0x80) == 0) charLen = 1;
                else if ((c & 0xE0) == 0xC0) charLen = 2;
                else if ((c & 0xF0) == 0xE0) charLen = 3;
                else if ((c & 0xF8) == 0xF0) charLen = 4;
                if (i + charLen > len) break;
                std::string sub = text.substr(0, i + charLen);
                if (ImGui::CalcTextSize(sub.c_str(), nullptr, true).x > targetW) break;
                bestLen = i + charLen;
                i += charLen;
            }
            return { text.substr(0, bestLen) + ellipsis, true };
            };

        struct PreparedChip {
            std::string displayText;
            float width;
            bool truncated;
        };
        std::vector<PreparedChip> preparedChips;

        auto computeBookmarkLayout = [&](float maxLineW, const std::vector<AudioBookmark>& bmList) -> int {
            preparedChips.clear();
            if (bmList.empty()) return 1;
            preparedChips.reserve(bmList.size());

            int rows = 1;
            float curX = 0.0f;
            float maxTextW = (std::max)(20.0f, maxLineW - style.FramePadding.x * 2.0f);

            for (size_t b = 0; b < bmList.size(); ++b) {
                std::string rawText = std::string(ICON_FA_BOOKMARK " ") + bmList[b].label;
                auto [dispText, wasTruncated] = truncateUtf8Label(rawText, maxTextW);
                float chipW = ImGui::CalcTextSize(dispText.c_str(), nullptr, true).x + style.FramePadding.x * 2.0f;
                chipW = (std::min)(chipW, maxLineW);
                preparedChips.push_back({ dispText, chipW, wasTruncated });

                if (curX > 0.0f && curX + chipGapX + chipW > maxLineW) {
                    rows++;
                    curX = chipW;
                }
                else {
                    curX += (curX > 0.0f ? chipGapX : 0.0f) + chipW;
                }
            }
            return rows;
            };

        float viewportH = ImGui::GetMainViewport()->WorkSize.y;
        int maxVisibleRows = (viewportH >= 800.0f) ? 3 : ((viewportH >= 650.0f) ? 2 : 1);

        int totalBookmarkRows = 1;
        bool bookmarksNeedScroll = false;
        float bookmarkLineMaxW = bookmarksAreaW;

        if (!trackSig.empty()) {
            auto preBmIt = ctx.mainRenderer->m_bookmarksMap.find(trackSig);
            if (preBmIt != ctx.mainRenderer->m_bookmarksMap.end() && !preBmIt->second.empty()) {
                totalBookmarkRows = computeBookmarkLayout(bookmarksAreaW, preBmIt->second);
                if (totalBookmarkRows > maxVisibleRows) {
                    bookmarksNeedScroll = true;
                    bookmarkLineMaxW = (std::max)(80.0f, bookmarksAreaW - style.ScrollbarSize - 6.0f);
                    totalBookmarkRows = computeBookmarkLayout(bookmarkLineMaxW, preBmIt->second);
                }
            }
        }

        int visibleBookmarkRows = (std::clamp)(totalBookmarkRows, 1, maxVisibleRows);
        float bookmarksAreaH = static_cast<float>(visibleBookmarkRows) * btnH + static_cast<float>(visibleBookmarkRows - 1) * rowGap;

        float albumArtSize = 64.0f * s;
        float artRowH = (std::max)(albumArtSize, ImGui::GetTextLineHeight() * 2.0f + style.ItemSpacing.y * 2.0f);
        float seekerRowH = (std::max)(28.0f * s, ImGui::GetFrameHeight());
        float playerCardHeight = style.WindowPadding.y * 2.0f
            + artRowH
            + style.ItemSpacing.y * 2.0f
            + seekerRowH
            + 8.0f * s
            + bookmarksAreaH
            + 4.0f * s;

        ImGui::BeginChild("PlayerCard", ImVec2(0, playerCardHeight), true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ImVec2 artPos = ImGui::GetCursorScreenPos();
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        ImFont* monoFont = Constants::GetUiFonts().SafeMono();

        float curTime = static_cast<float>(ImGui::GetTime());
        bool isPlaying = (ctx.engine->GetState() == EngineState::Playing);
        const float artRadius = 8.0f * s;

        if (ctx.mainRenderer->m_albumArtTexture) {
            drawList->AddImageRounded((ImTextureID)ctx.mainRenderer->m_albumArtTexture, artPos, ImVec2(artPos.x + albumArtSize, artPos.y + albumArtSize), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, artRadius);
            drawList->AddRect(artPos, ImVec2(artPos.x + albumArtSize, artPos.y + albumArtSize), Constants::Theme::ToU32(Constants::Theme::HairlineStrong()), artRadius, 0, 1.0f);
            ImGui::Dummy(ImVec2(albumArtSize, albumArtSize));
        }
        else {
            drawList->AddRectFilled(artPos, ImVec2(artPos.x + albumArtSize, artPos.y + albumArtSize), Constants::Theme::ToU32(Constants::Theme::BgRaised()), artRadius);
            drawList->AddRect(artPos, ImVec2(artPos.x + albumArtSize, artPos.y + albumArtSize), Constants::Theme::ToU32(Constants::Theme::Hairline()), artRadius, 0, 1.0f);
            ImVec2 center(artPos.x + albumArtSize * 0.5f, artPos.y + albumArtSize * 0.5f);
            drawList->AddCircleFilled(center, albumArtSize * 0.30f, Constants::Theme::ToU32(Constants::Theme::BgCard()), 24);

            if (ctx.mainRenderer->m_isStreamBuffering.load(std::memory_order_relaxed)) {
                float spinAngle = curTime * 5.0f;
                drawList->PathClear();
                drawList->PathArcTo(center, albumArtSize * 0.24f, spinAngle, spinAngle + 3.8f, 20);
                drawList->PathStroke(Constants::Theme::ToU32(Constants::Theme::Accent()), 0, 2.0f * s);
            }
            else {
                drawList->AddCircleFilled(center, albumArtSize * 0.08f, Constants::Theme::ToU32(Constants::Theme::TextMuted()), 16);
            }
            ImGui::Dummy(ImVec2(albumArtSize, albumArtSize));
        }

        auto isVideoFileCheck = [](const std::string& path) -> bool {
            std::string actualPath = path;
            size_t cuePos = actualPath.find("?cue_start=");
            if (cuePos != std::string::npos) actualPath = actualPath.substr(0, cuePos);
            size_t dot = actualPath.find_last_of('.');
            if (dot == std::string::npos) return false;
            std::string ext = actualPath.substr(dot);
            for (auto& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return ext == ".mp4" || ext == ".mkv" || ext == ".avi" || ext == ".mov" ||
                ext == ".flv" || ext == ".wmv" || ext == ".webm" || ext == ".m4v" || ext == ".ts";
            };

        bool isCurrentVideo = isVideoFileCheck(snapFilePath);

        if (!isCurrentVideo && !snapFilePath.empty()) {
            if (ImGui::BeginPopupContextItem("AlbumArtRightClickMenu", ImGuiPopupFlags_MouseButtonRight)) {
                LockPopupNoMove();
                std::string changeCovStr = std::string(ICON_FA_IMAGE "  ") + Loc::Get("UI_CTX_CHANGE_COVER");
                if (ImGui::MenuItem(changeCovStr.c_str())) {
                    wchar_t imgFileBuf[MAX_PATH] = { 0 };
                    OPENFILENAMEW ofn = { 0 };
                    ofn.lStructSize = sizeof(ofn);
                    ofn.hwndOwner = ctx.hwnd;
                    ofn.lpstrFile = imgFileBuf;
                    ofn.nMaxFile = sizeof(imgFileBuf) / sizeof(wchar_t);
                    ofn.lpstrFilter = L"Image Files (*.jpg;*.png;*.bmp;*.webp)\0*.jpg;*.png;*.bmp;*.webp\0All Files (*.*)\0*.*\0";
                    ofn.nFilterIndex = 1;
                    ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;

                    if (GetOpenFileNameW(&ofn)) {
                        auto optimizedBytes = AlbumArtLoader::OptimizeAndResizeImage(imgFileBuf, 800);
                        if (!optimizedBytes.empty()) {
                            double currentPos = ctx.decoder->GetCurrentPositionInSeconds();
                            bool wasPlaying = (ctx.engine->GetState() == EngineState::Playing);
                            ctx.engine->Stop();
                            ctx.decoder->Close();

                            if (MetadataReader::EmbedAlbumArt(snapFilePath, optimizedBytes, "image/jpeg")) {
                                AlbumArtLoader::ReleaseTexture(ctx.mainRenderer->m_albumArtTexture);
                                if (ctx.device) {
                                    ctx.mainRenderer->m_albumArtTexture = AlbumArtLoader::CreateTextureFromMemory(ctx.device, optimizedBytes);
                                }
                                ctx.mainRenderer->m_targetDominantColor = AlbumArtLoader::ExtractDominantColor(optimizedBytes);

                                std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_coverMutex);
                                auto covIt = ctx.mainRenderer->m_albumCovers.find(snapTrack.album);
                                if (covIt != ctx.mainRenderer->m_albumCovers.end()) {
                                    if (covIt->second) covIt->second->Release();
                                    ctx.mainRenderer->m_albumCovers.erase(covIt);
                                    ctx.mainRenderer->m_pendingCovers.erase(snapTrack.album);
                                }
                            }

                            ctx.decoder->OpenFile(snapFilePath);
                            ctx.decoder->StartDecoding(&ctx.engine->GetRingBuffer(), currentPos);
                            if (wasPlaying) ctx.engine->Start();
                        }
                    }
                }
                ImGui::EndPopup();
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Loc::Get("UI_TT_CHANGE_COVER"));
        }

        ImGui::SameLine(0, 12.0f * s);

        std::string curTitle = Loc::Get("UI_NO_TRACK");
        std::string curArtist = Loc::Get("UI_SELECT_TRACK");

        if (!snapFilePath.empty()) {
            curTitle = snapTrack.title.empty() ? Loc::Get("UI_UNKNOWN_TITLE") : snapTrack.title;
            curArtist = snapTrack.artist + " - " + snapTrack.album;
        }

        bool isLiveStream = isLiveStreamPre;

        bool isDetecting = !ctx.mainRenderer->m_waveformGen.IsReady();
        float stableBPM = ctx.mainRenderer->m_waveformGen.GetBPM();
        float curSpeed = ctx.decoder ? ctx.decoder->GetPlaybackSpeed() : 1.0f;
        float effectiveBPM = stableBPM * curSpeed;
        std::string bpmDisplayText;
        bool bpmIsAsciiMono = false;
        ImVec4 bpmDisplayColor = Constants::Theme::TextMuted();
        if (isLiveStream) {
            if (ctx.mainRenderer->m_isStreamBuffering.load(std::memory_order_relaxed)) {
                bpmDisplayText = Loc::Get("UI_BPM_BUFFERING");
                bpmDisplayColor = Constants::Theme::Accent();
            }
            else {
                bpmDisplayText = Loc::Get("UI_BPM_NOT_SUPPORTED");
                bpmDisplayColor = Constants::Theme::TextMuted();
            }
        }
        else if (isDetecting) {
            bpmDisplayText = Loc::Get("UI_BPM_DETECTING");
            bpmDisplayColor = Constants::Theme::TextMuted();
        }
        else if (stableBPM > 0.0f) {
            char bpmBuf[32];
            snprintf(bpmBuf, sizeof(bpmBuf), "%.0f BPM", effectiveBPM);
            bpmDisplayText = bpmBuf;
            if (curSpeed > 1.005f) {
                bpmDisplayColor = Constants::Theme::WarningRed();
            }
            else if (curSpeed < 0.995f) {
                bpmDisplayColor = Constants::Theme::Accent();
            }
            else {
                bpmDisplayColor = Constants::Theme::TextSecondary();
            }
            bpmIsAsciiMono = true;
        }
        else {
            bpmDisplayText = "-- BPM";
            bpmDisplayColor = Constants::Theme::TextMuted();
            bpmIsAsciiMono = true;
        }

        const float topRowY = style.WindowPadding.y;
        float baseLeftX = ImGui::GetCursorPosX();
        float totalWidth = ImGui::GetContentRegionAvail().x;
        float rowRightEdgeX = baseLeftX + totalWidth;
        float ctrlH = 32.0f * s;
        float ctrlSmallW = 32.0f * s;
        float ctrlPlayW = 44.0f * s;
        float ctrlModeW = 40.0f * s;
        float ctrlGap = 8.0f * s;
        float centerWidth = ctrlSmallW * 3.0f + ctrlPlayW + ctrlModeW + ctrlGap * 4.0f;

        if (bpmIsAsciiMono) ImGui::PushFont(monoFont);
        float bpmTextW = ImGui::CalcTextSize(bpmDisplayText.c_str()).x;
        float bpmTextH = ImGui::GetTextLineHeight();
        if (bpmIsAsciiMono) ImGui::PopFont();

        float volIconSlotW = 24.0f * s;
        float volSliderW = 120.0f * s;
        float bpmVolGap = 16.0f * s;
        bool showBpmText = true;
        float rightWidth = bpmTextW + bpmVolGap + volIconSlotW + volSliderW;

        float availForSides = totalWidth - centerWidth - 24.0f * s;
        if (availForSides - rightWidth < 140.0f * s) {
            volSliderW = (std::clamp)(availForSides - 140.0f * s - bpmTextW - bpmVolGap - volIconSlotW, 72.0f * s, 120.0f * s);
            rightWidth = bpmTextW + bpmVolGap + volIconSlotW + volSliderW;
        }
        if (availForSides - rightWidth < 110.0f * s) {
            showBpmText = false;
            rightWidth = volIconSlotW + volSliderW;
        }

        float maxLeftW = (std::max)(80.0f * s, totalWidth - centerWidth - rightWidth - 24.0f * s);
        float leftWidth = (std::min)(totalWidth * 0.28f, maxLeftW);

        ctx.mainRenderer->m_playerCardMarqueeTimer += ImGui::GetIO().DeltaTime;

        float textBlockH = ImGui::GetTextLineHeight() * 2.0f + 4.0f * s;
        float textBlockY = topRowY + (std::max)(0.0f, (albumArtSize - textBlockH) * 0.5f);
        ImGui::SetCursorPos(ImVec2(baseLeftX, textBlockY));
        ImGui::BeginGroup();
        ctx.mainRenderer->RenderMarqueeText(curTitle.c_str(), Constants::Theme::TextPrimary(), leftWidth, 35.0f);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4.0f * s);
        ctx.mainRenderer->RenderMarqueeText(curArtist.c_str(), Constants::Theme::TextSecondary(), leftWidth, 25.0f);
        ImGui::EndGroup();

        float ctrlY = topRowY + (std::max)(0.0f, (albumArtSize - ctrlH) * 0.5f);
        float idealCenterX = style.WindowPadding.x + (innerPanelW - centerWidth) * 0.5f;
        float minCenterX = baseLeftX + leftWidth + 12.0f * s;
        float maxCenterX = rowRightEdgeX - rightWidth - 12.0f * s - centerWidth;
        float centerStartX = (minCenterX <= maxCenterX) ? (std::clamp)(idealCenterX, minCenterX, maxCenterX) : minCenterX;
        float bx = centerStartX;

        ImGui::SetCursorPos(ImVec2(bx, ctrlY));
        ImGui::BeginDisabled(isLiveStream);
        if (ImGui::Button(ICON_FA_BACKWARD_STEP "##PlayerPrev", ImVec2(ctrlSmallW, ctrlH))) ctx.mainRenderer->PlayPrevious(ctx.engine, ctx.decoder, ctx.device);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Loc::Get("UI_PREV_TRACK"));
        ImGui::EndDisabled();
        bx += ctrlSmallW + ctrlGap;

        ImGui::SetCursorPos(ImVec2(bx, ctrlY));
        isPlaying = (ctx.engine->GetState() == EngineState::Playing);
        std::string playBtnLabel = std::string(isPlaying ? ICON_FA_PAUSE : ICON_FA_PLAY) + "##PlayerPlayPause";
        ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::Accent());
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::AccentHover());
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, Constants::Theme::AccentActive());
        ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextOnAccent());
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        if (ImGui::Button(playBtnLabel.c_str(), ImVec2(ctrlPlayW, ctrlH))) {
            ctx.mainRenderer->TogglePlayPause(ctx.engine, ctx.decoder, ctx.device);
        }
        ImGui::PopStyleColor(5);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", isPlaying ? Loc::Get("UI_PAUSE") : Loc::Get("UI_PLAY"));
        bx += ctrlPlayW + ctrlGap;

        ImGui::BeginDisabled(isLiveStream);
        ImGui::SetCursorPos(ImVec2(bx, ctrlY));
        if (ImGui::Button(ICON_FA_STOP "##PlayerStop", ImVec2(ctrlSmallW, ctrlH))) {
            ctx.engine->Stop();
            ctx.decoder->StopDecoding();
        }
        bx += ctrlSmallW + ctrlGap;

        ImGui::SetCursorPos(ImVec2(bx, ctrlY));
        if (ImGui::Button(ICON_FA_FORWARD_STEP "##PlayerNext", ImVec2(ctrlSmallW, ctrlH))) ctx.mainRenderer->PlayNext(ctx.engine, ctx.decoder, ctx.device);
        if (ImGui::IsItemHovered()) {
            if (!ctx.mainRenderer->m_playQueue.empty()) {
                ImGui::SetTooltip(Loc::Get("UI_TT_NEXT_IN_QUEUE"), ctx.mainRenderer->m_playQueue.front().title.c_str(), ctx.mainRenderer->m_playQueue.front().artist.c_str());
            }
            else {
                ImGui::SetTooltip("%s", Loc::Get("UI_NEXT_TRACK"));
            }
        }
        bx += ctrlSmallW + ctrlGap;

        const char* modeIcon = ICON_FA_REPEAT;
        const char* modeTooltip = Loc::Get("UI_MODE_REPEAT_ALL");
        if (ctx.mainRenderer->m_playMode == PlayMode::Sequential) { modeIcon = ICON_FA_REPEAT; modeTooltip = Loc::Get("UI_MODE_SEQ"); }
        else if (ctx.mainRenderer->m_playMode == PlayMode::RepeatAll) { modeIcon = ICON_FA_REPEAT; modeTooltip = Loc::Get("UI_MODE_REPEAT_ALL"); }
        else if (ctx.mainRenderer->m_playMode == PlayMode::RepeatOne) { modeIcon = ICON_FA_REPEAT " 1"; modeTooltip = Loc::Get("UI_MODE_REPEAT_ONE"); }
        else if (ctx.mainRenderer->m_playMode == PlayMode::Shuffle) { modeIcon = ICON_FA_SHUFFLE; modeTooltip = Loc::Get("UI_MODE_SHUFFLE"); }

        bool isModeHighlighted = (ctx.mainRenderer->m_playMode != PlayMode::Sequential);
        std::string modeBtnLabel = std::string(modeIcon) + "##PlayerPlayMode";
        if (isModeHighlighted) {
            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::Accent());
            ImGui::PushStyleColor(ImGuiCol_Border, Constants::Theme::AccentSoft(0.55f));
        }
        else {
            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextMuted());
        }
        ImGui::SetCursorPos(ImVec2(bx, ctrlY));
        if (ImGui::Button(modeBtnLabel.c_str(), ImVec2(ctrlModeW, ctrlH))) {
            int nextMode = (static_cast<int>(ctx.mainRenderer->m_playMode) + 1) % 4;
            ctx.mainRenderer->m_playMode = static_cast<PlayMode>(nextMode);
        }
        ImGui::PopStyleColor(isModeHighlighted ? 2 : 1);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", modeTooltip);
        ImGui::EndDisabled();

        float rightStartX = (std::max)(centerStartX + centerWidth + 8.0f * s, rowRightEdgeX - rightWidth);
        float rowCenterY = topRowY + albumArtSize * 0.5f;
        float rx = rightStartX;

        if (showBpmText) {
            if (bpmIsAsciiMono) ImGui::PushFont(monoFont);
            ImGui::SetCursorPos(ImVec2(rx, rowCenterY - bpmTextH * 0.5f));
            ImGui::TextColored(bpmDisplayColor, "%s", bpmDisplayText.c_str());
            if (stableBPM > 0.0f && std::abs(curSpeed - 1.0f) > 0.005f && ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%.0f BPM x %.2fx = %.0f BPM", stableBPM, curSpeed, effectiveBPM);
            }
            if (bpmIsAsciiMono) ImGui::PopFont();
            rx += bpmTextW + bpmVolGap;
        }

        float currentVol = ctx.engine->GetMasterVolume();
        float volPercentage = currentVol * 100.0f;
        const char* volIcon = currentVol <= 0.001f ? ICON_FA_VOLUME_XMARK : (currentVol < 0.5f ? ICON_FA_VOLUME_LOW : ICON_FA_VOLUME_HIGH);
        ImVec4 iconCol = (volPercentage > 100.0f) ? Constants::Theme::HighlightYellow() : Constants::Theme::TextSecondary();
        ImGui::SetCursorPos(ImVec2(rx, rowCenterY - ImGui::GetTextLineHeight() * 0.5f));
        ImGui::TextColored(iconCol, "%s", volIcon);
        rx += volIconSlotW;

        float maxSliderVol = ctx.mainRenderer->m_volumeBoostEnabled ? 200.0f : 100.0f;
        ImGui::PushFont(monoFont);
        float sliderH = ImGui::GetFrameHeight();
        ImGui::SetCursorPos(ImVec2(rx, rowCenterY - sliderH * 0.5f));
        ImGui::SetNextItemWidth(volSliderW);
        if (volPercentage > 100.0f) {
            ImGui::PushStyleColor(ImGuiCol_SliderGrab, Constants::Theme::HighlightYellow());
            ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, ImVec4(0.95f, 0.72f, 0.30f, 1.0f));
        }
        if (ImGui::SliderFloat("##VolumeSlider", &volPercentage, 0.0f, maxSliderVol, "%.0f%%")) {
            ctx.engine->SetMasterVolume(volPercentage / 100.0f);
        }
        if (volPercentage > 100.0f) {
            ImGui::PopStyleColor(2);
        }
        ImGui::PopFont();

        if (ImGui::IsKeyPressed(ImGuiKey_Space) && !ImGui::IsAnyItemActive()) {
            ctx.mainRenderer->TogglePlayPause(ctx.engine, ctx.decoder, ctx.device);
        }

        ImGui::SetCursorPosY(style.WindowPadding.y + artRowH + 8.0f * s);
        RenderWaveformSeeker(ctx);

        double currentPos = ctx.decoder->GetCurrentPositionInSeconds();

        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4.0f * s);

        ImGui::BeginDisabled(isLiveStream);

        bool isFav = snapTrack.isFavorite;
        if (isFav) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.898f, 0.282f, 0.302f, 0.16f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.898f, 0.282f, 0.302f, 0.28f));
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.898f, 0.282f, 0.302f, 0.45f));
            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::WarningRed());
        }
        else {
            ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::BgRaised());
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::BgHover());
            ImGui::PushStyleColor(ImGuiCol_Border, Constants::Theme::Hairline());
            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextSecondary());
        }
        if (ImGui::Button(ICON_FA_HEART "##GlobalFav", ImVec2(favBtnW, btnH))) {
            std::string fp;
            {
                std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_trackStateMutex);
                ctx.mainRenderer->m_currentPlayingTrack.isFavorite = !isFav;
                fp = ctx.mainRenderer->m_currentPlayingTrack.filepath;
            }
            if (ctx.mainRenderer->m_db) {
                ctx.mainRenderer->m_db->SetTrackFavorite(fp, !isFav);
                ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
            }
        }
        ImGui::PopStyleColor(4);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", isFav ? Loc::Get("UI_FAV_REMOVE") : Loc::Get("UI_FAV_ADD"));

        ImGui::SameLine(0, actionGap);

        bool justAddedBookmark = false;
        ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextSecondary());
        if (ImGui::Button((markBtnLabel + "##AddBookmarkBtn").c_str(), ImVec2(markBtnW, btnH))) {
            if (!trackSig.empty()) {
                AudioBookmark newBm;
                newBm.timestamp = currentPos;
                newBm.label = std::string(Loc::Get("UI_MARK")) + " " + formatTimeShort(currentPos);
                newBm.color = Constants::MARKER_COLORS[1];

                auto& list = ctx.mainRenderer->m_bookmarksMap[trackSig];
                bool duplicate = false;
                for (const auto& item : list) {
                    if (std::abs(item.timestamp - currentPos) < 0.8) {
                        duplicate = true;
                        break;
                    }
                }
                if (!duplicate) {
                    list.push_back(newBm);
                    std::sort(list.begin(), list.end(), [](const AudioBookmark& a, const AudioBookmark& b) {
                        return a.timestamp < b.timestamp;
                        });
                    ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                    justAddedBookmark = true;
                }
            }
        }
        ImGui::PopStyleColor();
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", isLiveStream ? Loc::Get("UI_TT_BOOKMARK_DISABLED") : Loc::Get("UI_TT_BOOKMARK_ADD"));

        if (isLiveStream) {
            ImGui::SameLine(0, actionGap);
            double recSec = ctx.engine ? ctx.engine->GetLiveStreamRecordedSeconds() : 0.0;
            int recM = static_cast<int>(recSec) / 60;
            int recS = static_cast<int>(recSec) % 60;
            char dvrBtnBuf[128];
            snprintf(dvrBtnBuf, sizeof(dvrBtnBuf), ICON_FA_CLOCK " %s %02d:%02d##LiveDvrBtn", Loc::Get("UI_DVR_BTN_LABEL"), recM, recS);

            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::HighlightYellow());
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.878f, 0.635f, 0.227f, 0.45f));
            if (ImGui::Button(dvrBtnBuf, ImVec2(0, btnH))) {
                ctx.mainRenderer->m_dvrClipSeconds = (recSec > 10.0) ? static_cast<float>((std::min)(recSec, 180.0)) : static_cast<float>(recSec);
                snprintf(ctx.mainRenderer->m_dvrTitleInput, sizeof(ctx.mainRenderer->m_dvrTitleInput), "%s%s", snapTrack.title.c_str(), Loc::Get("UI_DVR_LIVE_CLIP"));
                snprintf(ctx.mainRenderer->m_dvrArtistInput, sizeof(ctx.mainRenderer->m_dvrArtistInput), "%s", snapTrack.artist.c_str());
                snprintf(ctx.mainRenderer->m_dvrAlbumInput, sizeof(ctx.mainRenderer->m_dvrAlbumInput), "%s", Loc::Get("UI_DVR_LIVE_RADIO"));
                ctx.mainRenderer->m_dvrExportStatus.clear();
                ctx.mainRenderer->m_showLiveDvrModal = true;
            }
            ImGui::PopStyleColor(2);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Loc::Get("UI_TT_OPEN_DVR"));
        }

        auto curBmIt = (!trackSig.empty()) ? ctx.mainRenderer->m_bookmarksMap.find(trackSig) : ctx.mainRenderer->m_bookmarksMap.end();
        if (curBmIt != ctx.mainRenderer->m_bookmarksMap.end() && !curBmIt->second.empty()) {
            auto& list = curBmIt->second;

            ImGui::SameLine(0, actionGap);
            const float actualAreaW = (std::max)(80.0f * s, ImGui::GetContentRegionAvail().x);
            if (justAddedBookmark || list.size() != preparedChips.size()) {
                float calcW = bookmarksNeedScroll ? (std::max)(80.0f * s, actualAreaW - style.ScrollbarSize - 6.0f * s) : actualAreaW;
                totalBookmarkRows = computeBookmarkLayout(calcW, list);
                if (totalBookmarkRows > maxVisibleRows && !bookmarksNeedScroll) {
                    bookmarksNeedScroll = true;
                    calcW = (std::max)(80.0f * s, actualAreaW - style.ScrollbarSize - 6.0f * s);
                    computeBookmarkLayout(calcW, list);
                }
                bookmarkLineMaxW = calcW;
            }

            static std::string s_lastBmTrackSig;
            bool bmTrackChanged = (trackSig != s_lastBmTrackSig);
            if (bmTrackChanged) s_lastBmTrackSig = trackSig;

            int markToDelete = -1;

            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
            ImGuiWindowFlags bmFlags = bookmarksNeedScroll
                ? ImGuiWindowFlags_None
                : (ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

            bool bmChildOpen = ImGui::BeginChild("BookmarksScrollRegion", ImVec2(0.0f, bookmarksAreaH), false, bmFlags);
            ImGui::PopStyleColor();
            ImGui::PopStyleVar();

            if (bmChildOpen) {
                if (bmTrackChanged || !bookmarksNeedScroll) {
                    ImGui::SetScrollY(0.0f);
                }

                float curLineX = 0.0f;
                int curRow = 0;

                for (size_t b = 0; b < list.size(); ++b) {
                    const auto& chip = preparedChips[b];
                    if (b > 0 && curLineX + chipGapX + chip.width > bookmarkLineMaxW) {
                        curRow++;
                        curLineX = 0.0f;
                        ImGui::SetCursorPos(ImVec2(0.0f, static_cast<float>(curRow) * (btnH + rowGap)));
                    }
                    else if (b > 0) {
                        ImGui::SameLine(0.0f, chipGapX);
                        curLineX += chipGapX;
                    }

                    std::string btnLabel = chip.displayText + "##bm" + std::to_string(b);

                    ImVec2 chipScreenPos = ImGui::GetCursorScreenPos();
                    ImVec4 c = ImGui::ColorConvertU32ToFloat4(list[b].color);
                    ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::BgRaised());
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::BgHover());
                    ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextPrimary());

                    if (ImGui::Button(btnLabel.c_str(), ImVec2(chip.truncated ? chip.width : 0.0f, btnH))) {
                        if (ctx.engine) ctx.engine->CancelCrossfade();
                        ctx.mainRenderer->m_crossfadeTriggered = false;
                        ctx.decoder->Seek(list[b].timestamp);
                    }
                    ImGui::PopStyleColor(3);

                    ImVec2 chipMax = ImGui::GetItemRectMax();
                    ImGui::GetWindowDrawList()->AddRectFilled(
                        ImVec2(chipScreenPos.x + 3.0f * s, chipScreenPos.y + 6.0f * s),
                        ImVec2(chipScreenPos.x + 5.0f * s, chipMax.y - 6.0f * s),
                        list[b].color, 1.0f);

                    curLineX += chip.width;

                    if (ImGui::BeginPopupContextItem()) {
                        LockPopupNoMove();
                        if (ImGui::MenuItem(Loc::Get("UI_MARKER_EDIT"))) {
                            ctx.mainRenderer->m_editingMarkerIndex = static_cast<int>(b);
                            strncpy_s(ctx.mainRenderer->m_markerNameInput, list[b].label.c_str(), sizeof(ctx.mainRenderer->m_markerNameInput) - 1);
                            ctx.mainRenderer->m_markerColorSelected = list[b].color;
                            ctx.mainRenderer->m_showEditMarkerModal = true;
                        }
                        ImGui::Separator();
                        if (ImGui::MenuItem(Loc::Get("UI_MARKER_DELETE"))) {
                            markToDelete = static_cast<int>(b);
                        }
                        ImGui::EndPopup();
                    }
                    if (ImGui::IsItemHovered()) {
                        if (chip.truncated) {
                            ImGui::BeginTooltip();
                            ImGui::TextColored(c, "%s", list[b].label.c_str());
                            ImGui::Text(Loc::Get("UI_TT_MARKER_ACTION"), formatTimeShort(list[b].timestamp).c_str());
                            ImGui::EndTooltip();
                        }
                        else {
                            ImGui::SetTooltip(Loc::Get("UI_TT_MARKER_ACTION"), formatTimeShort(list[b].timestamp).c_str());
                        }
                    }
                }
            }
            ImGui::EndChild();

            if (markToDelete >= 0 && markToDelete < static_cast<int>(list.size())) {
                list.erase(list.begin() + markToDelete);
                ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
            }
        }

        if (ctx.mainRenderer->m_showEditMarkerModal) {
            ImGui::OpenPopup(Loc::Get("UI_MODAL_EDIT_MARKER"));
            ctx.mainRenderer->m_showEditMarkerModal = false;
        }
        if (ImGui::BeginPopupModal(Loc::Get("UI_MODAL_EDIT_MARKER"), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize)) {
            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_MARKER_LABEL"));
            ImGui::SetNextItemWidth(240.0f * s);
            ImGui::InputText("##MNameInput", ctx.mainRenderer->m_markerNameInput, sizeof(ctx.mainRenderer->m_markerNameInput));

            ImGui::Spacing();
            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_MARKER_COLOR"));

            const char* markerColorLabels[6] = {
                            Loc::Get("UI_MARKER_COL_0"), Loc::Get("UI_MARKER_COL_1"), Loc::Get("UI_MARKER_COL_2"),
                            Loc::Get("UI_MARKER_COL_3"), Loc::Get("UI_MARKER_COL_4"), Loc::Get("UI_MARKER_COL_5")
            };
            for (int k = 0; k < 6; ++k) {
                ImVec4 c = ImGui::ColorConvertU32ToFloat4(Constants::MARKER_COLORS[k]);
                bool isPicked = (ctx.mainRenderer->m_markerColorSelected == Constants::MARKER_COLORS[k]);
                ImGui::PushStyleColor(ImGuiCol_Button, c);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, c);
                ImGui::PushStyleColor(ImGuiCol_Border, isPicked ? Constants::Theme::TextPrimary() : Constants::Theme::Hairline());
                char colBtnId[32]; snprintf(colBtnId, sizeof(colBtnId), "##cbtn%d", k);
                if (ImGui::Button(colBtnId, ImVec2(32.0f * s, 24.0f * s))) {
                    ctx.mainRenderer->m_markerColorSelected = Constants::MARKER_COLORS[k];
                }
                ImGui::PopStyleColor(3);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", markerColorLabels[k]);
                if (k < 5) ImGui::SameLine(0, 8.0f * s);
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            if (ImGui::Button(Loc::Get("UI_MODAL_SAVE"), ImVec2(0, 32.0f * s))) {
                if (!trackSig.empty() && ctx.mainRenderer->m_editingMarkerIndex >= 0 && ctx.mainRenderer->m_editingMarkerIndex < static_cast<int>(ctx.mainRenderer->m_bookmarksMap[trackSig].size())) {
                    ctx.mainRenderer->m_bookmarksMap[trackSig][ctx.mainRenderer->m_editingMarkerIndex].label = ctx.mainRenderer->m_markerNameInput;
                    ctx.mainRenderer->m_bookmarksMap[trackSig][ctx.mainRenderer->m_editingMarkerIndex].color = ctx.mainRenderer->m_markerColorSelected;
                    ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                }
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine(0, 8.0f * s);
            if (ImGui::Button(Loc::Get("UI_MODAL_CANCEL"), ImVec2(0, 32.0f * s))) {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }

        ImGui::EndChild();
    }
}