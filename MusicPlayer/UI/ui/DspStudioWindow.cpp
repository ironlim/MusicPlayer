#include "DspStudioWindow.h"
#include "../UIRenderer.h"
#include "../../Core/LocalizationManager.h"
#include "../../Core/AppConstants.h"
#include "../../Utils/CommonUtils.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>

namespace {
    static inline void LockPopupNoMove() {
        if (ImGuiWindow* win = ImGui::GetCurrentWindow()) {
            win->Flags |= ImGuiWindowFlags_NoMove;
        }
    }
}

namespace Audio {

    void DspStudioWindow::Render(const UIContext& ctx) {
        std::string dspTitle = std::string(ICON_FA_SLIDERS " ") + Loc::Get("UI_DSP_TITLE");
        if (ctx.mainRenderer->m_showEqualizer) {
            ImGui::OpenPopup(dspTitle.c_str());
            ctx.mainRenderer->m_showEqualizer = false;
        }

        auto formatTime = CommonUtils::FormatTime;
        auto parseTimeStr = CommonUtils::ParseTime;

        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const float s = ctx.mainRenderer->GetDpiScale();
        ImFont* monoFont = Constants::GetUiFonts().SafeMono();
        ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2((std::min)(960.0f * s, vp->WorkSize.x * 0.94f), (std::min)(504.0f * s, vp->WorkSize.y * 0.88f)));

        bool isOpen = true;
        if (ImGui::BeginPopupModal(dspTitle.c_str(), &isOpen,
            ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse))
        {
            LockPopupNoMove();
            if (!isOpen) {
                ImGui::CloseCurrentPopup();
            }

            float eqPanelW = (std::min)(464.0f * s, ImGui::GetContentRegionAvail().x * 0.48f);
            ImGui::BeginChild("EQSection", ImVec2(eqPanelW, 0), true);

            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(Constants::Theme::TextPrimary(), "%s", Loc::Get("UI_DSP_EQ_TITLE"));
            float presetComboW = (std::min)(168.0f * s, (std::max)(112.0f * s, ImGui::GetContentRegionAvail().x * 0.45f));
            float presetTargetX = ImGui::GetWindowContentRegionMax().x - presetComboW;
            ImGui::SameLine();
            if (ImGui::GetCursorPosX() + 8.0f * s <= presetTargetX) {
                ImGui::SetCursorPosX(presetTargetX);
            }
            ImGui::SetNextItemWidth(presetComboW);

            const char* eqPresetLabels[9] = {
                  Loc::Get("UI_EQ_PRESET_0"), Loc::Get("UI_EQ_PRESET_1"), Loc::Get("UI_EQ_PRESET_2"),
                  Loc::Get("UI_EQ_PRESET_3"), Loc::Get("UI_EQ_PRESET_4"), Loc::Get("UI_EQ_PRESET_5"),
                  Loc::Get("UI_EQ_PRESET_6"), Loc::Get("UI_EQ_PRESET_7"), Loc::Get("UI_EQ_PRESET_8")
            };
            if (ImGui::Combo("##EQPresets", &ctx.mainRenderer->m_currentEqPreset, eqPresetLabels, IM_ARRAYSIZE(eqPresetLabels))) {
                if (ctx.mainRenderer->m_currentEqPreset >= 0 && ctx.mainRenderer->m_currentEqPreset < 9) {
                    for (int i = 0; i < 10; ++i) {
                        ctx.engine->SetEQBand(i, Constants::EQ_PRESETS[ctx.mainRenderer->m_currentEqPreset][i]);
                    }
                }
            }

            ImGui::Spacing();
            const char* freqLabels[10] = { "31", "62", "125", "250", "500", "1K", "2K", "4K", "8K", "16K" };
            float eqGap = 4.0f * s;
            float bandW = (std::max)(28.0f * s, (ImGui::GetContentRegionAvail().x - eqGap * 9.0f) / 10.0f);
            float eqSliderH = (std::max)(160.0f * s, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeight() - ImGui::GetTextLineHeight() - ImGui::GetStyle().ItemSpacing.y * 3.0f);

            for (int i = 0; i < 10; i++) {
                ImGui::PushID(i);
                ImGui::BeginGroup();

                float gain = ctx.engine->GetEQBand(i);

                ImGui::PushFont(monoFont);
                char dbBuf[16];
                snprintf(dbBuf, sizeof(dbBuf), (gain > 0.05f) ? "+%.1f" : "%.1f", gain);
                ImGui::SetNextItemWidth(bandW);
                if (ImGui::InputText("##dbIn", dbBuf, sizeof(dbBuf), ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_EnterReturnsTrue)) {
                    float val = 0.0f;
                    if (sscanf_s(dbBuf, "%f", &val) == 1) {
                        val = (std::clamp)(val, -24.0f, 24.0f);
                        ctx.engine->SetEQBand(i, val);
                        ctx.mainRenderer->m_currentEqPreset = -1;
                    }
                }
                ImGui::PopFont();
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Loc::Get("UI_DSP_EQ_TIP"));

                if (ImGui::VSliderFloat("##eq", ImVec2(bandW, eqSliderH), &gain, -24.0f, 24.0f, "")) {
                    ctx.engine->SetEQBand(i, gain);
                    ctx.mainRenderer->m_currentEqPreset = -1;
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%.1f dB", gain);

                ImGui::PushFont(monoFont);
                float txtW = ImGui::CalcTextSize(freqLabels[i]).x;
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (std::max)(0.0f, (bandW - txtW) * 0.5f));
                ImGui::TextColored(Constants::Theme::TextMuted(), "%s", freqLabels[i]);
                ImGui::PopFont();

                ImGui::EndGroup();
                ImGui::PopID();

                if (i < 9) ImGui::SameLine(0, eqGap);
            }

            ImGui::EndChild();

            ImGui::SameLine(0, 8.0f * s);

            ImGui::BeginChild("DSPControls", ImVec2(0, 0), true);

            auto placeInlineSlider = [s](float minW = 112.0f) {
                ImGui::SameLine(0, 12.0f * s);
                if (ImGui::GetContentRegionAvail().x < minW * s) {
                    ImGui::NewLine();
                    ImGui::Indent(24.0f * s);
                    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
                    return true;
                }
                ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
                return false;
                };

            if (ImGui::BeginTabBar("DspRightTabs")) {
                std::string sfTab = std::string(Loc::Get("UI_DSP_SOUNDFIELD")) + "###DspTabSF";
                if (ImGui::BeginTabItem(sfTab.c_str())) {
                    ImGui::Spacing();
                    ImGui::BeginChild("DspSFBody", ImVec2(0, 0), false);

                    if (ImGui::BeginTable("DspTopToggleTable", 2, ImGuiTableFlags_SizingStretchSame)) {
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        bool monoBass = ctx.engine->GetMonoBassEnabled();
                        if (ImGui::Checkbox(Loc::Get("UI_DSP_MONO_BASS"), &monoBass)) {
                            ctx.engine->SetMonoBassEnabled(monoBass);
                        }
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Loc::Get("TT_DSP_MONO_BASS"));

                        ImGui::TableSetColumnIndex(1);
                        bool deMud = ctx.engine->GetDeMudEnabled();
                        if (ImGui::Checkbox(Loc::Get("UI_DSP_DE_MUD"), &deMud)) {
                            ctx.engine->SetDeMudEnabled(deMud);
                        }
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Loc::Get("TT_DSP_DE_MUD"));
                        ImGui::EndTable();
                    }

                    bool punch = ctx.engine->GetPunchBoosterEnabled();
                    if (ImGui::Checkbox(Loc::Get("UI_DSP_PUNCH"), &punch)) {
                        ctx.engine->SetPunchBoosterEnabled(punch);
                    }
                    if (punch) {
                        bool indented = placeInlineSlider();
                        float pAmount = ctx.engine->GetPunchAmount();
                        if (ImGui::SliderFloat("##PunchAmount", &pAmount, 0.0f, 1.0f, Loc::Get("UI_DSP_PUNCH_FMT"))) {
                            ctx.engine->SetPunchAmount(pAmount);
                        }
                        if (indented) ImGui::Unindent(24.0f * s);
                    }

                    bool exciter = ctx.engine->GetBassExciterEnabled();
                    if (ImGui::Checkbox(Loc::Get("UI_DSP_EXCITER"), &exciter)) {
                        ctx.engine->SetBassExciterEnabled(exciter);
                    }
                    if (exciter) {
                        bool indented = placeInlineSlider();
                        float bAmount = ctx.engine->GetBassExciterAmount();
                        if (ImGui::SliderFloat("##ExciterAmount", &bAmount, 0.0f, 1.0f, Loc::Get("UI_DSP_EXCITER_FMT"))) {
                            ctx.engine->SetBassExciterAmount(bAmount);
                        }
                        if (indented) ImGui::Unindent(24.0f * s);
                    }

                    bool air = ctx.engine->GetAirBandEnabled();
                    if (ImGui::Checkbox(Loc::Get("UI_DSP_AIR"), &air)) {
                        ctx.engine->SetAirBandEnabled(air);
                    }
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Loc::Get("TT_DSP_AIR"));

                    ImGui::Spacing();
                    ImGui::Separator();
                    ImGui::Spacing();

                    if (ImGui::BeginTable("DspSlidersTable", 2, ImGuiTableFlags_SizingStretchProp)) {
                        ImGui::TableSetupColumn("##Ctrl", ImGuiTableColumnFlags_WidthStretch, 1.3f);
                        ImGui::TableSetupColumn("##Lbl", ImGuiTableColumnFlags_WidthStretch, 1.0f);

                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        float width = ctx.engine->GetStereoWidth();
                        ImGui::SetNextItemWidth(-1.0f);
                        if (ImGui::SliderFloat("##StereoWidth", &width, 0.0f, 2.0f, Loc::Get("UI_DSP_WIDTH_FMT"))) {
                            ctx.engine->SetStereoWidth(width);
                        }
                        ImGui::TableSetColumnIndex(1);
                        ImGui::AlignTextToFramePadding();
                        ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_DSP_STEREO_WIDTH"));

                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::SetNextItemWidth(-1.0f);
                        const char* channelModesList[] = {
                            Loc::Get("UI_DSP_CH_STEREO"),
                            Loc::Get("UI_DSP_CH_MONO"),
                            Loc::Get("UI_DSP_CH_LEFT"),
                            Loc::Get("UI_DSP_CH_RIGHT"),
                            Loc::Get("UI_DSP_CH_INV")
                        };
                        if (ImGui::Combo("##StereoChannelMode", &ctx.mainRenderer->m_channelMode, channelModesList, IM_ARRAYSIZE(channelModesList))) {
                            ctx.engine->SetChannelMode(ctx.mainRenderer->m_channelMode);
                        }
                        ImGui::TableSetColumnIndex(1);
                        ImGui::AlignTextToFramePadding();
                        ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_DSP_CHANNEL_MODE"));

                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        float speed = ctx.decoder->GetPlaybackSpeed();
                        ImGui::SetNextItemWidth(-1.0f);
                        if (ImGui::SliderFloat("##PlaySpeed", &speed, 0.5f, 2.0f, Loc::Get("UI_DSP_SPEED_FMT"))) {
                            ctx.decoder->SetPlaybackSpeed(speed);
                        }
                        ImGui::TableSetColumnIndex(1);
                        ImGui::AlignTextToFramePadding();
                        ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_DSP_PLAY_SPEED"));

                        ImGui::EndTable();
                    }

                    if (ImGui::BeginTable("DspSpeedToggleTable", 2, ImGuiTableFlags_SizingStretchSame)) {
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        bool pitchShift = ctx.decoder->GetPitchShiftEnabled();
                        if (ImGui::Checkbox(Loc::Get("UI_DSP_PITCH_SHIFT"), &pitchShift)) {
                            ctx.decoder->SetPitchShiftEnabled(pitchShift);
                        }

                        ImGui::TableSetColumnIndex(1);
                        bool autoLoud = ctx.engine->GetAutoLoudness();
                        if (ImGui::Checkbox(Loc::Get("UI_DSP_AUTO_LOUDNESS"), &autoLoud)) {
                            ctx.engine->SetAutoLoudness(autoLoud);
                            if (autoLoud) {
                                ctx.mainRenderer->m_volumeBoostEnabled = false;
                                if (ctx.engine->GetMasterVolume() > 1.0f) ctx.engine->SetMasterVolume(1.0f);
                            }
                        }
                        ImGui::EndTable();
                    }

                    bool bassBoost = ctx.engine->GetBassBoostEnabled();
                    if (ImGui::Checkbox(Loc::Get("UI_DSP_PURE_BASS"), &bassBoost)) {
                        ctx.engine->SetBassBoostEnabled(bassBoost);
                    }
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Loc::Get("TT_DSP_PURE_BASS"));
                    if (bassBoost) {
                        bool indented = placeInlineSlider();
                        float bassLevel = ctx.engine->GetBassBoostLevel();
                        if (ImGui::SliderFloat("##BassLevel", &bassLevel, 0.0f, 24.0f, Loc::Get("UI_DSP_PURE_BASS_FMT"))) {
                            ctx.engine->SetBassBoostLevel(bassLevel);
                        }
                        if (indented) ImGui::Unindent(24.0f * s);
                    }

                    bool subDirect = ctx.engine->GetSubDirectEnabled();
                    if (ImGui::Checkbox(Loc::Get("UI_DSP_SUB_DIRECT"), &subDirect)) {
                        ctx.engine->SetSubDirectEnabled(subDirect);
                    }
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Loc::Get("TT_DSP_SUB_DIRECT"));
                    if (subDirect) {
                        bool indented = placeInlineSlider();
                        float subLevel = ctx.engine->GetSubDirectLevel() * 100.0f;
                        if (ImGui::SliderFloat("##SubLevel", &subLevel, 0.0f, 200.0f, Loc::Get("UI_DSP_SUB_LEVEL_FMT"))) {
                            ctx.engine->SetSubDirectLevel(subLevel / 100.0f);
                        }
                        if (indented) ImGui::Unindent(24.0f * s);
                    }

                    bool boost = ctx.mainRenderer->m_volumeBoostEnabled;
                    if (ImGui::Checkbox(Loc::Get("UI_DSP_VOL_OVERDRIVE"), &boost)) {
                        if (boost) {
                            ctx.mainRenderer->m_volumeBoostEnabled = true;
                            ctx.engine->SetAutoLoudness(false);
                            ctx.mainRenderer->m_showVolumeBoostWarningModal = true;
                        }
                        else {
                            ctx.mainRenderer->m_volumeBoostEnabled = false;
                            if (ctx.engine->GetMasterVolume() > 1.0f) {
                                ctx.engine->SetMasterVolume(1.0f);
                            }
                        }
                    }

                    ImGui::EndChild();
                    ImGui::EndTabItem();
                }

                std::string loopTab = std::string(Loc::Get("UI_DSP_AB_LOOP")) + "###DspTabAB";
                if (ImGui::BeginTabItem(loopTab.c_str())) {
                    ImGui::Spacing();
                    ImGui::BeginChild("DspABBody", ImVec2(0, 0), false);

                    double curPos = ctx.decoder->GetCurrentPositionInSeconds();
                    double duration = ctx.decoder->GetDurationInSeconds();

                    if (ImGui::Checkbox(Loc::Get("UI_DSP_ENABLE_AB"), &ctx.mainRenderer->m_abLoopEnabled)) {
                        if (ctx.mainRenderer->m_abLoopEnabled) {
                            if (ctx.mainRenderer->m_loopPointB <= ctx.mainRenderer->m_loopPointA) {
                                if (duration > 0.0) ctx.mainRenderer->m_loopPointB = duration;
                            }
                            if (curPos < ctx.mainRenderer->m_loopPointA || curPos >= ctx.mainRenderer->m_loopPointB) {
                                ctx.decoder->Seek(ctx.mainRenderer->m_loopPointA);
                            }
                        }
                    }

                    if (ImGui::Button(Loc::Get("UI_DSP_SET_A"), ImVec2(0, 28.0f * s))) {
                        ctx.mainRenderer->m_loopPointA = curPos;
                        if (ctx.mainRenderer->m_loopPointB <= ctx.mainRenderer->m_loopPointA) ctx.mainRenderer->m_loopPointB = (std::min)(ctx.mainRenderer->m_loopPointA + 30.0, duration);
                        ctx.mainRenderer->m_abLoopEnabled = true;
                    }
                    ImGui::SameLine(0, 8.0f * s);
                    if (ImGui::Button(Loc::Get("UI_DSP_SET_B"), ImVec2(0, 28.0f * s))) {
                        ctx.mainRenderer->m_loopPointB = curPos;
                        if (ctx.mainRenderer->m_loopPointB < ctx.mainRenderer->m_loopPointA) std::swap(ctx.mainRenderer->m_loopPointA, ctx.mainRenderer->m_loopPointB);
                        ctx.mainRenderer->m_abLoopEnabled = true;
                        if (curPos < ctx.mainRenderer->m_loopPointA || curPos >= ctx.mainRenderer->m_loopPointB) {
                            ctx.decoder->Seek(ctx.mainRenderer->m_loopPointA);
                        }
                    }
                    ImGui::SameLine(0, 8.0f * s);
                    if (ImGui::Button(Loc::Get("UI_DSP_RESET"), ImVec2(0, 28.0f * s))) {
                        ctx.mainRenderer->m_loopPointA = 0.0;
                        ctx.mainRenderer->m_loopPointB = 0.0;
                        ctx.mainRenderer->m_abLoopEnabled = false;
                        ctx.mainRenderer->m_isLoopSeeking = false;
                    }

                    ImGui::Spacing();
                    float fA = static_cast<float>(ctx.mainRenderer->m_loopPointA);
                    float fB = static_cast<float>(ctx.mainRenderer->m_loopPointB);
                    float fMax = static_cast<float>(duration > 0.0 ? duration : 1.0);

                    std::string loopStrA = "A: " + formatTime(ctx.mainRenderer->m_loopPointA);
                    std::string loopStrB = "B: " + formatTime(ctx.mainRenderer->m_loopPointB);

                    ImGui::PushFont(monoFont);
                    char bufA[32];
                    snprintf(bufA, sizeof(bufA), "%s", formatTime(ctx.mainRenderer->m_loopPointA).c_str());
                    ImGui::SetNextItemWidth(80.0f * s);
                    if (ImGui::InputText("##InputA", bufA, sizeof(bufA), ImGuiInputTextFlags_EnterReturnsTrue)) {
                        ctx.mainRenderer->m_loopPointA = parseTimeStr(bufA);
                        if (ctx.mainRenderer->m_loopPointB < ctx.mainRenderer->m_loopPointA) ctx.mainRenderer->m_loopPointB = ctx.mainRenderer->m_loopPointA;
                        ctx.mainRenderer->m_abLoopEnabled = true;
                        if (curPos < ctx.mainRenderer->m_loopPointA || curPos >= ctx.mainRenderer->m_loopPointB) {
                            ctx.decoder->Seek(ctx.mainRenderer->m_loopPointA);
                        }
                    }
                    ImGui::SameLine(0, 8.0f * s);
                    ImGui::SetNextItemWidth(-1.0f);
                    if (ImGui::SliderFloat("##LoopA", &fA, 0.0f, fMax, loopStrA.c_str(), ImGuiSliderFlags_NoInput)) {
                        ctx.mainRenderer->m_loopPointA = static_cast<double>(fA);
                        if (ctx.mainRenderer->m_loopPointB < ctx.mainRenderer->m_loopPointA) ctx.mainRenderer->m_loopPointB = ctx.mainRenderer->m_loopPointA;
                        if (ctx.mainRenderer->m_abLoopEnabled && (curPos < ctx.mainRenderer->m_loopPointA || curPos >= ctx.mainRenderer->m_loopPointB)) {
                            ctx.decoder->Seek(ctx.mainRenderer->m_loopPointA);
                        }
                    }

                    char bufB[32];
                    snprintf(bufB, sizeof(bufB), "%s", formatTime(ctx.mainRenderer->m_loopPointB).c_str());
                    ImGui::SetNextItemWidth(80.0f * s);
                    if (ImGui::InputText("##InputB", bufB, sizeof(bufB), ImGuiInputTextFlags_EnterReturnsTrue)) {
                        ctx.mainRenderer->m_loopPointB = parseTimeStr(bufB);
                        if (ctx.mainRenderer->m_loopPointB < ctx.mainRenderer->m_loopPointA) ctx.mainRenderer->m_loopPointA = ctx.mainRenderer->m_loopPointB;
                        ctx.mainRenderer->m_abLoopEnabled = true;
                        if (curPos >= ctx.mainRenderer->m_loopPointB) {
                            ctx.decoder->Seek(ctx.mainRenderer->m_loopPointA);
                        }
                    }
                    ImGui::SameLine(0, 8.0f * s);
                    ImGui::SetNextItemWidth(-1.0f);
                    if (ImGui::SliderFloat("##LoopB", &fB, 0.0f, fMax, loopStrB.c_str(), ImGuiSliderFlags_NoInput)) {
                        ctx.mainRenderer->m_loopPointB = static_cast<double>(fB);
                        if (ctx.mainRenderer->m_loopPointB < ctx.mainRenderer->m_loopPointA) ctx.mainRenderer->m_loopPointA = ctx.mainRenderer->m_loopPointB;
                        if (ctx.mainRenderer->m_abLoopEnabled && curPos >= ctx.mainRenderer->m_loopPointB) {
                            ctx.decoder->Seek(ctx.mainRenderer->m_loopPointA);
                        }
                    }
                    ImGui::PopFont();

                    ImGui::Spacing();
                    ImGui::Separator();
                    ImGui::Spacing();

                    float safeDt = (std::clamp)(ImGui::GetIO().DeltaTime, 0.0f, 0.1f);
                    float vuDecay = 1.6f * safeDt;
                    float realL = ctx.engine->GetVULeft();
                    float realR = ctx.engine->GetVURight();
                    ctx.mainRenderer->m_smoothVuL = (std::max)(realL, (std::max)(0.0f, ctx.mainRenderer->m_smoothVuL - vuDecay));
                    ctx.mainRenderer->m_smoothVuR = (std::max)(realR, (std::max)(0.0f, ctx.mainRenderer->m_smoothVuR - vuDecay));

                    ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_DSP_TRUE_PEAK"));
                    float vuL = (std::clamp)(ctx.mainRenderer->m_smoothVuL, 0.0f, 1.0f);
                    float vuR = (std::clamp)(ctx.mainRenderer->m_smoothVuR, 0.0f, 1.0f);

                    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, (vuL > 0.92f) ? Constants::Theme::WarningRed() : Constants::Theme::Accent());
                    ImGui::ProgressBar(vuL, ImVec2(-1.0f, 8.0f * s), "");
                    ImGui::PopStyleColor();

                    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, (vuR > 0.92f) ? Constants::Theme::WarningRed() : Constants::Theme::Accent());
                    ImGui::ProgressBar(vuR, ImVec2(-1.0f, 8.0f * s), "");
                    ImGui::PopStyleColor();

                    ImGui::EndChild();
                    ImGui::EndTabItem();
                }

                ImGui::EndTabBar();
            }

            ImGui::EndChild();

            if (ctx.mainRenderer->m_showVolumeBoostWarningModal) {
                ImGui::OpenPopup(Loc::Get("UI_VOL_WARN_TITLE"));
                ctx.mainRenderer->m_showVolumeBoostWarningModal = false;
            }

            if (ImGui::BeginPopupModal(Loc::Get("UI_VOL_WARN_TITLE"), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize)) {
                LockPopupNoMove();
                ImGui::TextColored(Constants::Theme::HighlightYellow(), "%s", Loc::Get("UI_VOL_WARN_HEADER"));
                ImGui::Separator();
                ImGui::Spacing();

                ImGui::TextColored(Constants::Theme::TextPrimary(), "%s", Loc::Get("UI_VOL_WARN_DESC"));
                ImGui::Spacing();
                ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_VOL_WARN_1"));
                ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_VOL_WARN_2"));
                ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_VOL_WARN_3"));
                ImGui::Spacing();
                ImGui::TextColored(Constants::Theme::TextMuted(), "%s", Loc::Get("UI_VOL_WARN_FOOTER"));

                ImGui::Spacing();
                ImGui::Separator();
                ImGui::Spacing();

                std::string warnBtnStr = Loc::Get("UI_VOL_WARN_BTN");
                float warnBtnW = ImGui::CalcTextSize(warnBtnStr.c_str()).x + ImGui::GetStyle().FramePadding.x * 2.0f;
                ImGui::SetCursorPosX((ImGui::GetWindowWidth() - warnBtnW) * 0.5f);
                ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::Accent());
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::AccentHover());
                ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextOnAccent());
                if (ImGui::Button(warnBtnStr.c_str(), ImVec2(0, 32.0f * s))) {
                    ImGui::CloseCurrentPopup();
                }
                ImGui::PopStyleColor(3);
                ImGui::EndPopup();
            }

            ImGui::EndPopup();
        }
    }
}