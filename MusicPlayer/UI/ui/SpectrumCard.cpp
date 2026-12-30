#include "SpectrumCard.h"
#include "../UIRenderer.h"
#include "../../Core/LocalizationManager.h"
#include "../../Core/AppConstants.h"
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

    void SpectrumCard::Render(const UIContext& ctx, ImVec2 size) {
        if (!ctx.mainRenderer->m_showVisualizer) return;

        const float s = ctx.mainRenderer->GetDpiScale();
        ImGui::BeginChild("SpectrumCard", size, true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

        if (!ctx.mainRenderer->m_visParticles.empty()) {
            ctx.mainRenderer->m_visParticles.clear();
        }
        ctx.mainRenderer->m_isWindowShaking = false;
        ctx.mainRenderer->m_currentShakeOffsetX = 0;
        ctx.mainRenderer->m_currentShakeOffsetY = 0;

        std::array<float, SPECTRUM_BANDS> fullSpectrum;
        ctx.engine->GetSpectrumData(fullSpectrum);

        float playbackSpeed = ctx.decoder ? ctx.decoder->GetPlaybackSpeed() : 1.0f;
        float safeDt = (std::clamp)(ImGui::GetIO().DeltaTime, 0.0f, 0.05f);
        float dt = safeDt * (std::clamp)(playbackSpeed, 0.25f, 2.0f);

        int barCount = (std::clamp)(ctx.mainRenderer->m_visBarCount, 16, 64);
        std::vector<float> spectrum(barCount, 0.0f);
        float halfCount = (barCount - 1) * 0.5f;

        for (int i = 0; i < barCount; ++i) {
            float distFromCenter = std::abs(static_cast<float>(i) - halfCount) / (halfCount > 0.0f ? halfCount : 1.0f);
            float srcIdx = distFromCenter * static_cast<float>(SPECTRUM_BANDS - 1);
            int idx0 = (std::clamp)(static_cast<int>(srcIdx), 0, static_cast<int>(SPECTRUM_BANDS) - 1);
            int idx1 = (std::clamp)(idx0 + 1, 0, static_cast<int>(SPECTRUM_BANDS) - 1);
            float fract = srcIdx - static_cast<float>(idx0);
            spectrum[i] = (std::clamp)(fullSpectrum[idx0] * (1.0f - fract) + fullSpectrum[idx1] * fract, 0.0f, 1.0f);
        }

        ImDrawList* drawList = ImGui::GetWindowDrawList();
        ImVec2 canvasPos = ImGui::GetCursorScreenPos();
        float canvasWidth = ImGui::GetContentRegionAvail().x;
        float canvasHeight = ImGui::GetContentRegionAvail().y;

        const float innerRadius = 6.0f * s;
        drawList->AddRectFilled(canvasPos, ImVec2(canvasPos.x + canvasWidth, canvasPos.y + canvasHeight), Constants::Theme::ToU32(Constants::Theme::BgDeepest()), innerRadius);
        drawList->AddRect(canvasPos, ImVec2(canvasPos.x + canvasWidth, canvasPos.y + canvasHeight), Constants::Theme::ToU32(Constants::Theme::Hairline()), innerRadius, 0, 1.0f);

        const ImU32 gridCol = IM_COL32(237, 237, 237, 11);
        for (int g = 1; g <= 3; ++g) {
            float gy = canvasPos.y + canvasHeight * (static_cast<float>(g) * 0.25f);
            drawList->AddLine(ImVec2(canvasPos.x + 4.0f * s, gy), ImVec2(canvasPos.x + canvasWidth - 4.0f * s, gy), gridCol, 1.0f);
        }

        const ImVec4 signalCol = Constants::Theme::SignalThemeColor(ctx.mainRenderer->m_visColorTheme);
        const ImU32 barBaseBot = IM_COL32(40, 40, 44, 255);
        const ImU32 barBaseTop = IM_COL32(72, 72, 80, 255);
        const ImU32 peakCapCol = Constants::Theme::ToU32(signalCol, 0.95f);

        const float padX = 8.0f * s;
        const float padY = 8.0f * s;
        const float plotW = (std::max)(16.0f * s, canvasWidth - padX * 2.0f);
        const float plotH = (std::max)(12.0f * s, canvasHeight - padY * 2.0f);
        const float spacing = 3.0f * s;
        float barWidth = (plotW - (barCount - 1) * spacing) / static_cast<float>(barCount);
        if (barWidth < 1.5f) barWidth = 1.5f;

        const float baseY = canvasPos.y + canvasHeight - padY;

        for (int i = 0; i < barCount; ++i) {
            float val = spectrum[i];
            float h = (std::clamp)(val * plotH, 2.0f * s, plotH);

            if (val >= ctx.mainRenderer->m_peakValues[i]) {
                ctx.mainRenderer->m_peakValues[i] = val;
                ctx.mainRenderer->m_peakHoldTimes[i] = 0.24f;
                ctx.mainRenderer->m_peakVelocities[i] = 0.0f;
            }
            else {
                if (ctx.mainRenderer->m_peakHoldTimes[i] > 0.0f) {
                    ctx.mainRenderer->m_peakHoldTimes[i] = (std::max)(0.0f, ctx.mainRenderer->m_peakHoldTimes[i] - dt);
                }
                else {
                    ctx.mainRenderer->m_peakVelocities[i] = (std::min)(1.8f, ctx.mainRenderer->m_peakVelocities[i] + 2.4f * dt);
                    ctx.mainRenderer->m_peakValues[i] -= ctx.mainRenderer->m_peakVelocities[i] * dt * 1.4f;
                    if (ctx.mainRenderer->m_peakValues[i] < val) {
                        ctx.mainRenderer->m_peakValues[i] = val;
                        ctx.mainRenderer->m_peakVelocities[i] = 0.0f;
                    }
                }
            }
            ctx.mainRenderer->m_peakValues[i] = (std::clamp)(ctx.mainRenderer->m_peakValues[i], 0.0f, 1.0f);

            float x0 = canvasPos.x + padX + i * (barWidth + spacing);
            float x1 = x0 + barWidth;
            float y0 = baseY - h;

            float energyBlend = (std::clamp)((val - 0.28f) / 0.55f, 0.0f, 1.0f);
            ImVec4 topNeutral(78.0f / 255.0f, 78.0f / 255.0f, 86.0f / 255.0f, 1.0f);
            ImVec4 activeTop(
                topNeutral.x + (signalCol.x - topNeutral.x) * energyBlend,
                topNeutral.y + (signalCol.y - topNeutral.y) * energyBlend,
                topNeutral.z + (signalCol.z - topNeutral.z) * energyBlend,
                1.0f
            );

            ImU32 colTop = (energyBlend > 0.01f) ? Constants::Theme::ToU32(activeTop) : barBaseTop;
            drawList->AddRectFilledMultiColor(ImVec2(x0, y0), ImVec2(x1, baseY), colTop, colTop, barBaseBot, barBaseBot);

            if (ctx.mainRenderer->m_visEnablePeaks) {
                float peakH = (std::clamp)(ctx.mainRenderer->m_peakValues[i] * plotH, 2.0f * s, plotH);
                float peakY = baseY - peakH;
                drawList->AddRectFilled(ImVec2(x0, peakY - 2.0f * s), ImVec2(x1, peakY), peakCapCol, 0.5f);
            }
        }

        ImGui::SetCursorScreenPos(canvasPos);
        ImGui::InvisibleButton("##SpectrumInteractHitbox", ImVec2(canvasWidth, canvasHeight));

        if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
            ctx.mainRenderer->m_visColorTheme = (ctx.mainRenderer->m_visColorTheme + 1) % 5;
            ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
        }

        if (ImGui::BeginPopupContextItem("SpectrumSettingsMenu", ImGuiPopupFlags_MouseButtonRight)) {
            LockPopupNoMove();
            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_VIS_SETTINGS_TITLE"));
            ImGui::Separator();

            const char* themes[] = {
                        Loc::Get("UI_VIS_THEME_0"),
                        Loc::Get("UI_VIS_THEME_1"),
                        Loc::Get("UI_VIS_THEME_2"),
                        Loc::Get("UI_VIS_THEME_3"),
                        Loc::Get("UI_VIS_THEME_4")
            };
            ImGui::SetNextItemWidth(168.0f * s);
            if (ImGui::Combo(Loc::Get("UI_VIS_THEME"), &ctx.mainRenderer->m_visColorTheme, themes, IM_ARRAYSIZE(themes))) {
                ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
            }

            ImGui::SetNextItemWidth(168.0f * s);
            if (ImGui::SliderInt(Loc::Get("UI_VIS_BARS_COUNT"), &ctx.mainRenderer->m_visBarCount, 16, 64)) {
                ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
            }

            ImGui::Separator();
            if (ImGui::Checkbox(Loc::Get("UI_VIS_PEAKS"), &ctx.mainRenderer->m_visEnablePeaks)) {
                ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
            }
            ImGui::EndPopup();
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", Loc::Get("UI_TT_VIS_ACTION"));
        }

        ImGui::EndChild();
    }
}