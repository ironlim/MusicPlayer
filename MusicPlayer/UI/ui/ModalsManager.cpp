#include "ModalsManager.h"
#include "../UIRenderer.h"
#include "../../Core/LocalizationManager.h"
#include "../../Core/AppConstants.h"
#include "../../Core/ConfigManager.h"
#include "../../Utils/CommonUtils.h"
#include "../../Utils/MetadataReader.h"
#include "../../Utils/AlbumArtLoader.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <shlobj.h>
#include <commdlg.h>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <regex>
#include <complex>
#include <onnxruntime_cxx_api.h>
#include <dml_provider_factory.h>

#define TAGLIB_STATIC
#include <taglib/fileref.h>
#include <taglib/tag.h>

namespace {
    static inline void LockPopupNoMove() {
        if (ImGuiWindow* win = ImGui::GetCurrentWindow()) {
            win->Flags |= ImGuiWindowFlags_NoMove;
        }
    }
}

namespace Audio {

    void ModalsManager::Render(const UIContext& ctx) {
        RenderSleepTimerModal(ctx);
        RenderPropertiesModal(ctx);
        RenderRealFileModals(ctx);
        RenderConverterModal(ctx);
        RenderAiSeparatorModal(ctx);
        RenderNetworkStreamModal(ctx);
        RenderLiveDvrModal(ctx);
        RenderBatchTagEditorModal(ctx);
        RenderTabColorModal(ctx);
        RenderAboutModal(ctx);
        RenderTagEditorModal(ctx);
        RenderSettingsModal(ctx);
    }
    void ModalsManager::RenderSleepTimerModal(const UIContext& ctx) {
        const float s = ctx.mainRenderer->GetDpiScale();
        ImFont* monoFont = Constants::GetUiFonts().SafeMono();
        ImFont* titleFont = Constants::GetUiFonts().SafeTitle();

        std::string timerTitle = std::string(ICON_FA_CLOCK " ") + Loc::Get("UI_TIMER_TITLE");
        if (ctx.mainRenderer->m_showTimerModal) {
            ImGui::OpenPopup(timerTitle.c_str());
            ctx.mainRenderer->m_showTimerModal = false;
        }

        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const float modalW = (std::min)(520.0f * s, vp->WorkSize.x * 0.90f);
        ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.85f));

        bool isOpen = true;
        if (ImGui::BeginPopupModal(timerTitle.c_str(), &isOpen, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse)) {
            LockPopupNoMove();
            if (!isOpen) ImGui::CloseCurrentPopup();

            const float btnH = 32.0f * s;

            if (ctx.mainRenderer->m_timerEnabled) {
                int totalSec = static_cast<int>(ctx.mainRenderer->m_timerRemainingSeconds);
                int h = totalSec / 3600;
                int m = (totalSec % 3600) / 60;
                int sec = totalSec % 60;

                char timeBuf[64];
                if (h > 0) snprintf(timeBuf, sizeof(timeBuf), "%02d:%02d:%02d", h, m, sec);
                else snprintf(timeBuf, sizeof(timeBuf), "%02d:%02d", m, sec);

                ImGui::Spacing();
                ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_TIMER_RUNNING"));

                ImGui::Spacing();
                ImGui::PushFont(titleFont);
                float availW = ImGui::GetContentRegionAvail().x;
                float txtW = ImGui::CalcTextSize(timeBuf).x;
                ImGui::SetCursorPosX((std::max)(0.0f, (availW - txtW) * 0.5f));
                ImGui::TextColored(Constants::Theme::HighlightYellow(), "%s", timeBuf);
                ImGui::PopFont();

                float progress = (ctx.mainRenderer->m_timerTotalSeconds > 0.0f) ? (ctx.mainRenderer->m_timerRemainingSeconds / ctx.mainRenderer->m_timerTotalSeconds) : 0.0f;
                ImGui::PushStyleColor(ImGuiCol_PlotHistogram, Constants::Theme::Accent());
                ImGui::ProgressBar((std::clamp)(progress, 0.0f, 1.0f), ImVec2(-1.0f, 12.0f * s), "");
                ImGui::PopStyleColor();

                ImGui::Spacing();
                const char* actionNames[] = { Loc::Get("UI_TIMER_ACT_PAUSE"), Loc::Get("UI_TIMER_ACT_EXIT"), Loc::Get("UI_TIMER_ACT_SLEEP"), Loc::Get("UI_TIMER_ACT_SHUTDOWN") };
                ImGui::TextColored(Constants::Theme::TextSecondary(), "%s %s", Loc::Get("UI_TIMER_ACTION"), actionNames[(std::clamp)(ctx.mainRenderer->m_timerAction, 0, 3)]);

                if (ctx.mainRenderer->m_timerStopAfterTrack) {
                    ImGui::TextColored(Constants::Theme::Accent(), "%s", Loc::Get("UI_TIMER_WAIT_TRACK_DESC"));
                }

                ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

                if (ImGui::Button(Loc::Get("UI_TIMER_CANCEL"), ImVec2(0, btnH))) {
                    ctx.mainRenderer->m_timerEnabled = false;
                    ctx.mainRenderer->m_timerRemainingSeconds = 0.0f;
                    ctx.engine->SetMasterVolume(ctx.mainRenderer->m_preTimerVolume);
                }
                ImGui::SameLine(0, 8.0f * s);
                if (ImGui::Button(Loc::Get("UI_TIMER_CLOSE"), ImVec2(0, btnH))) {
                    ImGui::CloseCurrentPopup();
                }
            }
            else {
                ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_TIMER_PRESET"));

                const int presets[] = { 15, 30, 45, 60, 90, 120 };
                ImGui::PushFont(monoFont);
                for (int i = 0; i < 6; ++i) {
                    char pLabel[32];
                    snprintf(pLabel, sizeof(pLabel), "%dm##pre%d", presets[i], i);
                    bool isSel = (ctx.mainRenderer->m_customTimerMinutes == presets[i]);
                    if (isSel) {
                        ImGui::PushStyleColor(ImGuiCol_Border, Constants::Theme::AccentSoft(0.60f));
                        ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::Accent());
                    }
                    if (ImGui::Button(pLabel, ImVec2(0, 28.0f * s))) {
                        ctx.mainRenderer->m_customTimerMinutes = presets[i];
                    }
                    if (isSel) ImGui::PopStyleColor(2);
                    if (i < 5) ImGui::SameLine(0, 8.0f * s);
                }
                ImGui::PopFont();

                ImGui::Spacing();
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_TIMER_CUSTOM"));
                ImGui::SameLine(0, 8.0f * s);
                ImGui::SetNextItemWidth(192.0f * s);
                ImGui::SliderInt("##TimerMinSlider", &ctx.mainRenderer->m_customTimerMinutes, 1, 360, Loc::Get("UI_TIMER_MINS_FMT"));

                ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

                ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_TIMER_DO_THIS"));
                if (ImGui::BeginTable("TimerActionTable", 2, ImGuiTableFlags_SizingStretchSame)) {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::RadioButton(Loc::Get("UI_TIMER_ACT_PAUSE"), &ctx.mainRenderer->m_timerAction, 0);
                    ImGui::TableSetColumnIndex(1);
                    ImGui::RadioButton(Loc::Get("UI_TIMER_ACT_EXIT"), &ctx.mainRenderer->m_timerAction, 1);

                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::RadioButton(Loc::Get("UI_TIMER_ACT_SLEEP"), &ctx.mainRenderer->m_timerAction, 2);
                    ImGui::TableSetColumnIndex(1);
                    ImGui::RadioButton(Loc::Get("UI_TIMER_ACT_SHUTDOWN"), &ctx.mainRenderer->m_timerAction, 3);
                    ImGui::EndTable();
                }

                ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

                ImGui::Checkbox(Loc::Get("UI_TIMER_FADE_OUT"), &ctx.mainRenderer->m_timerFadeOut);
                ImGui::Checkbox(Loc::Get("UI_TIMER_WAIT_TRACK"), &ctx.mainRenderer->m_timerStopAfterTrack);

                ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

                ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::Accent());
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::AccentHover());
                ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextOnAccent());
                if (ImGui::Button(Loc::Get("UI_TIMER_START"), ImVec2(0, btnH))) {
                    ctx.mainRenderer->m_preTimerVolume = ctx.engine->GetMasterVolume();
                    ctx.mainRenderer->m_timerTotalSeconds = static_cast<float>(ctx.mainRenderer->m_customTimerMinutes * 60);
                    ctx.mainRenderer->m_timerRemainingSeconds = ctx.mainRenderer->m_timerTotalSeconds;
                    ctx.mainRenderer->m_timerEnabled = true;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::PopStyleColor(3);

                ImGui::SameLine(0, 8.0f * s);
                if (ImGui::Button(Loc::Get("UI_TIMER_CANCEL"), ImVec2(0, btnH))) {
                    ImGui::CloseCurrentPopup();
                }
            }
            ImGui::EndPopup();
        }
    }

    void ModalsManager::RenderPropertiesModal(const UIContext& ctx) {
        const float s = ctx.mainRenderer->GetDpiScale();
        ImFont* monoFont = Constants::GetUiFonts().SafeMono();

        std::string propTitle = std::string(ICON_FA_FILE_AUDIO " ") + Loc::Get("UI_PROP_TITLE");
        if (ctx.mainRenderer->m_showPropertiesModal) {
            ImGui::OpenPopup(propTitle.c_str());
            ctx.mainRenderer->m_showPropertiesModal = false;
        }

        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const float modalW = (std::min)(620.0f * s, vp->WorkSize.x * 0.90f);
        ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.85f));

        bool isOpen = true;
        if (ImGui::BeginPopupModal(propTitle.c_str(), &isOpen, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse)) {
            LockPopupNoMove();
            if (!isOpen) ImGui::CloseCurrentPopup();
            auto renderPropCell = [&](const char* label, const char* val, bool isMono = false) {
                ImGui::TextColored(Constants::Theme::TextMuted(), "%s", label);
                if (isMono) ImGui::PushFont(monoFont);
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextColored(Constants::Theme::TextPrimary(), "%s", (val && val[0] != '\0') ? val : "-");
                ImGui::PopTextWrapPos();
                if (isMono) ImGui::PopFont();
                ImGui::Spacing();
                };

            if (ImGui::BeginTable("PropsGridTable", 2, ImGuiTableFlags_SizingStretchSame)) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0); renderPropCell(Loc::Get("UI_PROP_TITLE_FIELD"), ctx.mainRenderer->m_currentProperties.title.c_str());
                ImGui::TableSetColumnIndex(1); renderPropCell(Loc::Get("UI_PROP_ARTISTS"), ctx.mainRenderer->m_currentProperties.artist.c_str());

                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0); renderPropCell(Loc::Get("UI_PROP_ALBUM_FIELD"), ctx.mainRenderer->m_currentProperties.album.c_str());
                ImGui::TableSetColumnIndex(1); renderPropCell(Loc::Get("UI_PROP_ALBUM_ARTIST"), ctx.mainRenderer->m_currentProperties.albumArtist.c_str());

                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0); renderPropCell(Loc::Get("UI_PROP_TRACK_NUM"), ctx.mainRenderer->m_currentProperties.trackNumber.c_str(), true);
                ImGui::TableSetColumnIndex(1); renderPropCell(Loc::Get("UI_PROP_DURATION_FIELD"), ctx.mainRenderer->m_currentProperties.duration.c_str(), true);

                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0); renderPropCell(Loc::Get("UI_PROP_GENRE"), ctx.mainRenderer->m_currentProperties.genre.c_str());
                ImGui::TableSetColumnIndex(1); renderPropCell(Loc::Get("UI_PROP_YEAR"), ctx.mainRenderer->m_currentProperties.year.c_str(), true);

                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0); renderPropCell(Loc::Get("UI_PROP_BITRATE"), ctx.mainRenderer->m_currentProperties.bitrate.c_str(), true);
                ImGui::TableSetColumnIndex(1); renderPropCell(Loc::Get("UI_PROP_ITEM_TYPE"), ctx.mainRenderer->m_currentProperties.fileType.c_str(), true);

                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0); renderPropCell(Loc::Get("UI_PROP_FILE_SIZE"), ctx.mainRenderer->m_currentProperties.fileSize.c_str(), true);
                ImGui::TableSetColumnIndex(1);
                std::string audioSpecs = ctx.mainRenderer->m_currentProperties.sampleRate + "  |  " + ctx.mainRenderer->m_currentProperties.channels;
                renderPropCell(Loc::Get("UI_PROP_AUDIO_SPECS"), audioSpecs.c_str(), true);
                ImGui::EndTable();
            }

            ImGui::Separator(); ImGui::Spacing();

            ImGui::TextColored(Constants::Theme::TextMuted(), "%s", Loc::Get("UI_PROP_FILE_LOC"));
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextColored(Constants::Theme::TextPrimary(), "%s", ctx.mainRenderer->m_currentProperties.filePath.c_str());
            ImGui::PopTextWrapPos();

            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::Accent());
            float openLocW = ImGui::CalcTextSize(Loc::Get("UI_PROP_OPEN_LOC")).x + 8.0f * s;
            if (ImGui::Selectable(Loc::Get("UI_PROP_OPEN_LOC"), false, ImGuiSelectableFlags_None, ImVec2(openLocW, 20.0f * s))) {
                std::wstring wPath = CommonUtils::Utf8ToWide(ctx.mainRenderer->m_currentProperties.filePath);
                std::wstring param = L"/select,\"" + wPath + L"\"";
                ShellExecuteW(nullptr, L"open", L"explorer.exe", param.c_str(), nullptr, SW_SHOW);
            }
            if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::PopStyleColor();

            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

            if (ImGui::Button(Loc::Get("UI_PROP_CLOSE"), ImVec2(0, 32.0f * s))) {
                ImGui::CloseCurrentPopup();
            }

            ImGui::EndPopup();
        }
    }

    void ModalsManager::RenderRealFileModals(const UIContext& ctx) {
        const float s = ctx.mainRenderer->GetDpiScale();
        if (ctx.mainRenderer->m_showRealRenameModal) {
            ImGui::OpenPopup(Loc::Get("UI_FILE_RENAME_TITLE"));
            ctx.mainRenderer->m_showRealRenameModal = false;
        }

        if (ImGui::BeginPopupModal(Loc::Get("UI_FILE_RENAME_TITLE"), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize)) {
            LockPopupNoMove();
            ImGui::TextColored(Constants::Theme::TextPrimary(), "%s", Loc::Get("UI_FILE_RENAME_TITLE"));
            ImGui::Separator(); ImGui::Spacing();

            ImGui::PushTextWrapPos(380.0f * s);
            ImGui::TextColored(Constants::Theme::TextMuted(), "%s", ctx.mainRenderer->m_renameTargetFilePath.c_str());
            ImGui::PopTextWrapPos();
            ImGui::Spacing();

            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_FILE_RENAME_NEW"));
            ImGui::SetNextItemWidth(360.0f * s);
            ImGui::InputText("##NewFileName", ctx.mainRenderer->m_newFileNameInput, sizeof(ctx.mainRenderer->m_newFileNameInput));

            if (!ctx.mainRenderer->m_renameErrorMsg.empty()) {
                ImGui::Spacing();
                ImGui::TextColored(Constants::Theme::WarningRed(), "%s", ctx.mainRenderer->m_renameErrorMsg.c_str());
            }

            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

            ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::Accent());
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::AccentHover());
            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextOnAccent());
            if (ImGui::Button(Loc::Get("UI_FILE_RENAME_BTN"), ImVec2(0, 32.0f * s))) {
                std::string newName = ctx.mainRenderer->m_newFileNameInput;
                if (newName.empty() || newName.find_first_of("\\/:*?\"<>|") != std::string::npos) {
                    ctx.mainRenderer->m_renameErrorMsg = Loc::Get("UI_ERR_INVALID_NAME");
                }
                else {
                    try {
                        std::filesystem::path oldP(CommonUtils::Utf8ToWide(ctx.mainRenderer->m_renameTargetFilePath));
                        std::wstring newFilenameW = CommonUtils::Utf8ToWide(newName) + oldP.extension().wstring();
                        std::filesystem::path newP = oldP.parent_path() / newFilenameW;
                        std::string newFilePathUtf8 = CommonUtils::WideToUtf8(newP.wstring());

                        if (std::filesystem::exists(newP) && newP != oldP) {
                            ctx.mainRenderer->m_renameErrorMsg = Loc::Get("UI_ERR_FILE_EXISTS");
                        }
                        else {
                            std::string curPlayPath = ctx.mainRenderer->GetCurrentPlayingFilePath();
                            bool isCurrentlyPlaying = (!curPlayPath.empty() && curPlayPath == ctx.mainRenderer->m_renameTargetFilePath);
                            double lastPlayPos = 0.0;

                            if (isCurrentlyPlaying) {
                                lastPlayPos = ctx.decoder->GetCurrentPositionInSeconds();
                                ctx.engine->Stop();
                                ctx.decoder->Close();
                                ctx.mainRenderer->m_waveformGen.Cancel();
                            }

                            std::error_code ec;
                            std::filesystem::rename(oldP, newP, ec);

                            if (ec) {
                                ctx.mainRenderer->m_renameErrorMsg = std::string(Loc::Get("UI_ERR_SYS")) + ec.message() + Loc::Get("UI_ERR_LOCKED");
                                if (isCurrentlyPlaying) {
                                    ctx.decoder->OpenFile(ctx.mainRenderer->m_renameTargetFilePath);
                                    ctx.decoder->StartDecoding(&ctx.engine->GetRingBuffer(), lastPlayPos);
                                    ctx.engine->Start();
                                }
                            }
                            else {
                                if (ctx.db) ctx.db->UpdateTrackFilePath(ctx.mainRenderer->m_renameTargetFilePath, newFilePathUtf8);

                                if (isCurrentlyPlaying) {
                                    {
                                        std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_trackStateMutex);
                                        ctx.mainRenderer->m_currentPlayingFilePath = newFilePathUtf8;
                                        ctx.mainRenderer->m_currentPlayingTrack.filepath = newFilePathUtf8;
                                    }
                                    ctx.decoder->OpenFile(newFilePathUtf8);
                                    ctx.decoder->StartDecoding(&ctx.engine->GetRingBuffer(), lastPlayPos);
                                    ctx.engine->Start();
                                }

                                ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
                                ImGui::CloseCurrentPopup();
                            }
                        }
                    }
                    catch (const std::exception& e) {
                        ctx.mainRenderer->m_renameErrorMsg = std::string("Exception: ") + e.what();
                    }
                }
            }
            ImGui::PopStyleColor(3);

            ImGui::SameLine(0, 8.0f * s);
            if (ImGui::Button(Loc::Get("UI_BATCH_CANCEL"), ImVec2(0, 32.0f * s))) {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }

        if (ctx.mainRenderer->m_showRealDeleteModal) {
            ImGui::OpenPopup(Loc::Get("UI_FILE_DEL_TITLE"));
            ctx.mainRenderer->m_showRealDeleteModal = false;
        }

        if (ImGui::BeginPopupModal(Loc::Get("UI_FILE_DEL_TITLE"), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize)) {
            LockPopupNoMove();
            ImGui::TextColored(Constants::Theme::WarningRed(), "%s", Loc::Get("UI_FILE_DEL_TITLE"));
            ImGui::Separator(); ImGui::Spacing();

            ImGui::TextColored(Constants::Theme::TextPrimary(), "%s", Loc::Get("UI_FILE_DEL_DESC"));
            ImGui::Spacing();
            ImGui::TextColored(Constants::Theme::TextPrimary(), "%s", ctx.mainRenderer->m_deleteTargetTitle.c_str());
            ImGui::PushTextWrapPos(400.0f * s);
            ImGui::TextColored(Constants::Theme::TextMuted(), "%s", ctx.mainRenderer->m_deleteTargetFilePath.c_str());
            ImGui::PopTextWrapPos();
            ImGui::Spacing();
            ImGui::TextColored(Constants::Theme::HighlightYellow(), "%s", Loc::Get("UI_FILE_DEL_WARN"));

            if (!ctx.mainRenderer->m_deleteErrorMsg.empty()) {
                ImGui::Spacing();
                ImGui::TextColored(Constants::Theme::WarningRed(), "%s", ctx.mainRenderer->m_deleteErrorMsg.c_str());
            }

            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

            ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::WarningRed());
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.95f, 0.35f, 0.37f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.75f, 0.22f, 0.24f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextPrimary());
            if (ImGui::Button(Loc::Get("UI_FILE_DEL_BTN"), ImVec2(0, 32.0f * s))) {
                std::string curPlayPath = ctx.mainRenderer->GetCurrentPlayingFilePath();
                bool isCurrentlyPlaying = (!curPlayPath.empty() && curPlayPath == ctx.mainRenderer->m_deleteTargetFilePath);

                if (isCurrentlyPlaying) {
                    ctx.engine->Stop();
                    ctx.decoder->Close();
                    ctx.mainRenderer->m_waveformGen.Cancel();
                    {
                        std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_trackStateMutex);
                        ctx.mainRenderer->m_currentPlayingFilePath.clear();
                        ctx.mainRenderer->m_currentPlayingTrack = TrackMetadata();
                    }
                    AlbumArtLoader::ReleaseTexture(ctx.mainRenderer->m_albumArtTexture);
                }

                std::wstring wPath = CommonUtils::Utf8ToWide(ctx.mainRenderer->m_deleteTargetFilePath);
                wPath.push_back(L'\0');

                SHFILEOPSTRUCTW fileOp = { 0 };
                fileOp.wFunc = FO_DELETE;
                fileOp.pFrom = wPath.c_str();
                fileOp.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT;

                int res = SHFileOperationW(&fileOp);
                if (res == 0 && !fileOp.fAnyOperationsAborted) {
                    if (ctx.db) ctx.db->DeleteTrack(ctx.mainRenderer->m_deleteTargetFilePath);
                    ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
                    ImGui::CloseCurrentPopup();
                }
                else {
                    std::error_code ec;
                    if (std::filesystem::remove(CommonUtils::Utf8ToWide(ctx.mainRenderer->m_deleteTargetFilePath), ec)) {
                        if (ctx.db) ctx.db->DeleteTrack(ctx.mainRenderer->m_deleteTargetFilePath);
                        ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
                        ImGui::CloseCurrentPopup();
                    }
                    else {
                        ctx.mainRenderer->m_deleteErrorMsg = std::string(Loc::Get("UI_ERR_DEL_FAIL")) + ec.message() + Loc::Get("UI_ERR_IN_USE");
                    }
                }
            }
            ImGui::PopStyleColor(4);

            ImGui::SameLine(0, 8.0f * s);
            if (ImGui::Button(Loc::Get("UI_BATCH_CANCEL"), ImVec2(0, 32.0f * s))) {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }

    void ModalsManager::RenderConverterModal(const UIContext& ctx) {
        const float s = ctx.mainRenderer->GetDpiScale();
        std::string convTitle = std::string(ICON_FA_FILE_AUDIO " ") + Loc::Get("UI_CONV_TITLE");
        if (ctx.mainRenderer->m_showConverterModal) {
            ImGui::OpenPopup(convTitle.c_str());
            ctx.mainRenderer->m_showConverterModal = false;
        }

        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const float modalW = (std::min)(540.0f * s, vp->WorkSize.x * 0.90f);
        ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.85f));

        if (ImGui::BeginPopupModal(convTitle.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse)) {
            LockPopupNoMove();
            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_CONV_SOURCE"));
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextColored(Constants::Theme::TextPrimary(), "%s", ctx.mainRenderer->m_converterSourcePath.c_str());
            ImGui::PopTextWrapPos();

            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_CONV_TARGET"));
            ImGui::SameLine(0, 12.0f * s);
            ImGui::SetNextItemWidth((std::min)(224.0f * s, (std::max)(140.0f * s, ImGui::GetContentRegionAvail().x)));
            const char* formats[] = { Loc::Get("UI_CONV_FMT_MP3"), Loc::Get("UI_CONV_FMT_FLAC"), Loc::Get("UI_CONV_FMT_WAV") };
            ImGui::Combo("##ConvFormat", &ctx.mainRenderer->m_converterTargetFormat, formats, IM_ARRAYSIZE(formats));

            if (ctx.mainRenderer->m_converterTargetFormat == 0) {
                ImGui::Spacing();
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_CONV_QUALITY"));
                ImGui::SameLine(0, 12.0f * s);
                ImGui::SetNextItemWidth((std::min)(224.0f * s, (std::max)(140.0f * s, ImGui::GetContentRegionAvail().x)));
                const char* qualities[] = { Loc::Get("UI_CONV_QUAL_320"), Loc::Get("UI_CONV_QUAL_V0"), Loc::Get("UI_CONV_QUAL_192") };
                ImGui::Combo("##ConvQuality", &ctx.mainRenderer->m_converterQuality, qualities, IM_ARRAYSIZE(qualities));
            }
            else if (ctx.mainRenderer->m_converterTargetFormat == 1) {
                ImGui::Spacing();
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextColored(Constants::Theme::TextMuted(), "%s", Loc::Get("UI_CONV_FLAC_NOTE"));
                ImGui::PopTextWrapPos();
            }
            else {
                ImGui::Spacing();
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextColored(Constants::Theme::TextMuted(), "%s", Loc::Get("UI_CONV_WAV_NOTE"));
                ImGui::PopTextWrapPos();
            }

            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

            if (ctx.mainRenderer->m_isConverting.load()) {
                ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_CONV_CONVERTING"));
                ImGui::PushStyleColor(ImGuiCol_PlotHistogram, Constants::Theme::Accent());
                ImGui::ProgressBar(-1.0f, ImVec2(-1.0f, 14.0f * s), "");
                ImGui::PopStyleColor();
            }
            else {
                std::string convStatusCopy;
                {
                    std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_workerStatusMutex);
                    convStatusCopy = ctx.mainRenderer->m_converterStatus;
                }
                if (!convStatusCopy.empty()) {
                    if (convStatusCopy.find("Failed") != std::string::npos) {
                        ImGui::TextColored(Constants::Theme::WarningRed(), "%s", convStatusCopy.c_str());
                    }
                    else {
                        ImGui::TextColored(Constants::Theme::SuccessGreen(), "%s", convStatusCopy.c_str());
                    }
                }
            }

            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

            ImGui::BeginDisabled(ctx.mainRenderer->m_isConverting.load());
            ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::Accent());
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::AccentHover());
            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextOnAccent());
            std::string startBtn = std::string(ICON_FA_COMPACT_DISC " ") + Loc::Get("UI_CONV_START");
            if (ImGui::Button(startBtn.c_str(), ImVec2(0, 32.0f * s))) {
                ctx.mainRenderer->m_isConverting.store(true);
                {
                    std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_workerStatusMutex);
                    ctx.mainRenderer->m_converterStatus.clear();
                }
                std::string src = ctx.mainRenderer->m_converterSourcePath;
                int fmt = ctx.mainRenderer->m_converterTargetFormat;
                int q = ctx.mainRenderer->m_converterQuality;

                if (ctx.mainRenderer->m_converterThread.joinable()) ctx.mainRenderer->m_converterThread.join();
                ctx.mainRenderer->m_converterThread = std::thread([ctx, src, fmt, q]() {
                    std::string toolsDir = ConfigManager::GetToolsDirectory();
                    std::string ffmpegPath = toolsDir + "\\ffmpeg.exe";

                    std::filesystem::path p(CommonUtils::Utf8ToWide(src));
                    std::wstring ext = (fmt == 0) ? L".mp3" : (fmt == 1 ? L".flac" : L".wav");
                    std::filesystem::path outPath = p.parent_path() / (p.stem().wstring() + L"_converted" + ext);

                    std::string cmd = "\"" + ffmpegPath + "\" -y -i \"" + src + "\" ";
                    if (fmt == 0) {
                        if (q == 0) cmd += std::string(Constants::FFMPEG_ARGS_MP3_320) + " ";
                        else if (q == 1) cmd += std::string(Constants::FFMPEG_ARGS_MP3_V0) + " ";
                        else cmd += std::string(Constants::FFMPEG_ARGS_MP3_192) + " ";
                    }
                    else if (fmt == 1) {
                        cmd += std::string(Constants::FFMPEG_ARGS_FLAC) + " ";
                    }
                    else if (fmt == 2) {
                        cmd += std::string(Constants::FFMPEG_ARGS_WAV) + " ";
                    }
                    cmd += "\"" + CommonUtils::WideToUtf8(outPath.wstring()) + "\"";

                    STARTUPINFOW si = { sizeof(si) };
                    si.dwFlags = STARTF_USESHOWWINDOW;
                    si.wShowWindow = SW_HIDE;
                    PROCESS_INFORMATION pi = { 0 };
                    std::wstring wcmd = CommonUtils::Utf8ToWide(cmd);
                    std::vector<wchar_t> cmdBuf(wcmd.begin(), wcmd.end());
                    cmdBuf.push_back(L'\0');

                    if (CreateProcessW(NULL, cmdBuf.data(), NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
                        WaitForSingleObject(pi.hProcess, INFINITE);
                        CloseHandle(pi.hProcess);
                        CloseHandle(pi.hThread);
                        {
                            std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_workerStatusMutex);
                            ctx.mainRenderer->m_converterStatus = Loc::Get("UI_CONV_DONE");
                        }

                        if (ctx.db) {
                            TrackMetadata meta = MetadataReader::Read(CommonUtils::WideToUtf8(outPath.wstring()));
                            ctx.db->AddTrack(meta);
                            ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
                        }
                    }
                    else {
                        std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_workerStatusMutex);
                        ctx.mainRenderer->m_converterStatus = Loc::Get("UI_CONV_FAIL");
                    }
                    ctx.mainRenderer->m_isConverting.store(false);
                    });
            }
            ImGui::PopStyleColor(3);
            ImGui::EndDisabled();

            ImGui::SameLine(0, 8.0f * s);
            if (ImGui::Button(Loc::Get("UI_CONV_CLOSE"), ImVec2(0, 32.0f * s))) {
                if (!ctx.mainRenderer->m_isConverting.load()) {
                    ImGui::CloseCurrentPopup();
                }
            }
            ImGui::EndPopup();
        }
    }

    namespace {
        static void Radix2FFT(std::vector<std::complex<float>>& a, bool invert) {
            const size_t n = a.size();
            for (size_t i = 1, j = 0; i < n; ++i) {
                size_t bit = n >> 1;
                for (; j & bit; bit >>= 1) j ^= bit;
                j ^= bit;
                if (i < j) std::swap(a[i], a[j]);
            }
            constexpr float PI = 3.14159265358979323846f;
            for (size_t len = 2; len <= n; len <<= 1) {
                float ang = 2.0f * PI / static_cast<float>(len) * (invert ? 1.0f : -1.0f);
                std::complex<float> wlen(std::cos(ang), std::sin(ang));
                for (size_t i = 0; i < n; i += len) {
                    std::complex<float> w(1.0f, 0.0f);
                    for (size_t j = 0; j < len / 2; ++j) {
                        std::complex<float> u = a[i + j];
                        std::complex<float> v = a[i + j + len / 2] * w;
                        a[i + j] = u + v;
                        a[i + j + len / 2] = u - v;
                        w *= wlen;
                    }
                }
            }
            if (invert) {
                float invN = 1.0f / static_cast<float>(n);
                for (auto& x : a) x *= invN;
            }
        }

        static bool RunMdxNetGpuInference(
            const std::wstring& modelPath,
            const std::vector<float>& inL,
            const std::vector<float>& inR,
            std::vector<float>& outVocalL,
            std::vector<float>& outVocalR,
            std::atomic<float>& progress,
            std::atomic<bool>& cancelFlag,
            std::string& errOut)
        {
            try {
                Ort::Env env(ORT_LOGGING_LEVEL_WARNING, "IronlimMdxGpu");
                Ort::SessionOptions sessionOpts;
                sessionOpts.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
                sessionOpts.DisableMemPattern();
                sessionOpts.SetExecutionMode(ExecutionMode::ORT_SEQUENTIAL);

                OrtSessionOptionsAppendExecutionProvider_DML(sessionOpts, 0);

                Ort::Session session(env, modelPath.c_str(), sessionOpts);
                Ort::AllocatorWithDefaultOptions allocator;

                auto inNameAlloc = session.GetInputNameAllocated(0, allocator);
                auto outNameAlloc = session.GetOutputNameAllocated(0, allocator);
                const char* inputNames[] = { inNameAlloc.get() };
                const char* outputNames[] = { outNameAlloc.get() };

                auto inTypeInfo = session.GetInputTypeInfo(0);
                auto inTensorInfo = inTypeInfo.GetTensorTypeAndShapeInfo();
                auto inShape = inTensorInfo.GetShape();

                const int64_t dimF = (inShape.size() >= 4 && inShape[2] > 0) ? inShape[2] : 3072;
                const int64_t dimT = (inShape.size() >= 4 && inShape[3] > 0) ? inShape[3] : 256;

                constexpr int N_FFT = 6144;
                constexpr int FFT_PAD = 8192;
                constexpr int HOP_LEN = 1024;
                const int chunkLen = HOP_LEN * static_cast<int>(dimT - 1);
                const int stepLen = chunkLen / 2;

                constexpr float PI = 3.14159265358979323846f;
                std::vector<float> hannWin(N_FFT);
                for (int i = 0; i < N_FFT; ++i) {
                    hannWin[i] = 0.5f * (1.0f - std::cos(2.0f * PI * static_cast<float>(i) / static_cast<float>(N_FFT)));
                }

                constexpr int CZT_M = 16384;
                std::vector<std::complex<float>> cztChirp(N_FFT);
                std::vector<std::complex<float>> cztKernelFft(CZT_M, { 0.0f, 0.0f });
                for (int n = 0; n < N_FFT; ++n) {
                    float angle = PI * static_cast<float>(static_cast<int64_t>(n) * n) / static_cast<float>(N_FFT);
                    cztChirp[n] = std::complex<float>(std::cos(angle), -std::sin(angle));
                    cztKernelFft[n] = std::conj(cztChirp[n]);
                    if (n > 0) cztKernelFft[CZT_M - n] = cztKernelFft[n];
                }
                Radix2FFT(cztKernelFft, false);

                auto ExactDft6144 = [&](const float* timeIn, std::vector<std::complex<float>>& freqOut, std::vector<std::complex<float>>& workBuf) {
                    std::fill(workBuf.begin(), workBuf.end(), std::complex<float>(0.0f, 0.0f));
                    for (int n = 0; n < N_FFT; ++n) {
                        workBuf[n] = (timeIn[n] * hannWin[n]) * cztChirp[n];
                    }
                    Radix2FFT(workBuf, false);
                    for (int k = 0; k < CZT_M; ++k) workBuf[k] *= cztKernelFft[k];
                    Radix2FFT(workBuf, true);
                    for (int k = 0; k < dimF; ++k) {
                        freqOut[k] = workBuf[k] * cztChirp[k];
                    }
                    };

                auto ExactIdft6144 = [&](const std::vector<std::complex<float>>& freqIn, float* timeOut, std::vector<std::complex<float>>& workBuf) {
                    std::fill(workBuf.begin(), workBuf.end(), std::complex<float>(0.0f, 0.0f));
                    workBuf[0] = std::conj(freqIn[0]) * cztChirp[0];
                    for (int k = 1; k < dimF; ++k) {
                        workBuf[k] = std::conj(freqIn[k]) * cztChirp[k];
                        workBuf[N_FFT - k] = std::conj(freqIn[k]) * cztChirp[N_FFT - k];
                    }
                    Radix2FFT(workBuf, false);
                    for (int k = 0; k < CZT_M; ++k) workBuf[k] *= cztKernelFft[k];
                    Radix2FFT(workBuf, true);
                    const float invN = 1.0f / static_cast<float>(N_FFT);
                    for (int n = 0; n < N_FFT; ++n) {
                        std::complex<float> val = std::conj(workBuf[n] * cztChirp[n]) * invN;
                        timeOut[n] = val.real() * hannWin[n];
                    }
                    };

                const size_t totalSamples = inL.size();
                const int padFront = N_FFT / 2;
                const size_t paddedLen = totalSamples + chunkLen + N_FFT;
                std::vector<float> padL(paddedLen, 0.0f), padR(paddedLen, 0.0f);
                std::copy(inL.begin(), inL.end(), padL.begin() + padFront);
                std::copy(inR.begin(), inR.end(), padR.begin() + padFront);

                std::vector<float> accVocL(paddedLen, 0.0f), accVocR(paddedLen, 0.0f);
                std::vector<float> accWeight(paddedLen, 0.0f);

                std::vector<float> chunkWin(chunkLen);
                for (int i = 0; i < chunkLen; ++i) {
                    float x = static_cast<float>(i) / static_cast<float>(chunkLen);
                    chunkWin[i] = 1.0f - std::abs(2.0f * x - 1.0f);
                }

                std::vector<float> istftNorm(chunkLen + N_FFT, 0.0f);
                for (int t = 0; t < dimT; ++t) {
                    int pos = t * HOP_LEN;
                    for (int n = 0; n < N_FFT; ++n) {
                        istftNorm[pos + n] += hannWin[n] * hannWin[n];
                    }
                }

                const int64_t tensorElements = 1 * 4 * dimF * dimT;
                std::vector<float> inputTensor(tensorElements, 0.0f);
                std::array<int64_t, 4> tensorShape = { 1, 4, dimF, dimT };
                auto memInfo = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);

                std::vector<std::complex<float>> cztWork(CZT_M);
                std::vector<std::complex<float>> specL(dimF), specR(dimF);
                std::vector<float> timeBufL(N_FFT), timeBufR(N_FFT);
                std::vector<float> chunkVocL(chunkLen + N_FFT, 0.0f), chunkVocR(chunkLen + N_FFT, 0.0f);

                const size_t numChunks = (totalSamples + stepLen - 1) / stepLen;

                for (size_t c = 0; c < numChunks; ++c) {
                    if (cancelFlag.load()) return false;

                    const size_t startSample = c * stepLen;

                    for (int t = 0; t < dimT; ++t) {
                        size_t framePos = startSample + t * HOP_LEN;
                        ExactDft6144(&padL[framePos], specL, cztWork);
                        ExactDft6144(&padR[framePos], specR, cztWork);

                        for (int f = 0; f < dimF; ++f) {
                            size_t idx = static_cast<size_t>(f) * dimT + t;
                            inputTensor[0 * dimF * dimT + idx] = specL[f].real();
                            inputTensor[1 * dimF * dimT + idx] = specL[f].imag();
                            inputTensor[2 * dimF * dimT + idx] = specR[f].real();
                            inputTensor[3 * dimF * dimT + idx] = specR[f].imag();
                        }
                    }

                    Ort::Value inOrt = Ort::Value::CreateTensor<float>(memInfo, inputTensor.data(), inputTensor.size(), tensorShape.data(), tensorShape.size());
                    auto outOrt = session.Run(Ort::RunOptions{ nullptr }, inputNames, &inOrt, 1, outputNames, 1);
                    const float* outData = outOrt[0].GetTensorData<float>();

                    std::fill(chunkVocL.begin(), chunkVocL.end(), 0.0f);
                    std::fill(chunkVocR.begin(), chunkVocR.end(), 0.0f);

                    for (int t = 0; t < dimT; ++t) {
                        for (int f = 0; f < dimF; ++f) {
                            size_t idx = static_cast<size_t>(f) * dimT + t;
                            specL[f] = std::complex<float>(outData[0 * dimF * dimT + idx], outData[1 * dimF * dimT + idx]);
                            specR[f] = std::complex<float>(outData[2 * dimF * dimT + idx], outData[3 * dimF * dimT + idx]);
                        }
                        ExactIdft6144(specL, timeBufL.data(), cztWork);
                        ExactIdft6144(specR, timeBufR.data(), cztWork);

                        int pos = t * HOP_LEN;
                        for (int n = 0; n < N_FFT; ++n) {
                            chunkVocL[pos + n] += timeBufL[n];
                            chunkVocR[pos + n] += timeBufR[n];
                        }
                    }

                    for (int i = 0; i < chunkLen; ++i) {
                        int stftPos = i + padFront;
                        float norm = (istftNorm[stftPos] > 1e-6f) ? (1.0f / istftNorm[stftPos]) : 1.0f;
                        float w = chunkWin[i];
                        accVocL[startSample + stftPos] += (chunkVocL[stftPos] * norm) * w;
                        accVocR[startSample + stftPos] += (chunkVocR[stftPos] * norm) * w;
                        accWeight[startSample + stftPos] += w;
                    }

                    float pct = static_cast<float>(c + 1) / static_cast<float>(numChunks);
                    progress.store(0.08f + pct * 0.80f);
                }

                outVocalL.resize(totalSamples);
                outVocalR.resize(totalSamples);
                for (size_t i = 0; i < totalSamples; ++i) {
                    float w = accWeight[i + padFront];
                    float invW = (w > 1e-5f) ? (1.0f / w) : 1.0f;
                    outVocalL[i] = (std::clamp)(accVocL[i + padFront] * invW, -1.0f, 1.0f);
                    outVocalR[i] = (std::clamp)(accVocR[i + padFront] * invW, -1.0f, 1.0f);
                }
                return true;
            }
            catch (const std::exception& e) {
                errOut = std::string("GPU Inference Error: ") + e.what();
                return false;
            }
        }

        static bool WriteWav16Stereo(const std::wstring& path, const std::vector<float>& L, const std::vector<float>& R, uint32_t sampleRate = 44100) {
            std::ofstream file(path, std::ios::binary | std::ios::trunc);
            if (!file.is_open()) return false;
            uint32_t numFrames = static_cast<uint32_t>(L.size());
            uint16_t channels = 2;
            uint16_t bits = 16;
            uint32_t byteRate = sampleRate * channels * 2;
            uint16_t blockAlign = channels * 2;
            uint32_t dataSize = numFrames * channels * 2;
            uint32_t chunkSize = 36 + dataSize;

            file.write("RIFF", 4);
            file.write(reinterpret_cast<const char*>(&chunkSize), 4);
            file.write("WAVEfmt ", 8);
            uint32_t sub1 = 16; uint16_t audioFmt = 1;
            file.write(reinterpret_cast<const char*>(&sub1), 4);
            file.write(reinterpret_cast<const char*>(&audioFmt), 2);
            file.write(reinterpret_cast<const char*>(&channels), 2);
            file.write(reinterpret_cast<const char*>(&sampleRate), 4);
            file.write(reinterpret_cast<const char*>(&byteRate), 4);
            file.write(reinterpret_cast<const char*>(&blockAlign), 2);
            file.write(reinterpret_cast<const char*>(&bits), 2);
            file.write("data", 4);
            file.write(reinterpret_cast<const char*>(&dataSize), 4);

            std::vector<int16_t> pcm(numFrames * 2);
            for (size_t i = 0; i < numFrames; ++i) {
                pcm[i * 2 + 0] = static_cast<int16_t>((std::clamp)(L[i], -1.0f, 1.0f) * 32767.0f);
                pcm[i * 2 + 1] = static_cast<int16_t>((std::clamp)(R[i], -1.0f, 1.0f) * 32767.0f);
            }
            file.write(reinterpret_cast<const char*>(pcm.data()), pcm.size() * sizeof(int16_t));
            return true;
        }
    }

    void ModalsManager::RenderAiSeparatorModal(const UIContext& ctx) {
        const float s = ctx.mainRenderer->GetDpiScale();
        ImFont* monoFont = Constants::GetUiFonts().SafeMono();
        auto L = [](const char* key, const char* fallback) -> const char* {
            const char* val = Loc::Get(key);
            return (strcmp(val, key) == 0) ? fallback : val;
            };

        std::string aiTitle = std::string(ICON_FA_SLIDERS " ") + L("UI_AI_SEP_TITLE", "Vocal & Instrumental Separator");
        if (ctx.mainRenderer->m_showAiSeparatorModal) {
            ImGui::OpenPopup(aiTitle.c_str());
            ctx.mainRenderer->m_showAiSeparatorModal = false;
        }

        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const float modalW = (std::min)(580.0f * s, vp->WorkSize.x * 0.90f);
        ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.86f));

        if (ImGui::BeginPopupModal(aiTitle.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse)) {
            LockPopupNoMove();
            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", L("UI_CONV_SOURCE", "Source Track"));
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextColored(Constants::Theme::TextPrimary(), "%s", ctx.mainRenderer->m_aiSepSourceTitle.empty() ? ctx.mainRenderer->m_aiSepSourcePath.c_str() : ctx.mainRenderer->m_aiSepSourceTitle.c_str());
            ImGui::TextColored(Constants::Theme::TextMuted(), "%s", ctx.mainRenderer->m_aiSepSourcePath.c_str());
            ImGui::PopTextWrapPos();

            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

            bool isRunning = ctx.mainRenderer->m_isAiSeparating.load();

            ImGui::BeginDisabled(isRunning);
            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", L("UI_AI_SEP_MODE", "Separation Mode (DirectML GPU)"));
            ImGui::Spacing();

            if (ctx.mainRenderer->m_aiSepMode > 2) ctx.mainRenderer->m_aiSepMode = 0;
            ImGui::RadioButton(L("UI_AI_MODE_INST", "Remove Vocals (Keep Instrumental)"), &ctx.mainRenderer->m_aiSepMode, 0);
            ImGui::RadioButton(L("UI_AI_MODE_VOCALS", "Remove Background (Keep Vocals)"), &ctx.mainRenderer->m_aiSepMode, 1);
            ImGui::RadioButton(L("UI_AI_MODE_BOTH", "Export Both (Instrumental + Vocals)"), &ctx.mainRenderer->m_aiSepMode, 2);

            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", L("UI_CONV_TARGET", "Output Format"));
            ImGui::SameLine(0, 12.0f * s);
            ImGui::SetNextItemWidth((std::min)(224.0f * s, (std::max)(140.0f * s, ImGui::GetContentRegionAvail().x)));
            const char* formats[] = {
                L("UI_AI_FMT_MP3", "MP3 (320 kbps)"),
                L("UI_AI_FMT_FLAC", "FLAC (Lossless)"),
                L("UI_AI_FMT_WAV", "WAV (Uncompressed)")
            };
            ImGui::Combo("##AiSepFormat", &ctx.mainRenderer->m_aiSepFormat, formats, IM_ARRAYSIZE(formats));
            ImGui::EndDisabled();

            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

            std::string statusText;
            std::vector<std::string> outFiles;
            {
                std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_aiSepMutex);
                statusText = ctx.mainRenderer->m_aiSepStatus;
                outFiles = ctx.mainRenderer->m_aiSepOutputFiles;
            }

            if (isRunning) {
                float prog = ctx.mainRenderer->m_aiSepProgress.load();
                ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", statusText.empty() ? L("UI_AI_STATUS_RUNNING", "Running DirectML GPU inference...") : statusText.c_str());
                char progBuf[32];
                snprintf(progBuf, sizeof(progBuf), "%.1f%%", prog * 100.0f);
                ImGui::PushFont(monoFont);
                ImGui::PushStyleColor(ImGuiCol_PlotHistogram, Constants::Theme::Accent());
                ImGui::ProgressBar(prog, ImVec2(-1.0f, 18.0f * s), progBuf);
                ImGui::PopStyleColor();
                ImGui::PopFont();
            }
            else if (!statusText.empty()) {
                bool isErr = (statusText != L("UI_AI_STATUS_DONE", "Separation complete. Added to library"));
                ImGui::TextColored(isErr ? Constants::Theme::WarningRed() : Constants::Theme::SuccessGreen(), "%s %s", isErr ? ICON_FA_XMARK : ICON_FA_CHECK, statusText.c_str());

                if (!outFiles.empty() && ctx.engine && ctx.decoder) {
                    ImGui::Spacing();
                    ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::Accent());
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::AccentHover());
                    ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextOnAccent());
                    std::string playNowBtn = std::string(ICON_FA_PLAY " ") + L("UI_AI_PLAY_RESULT", "Play Separated Track");
                    if (ImGui::Button(playNowBtn.c_str(), ImVec2(0, 28.0f * s))) {
                        TrackMetadata meta = MetadataReader::Read(outFiles.front());
                        ctx.mainRenderer->PlayTrackDirect(meta, ctx.engine, ctx.decoder, ctx.device, 0.0);
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::PopStyleColor(3);

                    ImGui::SameLine(0, 8.0f * s);
                    std::string openDirBtn = std::string(ICON_FA_FOLDER_OPEN " ") + L("UI_PROP_OPEN_LOC", "Show in Explorer");
                    if (ImGui::Button(openDirBtn.c_str(), ImVec2(0, 28.0f * s))) {
                        std::wstring wPath = CommonUtils::Utf8ToWide(outFiles.front());
                        std::wstring param = L"/select,\"" + wPath + L"\"";
                        ShellExecuteW(nullptr, L"open", L"explorer.exe", param.c_str(), nullptr, SW_SHOW);
                    }
                }
            }

            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

            if (!isRunning) {
                ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::Accent());
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::AccentHover());
                ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextOnAccent());
                std::string startBtn = std::string(ICON_FA_SLIDERS " ") + L("UI_AI_START_BTN", "Start Separation");
                if (ImGui::Button(startBtn.c_str(), ImVec2(0, 32.0f * s))) {
                    ctx.mainRenderer->m_isAiSeparating.store(true);
                    ctx.mainRenderer->m_aiSepCancelFlag.store(false);
                    ctx.mainRenderer->m_aiSepProgress.store(0.02f);
                    {
                        std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_aiSepMutex);
                        ctx.mainRenderer->m_aiSepStatus = Loc::Get("UI_AI_STAGE_1");
                        ctx.mainRenderer->m_aiSepOutputFiles.clear();
                    }

                    std::string srcPath = ctx.mainRenderer->m_aiSepSourcePath;
                    int mode = ctx.mainRenderer->m_aiSepMode;
                    int fmt = ctx.mainRenderer->m_aiSepFormat;

                    if (ctx.mainRenderer->m_aiSepThread.joinable()) {
                        ctx.mainRenderer->m_aiSepThread.join();
                    }

                    ctx.mainRenderer->m_aiSepThread = std::thread([ctx, srcPath, mode, fmt]() {
                        auto setStatus = [ctx](const std::string& msg) {
                            std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_aiSepMutex);
                            ctx.mainRenderer->m_aiSepStatus = msg;
                            };

                        auto runHiddenCmd = [ctx](const std::string& cmdLine) -> bool {
                            STARTUPINFOW si = { sizeof(si) };
                            si.dwFlags = STARTF_USESHOWWINDOW;
                            si.wShowWindow = SW_HIDE;
                            PROCESS_INFORMATION pi = { 0 };
                            std::wstring wcmd = CommonUtils::Utf8ToWide(cmdLine);
                            std::vector<wchar_t> cmdBuf(wcmd.begin(), wcmd.end());
                            cmdBuf.push_back(L'\0');

                            if (!CreateProcessW(NULL, cmdBuf.data(), NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
                                return false;
                            }
                            {
                                std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_aiSepMutex);
                                ctx.mainRenderer->m_aiSepProcessHandle = pi.hProcess;
                            }
                            WaitForSingleObject(pi.hProcess, INFINITE);
                            DWORD exitCode = 1;
                            GetExitCodeProcess(pi.hProcess, &exitCode);
                            {
                                std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_aiSepMutex);
                                CloseHandle(pi.hProcess);
                                ctx.mainRenderer->m_aiSepProcessHandle = nullptr;
                            }
                            CloseHandle(pi.hThread);
                            return (exitCode == 0 && !ctx.mainRenderer->m_aiSepCancelFlag.load());
                            };

                        std::string toolsDir = ConfigManager::GetToolsDirectory();
                        std::string ffmpegExe = toolsDir + "\\ffmpeg.exe";
                        std::wstring onnxModelW = CommonUtils::Utf8ToWide(toolsDir + "\\Kim_Vocal_2.onnx");

                        std::string workDir = ConfigManager::GetTempDirectory() + "\\ai_sep_work";
                        std::error_code ec;
                        std::filesystem::remove_all(CommonUtils::Utf8ToWide(workDir), ec);
                        std::filesystem::create_directories(CommonUtils::Utf8ToWide(workDir), ec);

                        std::string rawPcmFile = workDir + "\\input.f32";

                        std::string cmdStage1 = "\"" + ffmpegExe + "\" -y -i \"" + srcPath + "\" -f f32le -acodec pcm_f32le -ar 44100 -ac 2 \"" + rawPcmFile + "\"";
                        if (!runHiddenCmd(cmdStage1) || !std::filesystem::exists(CommonUtils::Utf8ToWide(rawPcmFile), ec)) {
                            setStatus(ctx.mainRenderer->m_aiSepCancelFlag.load() ? Loc::Get("UI_AI_STATUS_CANCELLED") : Loc::Get("UI_AI_ERR_DECODE"));
                            std::filesystem::remove_all(CommonUtils::Utf8ToWide(workDir), ec);
                            ctx.mainRenderer->m_isAiSeparating.store(false);
                            return;
                        }

                        std::ifstream pcmIn(CommonUtils::Utf8ToWide(rawPcmFile), std::ios::binary | std::ios::ate);
                        size_t byteSize = static_cast<size_t>(pcmIn.tellg());
                        pcmIn.seekg(0, std::ios::beg);
                        size_t totalFrames = byteSize / (2 * sizeof(float));
                        std::vector<float> interleaved(totalFrames * 2);
                        pcmIn.read(reinterpret_cast<char*>(interleaved.data()), byteSize);
                        pcmIn.close();

                        std::vector<float> inL(totalFrames), inR(totalFrames);
                        for (size_t i = 0; i < totalFrames; ++i) {
                            inL[i] = interleaved[i * 2 + 0];
                            inR[i] = interleaved[i * 2 + 1];
                        }
                        interleaved.clear();
                        interleaved.shrink_to_fit();

                        ctx.mainRenderer->m_aiSepProgress.store(0.08f);
                        setStatus(Loc::Get("UI_AI_STAGE_2"));

                        std::vector<float> vocL, vocR;
                        std::string gpuErr;
                        if (!RunMdxNetGpuInference(onnxModelW, inL, inR, vocL, vocR, ctx.mainRenderer->m_aiSepProgress, ctx.mainRenderer->m_aiSepCancelFlag, gpuErr)) {
                            setStatus(ctx.mainRenderer->m_aiSepCancelFlag.load() ? Loc::Get("UI_AI_STATUS_CANCELLED") : gpuErr);
                            std::filesystem::remove_all(CommonUtils::Utf8ToWide(workDir), ec);
                            ctx.mainRenderer->m_isAiSeparating.store(false);
                            return;
                        }

                        ctx.mainRenderer->m_aiSepProgress.store(0.90f);
                        setStatus(Loc::Get("UI_AI_STAGE_3"));

                        std::filesystem::path srcFsPath(CommonUtils::Utf8ToWide(srcPath));
                        std::filesystem::path parentDir = srcFsPath.parent_path();
                        std::wstring baseStemW = srcFsPath.stem().wstring();
                        std::wstring outExtW = (fmt == 0) ? L".mp3" : (fmt == 1 ? L".flac" : L".wav");
                        std::string codecArgs = (fmt == 0) ? Constants::FFMPEG_ARGS_MP3_320 : (fmt == 1 ? Constants::FFMPEG_ARGS_FLAC : Constants::FFMPEG_ARGS_WAV);

                        TrackMetadata origMeta = MetadataReader::Read(srcPath);
                        auto origCover = MetadataReader::ExtractAlbumArt(srcPath);
                        std::filesystem::path origLrcPath = srcFsPath;
                        origLrcPath.replace_extension(L".lrc");
                        bool hasOrigLrc = std::filesystem::exists(origLrcPath, ec);

                        std::vector<std::string> finalCreatedFiles;

                        auto finalizeTrack = [&](const std::string& outFilePath, const std::string& suffixTag) {
                            TrackMetadata newMeta = origMeta;
                            newMeta.filepath = outFilePath;
                            newMeta.title = origMeta.title + " (" + suffixTag + ")";
                            MetadataReader::WriteMetadata(outFilePath, newMeta.title, newMeta.artist, newMeta.album);
                            if (!origCover.empty()) {
                                MetadataReader::EmbedAlbumArt(outFilePath, origCover, "image/jpeg");
                            }
                            if (hasOrigLrc) {
                                std::filesystem::path newLrcPath(CommonUtils::Utf8ToWide(outFilePath));
                                newLrcPath.replace_extension(L".lrc");
                                std::filesystem::copy_file(origLrcPath, newLrcPath, std::filesystem::copy_options::overwrite_existing, ec);
                            }
                            if (ctx.db) {
                                ctx.db->AddTrack(MetadataReader::Read(outFilePath));
                            }
                            finalCreatedFiles.push_back(outFilePath);
                            };

                        if (mode == 0 || mode == 2) {
                            std::vector<float> instL(totalFrames), instR(totalFrames);
                            for (size_t i = 0; i < totalFrames; ++i) {
                                instL[i] = (std::clamp)(inL[i] - vocL[i], -1.0f, 1.0f);
                                instR[i] = (std::clamp)(inR[i] - vocR[i], -1.0f, 1.0f);
                            }
                            std::string tempInstWav = workDir + "\\temp_inst.wav";
                            if (WriteWav16Stereo(CommonUtils::Utf8ToWide(tempInstWav), instL, instR, 44100)) {
                                std::string outInst = CommonUtils::WideToUtf8((parentDir / (baseStemW + L" (Instrumental)" + outExtW)).wstring());
                                std::string cmd = "\"" + ffmpegExe + "\" -y -i \"" + tempInstWav + "\" " + codecArgs + " \"" + outInst + "\"";
                                if (runHiddenCmd(cmd)) {
                                    finalizeTrack(outInst, "Instrumental");
                                }
                            }
                        }

                        if (mode == 1 || mode == 2) {
                            std::string tempVocWav = workDir + "\\temp_voc.wav";
                            if (WriteWav16Stereo(CommonUtils::Utf8ToWide(tempVocWav), vocL, vocR, 44100)) {
                                std::string outVoc = CommonUtils::WideToUtf8((parentDir / (baseStemW + L" (Vocals)" + outExtW)).wstring());
                                std::string cmd = "\"" + ffmpegExe + "\" -y -i \"" + tempVocWav + "\" " + codecArgs + " \"" + outVoc + "\"";
                                if (runHiddenCmd(cmd)) {
                                    finalizeTrack(outVoc, "Vocals");
                                }
                            }
                        }

                        std::filesystem::remove_all(CommonUtils::Utf8ToWide(workDir), ec);

                        if (!finalCreatedFiles.empty()) {
                            ctx.mainRenderer->m_aiSepProgress.store(1.0f);
                            {
                                std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_aiSepMutex);
                                ctx.mainRenderer->m_aiSepOutputFiles = finalCreatedFiles;
                                ctx.mainRenderer->m_aiSepStatus = Loc::Get("UI_AI_STATUS_DONE");
                            }
                            ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
                        }
                        else if (!ctx.mainRenderer->m_aiSepCancelFlag.load()) {
                            setStatus(Loc::Get("UI_AI_ERR_ENCODE"));
                        }

                        ctx.mainRenderer->m_isAiSeparating.store(false);
                        });
                }
                ImGui::PopStyleColor(3);

                ImGui::SameLine(0, 8.0f * s);
                if (ImGui::Button(L("UI_CONV_CLOSE", "Close"), ImVec2(0, 32.0f * s))) {
                    ImGui::CloseCurrentPopup();
                }
            }
            else {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.898f, 0.282f, 0.302f, 0.16f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.898f, 0.282f, 0.302f, 0.30f));
                ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.898f, 0.282f, 0.302f, 0.45f));
                ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::WarningRed());
                if (ImGui::Button(L("UI_BATCH_CANCEL", "Cancel"), ImVec2(0, 32.0f * s))) {
                    ctx.mainRenderer->m_aiSepCancelFlag.store(true);
                    std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_aiSepMutex);
                    if (ctx.mainRenderer->m_aiSepProcessHandle) {
                        TerminateProcess(static_cast<HANDLE>(ctx.mainRenderer->m_aiSepProcessHandle), 0);
                    }
                }
                ImGui::PopStyleColor(4);
            }

            ImGui::EndPopup();
        }
    }

    void ModalsManager::RenderNetworkStreamModal(const UIContext& ctx) {
        std::string netTitle = std::string(ICON_FA_GLOBE " ") + Loc::Get("UI_NET_TITLE");
        if (ctx.mainRenderer->m_showNetworkStreamModal) {
            ImGui::OpenPopup(netTitle.c_str());
            ctx.mainRenderer->m_showNetworkStreamModal = false;
        }

        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const float s = ctx.mainRenderer->GetDpiScale();
        const float modalW = (std::min)(580.0f * s, vp->WorkSize.x * 0.92f);
        ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.86f));

        if (ImGui::BeginPopupModal(netTitle.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse)) {
            LockPopupNoMove();
            if (ctx.mainRenderer->m_closeNetworkStreamModal.exchange(false, std::memory_order_acq_rel)) {
                ImGui::CloseCurrentPopup();
            }

            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_NET_URL"));
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
            ImGui::InputTextWithHint("##StreamUrlInput", Loc::Get("UI_NET_URL_HINT"), ctx.mainRenderer->m_streamUrlInput, sizeof(ctx.mainRenderer->m_streamUrlInput));

            ImGui::Spacing();

            float colWidth = (ImGui::GetContentRegionAvail().x - 16.0f * s) * 0.5f;

            ImGui::BeginGroup();
            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_NET_NAME"));
            ImGui::SetNextItemWidth(colWidth);
            ImGui::InputTextWithHint("##StreamTitleInput", Loc::Get("UI_NET_NAME_HINT"), ctx.mainRenderer->m_streamTitleInput, sizeof(ctx.mainRenderer->m_streamTitleInput));
            ImGui::EndGroup();

            ImGui::SameLine(0, 16.0f * s);

            ImGui::BeginGroup();
            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_NET_ARTIST"));
            ImGui::SetNextItemWidth(colWidth);
            ImGui::InputTextWithHint("##StreamArtistInput", Loc::Get("UI_NET_ARTIST_HINT"), ctx.mainRenderer->m_streamArtistInput, sizeof(ctx.mainRenderer->m_streamArtistInput));
            ImGui::EndGroup();

            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_NET_STATION_LIB"));
            ImGui::Spacing();
            std::string presetBtn = std::string(ICON_FA_BOOKMARK " ") + Loc::Get("UI_NET_PRESETS_BTN");
            if (ImGui::Button(presetBtn.c_str(), ImVec2(-1.0f, 32.0f * s))) {
                std::string radioTitle = std::string(ICON_FA_GLOBE " ") + Loc::Get("UI_RADIO_TITLE");
                ImGui::OpenPopup(radioTitle.c_str());
            }

            ImGui::Spacing();

            if (ctx.mainRenderer->m_isStreamConnecting.load()) {
                float time = static_cast<float>(ImGui::GetTime());
                ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_NET_CONNECTING"));
                ImGui::PushStyleColor(ImGuiCol_PlotHistogram, Constants::Theme::Accent());
                ImGui::ProgressBar(-1.0f * time, ImVec2(-1.0f, 12.0f * s), "");
                ImGui::PopStyleColor();
            }
            else {
                std::string streamErrCopy;
                {
                    std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_workerStatusMutex);
                    streamErrCopy = ctx.mainRenderer->m_streamConnectError;
                }
                if (!streamErrCopy.empty()) {
                    ImGui::TextColored(Constants::Theme::WarningRed(), ICON_FA_XMARK " %s", streamErrCopy.c_str());
                }
                else {
                    ImGui::PushTextWrapPos(0.0f);
                    ImGui::TextColored(Constants::Theme::TextMuted(), "%s", Loc::Get("UI_NET_SUPPORT_NOTE"));
                    ImGui::PopTextWrapPos();
                }
            }

            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

            bool canSubmit = (strlen(ctx.mainRenderer->m_streamUrlInput) > 0 && !ctx.mainRenderer->m_isStreamConnecting.load());
            ImGui::BeginDisabled(!canSubmit);
            ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::Accent());
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::AccentHover());
            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextOnAccent());

            std::string playBtn = ctx.mainRenderer->m_isStreamConnecting.load() ? Loc::Get("UI_NET_BTN_CONNECTING") : (std::string(ICON_FA_PLAY " ") + Loc::Get("UI_NET_PLAY_BTN"));
            if (ImGui::Button(playBtn.c_str(), ImVec2(0, 32.0f * s))) {
                ctx.mainRenderer->m_isStreamConnecting.store(true);
                ctx.mainRenderer->m_closeNetworkStreamModal.store(false, std::memory_order_release);
                {
                    std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_workerStatusMutex);
                    ctx.mainRenderer->m_streamConnectError.clear();
                }

                std::string url = ctx.mainRenderer->m_streamUrlInput;
                std::string title = (strlen(ctx.mainRenderer->m_streamTitleInput) > 0) ? ctx.mainRenderer->m_streamTitleInput : Loc::Get("UI_ONLINE_STREAM");
                std::string artist = (strlen(ctx.mainRenderer->m_streamArtistInput) > 0) ? ctx.mainRenderer->m_streamArtistInput : Loc::Get("UI_ONLINE_ARTIST");

                if (ctx.mainRenderer->m_streamConnectThread.joinable()) {
                    ctx.mainRenderer->m_streamConnectThread.join();
                }

                ctx.mainRenderer->m_streamConnectThread = std::thread([ctx, url, title, artist]() {
                    std::string playableUrl = ctx.mainRenderer->m_cloudDownloader.ResolveStreamUrl(url);
                    if (playableUrl.empty() || !ctx.decoder->OpenFile(playableUrl)) {
                        ctx.engine->Stop();
                        ctx.decoder->StopDecoding();
                        {
                            std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_workerStatusMutex);
                            ctx.mainRenderer->m_streamConnectError = Loc::Get("UI_ERR_STREAM_CONN");
                        }
                        ctx.mainRenderer->m_isStreamConnecting.store(false);
                        return;
                    }

                    ctx.engine->EnableLiveStreamRecorder(true);
                    ctx.engine->ClearLiveStreamRecordBuffer();

                    TrackMetadata streamTrack;
                    streamTrack.filepath = url;
                    streamTrack.title = title;
                    streamTrack.artist = artist;
                    streamTrack.album = "Web Live Stream";
                    streamTrack.durationSeconds = 0;

                    if (ctx.db) {
                        ctx.db->AddTrack(streamTrack);
                        ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
                    }

                    {
                        std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_trackStateMutex);
                        ctx.mainRenderer->m_currentPlayingFilePath = url;
                        ctx.mainRenderer->m_currentPlayingTrack = streamTrack;
                        ctx.mainRenderer->m_lyrics.clear();
                    }
                    ctx.mainRenderer->m_pendingClearAlbumArt.store(true, std::memory_order_release);
                    ctx.mainRenderer->m_targetDominantColor = ImVec4(0.0f, 0.70f, 1.0f, 1.0f);
                    ctx.mainRenderer->m_waveformGen.Cancel();

                    ctx.engine->SetSampleRate(ctx.decoder->GetSampleRate());
                    ctx.decoder->SetOutputSampleRate(ctx.engine->GetSampleRate());
                    ctx.decoder->StartDecoding(&ctx.engine->GetRingBuffer(), 0.0);
                    ctx.engine->Start();
                    ctx.mainRenderer->m_isStreamConnecting.store(false);
                    ctx.mainRenderer->m_closeNetworkStreamModal.store(true, std::memory_order_release);
                    });
            }
            ImGui::PopStyleColor(3);

            ImGui::SameLine(0, 8.0f * s);
            std::string addLibBtn = std::string(ICON_FA_PLUS " ") + Loc::Get("UI_NET_ADD_LIB");
            if (ImGui::Button(addLibBtn.c_str(), ImVec2(0, 32.0f * s))) {
                TrackMetadata streamTrack;
                streamTrack.filepath = ctx.mainRenderer->m_streamUrlInput;
                streamTrack.title = (strlen(ctx.mainRenderer->m_streamTitleInput) > 0) ? ctx.mainRenderer->m_streamTitleInput : Loc::Get("UI_ONLINE_STREAM");
                streamTrack.artist = (strlen(ctx.mainRenderer->m_streamArtistInput) > 0) ? ctx.mainRenderer->m_streamArtistInput : Loc::Get("UI_ONLINE_ARTIST");
                streamTrack.album = "Web Live Stream";
                streamTrack.durationSeconds = 0;

                if (ctx.db) {
                    ctx.db->AddTrack(streamTrack);
                    ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
                }
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndDisabled();

            ImGui::SameLine(0, 8.0f * s);
            if (ImGui::Button(Loc::Get("UI_BATCH_CANCEL"), ImVec2(0, 32.0f * s))) {
                if (!ctx.mainRenderer->m_isStreamConnecting.load()) {
                    ImGui::CloseCurrentPopup();
                }
            }

            RenderPresetRadioPickerModal(ctx);
            ImGui::EndPopup();
        }
    }

    void ModalsManager::RenderPresetRadioPickerModal(const UIContext& ctx) {
        const float s = ctx.mainRenderer->GetDpiScale();
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const float modalW = (std::min)(740.0f * s, vp->WorkSize.x * 0.92f);
        ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.86f));

        std::string radioTitle = std::string(ICON_FA_GLOBE " ") + Loc::Get("UI_RADIO_TITLE");
        if (ImGui::BeginPopupModal(radioTitle.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse)) {
            LockPopupNoMove();
            const float listH = (std::min)(360.0f * s, vp->WorkSize.y * 0.50f);

            if (ImGui::BeginTabBar("RadioStationPickerTabBar")) {
                std::string customTabLabel = std::string(Loc::Get("UI_RADIO_TAB_CUSTOM")) + " (" + std::to_string(ctx.mainRenderer->m_customRadioStreams.size()) + ")###RadioCustomTab";
                if (ImGui::BeginTabItem(customTabLabel.c_str())) {
                    ImGui::Spacing();

                    ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::Accent());
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::AccentHover());
                    ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextOnAccent());
                    std::string addCustomBtn = std::string(ICON_FA_PLUS " ") + Loc::Get("UI_RADIO_ADD_CUSTOM");
                    if (ImGui::Button(addCustomBtn.c_str(), ImVec2(0, 32.0f * s))) {
                        ctx.mainRenderer->m_isEditingCustomStream = false;
                        ctx.mainRenderer->m_editingCustomStreamIndex = -1;
                        ctx.mainRenderer->m_customStreamUrlInput[0] = '\0';
                        ctx.mainRenderer->m_customStreamTitleInput[0] = '\0';
                        ctx.mainRenderer->m_customStreamArtistInput[0] = '\0';
                        ctx.mainRenderer->m_showAddCustomStreamModal = true;
                    }
                    ImGui::PopStyleColor(3);

                    ImGui::Spacing();
                    ImGui::BeginChild("CustomSavedListRegion", ImVec2(0, listH), true);

                    if (ctx.mainRenderer->m_customRadioStreams.empty()) {
                        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 40.0f * s);
                        float txtW = ImGui::CalcTextSize(Loc::Get("UI_RADIO_EMPTY")).x;
                        ImGui::SetCursorPosX((std::max)(0.0f, (ImGui::GetWindowWidth() - txtW) * 0.5f));
                        ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_RADIO_EMPTY"));

                        ImGui::Spacing();
                        const char* tip = Loc::Get("UI_RADIO_EMPTY_TIP");
                        float tipW = ImGui::CalcTextSize(tip).x;
                        ImGui::SetCursorPosX((std::max)(0.0f, (ImGui::GetWindowWidth() - tipW) * 0.5f));
                        ImGui::TextColored(Constants::Theme::TextMuted(), "%s", tip);
                    }
                    else {
                        int itemToDelete = -1;
                        int itemToMoveUp = -1;
                        int itemToMoveDown = -1;

                        for (size_t i = 0; i < ctx.mainRenderer->m_customRadioStreams.size(); ++i) {
                            ImGui::PushID(static_cast<int>(i));
                            float startY = ImGui::GetCursorPosY();

                            std::string useBtn = std::string(Loc::Get("UI_RADIO_USE"));
                            float useBtnW = ImGui::CalcTextSize(useBtn.c_str()).x + ImGui::GetStyle().FramePadding.x * 2.0f;
                            std::string editBtn = std::string(Loc::Get("UI_EDIT")) + "##editCustom";
                            float editBtnW = ImGui::CalcTextSize(Loc::Get("UI_EDIT")).x + ImGui::GetStyle().FramePadding.x * 2.0f;

                            float actionBlockW = useBtnW + 4.0f * s + 24.0f * s + 4.0f * s + 24.0f * s + 4.0f * s + editBtnW + 4.0f * s + 28.0f * s;
                            float rightAlignX = (std::max)(120.0f * s, ImGui::GetWindowContentRegionMax().x - actionBlockW - 4.0f * s);

                            ImVec2 winPos = ImGui::GetWindowPos();
                            ImVec2 clipMin(winPos.x, ImGui::GetCursorScreenPos().y - 2.0f);
                            ImVec2 clipMax(winPos.x + rightAlignX - 8.0f * s, ImGui::GetCursorScreenPos().y + 28.0f * s);
                            ImGui::GetWindowDrawList()->PushClipRect(clipMin, clipMax, true);

                            ImGui::SetCursorPosY(startY + 4.0f * s);
                            ImGui::TextColored(Constants::Theme::TextPrimary(), "%s", ctx.mainRenderer->m_customRadioStreams[i].name.c_str());
                            ImGui::SameLine(0, 8.0f * s);
                            ImGui::TextColored(Constants::Theme::TextMuted(), "- %s", ctx.mainRenderer->m_customRadioStreams[i].artist.c_str());
                            ImGui::GetWindowDrawList()->PopClipRect();

                            ImGui::SetCursorPosY(startY);
                            ImGui::SetCursorPosX(rightAlignX);

                            ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::Accent());
                            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::AccentHover());
                            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextOnAccent());
                            if (ImGui::Button(useBtn.c_str(), ImVec2(0, 24.0f * s))) {
                                strncpy_s(ctx.mainRenderer->m_streamUrlInput, ctx.mainRenderer->m_customRadioStreams[i].url.c_str(), sizeof(ctx.mainRenderer->m_streamUrlInput) - 1);
                                strncpy_s(ctx.mainRenderer->m_streamTitleInput, ctx.mainRenderer->m_customRadioStreams[i].name.c_str(), sizeof(ctx.mainRenderer->m_streamTitleInput) - 1);
                                strncpy_s(ctx.mainRenderer->m_streamArtistInput, ctx.mainRenderer->m_customRadioStreams[i].artist.c_str(), sizeof(ctx.mainRenderer->m_streamArtistInput) - 1);
                                ctx.mainRenderer->m_streamConnectError.clear();
                                ImGui::CloseCurrentPopup();
                            }
                            ImGui::PopStyleColor(3);

                            ImGui::SameLine(0, 4.0f * s);
                            ImGui::BeginDisabled(i == 0);
                            if (ImGui::Button(ICON_FA_CARET_UP "##upCustom", ImVec2(24.0f * s, 24.0f * s))) itemToMoveUp = static_cast<int>(i);
                            ImGui::EndDisabled();

                            ImGui::SameLine(0, 4.0f * s);
                            ImGui::BeginDisabled(i + 1 >= ctx.mainRenderer->m_customRadioStreams.size());
                            if (ImGui::Button(ICON_FA_CARET_DOWN "##downCustom", ImVec2(24.0f * s, 24.0f * s))) itemToMoveDown = static_cast<int>(i);
                            ImGui::EndDisabled();

                            ImGui::SameLine(0, 4.0f * s);
                            if (ImGui::Button(editBtn.c_str(), ImVec2(0, 24.0f * s))) {
                                ctx.mainRenderer->m_isEditingCustomStream = true;
                                ctx.mainRenderer->m_editingCustomStreamIndex = static_cast<int>(i);
                                strncpy_s(ctx.mainRenderer->m_customStreamUrlInput, ctx.mainRenderer->m_customRadioStreams[i].url.c_str(), sizeof(ctx.mainRenderer->m_customStreamUrlInput) - 1);
                                strncpy_s(ctx.mainRenderer->m_customStreamTitleInput, ctx.mainRenderer->m_customRadioStreams[i].name.c_str(), sizeof(ctx.mainRenderer->m_customStreamTitleInput) - 1);
                                strncpy_s(ctx.mainRenderer->m_customStreamArtistInput, ctx.mainRenderer->m_customRadioStreams[i].artist.c_str(), sizeof(ctx.mainRenderer->m_customStreamArtistInput) - 1);
                                ctx.mainRenderer->m_showAddCustomStreamModal = true;
                            }

                            ImGui::SameLine(0, 4.0f * s);
                            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::WarningRed());
                            if (ImGui::Button(ICON_FA_XMARK "##delCustom", ImVec2(28.0f * s, 24.0f * s))) itemToDelete = static_cast<int>(i);
                            ImGui::PopStyleColor();

                            ImGui::PopID();
                            if (i < ctx.mainRenderer->m_customRadioStreams.size() - 1) ImGui::Spacing();
                        }

                        if (itemToMoveUp > 0 && itemToMoveUp < static_cast<int>(ctx.mainRenderer->m_customRadioStreams.size())) {
                            std::swap(ctx.mainRenderer->m_customRadioStreams[itemToMoveUp], ctx.mainRenderer->m_customRadioStreams[itemToMoveUp - 1]);
                            ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                        }
                        if (itemToMoveDown >= 0 && itemToMoveDown + 1 < static_cast<int>(ctx.mainRenderer->m_customRadioStreams.size())) {
                            std::swap(ctx.mainRenderer->m_customRadioStreams[itemToMoveDown], ctx.mainRenderer->m_customRadioStreams[itemToMoveDown + 1]);
                            ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                        }
                        if (itemToDelete >= 0 && itemToDelete < static_cast<int>(ctx.mainRenderer->m_customRadioStreams.size())) {
                            ctx.mainRenderer->m_customRadioStreams.erase(ctx.mainRenderer->m_customRadioStreams.begin() + itemToDelete);
                            ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                        }
                    }

                    ImGui::EndChild();
                    ImGui::EndTabItem();
                }

                std::string globalTabLabel = std::string(Loc::Get("UI_RADIO_TAB_GLOBAL")) + "###RadioGlobalTab";
                if (ImGui::BeginTabItem(globalTabLabel.c_str())) {
                    ImGui::Spacing();
                    ImGui::BeginChild("PresetsListRegion", ImVec2(0, listH), true);

                    std::string currentCategory;
                    for (size_t i = 0; i < ctx.mainRenderer->m_globalRadioPresets.size(); ++i) {
                        if (currentCategory != ctx.mainRenderer->m_globalRadioPresets[i].category) {
                            currentCategory = ctx.mainRenderer->m_globalRadioPresets[i].category;
                            if (i > 0) {
                                ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();
                            }
                            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", currentCategory.c_str());
                            ImGui::Spacing();
                        }

                        ImGui::PushID(static_cast<int>(i + 100));
                        float startY = ImGui::GetCursorPosY();

                        std::string useBtn = Loc::Get("UI_RADIO_USE");
                        float useBtnW = ImGui::CalcTextSize(useBtn.c_str()).x + ImGui::GetStyle().FramePadding.x * 2.0f;
                        float rightAlignX = (std::max)(120.0f * s, ImGui::GetWindowContentRegionMax().x - useBtnW - 4.0f * s);

                        ImVec2 winPos = ImGui::GetWindowPos();
                        ImVec2 clipMin(winPos.x, ImGui::GetCursorScreenPos().y - 2.0f);
                        ImVec2 clipMax(winPos.x + rightAlignX - 8.0f * s, ImGui::GetCursorScreenPos().y + 28.0f * s);
                        ImGui::GetWindowDrawList()->PushClipRect(clipMin, clipMax, true);

                        ImGui::SetCursorPosY(startY + 4.0f * s);
                        ImGui::TextColored(Constants::Theme::TextPrimary(), "%s", ctx.mainRenderer->m_globalRadioPresets[i].name.c_str());
                        ImGui::GetWindowDrawList()->PopClipRect();

                        ImGui::SetCursorPosY(startY);
                        ImGui::SetCursorPosX(rightAlignX);

                        if (ImGui::Button(useBtn.c_str(), ImVec2(0, 24.0f * s))) {
                            strncpy_s(ctx.mainRenderer->m_streamUrlInput, ctx.mainRenderer->m_globalRadioPresets[i].url.c_str(), sizeof(ctx.mainRenderer->m_streamUrlInput) - 1);
                            strncpy_s(ctx.mainRenderer->m_streamTitleInput, ctx.mainRenderer->m_globalRadioPresets[i].name.c_str(), sizeof(ctx.mainRenderer->m_streamTitleInput) - 1);
                            strncpy_s(ctx.mainRenderer->m_streamArtistInput, ctx.mainRenderer->m_globalRadioPresets[i].artist.c_str(), sizeof(ctx.mainRenderer->m_streamArtistInput) - 1);
                            ctx.mainRenderer->m_streamConnectError.clear();
                            ImGui::CloseCurrentPopup();
                        }

                        ImGui::PopID();
                        if (i < ctx.mainRenderer->m_globalRadioPresets.size() - 1) ImGui::Spacing();
                    }

                    ImGui::EndChild();
                    ImGui::EndTabItem();
                }

                ImGui::EndTabBar();
            }

            ImGui::Separator();
            ImGui::Spacing();
            if (ImGui::Button(Loc::Get("UI_PROP_CLOSE"), ImVec2(0, 32.0f * s))) {
                ImGui::CloseCurrentPopup();
            }

            RenderAddCustomStreamModal(ctx);
            ImGui::EndPopup();
        }
    }

    void ModalsManager::RenderAddCustomStreamModal(const UIContext& ctx) {
        std::string addTitle = std::string(ICON_FA_PLUS " ") + Loc::Get("UI_CUSTOM_ADD_TITLE");
        std::string editTitle = std::string(ICON_FA_SLIDERS " ") + Loc::Get("UI_CUSTOM_EDIT_TITLE");
        const char* modalTitle = ctx.mainRenderer->m_isEditingCustomStream ? editTitle.c_str() : addTitle.c_str();

        if (ctx.mainRenderer->m_showAddCustomStreamModal) {
            ImGui::OpenPopup(modalTitle);
            ctx.mainRenderer->m_showAddCustomStreamModal = false;
        }

        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const float s = ctx.mainRenderer->GetDpiScale();
        const float modalW = (std::min)(540.0f * s, vp->WorkSize.x * 0.90f);
        ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.85f));

        if (ImGui::BeginPopupModal(modalTitle, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse)) {
            LockPopupNoMove();
            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_NET_URL"));
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
            ImGui::InputTextWithHint("##NewCustomUrl", Loc::Get("UI_NET_URL_HINT"), ctx.mainRenderer->m_customStreamUrlInput, sizeof(ctx.mainRenderer->m_customStreamUrlInput));

            ImGui::Spacing();

            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_NET_NAME"));
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
            ImGui::InputTextWithHint("##NewCustomTitle", Loc::Get("UI_CUSTOM_NAME_HINT"), ctx.mainRenderer->m_customStreamTitleInput, sizeof(ctx.mainRenderer->m_customStreamTitleInput));

            ImGui::Spacing();

            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_NET_ARTIST"));
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
            ImGui::InputTextWithHint("##NewCustomArtist", Loc::Get("UI_CUSTOM_ARTIST_HINT"), ctx.mainRenderer->m_customStreamArtistInput, sizeof(ctx.mainRenderer->m_customStreamArtistInput));

            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

            bool canSave = (strlen(ctx.mainRenderer->m_customStreamUrlInput) > 0 && strlen(ctx.mainRenderer->m_customStreamTitleInput) > 0);
            ImGui::BeginDisabled(!canSave);
            ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::Accent());
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::AccentHover());
            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextOnAccent());

            std::string saveBtnLabel = ctx.mainRenderer->m_isEditingCustomStream ? Loc::Get("UI_CUSTOM_SAVE") : Loc::Get("UI_CUSTOM_SAVE_ADD");
            if (ImGui::Button(saveBtnLabel.c_str(), ImVec2(0, 32.0f * s))) {
                CustomRadioStream item;
                item.url = ctx.mainRenderer->m_customStreamUrlInput;
                item.name = ctx.mainRenderer->m_customStreamTitleInput;
                item.artist = (strlen(ctx.mainRenderer->m_customStreamArtistInput) > 0) ? ctx.mainRenderer->m_customStreamArtistInput : Loc::Get("UI_ONLINE_STREAM");

                if (ctx.mainRenderer->m_isEditingCustomStream && ctx.mainRenderer->m_editingCustomStreamIndex >= 0 && ctx.mainRenderer->m_editingCustomStreamIndex < static_cast<int>(ctx.mainRenderer->m_customRadioStreams.size())) {
                    ctx.mainRenderer->m_customRadioStreams[ctx.mainRenderer->m_editingCustomStreamIndex] = item;
                }
                else {
                    ctx.mainRenderer->m_customRadioStreams.push_back(item);
                }

                ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                ImGui::CloseCurrentPopup();
            }
            ImGui::PopStyleColor(3);
            ImGui::EndDisabled();

            ImGui::SameLine(0, 8.0f * s);
            if (ImGui::Button(Loc::Get("UI_BATCH_CANCEL"), ImVec2(0, 32.0f * s))) {
                ImGui::CloseCurrentPopup();
            }

            ImGui::EndPopup();
        }
    }

    void ModalsManager::RenderLiveDvrModal(const UIContext& ctx) {
        const float s = ctx.mainRenderer->GetDpiScale();
        ImFont* monoFont = Constants::GetUiFonts().SafeMono();

        std::string dvrTitle = std::string(ICON_FA_CLOCK " ") + Loc::Get("UI_DVR_TITLE");
        if (ctx.mainRenderer->m_showLiveDvrModal) {
            ImGui::OpenPopup(dvrTitle.c_str());
            ctx.mainRenderer->m_showLiveDvrModal = false;
        }

        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const float modalW = (std::min)(640.0f * s, vp->WorkSize.x * 0.92f);
        ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.86f));

        if (ImGui::BeginPopupModal(dvrTitle.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse)) {
            LockPopupNoMove();

            double totalRecorded = ctx.engine ? ctx.engine->GetLiveStreamRecordedSeconds() : 0.0;
            int bufM = static_cast<int>(totalRecorded) / 60;
            int bufS = static_cast<int>(totalRecorded) % 60;

            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_DVR_BUFFER"));
            ImGui::SameLine(0, 12.0f * s);
            ImGui::PushFont(monoFont);
            ImGui::TextColored(Constants::Theme::Accent(), "%02d:%02d", bufM, bufS);
            ImGui::PopFont();
            ImGui::SameLine(0, 6.0f * s);
            ImGui::TextColored(Constants::Theme::TextMuted(), "%s", Loc::Get("UI_DVR_AVAIL"));

            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_DVR_LEN"));

            float maxExtract = static_cast<float>(totalRecorded);
            if (maxExtract < 1.0f) maxExtract = 1.0f;

            const char* dvrPresetLabels[5] = {
                Loc::Get("UI_DVR_LAST_30S"), Loc::Get("UI_DVR_LAST_1M"),
                Loc::Get("UI_DVR_LAST_3M"), Loc::Get("UI_DVR_LAST_5M"), Loc::Get("UI_DVR_MAX_ALL")
            };
            const float dvrPresetVals[5] = { 30.0f, 60.0f, 180.0f, 300.0f, maxExtract };
            for (int pIdx = 0; pIdx < 5; ++pIdx) {
                float bw = ImGui::CalcTextSize(dvrPresetLabels[pIdx]).x + ImGui::GetStyle().FramePadding.x * 2.0f;
                if (pIdx > 0) {
                    ImGui::SameLine(0, 8.0f * s);
                    if (ImGui::GetContentRegionAvail().x < bw) ImGui::NewLine();
                }
                if (ImGui::Button(dvrPresetLabels[pIdx], ImVec2(0, 28.0f * s))) {
                    ctx.mainRenderer->m_dvrClipSeconds = (std::min)(dvrPresetVals[pIdx], maxExtract);
                }
            }

            if (ctx.mainRenderer->m_dvrClipSeconds > maxExtract) ctx.mainRenderer->m_dvrClipSeconds = maxExtract;
            if (ctx.mainRenderer->m_dvrClipSeconds < 1.0f) ctx.mainRenderer->m_dvrClipSeconds = maxExtract;

            int selM = static_cast<int>(ctx.mainRenderer->m_dvrClipSeconds) / 60;
            int selS = static_cast<int>(ctx.mainRenderer->m_dvrClipSeconds) % 60;
            char sliderFmt[64];
            snprintf(sliderFmt, sizeof(sliderFmt), "%s %02d:%02d", Loc::Get("UI_DVR_EXPORTING"), selM, selS);

            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
            ImGui::SliderFloat("##DvrClipSlider", &ctx.mainRenderer->m_dvrClipSeconds, 1.0f, maxExtract, sliderFmt);

            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

            if (ImGui::BeginTable("DvrFmtTable", 2, ImGuiTableFlags_SizingStretchSame)) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_DVR_FMT"));
                ImGui::SameLine(0, 8.0f * s);
                ImGui::SetNextItemWidth((std::max)(112.0f * s, ImGui::GetContentRegionAvail().x - 8.0f * s));
                const char* dvrFormats[] = { Loc::Get("UI_DVR_FMT_MP3"), Loc::Get("UI_DVR_FMT_FLAC"), Loc::Get("UI_DVR_FMT_WAV") };
                ImGui::Combo("##DvrFormat", &ctx.mainRenderer->m_dvrFormatIdx, dvrFormats, IM_ARRAYSIZE(dvrFormats));

                ImGui::TableSetColumnIndex(1);
                if (ctx.mainRenderer->m_dvrFormatIdx == 0) {
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_DVR_QUAL"));
                    ImGui::SameLine(0, 8.0f * s);
                    ImGui::SetNextItemWidth((std::max)(112.0f * s, ImGui::GetContentRegionAvail().x));
                    const char* dvrQualities[] = { Loc::Get("UI_DVR_QUAL_320"), Loc::Get("UI_DVR_QUAL_256"), Loc::Get("UI_DVR_QUAL_192") };
                    ImGui::Combo("##DvrQuality", &ctx.mainRenderer->m_dvrQualityIdx, dvrQualities, IM_ARRAYSIZE(dvrQualities));
                }
                ImGui::EndTable();
            }
            ImGui::Spacing();

            float colW = (ImGui::GetContentRegionAvail().x - 16.0f * s) * 0.5f;

            ImGui::BeginGroup();
            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_COL_TITLE"));
            ImGui::SetNextItemWidth(colW);
            ImGui::InputText("##DvrTitle", ctx.mainRenderer->m_dvrTitleInput, sizeof(ctx.mainRenderer->m_dvrTitleInput));
            ImGui::EndGroup();

            ImGui::SameLine(0, 16.0f * s);

            ImGui::BeginGroup();
            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_NET_ARTIST"));
            ImGui::SetNextItemWidth(colW);
            ImGui::InputText("##DvrArtist", ctx.mainRenderer->m_dvrArtistInput, sizeof(ctx.mainRenderer->m_dvrArtistInput));
            ImGui::EndGroup();

            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_DVR_SAVE_DIR"));
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 44.0f * s);
            if (ctx.mainRenderer->m_dlSavePath.empty()) {
                char docsPath[MAX_PATH];
                if (SHGetFolderPathA(nullptr, CSIDL_MYMUSIC, nullptr, 0, docsPath) == S_OK) ctx.mainRenderer->m_dlSavePath = docsPath;
            }
            char dvrPathBuf[1024];
            strncpy_s(dvrPathBuf, ctx.mainRenderer->m_dlSavePath.c_str(), sizeof(dvrPathBuf) - 1);
            ImGui::InputText("##DvrSavePath", dvrPathBuf, sizeof(dvrPathBuf), ImGuiInputTextFlags_ReadOnly);

            ImGui::SameLine(0, 8.0f * s);
            if (ImGui::Button("...##BrowseDvrPath", ImVec2(36.0f * s, 0))) {
                BROWSEINFOW bi = { 0 };
                bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
                PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
                if (pidl) {
                    wchar_t path[MAX_PATH];
                    if (SHGetPathFromIDListW(pidl, path)) {
                        char dirUtf8[MAX_PATH * 3];
                        WideCharToMultiByte(CP_UTF8, 0, path, -1, dirUtf8, sizeof(dirUtf8), nullptr, nullptr);
                        ctx.mainRenderer->m_dlSavePath = dirUtf8;
                    }
                    CoTaskMemFree(pidl);
                }
            }

            ImGui::Spacing();

            if (ctx.mainRenderer->m_isDvrExporting.load()) {
                ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_DVR_ENCODING"));
                ImGui::PushStyleColor(ImGuiCol_PlotHistogram, Constants::Theme::Accent());
                ImGui::ProgressBar(-1.0f, ImVec2(-1.0f, 12.0f * s), "");
                ImGui::PopStyleColor();
            }
            else {
                std::string dvrStatusCopy;
                {
                    std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_workerStatusMutex);
                    dvrStatusCopy = ctx.mainRenderer->m_dvrExportStatus;
                }
                if (!dvrStatusCopy.empty()) {
                    ImGui::TextColored(Constants::Theme::SuccessGreen(), ICON_FA_CHECK " %s", dvrStatusCopy.c_str());
                }
            }

            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

            bool canExport = (totalRecorded >= 5.0 && !ctx.mainRenderer->m_isDvrExporting.load() && strlen(ctx.mainRenderer->m_dvrTitleInput) > 0 && ctx.mainRenderer->m_hasFfmpeg);
            ImGui::BeginDisabled(!canExport);
            ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::Accent());
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::AccentHover());
            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextOnAccent());

            std::string expBtn = std::string(ICON_FA_DOWNLOAD " ") + Loc::Get("UI_DVR_EXPORT_BTN");
            if (ImGui::Button(expBtn.c_str(), ImVec2(0, 32.0f * s))) {
                ctx.mainRenderer->m_isDvrExporting.store(true);
                {
                    std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_workerStatusMutex);
                    ctx.mainRenderer->m_dvrExportStatus.clear();
                }

                uint32_t sRate = 48000, channels = 2;
                std::vector<float> samples = ctx.engine->ExtractLiveDvrSamples(static_cast<double>(ctx.mainRenderer->m_dvrClipSeconds), sRate, channels);

                std::string titleStr = ctx.mainRenderer->m_dvrTitleInput;
                std::string artistStr = ctx.mainRenderer->m_dvrArtistInput;
                std::string albumStr = ctx.mainRenderer->m_dvrAlbumInput;
                std::string saveDir = ctx.mainRenderer->m_dlSavePath;
                int fmtIdx = ctx.mainRenderer->m_dvrFormatIdx;
                int qIdx = ctx.mainRenderer->m_dvrQualityIdx;

                if (ctx.mainRenderer->m_dvrExportThread.joinable()) ctx.mainRenderer->m_dvrExportThread.join();
                ctx.mainRenderer->m_dvrExportThread = std::thread([ctx, samples, sRate, channels, titleStr, artistStr, albumStr, saveDir, fmtIdx, qIdx]() {
                    std::string tempWav = ConfigManager::GetTempDirectory() + "\\temp_dvr_raw.wav";

                    std::ofstream file(CommonUtils::Utf8ToWide(tempWav), std::ios::binary);
                    if (file.is_open()) {
                        uint32_t numSamples = static_cast<uint32_t>(samples.size());
                        uint32_t byteRate = sRate * channels * sizeof(int16_t);
                        uint16_t blockAlign = static_cast<uint16_t>(channels * sizeof(int16_t));
                        uint32_t dataSize = numSamples * sizeof(int16_t);
                        uint32_t chunkSize = 36 + dataSize;

                        file.write("RIFF", 4);
                        file.write(reinterpret_cast<const char*>(&chunkSize), 4);
                        file.write("WAVE", 4);
                        file.write("fmt ", 4);
                        uint32_t sub1 = 16; uint16_t fmt = 1; uint16_t ch = static_cast<uint16_t>(channels); uint16_t bits = 16;
                        file.write(reinterpret_cast<const char*>(&sub1), 4);
                        file.write(reinterpret_cast<const char*>(&fmt), 2);
                        file.write(reinterpret_cast<const char*>(&ch), 2);
                        file.write(reinterpret_cast<const char*>(&sRate), 4);
                        file.write(reinterpret_cast<const char*>(&byteRate), 4);
                        file.write(reinterpret_cast<const char*>(&blockAlign), 2);
                        file.write(reinterpret_cast<const char*>(&bits), 2);
                        file.write("data", 4);
                        file.write(reinterpret_cast<const char*>(&dataSize), 4);

                        for (float f : samples) {
                            float clamped = (std::clamp)(f, -1.0f, 1.0f);
                            int16_t s16 = static_cast<int16_t>(clamped * 32767.0f);
                            file.write(reinterpret_cast<const char*>(&s16), sizeof(int16_t));
                        }
                        file.close();
                    }

                    std::string safeTitle = titleStr;
                    safeTitle.erase(std::remove_if(safeTitle.begin(), safeTitle.end(), [](char c) {
                        return c == '\\' || c == '/' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|';
                        }), safeTitle.end());
                    if (safeTitle.empty()) safeTitle = "Live_Clip";

                    std::string ext = (fmtIdx == 0) ? ".mp3" : (fmtIdx == 1 ? ".flac" : ".wav");
                    std::string outFilePath = saveDir + "\\" + safeTitle + ext;

                    std::string toolsDir = ConfigManager::GetToolsDirectory();
                    std::string ffmpegPath = toolsDir + "\\ffmpeg.exe";

                    std::string cmd = "\"" + ffmpegPath + "\" -y -i \"" + tempWav + "\" ";
                    if (fmtIdx == 0) {
                        if (qIdx == 0) cmd += std::string(Constants::FFMPEG_ARGS_MP3_320) + " ";
                        else if (qIdx == 1) cmd += std::string(Constants::FFMPEG_ARGS_MP3_256) + " ";
                        else cmd += std::string(Constants::FFMPEG_ARGS_MP3_192) + " ";
                    }
                    else if (fmtIdx == 1) {
                        cmd += std::string(Constants::FFMPEG_ARGS_FLAC) + " ";
                    }
                    else {
                        cmd += std::string(Constants::FFMPEG_ARGS_WAV) + " ";
                    }

                    cmd += "-metadata title=\"" + titleStr + "\" -metadata artist=\"" + artistStr + "\" -metadata album=\"" + albumStr + "\" ";
                    cmd += "\"" + outFilePath + "\"";

                    STARTUPINFOW si = { sizeof(si) };
                    si.dwFlags = STARTF_USESHOWWINDOW;
                    si.wShowWindow = SW_HIDE;
                    PROCESS_INFORMATION pi = { 0 };
                    std::wstring wcmd = CommonUtils::Utf8ToWide(cmd);
                    std::vector<wchar_t> cmdBuf(wcmd.begin(), wcmd.end());
                    cmdBuf.push_back(L'\0');

                    if (CreateProcessW(NULL, cmdBuf.data(), NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
                        WaitForSingleObject(pi.hProcess, INFINITE);
                        CloseHandle(pi.hProcess);
                        CloseHandle(pi.hThread);

                        if (ctx.db) {
                            TrackMetadata meta = MetadataReader::Read(outFilePath);
                            meta.title = titleStr;
                            meta.artist = artistStr;
                            meta.album = albumStr;
                            ctx.db->AddTrack(meta);
                            ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
                        }

                        {
                            std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_workerStatusMutex);
                            ctx.mainRenderer->m_dvrExportStatus = std::string(Loc::Get("UI_DVR_EXPORTED")) + safeTitle + ext;
                        }
                    }
                    else {
                        std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_workerStatusMutex);
                        ctx.mainRenderer->m_dvrExportStatus = Loc::Get("UI_DVR_EXPORT_FAIL");
                    }

                    std::error_code ec;
                    std::filesystem::remove(CommonUtils::Utf8ToWide(tempWav), ec);
                    ctx.mainRenderer->m_isDvrExporting.store(false);
                    });
            }
            ImGui::PopStyleColor(3);
            ImGui::EndDisabled();

            ImGui::SameLine(0, 8.0f * s);
            if (ImGui::Button(Loc::Get("UI_PROP_CLOSE"), ImVec2(0, 32.0f * s))) {
                if (!ctx.mainRenderer->m_isDvrExporting.load()) {
                    ImGui::CloseCurrentPopup();
                }
            }

            ImGui::EndPopup();
        }
    }

    void ModalsManager::RenderBatchTagEditorModal(const UIContext& ctx) {
        std::string batchTitle = std::string(ICON_FA_SLIDERS " ") + Loc::Get("UI_BATCH_TITLE");
        if (ctx.mainRenderer->m_showBatchTagEditorModal) {
            ImGui::OpenPopup(batchTitle.c_str());
            ctx.mainRenderer->m_showBatchTagEditorModal = false;
        }

        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const float s = ctx.mainRenderer->GetDpiScale();
        const float modalW = (std::min)(580.0f * s, vp->WorkSize.x * 0.92f);
        ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.86f));

        if (ImGui::BeginPopupModal(batchTitle.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse)) {
            LockPopupNoMove();
            ImGui::TextColored(Constants::Theme::TextPrimary(), "%s (%zu)", Loc::Get("UI_BATCH_TITLE"), ctx.mainRenderer->m_selectedTrackIndices.size());
            ImGui::TextColored(Constants::Theme::TextMuted(), "%s", Loc::Get("UI_BATCH_DESC"));

            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

            ImGui::Checkbox("##ApplyArtist", &ctx.mainRenderer->m_batchApplyArtist);
            ImGui::SameLine(0, 8.0f * s);
            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_BATCH_ARTIST"));
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
            ImGui::BeginDisabled(!ctx.mainRenderer->m_batchApplyArtist);
            ImGui::InputTextWithHint("##BatchArtistInput", "", ctx.mainRenderer->m_batchArtist, sizeof(ctx.mainRenderer->m_batchArtist));
            ImGui::EndDisabled();

            ImGui::Spacing();

            ImGui::Checkbox("##ApplyAlbum", &ctx.mainRenderer->m_batchApplyAlbum);
            ImGui::SameLine(0, 8.0f * s);
            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_BATCH_ALBUM"));
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
            ImGui::BeginDisabled(!ctx.mainRenderer->m_batchApplyAlbum);
            ImGui::InputTextWithHint("##BatchAlbumInput", "", ctx.mainRenderer->m_batchAlbum, sizeof(ctx.mainRenderer->m_batchAlbum));
            ImGui::EndDisabled();

            ImGui::Spacing();

            float colW = (ImGui::GetContentRegionAvail().x - 16.0f * s) * 0.5f;

            ImGui::BeginGroup();
            ImGui::Checkbox("##ApplyGenre", &ctx.mainRenderer->m_batchApplyGenre);
            ImGui::SameLine(0, 8.0f * s);
            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_BATCH_GENRE"));
            ImGui::SetNextItemWidth(colW);
            ImGui::BeginDisabled(!ctx.mainRenderer->m_batchApplyGenre);
            ImGui::InputTextWithHint("##BatchGenreInput", "", ctx.mainRenderer->m_batchGenre, sizeof(ctx.mainRenderer->m_batchGenre));
            ImGui::EndDisabled();
            ImGui::EndGroup();

            ImGui::SameLine(0, 16.0f * s);

            ImGui::BeginGroup();
            ImGui::Checkbox("##ApplyYear", &ctx.mainRenderer->m_batchApplyYear);
            ImGui::SameLine(0, 8.0f * s);
            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_BATCH_YEAR"));
            ImGui::SetNextItemWidth(colW);
            ImGui::BeginDisabled(!ctx.mainRenderer->m_batchApplyYear);
            ImGui::InputTextWithHint("##BatchYearInput", "", ctx.mainRenderer->m_batchYear, sizeof(ctx.mainRenderer->m_batchYear));
            ImGui::EndDisabled();
            ImGui::EndGroup();

            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

            ImGui::Checkbox(Loc::Get("UI_BATCH_RENUMBER"), &ctx.mainRenderer->m_batchAutoRenumber);

            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

            ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::Accent());
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::AccentHover());
            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextOnAccent());
            std::string saveBtn = std::string(ICON_FA_CHECK " ") + Loc::Get("UI_BATCH_SAVE");
            if (ImGui::Button(saveBtn.c_str(), ImVec2(0, 32.0f * s))) {
                std::vector<int> sortedIndices(ctx.mainRenderer->m_selectedTrackIndices.begin(), ctx.mainRenderer->m_selectedTrackIndices.end());
                std::sort(sortedIndices.begin(), sortedIndices.end());

                int trackNo = 1;
                for (int idx : sortedIndices) {
                    if (idx >= 0 && idx < static_cast<int>(ctx.mainRenderer->m_trackList.size())) {
                        const auto& t = ctx.mainRenderer->m_trackList[idx];
                        std::string actualPath = t.filepath;
                        size_t cuePos = actualPath.find("?cue_start=");
                        if (cuePos != std::string::npos) actualPath = actualPath.substr(0, cuePos);

                        std::string curPlayActual = ctx.mainRenderer->m_currentPlayingFilePath;
                        size_t curCuePos = curPlayActual.find("?cue_start=");
                        if (curCuePos != std::string::npos) curPlayActual = curPlayActual.substr(0, curCuePos);

                        bool isPlayingThis = (!curPlayActual.empty() && curPlayActual == actualPath);
                        double lastPos = 0.0;
                        bool wasPlaying = false;
                        if (isPlayingThis) {
                            lastPos = ctx.decoder->GetCurrentPositionInSeconds();
                            wasPlaying = (ctx.engine->GetState() == EngineState::Playing);
                            ctx.engine->Stop();
                            ctx.decoder->Close();
                        }

                        std::wstring wpath = CommonUtils::Utf8ToWide(actualPath);
                        {
                            TagLib::FileName fn(wpath.c_str());
                            TagLib::FileRef f(fn);

                            if (!f.isNull() && f.tag()) {
                                TagLib::Tag* tag = f.tag();
                                std::string newTitle = t.title;
                                std::string newArtist = ctx.mainRenderer->m_batchApplyArtist ? ctx.mainRenderer->m_batchArtist : t.artist;
                                std::string newAlbum = ctx.mainRenderer->m_batchApplyAlbum ? ctx.mainRenderer->m_batchAlbum : t.album;

                                if (ctx.mainRenderer->m_batchApplyArtist) tag->setArtist(TagLib::String(newArtist, TagLib::String::UTF8));
                                if (ctx.mainRenderer->m_batchApplyAlbum) tag->setAlbum(TagLib::String(newAlbum, TagLib::String::UTF8));
                                if (ctx.mainRenderer->m_batchApplyGenre && strlen(ctx.mainRenderer->m_batchGenre) > 0) tag->setGenre(TagLib::String(ctx.mainRenderer->m_batchGenre, TagLib::String::UTF8));
                                if (ctx.mainRenderer->m_batchApplyYear && strlen(ctx.mainRenderer->m_batchYear) > 0) {
                                    try { tag->setYear(std::stoul(ctx.mainRenderer->m_batchYear)); }
                                    catch (...) {}
                                }
                                if (ctx.mainRenderer->m_batchAutoRenumber) tag->setTrack(trackNo++);

                                if (f.save() && ctx.db) {
                                    ctx.db->UpdateTrackMetadata(t.filepath, newTitle, newArtist, newAlbum);
                                    {
                                        std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_trackStateMutex);
                                        if (t.filepath == ctx.mainRenderer->m_currentPlayingFilePath) {
                                            ctx.mainRenderer->m_currentPlayingTrack.artist = newArtist;
                                            ctx.mainRenderer->m_currentPlayingTrack.album = newAlbum;
                                        }
                                    }
                                }
                            }
                        }

                        if (isPlayingThis) {
                            ctx.decoder->OpenFile(ctx.mainRenderer->m_currentPlayingFilePath);
                            ctx.decoder->StartDecoding(&ctx.engine->GetRingBuffer(), lastPos);
                            if (wasPlaying) ctx.engine->Start();
                        }
                    }
                }
                ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
                ImGui::CloseCurrentPopup();
            }
            ImGui::PopStyleColor(3);

            ImGui::SameLine(0, 8.0f * s);
            if (ImGui::Button(Loc::Get("UI_BATCH_CANCEL"), ImVec2(0, 32.0f * s))) {
                ImGui::CloseCurrentPopup();
            }

            ImGui::EndPopup();
        }
    }

    void ModalsManager::RenderTabColorModal(const UIContext& ctx) {
        const float s = ctx.mainRenderer->GetDpiScale();
        ImFont* monoFont = Constants::GetUiFonts().SafeMono();

        std::string colorTitle = std::string(ICON_FA_SLIDERS " ") + Loc::Get("UI_COLOR_TITLE");
        if (ctx.mainRenderer->m_showTabColorModal) {
            ImGui::OpenPopup(colorTitle.c_str());
            ctx.mainRenderer->m_showTabColorModal = false;
        }

        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const float modalW = (std::min)(620.0f * s, vp->WorkSize.x * 0.92f);
        ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.85f));

        if (ImGui::BeginPopupModal(colorTitle.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse)) {
            LockPopupNoMove();
            ImGui::BeginGroup();
            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_COLOR_PALETTE"));
            ImGui::SetNextItemWidth(240.0f * s);
            if (ImGui::ColorPicker4("##TabColorPicker", ctx.mainRenderer->m_customColorEdit,
                ImGuiColorEditFlags_NoAlpha | ImGuiColorEditFlags_NoSidePreview |
                ImGuiColorEditFlags_NoSmallPreview | ImGuiColorEditFlags_PickerHueBar |
                ImGuiColorEditFlags_NoInputs)) {
                int r = static_cast<int>(ctx.mainRenderer->m_customColorEdit[0] * 255);
                int g = static_cast<int>(ctx.mainRenderer->m_customColorEdit[1] * 255);
                int b = static_cast<int>(ctx.mainRenderer->m_customColorEdit[2] * 255);
                snprintf(ctx.mainRenderer->m_hexColorInput, sizeof(ctx.mainRenderer->m_hexColorInput), "#%02X%02X%02X", r, g, b);
            }
            ImGui::EndGroup();

            ImGui::SameLine(0, 20.0f * s);

            ImGui::BeginGroup();
            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_COLOR_TARGET"));
            ImGui::SameLine(0, 8.0f * s);
            const char* targetType = ctx.mainRenderer->m_isColoringFolder ? Loc::Get("UI_COLOR_FOLDER") : Loc::Get("UI_COLOR_PLAYLIST");
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextColored(Constants::Theme::TextPrimary(), "%s (%s)", ctx.mainRenderer->m_tabColorTargetName, targetType);
            ImGui::PopTextWrapPos();

            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_COLOR_HEX"));
            ImGui::PushFont(monoFont);
            ImGui::SetNextItemWidth(160.0f * s);
            if (ImGui::InputText("##HexColorIn", ctx.mainRenderer->m_hexColorInput, sizeof(ctx.mainRenderer->m_hexColorInput), ImGuiInputTextFlags_CharsUppercase)) {
                std::string str = ctx.mainRenderer->m_hexColorInput;
                if (str.rfind("#", 0) == 0) str = str.substr(1);
                if (str.length() == 6) {
                    try {
                        uint32_t val = std::stoul(str, nullptr, 16);
                        ctx.mainRenderer->m_customColorEdit[0] = ((val >> 16) & 0xFF) / 255.0f;
                        ctx.mainRenderer->m_customColorEdit[1] = ((val >> 8) & 0xFF) / 255.0f;
                        ctx.mainRenderer->m_customColorEdit[2] = (val & 0xFF) / 255.0f;
                    }
                    catch (...) {}
                }
            }
            ImGui::PopFont();

            ImGui::Spacing();
            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_COLOR_PRESETS"));

            const struct { const char* hex; ImVec4 col; } quickPresets[] = {
                { "#3BAEDB", Constants::Theme::Accent() },
                { "#E0A23A", Constants::Theme::HighlightYellow() },
                { "#4CC38A", Constants::Theme::SuccessGreen() },
                { "#D96B52", ImVec4(0.851f, 0.420f, 0.322f, 1.0f) },
                { "#E5484D", Constants::Theme::WarningRed() },
                { "#9D7BD4", ImVec4(0.616f, 0.482f, 0.831f, 1.0f) }
            };
            for (int q = 0; q < 6; ++q) {
                ImGui::PushStyleColor(ImGuiCol_Button, quickPresets[q].col);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, quickPresets[q].col);
                char btnId[32]; snprintf(btnId, sizeof(btnId), "##qcol%d", q);
                if (ImGui::Button(btnId, ImVec2(32.0f * s, 24.0f * s))) {
                    ctx.mainRenderer->m_customColorEdit[0] = quickPresets[q].col.x;
                    ctx.mainRenderer->m_customColorEdit[1] = quickPresets[q].col.y;
                    ctx.mainRenderer->m_customColorEdit[2] = quickPresets[q].col.z;
                    strncpy_s(ctx.mainRenderer->m_hexColorInput, quickPresets[q].hex, sizeof(ctx.mainRenderer->m_hexColorInput) - 1);
                }
                ImGui::PopStyleColor(2);
                if (q < 5) ImGui::SameLine(0, 6.0f * s);
            }

            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_COLOR_PREVIEW"));
            ImGui::SameLine(0, 8.0f * s);
            ImVec4 prevCol(ctx.mainRenderer->m_customColorEdit[0], ctx.mainRenderer->m_customColorEdit[1], ctx.mainRenderer->m_customColorEdit[2], 1.0f);
            ImVec2 prevPos = ImGui::GetCursorScreenPos();
            std::string prevBtn = std::string(ctx.mainRenderer->m_isColoringFolder ? ICON_FA_FOLDER_OPEN : ICON_FA_MUSIC) + " " + ctx.mainRenderer->m_tabColorTargetName;
            ImGui::Button(prevBtn.c_str(), ImVec2(0, 28.0f * s));
            ImVec2 prevMax = ImGui::GetItemRectMax();
            ImGui::GetWindowDrawList()->AddRectFilled(
                ImVec2(prevPos.x + 3.0f * s, prevPos.y + 6.0f * s),
                ImVec2(prevPos.x + 6.0f * s, prevMax.y - 6.0f * s),
                ImGui::ColorConvertFloat4ToU32(prevCol), 1.5f);

            ImGui::EndGroup();

            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

            ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::Accent());
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::AccentHover());
            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextOnAccent());
            if (ImGui::Button(Loc::Get("UI_COLOR_SAVE"), ImVec2(0, 32.0f * s))) {
                ImVec4 curCol(ctx.mainRenderer->m_customColorEdit[0], ctx.mainRenderer->m_customColorEdit[1], ctx.mainRenderer->m_customColorEdit[2], 1.0f);
                uint32_t finalColor = ImGui::ColorConvertFloat4ToU32(curCol);

                if (ctx.mainRenderer->m_isColoringFolder) {
                    ctx.mainRenderer->SetFolderColor(ctx.mainRenderer->m_tabColorTargetId, finalColor);
                    ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                }
                else if (ctx.db) {
                    ctx.db->SetPlaylistColor(ctx.mainRenderer->m_tabColorTargetId, finalColor);
                    ctx.mainRenderer->m_playlists = ctx.db->GetAllPlaylists();
                }
                ImGui::CloseCurrentPopup();
            }
            ImGui::PopStyleColor(3);

            ImGui::SameLine(0, 8.0f * s);
            if (ImGui::Button(Loc::Get("UI_BATCH_CANCEL"), ImVec2(0, 32.0f * s))) {
                ImGui::CloseCurrentPopup();
            }

            ImGui::EndPopup();
        }
    }

    void ModalsManager::RenderAboutModal(const UIContext& ctx) {
        const float s = ctx.mainRenderer->GetDpiScale();
        ImFont* titleFont = Constants::GetUiFonts().SafeTitle();
        ImFont* monoFont = Constants::GetUiFonts().SafeMono();

        if (ctx.mainRenderer->m_showAboutModal) {
            ImGui::OpenPopup(Loc::Get("UI_ABOUT_TITLE"));
            ctx.mainRenderer->m_showAboutModal = false;
        }

        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const float modalW = (std::min)(660.0f * s, vp->WorkSize.x * 0.92f);
        ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.88f));

        bool isOpen = true;
        if (ImGui::BeginPopupModal(Loc::Get("UI_ABOUT_TITLE"), &isOpen, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse)) {
            LockPopupNoMove();
            if (!isOpen) ImGui::CloseCurrentPopup();
            ImGui::PushTextWrapPos(0.0f);
            ImGui::BeginGroup();
            if (ctx.mainRenderer->m_appLogoTexture) {
                ImGui::Image((ImTextureID)ctx.mainRenderer->m_appLogoTexture, ImVec2(48.0f * s, 48.0f * s));
                ImGui::SameLine(0, 12.0f * s);
            }
            ImGui::BeginGroup();
            ImGui::PushFont(titleFont);
            ImGui::TextColored(Constants::Theme::TextPrimary(), "%s", Constants::APP_NAME);
            ImGui::PopFont();
            ImGui::PushFont(monoFont);
            ImGui::TextColored(Constants::Theme::TextMuted(), "%s", Constants::APP_VERSION);
            ImGui::PopFont();
            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_ABOUT_SUBTITLE"));
            ImGui::TextColored(Constants::Theme::TextMuted(), "%s", Loc::Get("UI_ABOUT_AUTHOR"));
            ImGui::EndGroup();
            ImGui::EndGroup();

            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_ABOUT_FORMATS"));
            ImGui::Spacing();

            const char* formatsList[] = {
                "MP3", "FLAC", "WAV", "AAC", "OGG", "M4A", "WMA", "OPUS", "APE", "CUE",
                "ALAC", "AIFF", "MKA", "WV", "TTA", "AC3", "DTS", "MP2", "DSF", "DFF",
                "MP4", "MKV", "AVI", "MOV", "FLV", "WEBM", "TS"
            };

            ImDrawList* drawList = ImGui::GetWindowDrawList();
            ImVec2 curP = ImGui::GetCursorScreenPos();
            float maxRowW = ImGui::GetContentRegionAvail().x;
            float startX = curP.x;
            float currentX = startX;
            float currentY = curP.y;
            const float tagH = 22.0f * s;

            ImGui::PushFont(monoFont);
            float monoH = ImGui::GetFontSize();
            for (int f = 0; f < IM_ARRAYSIZE(formatsList); ++f) {
                float textW = ImGui::CalcTextSize(formatsList[f]).x;
                float tw = textW + 12.0f * s;
                if (currentX + tw > startX + maxRowW) {
                    currentX = startX;
                    currentY += tagH + 6.0f * s;
                }
                drawList->AddRectFilled(ImVec2(currentX, currentY), ImVec2(currentX + tw, currentY + tagH), Constants::Theme::ToU32(Constants::Theme::BgRaised()), 4.0f * s);
                drawList->AddRect(ImVec2(currentX, currentY), ImVec2(currentX + tw, currentY + tagH), Constants::Theme::ToU32(Constants::Theme::Hairline()), 4.0f * s, 0, 1.0f);
                drawList->AddText(ImVec2(currentX + 6.0f * s, currentY + (tagH - monoH) * 0.5f), Constants::Theme::ToU32(Constants::Theme::TextSecondary()), formatsList[f]);
                currentX += tw + 6.0f * s;
            }
            ImGui::PopFont();
            ImGui::SetCursorScreenPos(ImVec2(startX, currentY + tagH + 8.0f * s));
            ImGui::Dummy(ImVec2(0.0f, 1.0f));

            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_ABOUT_ARCH"));
            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextPrimary());
            ImGui::BulletText("%s", Loc::Get("UI_ABOUT_ARCH_1"));
            ImGui::BulletText("%s", Loc::Get("UI_ABOUT_ARCH_2"));
            ImGui::BulletText("%s", Loc::Get("UI_ABOUT_ARCH_3"));
            ImGui::BulletText("%s", Loc::Get("UI_ABOUT_ARCH_4"));
            ImGui::BulletText("%s", Loc::Get("UI_ABOUT_ARCH_5"));
            ImGui::BulletText("%s", Loc::Get("UI_ABOUT_ARCH_6"));
            ImGui::PopStyleColor();

            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_ABOUT_TIPS"));
            ImGui::Spacing();
            ImGui::TextColored(Constants::Theme::TextMuted(), "%s", Loc::Get("UI_ABOUT_TIP_1"));
            ImGui::TextColored(Constants::Theme::TextMuted(), "%s", Loc::Get("UI_ABOUT_TIP_2"));
            ImGui::TextColored(Constants::Theme::TextMuted(), "%s", Loc::Get("UI_ABOUT_TIP_3"));
            ImGui::TextColored(Constants::Theme::TextMuted(), "%s", Loc::Get("UI_ABOUT_TIP_4"));

            ImGui::PopTextWrapPos();

            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();
            if (ImGui::Button(Loc::Get("UI_PROP_CLOSE"), ImVec2(0, 32.0f * s))) {
                ImGui::CloseCurrentPopup();
            }

            ImGui::EndPopup();
        }
    }

    void ModalsManager::RenderTagEditorModal(const UIContext& ctx) {
        const float s = ctx.mainRenderer->GetDpiScale();
        if (ctx.mainRenderer->m_showTagEditor) {
            ImGui::OpenPopup(Loc::Get("UI_TAG_EDIT_TITLE"));
            ctx.mainRenderer->m_showTagEditor = false;
        }

        const ImGuiViewport* tagVp = ImGui::GetMainViewport();
        ImGui::SetNextWindowSizeConstraints(ImVec2(440.0f * s, 0.0f), ImVec2((std::min)(600.0f * s, tagVp->WorkSize.x * 0.90f), tagVp->WorkSize.y * 0.85f));
        if (ImGui::BeginPopupModal(Loc::Get("UI_TAG_EDIT_TITLE"), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize)) {
            LockPopupNoMove();
            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_TAG_EDIT_DESC"));
            ImGui::Separator(); ImGui::Spacing();

            ImGui::PushTextWrapPos(ImGui::GetContentRegionAvail().x);
            ImGui::TextColored(Constants::Theme::TextMuted(), Loc::Get("UI_TAG_EDIT_FILE"), ctx.mainRenderer->m_editFilePath.c_str());
            ImGui::PopTextWrapPos();
            ImGui::Spacing();

            ImGui::InputText(Loc::Get("UI_TAG_EDIT_TITLE_FIELD"), ctx.mainRenderer->m_editTitle, sizeof(ctx.mainRenderer->m_editTitle));
            ImGui::InputText(Loc::Get("UI_TAG_EDIT_ARTIST_FIELD"), ctx.mainRenderer->m_editArtist, sizeof(ctx.mainRenderer->m_editArtist));
            ImGui::InputText(Loc::Get("UI_TAG_EDIT_ALBUM_FIELD"), ctx.mainRenderer->m_editAlbum, sizeof(ctx.mainRenderer->m_editAlbum));

            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

            ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::Accent());
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::AccentHover());
            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextOnAccent());
            if (ImGui::Button(Loc::Get("UI_TAG_EDIT_SAVE"), ImVec2(0, 32.0f * s))) {
                bool isNet = (ctx.mainRenderer->m_editFilePath.rfind("http", 0) == 0);
                if (isNet) {
                    ctx.db->UpdateTrackMetadata(ctx.mainRenderer->m_editFilePath, ctx.mainRenderer->m_editTitle, ctx.mainRenderer->m_editArtist, ctx.mainRenderer->m_editAlbum);
                    ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
                }
                else {
                    std::string actualEditPath = ctx.mainRenderer->m_editFilePath;
                    size_t cuePos = actualEditPath.find("?cue_start=");
                    if (cuePos != std::string::npos) actualEditPath = actualEditPath.substr(0, cuePos);

                    std::string curPlayPath = ctx.mainRenderer->GetCurrentPlayingFilePath();
                    std::string actualPlayPath = curPlayPath;
                    size_t playCuePos = actualPlayPath.find("?cue_start=");
                    if (playCuePos != std::string::npos) actualPlayPath = actualPlayPath.substr(0, playCuePos);

                    bool isCurrentlyPlaying = (!actualPlayPath.empty() && actualPlayPath == actualEditPath);
                    double lastPlayPos = 0.0;
                    bool wasPlaying = false;

                    if (isCurrentlyPlaying) {
                        lastPlayPos = ctx.decoder->GetCurrentPositionInSeconds();
                        wasPlaying = (ctx.engine->GetState() == EngineState::Playing);
                        ctx.engine->Stop();
                        ctx.decoder->Close();
                    }

                    bool writeOk = MetadataReader::WriteMetadata(actualEditPath, ctx.mainRenderer->m_editTitle, ctx.mainRenderer->m_editArtist, ctx.mainRenderer->m_editAlbum);

                    if (isCurrentlyPlaying) {
                        ctx.decoder->OpenFile(curPlayPath);
                        ctx.decoder->StartDecoding(&ctx.engine->GetRingBuffer(), lastPlayPos);
                        if (wasPlaying) ctx.engine->Start();
                    }

                    if (writeOk) {
                        ctx.db->UpdateTrackMetadata(ctx.mainRenderer->m_editFilePath, ctx.mainRenderer->m_editTitle, ctx.mainRenderer->m_editArtist, ctx.mainRenderer->m_editAlbum);
                        {
                            std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_trackStateMutex);
                            if (ctx.mainRenderer->m_editFilePath == ctx.mainRenderer->m_currentPlayingFilePath) {
                                ctx.mainRenderer->m_currentPlayingTrack.title = ctx.mainRenderer->m_editTitle;
                                ctx.mainRenderer->m_currentPlayingTrack.artist = ctx.mainRenderer->m_editArtist;
                                ctx.mainRenderer->m_currentPlayingTrack.album = ctx.mainRenderer->m_editAlbum;
                            }
                        }
                        ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
                        ctx.mainRenderer->m_toastMessage = Loc::Get("UI_TOAST_TAGS_SAVED");
                        ctx.mainRenderer->m_toastTimer = 2.5f;
                        ImGui::CloseCurrentPopup();
                    }
                    else {
                        ctx.mainRenderer->m_toastMessage = Loc::Get("UI_TOAST_TAGS_FAILED");
                        ctx.mainRenderer->m_toastTimer = 4.0f;
                    }
                }
                if (isNet) ImGui::CloseCurrentPopup();
            }
            ImGui::PopStyleColor(3);

            ImGui::SameLine(0, 8.0f * s);
            if (ImGui::Button(Loc::Get("UI_TAG_EDIT_CANCEL"), ImVec2(0, 32.0f * s))) {
                ImGui::CloseCurrentPopup();
            }

            ImGui::EndPopup();
        }
    }

    void ModalsManager::RenderSettingsModal(const UIContext& ctx) {
        const float s = ctx.mainRenderer->GetDpiScale();
        std::string settingsTitle = std::string(ICON_FA_WRENCH " ") + Loc::Get("UI_SETTINGS_TITLE") + "###SettingsModal";
        if (ctx.mainRenderer->m_showSettingsModal) {
            ctx.mainRenderer->m_availableLanguages = Loc::GetAvailableLanguages();
            ctx.mainRenderer->m_cachedAudioDevices = ctx.engine->GetPlaybackDevices();
            ImGui::OpenPopup(settingsTitle.c_str());
            ctx.mainRenderer->m_showSettingsModal = false;
        }

        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const float modalW = (std::min)(640.0f * s, vp->WorkSize.x * 0.92f);
        ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.86f));

        bool isOpen = true;
        if (ImGui::BeginPopupModal(settingsTitle.c_str(), &isOpen, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse)) {
            LockPopupNoMove();
            if (!isOpen) {
                ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                ImGui::CloseCurrentPopup();
            }

            if (ImGui::BeginTabBar("SettingsTabBar")) {
                std::string tabAudio = std::string(Loc::Get("UI_SET_TAB_AUDIO")) + "###SetTabAudio";
                if (ImGui::BeginTabItem(tabAudio.c_str())) {
                    ImGui::Spacing();

                    ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_DSP_DEVICE"));
                    ImGui::Spacing();
                    const auto& devices = ctx.mainRenderer->m_cachedAudioDevices;
                    if (!devices.empty()) {
                        std::vector<const char*> devNames;
                        int curDevIdx = 0;
                        std::string curDevId = ctx.engine->GetCurrentDeviceId();
                        for (size_t d = 0; d < devices.size(); ++d) {
                            devNames.push_back(devices[d].name.c_str());
                            if (!curDevId.empty() && devices[d].id == curDevId) curDevIdx = static_cast<int>(d);
                            else if (curDevId.empty() && devices[d].isDefault) curDevIdx = static_cast<int>(d);
                        }
                        ImGui::SetNextItemWidth((std::max)(180.0f * s, ImGui::GetContentRegionAvail().x - 40.0f * s));
                        if (ImGui::Combo("##SettingsAudioOutputDev", &curDevIdx, devNames.data(), static_cast<int>(devNames.size()))) {
                            ctx.engine->SetPlaybackDevice(devices[curDevIdx].id);
                            if (ctx.decoder) ctx.decoder->SetOutputSampleRate(ctx.engine->GetSampleRate());
                            ctx.mainRenderer->m_outputMode = ctx.engine->GetOutputMode();
                            ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                        }
                        ImGui::SameLine(0, 8.0f * s);
                    }
                    if (ImGui::Button(ICON_FA_REPEAT "##RefreshAudioDevs", ImVec2(32.0f * s, 0))) {
                        ctx.mainRenderer->m_cachedAudioDevices = ctx.engine->GetPlaybackDevices();
                    }

                    ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

                    ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_DSP_AUDIOPHILE"));
                    ImGui::Spacing();

                    ImGui::AlignTextToFramePadding();
                    ImGui::TextColored(Constants::Theme::TextPrimary(), "%s", Loc::Get("UI_DSP_OUTPUT_MODE"));
                    ImGui::SameLine(0, 12.0f * s);
                    int currentOutMode = ctx.mainRenderer->m_outputMode;
                    ImGui::SetNextItemWidth((std::min)(300.0f * s, (std::max)(160.0f * s, ImGui::GetContentRegionAvail().x)));
                    const char* outModes[] = {
                        Loc::Get("UI_DSP_OUT_SHARED"),
                        Loc::Get("UI_DSP_OUT_WASAPI")
                    };
                    if (ImGui::Combo("##SettingsOutputMode", &currentOutMode, outModes, IM_ARRAYSIZE(outModes))) {
                        ctx.mainRenderer->m_outputMode = currentOutMode;
                        ctx.engine->SetOutputMode(ctx.mainRenderer->m_outputMode);
                        if (ctx.decoder) {
                            if (ctx.mainRenderer->m_outputMode == 1) {
                                ctx.engine->SetSampleRate(ctx.decoder->GetSampleRate());
                            }
                            ctx.decoder->SetOutputSampleRate(ctx.engine->GetSampleRate());
                        }
                        ctx.mainRenderer->m_outputMode = ctx.engine->GetOutputMode();
                        ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                    }

                    ImGui::Spacing();
                    bool replayGain = ctx.mainRenderer->m_replayGainEnabled;
                    if (ImGui::Checkbox(Loc::Get("UI_DSP_REPLAYGAIN"), &replayGain)) {
                        ctx.mainRenderer->m_replayGainEnabled = replayGain;
                        ctx.engine->SetReplayGainEnabled(replayGain);
                        ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                    }

                    ImGui::EndTabItem();
                }

                std::string tabPlayback = std::string(Loc::Get("UI_SET_TAB_PLAYBACK")) + "###SetTabPlayback";
                if (ImGui::BeginTabItem(tabPlayback.c_str())) {
                    ImGui::Spacing();

                    ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_DSP_FADE"));
                    ImGui::Spacing();

                    bool fade = ctx.engine->GetFadeEnabled();
                    if (ImGui::Checkbox(Loc::Get("UI_DSP_FADE"), &fade)) {
                        ctx.engine->SetFadeEnabled(fade);
                        if (fade) {
                            ctx.mainRenderer->m_crossfadeEnabled = false;
                        }
                        ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                    }
                    if (fade) {
                        ImGui::Indent(24.0f * s);
                        float fadeIn = ctx.engine->GetFadeInDuration();
                        ImGui::SetNextItemWidth(180.0f * s);
                        if (ImGui::SliderFloat("##SetFadeInSec", &fadeIn, 0.0f, 10.0f, Loc::Get("UI_DSP_FADE_IN_FMT"))) {
                            ctx.engine->SetFadeInDuration(fadeIn);
                        }
                        ImGui::SameLine(0, 12.0f * s);
                        float fadeOut = ctx.engine->GetFadeOutDuration();
                        ImGui::SetNextItemWidth(180.0f * s);
                        if (ImGui::SliderFloat("##SetFadeOutSec", &fadeOut, 0.0f, 15.0f, Loc::Get("UI_DSP_FADE_OUT_FMT"))) {
                            ctx.engine->SetFadeOutDuration(fadeOut);
                        }
                        ImGui::Unindent(24.0f * s);
                    }

                    ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

                    ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_DSP_CROSSFADE"));
                    ImGui::Spacing();

                    if (ImGui::Checkbox(Loc::Get("UI_DSP_CROSSFADE"), &ctx.mainRenderer->m_crossfadeEnabled)) {
                        if (ctx.mainRenderer->m_crossfadeEnabled) {
                            ctx.engine->SetFadeEnabled(false);
                        }
                        ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                    }
                    if (ctx.mainRenderer->m_crossfadeEnabled) {
                        ImGui::Indent(24.0f * s);
                        ImGui::SetNextItemWidth(220.0f * s);
                        ImGui::SliderFloat("##SetCrossfadeSec", &ctx.mainRenderer->m_crossfadeSeconds, 1.0f, 10.0f, Loc::Get("UI_DSP_CROSSFADE_FMT"));
                        ImGui::Unindent(24.0f * s);
                    }

                    ImGui::EndTabItem();
                }

                std::string tabGeneral = std::string(Loc::Get("UI_SET_TAB_GENERAL")) + "###SetTabGeneral";
                if (ImGui::BeginTabItem(tabGeneral.c_str())) {
                    ImGui::Spacing();

                    ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_TT_LANG"));
                    ImGui::Spacing();
                    if (!ctx.mainRenderer->m_availableLanguages.empty()) {
                        std::vector<const char*> langNames;
                        int curLangIdx = 0;
                        for (size_t i = 0; i < ctx.mainRenderer->m_availableLanguages.size(); ++i) {
                            langNames.push_back(ctx.mainRenderer->m_availableLanguages[i].displayName.c_str());
                            if (ctx.mainRenderer->m_availableLanguages[i].code == Loc::GetCurrentLanguage()) {
                                curLangIdx = static_cast<int>(i);
                            }
                        }
                        ImGui::SetNextItemWidth(260.0f * s);
                        if (ImGui::Combo("##SettingsLangCombo", &curLangIdx, langNames.data(), static_cast<int>(langNames.size()))) {
                            Loc::LoadLanguage(ctx.mainRenderer->m_availableLanguages[curLangIdx].code);
                            ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                        }
                    }

                    ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

                    ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_SEEKER_STYLE_TITLE"));
                    ImGui::Spacing();
                    const char* seekerStyles[] = {
                        Loc::Get("UI_SEEKER_STYLE_LINE"),
                        Loc::Get("UI_SEEKER_STYLE_WAVE"),
                        Loc::Get("UI_SEEKER_STYLE_BLOCKS")
                    };
                    ImGui::SetNextItemWidth(320.0f * s);
                    if (ImGui::Combo("##SettingsSeekerStyle", &ctx.mainRenderer->m_seekerStyle, seekerStyles, IM_ARRAYSIZE(seekerStyles))) {
                        ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                    }

                    ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

                    if (ImGui::Checkbox(Loc::Get("UI_DSP_TOAST"), &ctx.mainRenderer->m_enableToastNotification)) {
                        ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                    }

                    ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

                    ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_SET_WEB_TITLE"));
                    ImGui::Spacing();
                    if (ImGui::Checkbox(Loc::Get("UI_SET_WEB_ENABLE"), &ctx.mainRenderer->m_webRemoteEnabled)) {
                        if (ctx.mainRenderer->m_webRemoteEnabled) {
                            ctx.mainRenderer->m_webController.Start(
                                &ctx.mainRenderer->m_webCommandQueue, ctx.engine, ctx.decoder,
                                ctx.mainRenderer, ctx.db, ctx.mainRenderer->m_webRemotePort,
                                ctx.mainRenderer->m_webRemoteToken, ctx.mainRenderer->m_webAllowShutdown);
                        }
                        else {
                            ctx.mainRenderer->m_webController.Stop();
                        }
                        ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                    }

                    ImGui::Indent(24.0f * s);
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_SET_WEB_PORT"));
                    ImGui::SameLine(0, 8.0f * s);
                    ImGui::SetNextItemWidth(100.0f * s);
                    if (ImGui::InputInt("##WebRemotePort", &ctx.mainRenderer->m_webRemotePort, 0, 0)) {
                        ctx.mainRenderer->m_webRemotePort = (std::clamp)(ctx.mainRenderer->m_webRemotePort, 1024, 65535);
                        if (ctx.mainRenderer->m_webRemoteEnabled) {
                            ctx.mainRenderer->m_webController.Stop();
                            ctx.mainRenderer->m_webController.Start(
                                &ctx.mainRenderer->m_webCommandQueue, ctx.engine, ctx.decoder,
                                ctx.mainRenderer, ctx.db, ctx.mainRenderer->m_webRemotePort,
                                ctx.mainRenderer->m_webRemoteToken, ctx.mainRenderer->m_webAllowShutdown);
                        }
                        ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                    }

                    ImGui::SameLine(0, 16.0f * s);
                    ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_SET_WEB_TOKEN"));
                    ImGui::SameLine(0, 8.0f * s);
                    ImGui::SetNextItemWidth((std::max)(120.0f * s, ImGui::GetContentRegionAvail().x));
                    if (ImGui::InputTextWithHint("##WebRemoteToken", Loc::Get("UI_SET_WEB_TOKEN_HINT"), ctx.mainRenderer->m_webRemoteToken, sizeof(ctx.mainRenderer->m_webRemoteToken))) {
                        ctx.mainRenderer->m_webController.UpdateSecurity(ctx.mainRenderer->m_webRemoteToken, ctx.mainRenderer->m_webAllowShutdown);
                        ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                    }

                    ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::HighlightYellow());
                    if (ImGui::Checkbox(Loc::Get("UI_SET_WEB_SHUTDOWN"), &ctx.mainRenderer->m_webAllowShutdown)) {
                        ctx.mainRenderer->m_webController.UpdateSecurity(ctx.mainRenderer->m_webRemoteToken, ctx.mainRenderer->m_webAllowShutdown);
                        ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                    }
                    ImGui::PopStyleColor();
                    ImGui::Unindent(24.0f * s);

                    ImGui::EndTabItem();
                }

                ImGui::EndTabBar();
            }

            ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();
            if (ImGui::Button(Loc::Get("UI_PROP_CLOSE"), ImVec2(0, 32.0f * s))) {
                ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                ImGui::CloseCurrentPopup();
            }

            ImGui::EndPopup();
        }
    }
}