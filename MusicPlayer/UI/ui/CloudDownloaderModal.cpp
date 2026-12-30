#include "CloudDownloaderModal.h"
#include "../UIRenderer.h"
#include "../../Core/LocalizationManager.h"
#include "../../Core/AppConstants.h"
#include "../../Network/CloudDownloader.h"
#include "../../Utils/AlbumArtLoader.h"
#include "../../Utils/MetadataReader.h"
#include "../../Utils/CommonUtils.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <shlobj.h>
#include <filesystem>
#include <algorithm>

namespace Audio {

    void CloudDownloaderModal::Render(const UIContext& ctx) {
        std::string dlTitle = std::string(ICON_FA_CLOUD " ") + Loc::Get("UI_DL_TITLE");
        if (ctx.mainRenderer->m_showCloudDownloader) {
            ImGui::OpenPopup(dlTitle.c_str());
            ctx.mainRenderer->m_showCloudDownloader = false;
        }

        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const float s = ctx.mainRenderer->GetDpiScale();
        const float modalW = (std::min)(740.0f * s, vp->WorkSize.x * 0.92f);
        ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.88f));

        bool isOpen = true;
        if (ImGui::BeginPopupModal(dlTitle.c_str(), &isOpen,
            ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse))
        {
            auto cleanupSearchAndProbeTextures = [&]() {
                for (auto& res : ctx.mainRenderer->m_uiSearchResults) {
                    if (res.textureSRV) static_cast<ID3D11ShaderResourceView*>(res.textureSRV)->Release();
                    if (!res.localThumbPath.empty()) {
                        std::error_code ec;
                        std::filesystem::remove(CommonUtils::Utf8ToWide(res.localThumbPath), ec);
                    }
                }
                ctx.mainRenderer->m_uiSearchResults.clear();
                if (ctx.mainRenderer->m_dlProbeThumbSRV) {
                    ctx.mainRenderer->m_dlProbeThumbSRV->Release();
                    ctx.mainRenderer->m_dlProbeThumbSRV = nullptr;
                }
                ctx.mainRenderer->m_dlProbeThumbLoaded = false;
                };

            if (!isOpen) {
                cleanupSearchAndProbeTextures();
                ctx.mainRenderer->m_cloudDownloader.Cancel();
                ctx.mainRenderer->m_cloudDownloader.Reset();
                ctx.mainRenderer->m_dlImportedToLibrary = false;
                ctx.mainRenderer->m_dlCreatedPlaylistId = -1;
                ctx.mainRenderer->m_dlCreatedPlaylistName.clear();
                ctx.mainRenderer->m_dlPlaylistFilter[0] = '\0';
                ImGui::CloseCurrentPopup();
            }

            auto formatLocCount = [](const char* fmt, size_t count) -> std::string {
                char buf[256];
                if (fmt && std::strchr(fmt, '%') != nullptr) {
                    snprintf(buf, sizeof(buf), fmt, count);
                    return buf;
                }
                snprintf(buf, sizeof(buf), "%s (%zu)", fmt ? fmt : "", count);
                return buf;
                };

            auto formatLocStr = [](const char* fmt, const char* arg) -> std::string {
                char buf[512];
                if (fmt && std::strchr(fmt, '%') != nullptr) {
                    snprintf(buf, sizeof(buf), fmt, arg ? arg : "");
                    return buf;
                }
                snprintf(buf, sizeof(buf), "%s %s", fmt ? fmt : "", arg ? arg : "");
                return buf;
                };

            const float btnH = 32.0f * s;
            ImFont* monoFont = Constants::GetUiFonts().SafeMono();

            DownloadState dlState = ctx.mainRenderer->m_cloudDownloader.GetState();
            if (dlState == DownloadState::Finished) {
                auto downloadedFiles = ctx.mainRenderer->m_cloudDownloader.GetDownloadedFiles();
                if (downloadedFiles.empty() && !ctx.mainRenderer->m_cloudDownloader.GetResultFilePath().empty()) {
                    downloadedFiles.push_back(ctx.mainRenderer->m_cloudDownloader.GetResultFilePath());
                }
                bool isPlaylist = ctx.mainRenderer->m_cloudDownloader.IsPlaylistMode() || downloadedFiles.size() > 1;
                if (!ctx.mainRenderer->m_dlImportedToLibrary && ctx.db && !downloadedFiles.empty()) {
                    std::vector<TrackMetadata> newTracks;
                    newTracks.reserve(downloadedFiles.size());
                    for (const auto& f : downloadedFiles) {
                        newTracks.push_back(MetadataReader::Read(f));
                    }
                    ctx.db->AddTracksBatch(newTracks);
                    if (isPlaylist) {
                        std::string plName = ctx.mainRenderer->m_cloudDownloader.GetPlaylistTitle();
                        if (plName.empty()) plName = "Cloud Playlist " + std::to_string(ctx.mainRenderer->m_playlists.size() + 1);
                        ctx.db->CreatePlaylist(plName);
                        ctx.mainRenderer->m_playlists = ctx.db->GetAllPlaylists();
                        int targetPlId = -1;
                        for (const auto& pl : ctx.mainRenderer->m_playlists) {
                            if (pl.name == plName) {
                                targetPlId = pl.id;
                                break;
                            }
                        }
                        if (targetPlId != -1) {
                            for (const auto& f : downloadedFiles) {
                                ctx.db->AddTrackToPlaylist(targetPlId, f);
                            }
                            ctx.mainRenderer->m_dlCreatedPlaylistId = targetPlId;
                            ctx.mainRenderer->m_dlCreatedPlaylistName = plName;
                        }
                    }
                    ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
                    ctx.mainRenderer->m_dlImportedToLibrary = true;
                }

                if (isPlaylist) {
                    std::string doneMsg = formatLocCount(Loc::Get("UI_DL_PL_DONE"), downloadedFiles.size());
                    ImGui::TextColored(Constants::Theme::SuccessGreen(), ICON_FA_CHECK " %s", doneMsg.c_str());
                    if (ctx.mainRenderer->m_dlCreatedPlaylistId != -1) {
                        std::string plMsg = formatLocStr(Loc::Get("UI_DL_PL_CREATED"), ctx.mainRenderer->m_dlCreatedPlaylistName.c_str());
                        ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", plMsg.c_str());
                    }
                }
                else {
                    ImGui::TextColored(Constants::Theme::SuccessGreen(), ICON_FA_CHECK " %s", Loc::Get("UI_DL_DONE_LIB"));
                }
                ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();
                ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_DL_SAVED_DIR"));
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextColored(Constants::Theme::TextPrimary(), "%s", ctx.mainRenderer->m_dlSavePath.c_str());
                ImGui::PopTextWrapPos();

                if (!downloadedFiles.empty()) {
                    ImGui::Spacing();
                    std::string importedHdr = formatLocCount(Loc::Get("UI_DL_IMPORTED_TRACKS"), downloadedFiles.size());
                    ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", importedHdr.c_str());
                    float listH = (std::min)(180.0f * s, (std::max)(44.0f * s, static_cast<float>(downloadedFiles.size()) * 24.0f * s + 16.0f * s));
                    ImGui::BeginChild("FinishedBatchList", ImVec2(0, listH), true);
                    for (size_t fIdx = 0; fIdx < downloadedFiles.size(); ++fIdx) {
                        size_t slash = downloadedFiles[fIdx].find_last_of("\\/");
                        std::string fname = (slash != std::string::npos) ? downloadedFiles[fIdx].substr(slash + 1) : downloadedFiles[fIdx];
                        ImGui::Bullet();
                        ImGui::TextColored(Constants::Theme::TextPrimary(), "%s", fname.c_str());
                    }
                    ImGui::EndChild();
                }

                ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

                if (ctx.engine && ctx.decoder && !downloadedFiles.empty()) {
                    ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::Accent());
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::AccentHover());
                    ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextOnAccent());
                    std::string playBtnText = std::string(ICON_FA_PLAY " ") + (isPlaylist ? Loc::Get("UI_DL_PLAY_PL_NOW") : Loc::Get("UI_DL_PLAY_TRK_NOW"));
                    if (ImGui::Button(playBtnText.c_str(), ImVec2(0, btnH))) {
                        if (isPlaylist && ctx.mainRenderer->m_dlCreatedPlaylistId != -1) {
                            ctx.mainRenderer->m_activePlaylistTab = ctx.mainRenderer->m_dlCreatedPlaylistId;
                            ctx.mainRenderer->m_trackList = ctx.db->GetPlaylistTracks(ctx.mainRenderer->m_dlCreatedPlaylistId);
                        }
                        else {
                            ctx.mainRenderer->m_activePlaylistTab = TabAllTracks;
                            ctx.mainRenderer->m_trackList = ctx.db->GetAllTracks();
                        }
                        ctx.mainRenderer->PlayTrackByIndex(0, ctx.engine, ctx.decoder, ctx.device);
                        ctx.mainRenderer->m_cloudDownloader.Reset();
                        ctx.mainRenderer->m_dlImportedToLibrary = false;
                        ctx.mainRenderer->m_dlCreatedPlaylistId = -1;
                        ctx.mainRenderer->m_dlCreatedPlaylistName.clear();
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::PopStyleColor(3);
                    ImGui::SameLine(0, 8.0f * s);
                }
                std::string openFolderBtn = std::string(ICON_FA_FOLDER_OPEN " ") + Loc::Get("UI_DL_OPEN_FOLDER");
                if (ImGui::Button(openFolderBtn.c_str(), ImVec2(0, btnH))) {
                    ShellExecuteW(nullptr, L"open", CommonUtils::Utf8ToWide(ctx.mainRenderer->m_dlSavePath).c_str(), nullptr, nullptr, SW_SHOW);
                }
                ImGui::SameLine(0, 8.0f * s);
                if (ImGui::Button(Loc::Get("UI_DL_DL_ANOTHER"), ImVec2(0, btnH))) {
                    ctx.mainRenderer->m_cloudDownloader.Reset();
                    ctx.mainRenderer->m_dlImportedToLibrary = false;
                    ctx.mainRenderer->m_dlCreatedPlaylistId = -1;
                    ctx.mainRenderer->m_dlCreatedPlaylistName.clear();
                    ctx.mainRenderer->m_dlUrlInput[0] = '\0';
                }
                ImGui::SameLine(0, 8.0f * s);
                if (ImGui::Button(Loc::Get("UI_DL_DONE"), ImVec2(0, btnH))) {
                    ctx.mainRenderer->m_cloudDownloader.Reset();
                    ctx.mainRenderer->m_dlImportedToLibrary = false;
                    ctx.mainRenderer->m_dlCreatedPlaylistId = -1;
                    ctx.mainRenderer->m_dlCreatedPlaylistName.clear();
                    ImGui::CloseCurrentPopup();
                }
            }
            else if (dlState == DownloadState::PlaylistPreviewDone) {
                auto playlistMeta = ctx.mainRenderer->m_cloudDownloader.GetPlaylistMetadata();

                ImGui::TextColored(Constants::Theme::TextPrimary(), "%s", playlistMeta.title.c_str());
                ImGui::TextColored(Constants::Theme::TextSecondary(), Loc::Get("UI_DL_PL_INFO"), playlistMeta.totalCount, playlistMeta.uploader.c_str());
                ImGui::Spacing();

                std::string filterKeyword = CommonUtils::ToLowerUtf8(CommonUtils::TrimAsciiWhitespace(ctx.mainRenderer->m_dlPlaylistFilter));

                auto matchesFilter = [&filterKeyword](const PlaylistTrackItem& item) -> bool {
                    if (filterKeyword.empty()) return true;
                    return CommonUtils::ContainsIgnoreCaseUtf8(item.title, filterKeyword) ||
                        CommonUtils::ContainsIgnoreCaseUtf8(item.uploader, filterKeyword);
                    };

                int selectedCount = 0;
                int matchingCount = 0;
                for (const auto& item : playlistMeta.items) {
                    if (item.selected) selectedCount++;
                    if (matchesFilter(item)) matchingCount++;
                }

                if (ImGui::Button(filterKeyword.empty() ? Loc::Get("UI_DL_SEL_ALL") : Loc::Get("UI_DL_SEL_FILT"), ImVec2(0, 28.0f * s))) {
                    if (filterKeyword.empty()) {
                        ctx.mainRenderer->m_cloudDownloader.SetAllPlaylistItemsSelected(true);
                    }
                    else {
                        for (const auto& item : playlistMeta.items) {
                            if (matchesFilter(item)) {
                                ctx.mainRenderer->m_cloudDownloader.SetPlaylistItemSelection(item.index, true);
                            }
                        }
                    }
                }
                ImGui::SameLine(0, 8.0f * s);
                if (ImGui::Button(filterKeyword.empty() ? Loc::Get("UI_DL_DESEL_ALL") : Loc::Get("UI_DL_DESEL_FILT"), ImVec2(0, 28.0f * s))) {
                    if (filterKeyword.empty()) {
                        ctx.mainRenderer->m_cloudDownloader.SetAllPlaylistItemsSelected(false);
                    }
                    else {
                        for (const auto& item : playlistMeta.items) {
                            if (matchesFilter(item)) {
                                ctx.mainRenderer->m_cloudDownloader.SetPlaylistItemSelection(item.index, false);
                            }
                        }
                    }
                }
                ImGui::SameLine(0, 8.0f * s);
                if (filterKeyword.empty()) {
                    ImGui::TextColored(Constants::Theme::Accent(), Loc::Get("UI_DL_SEL_COUNT"), selectedCount, playlistMeta.totalCount);
                }
                else {
                    ImGui::TextColored(Constants::Theme::Accent(), Loc::Get("UI_DL_SEL_MATCH"), selectedCount, matchingCount, playlistMeta.totalCount);
                }

                float filterW = 200.0f * s;
                float filterTargetX = ImGui::GetWindowContentRegionMax().x - filterW;
                ImGui::SameLine();
                if (ImGui::GetCursorPosX() + 12.0f * s > filterTargetX) {
                    ImGui::NewLine();
                    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
                }
                else {
                    ImGui::SetCursorPosX(filterTargetX);
                    ImGui::SetNextItemWidth(filterW);
                }
                std::string searchHint = std::string(ICON_FA_SEARCH " ") + Loc::Get("UI_DL_SEARCH_SONG");
                ImGui::InputTextWithHint("##PlaylistFilterBox", searchHint.c_str(), ctx.mainRenderer->m_dlPlaylistFilter, sizeof(ctx.mainRenderer->m_dlPlaylistFilter));

                ImGui::Spacing();
                float tableH = (std::min)(320.0f * s, vp->WorkSize.y * 0.45f);
                ImGui::BeginChild("PlaylistTrackListChild", ImVec2(0, tableH), true);
                if (ImGui::BeginTable("PlaylistTrackTable", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_ScrollY)) {
                    ImGui::TableSetupScrollFreeze(0, 1);
                    ImGui::TableSetupColumn("##CheckCol", ImGuiTableColumnFlags_WidthFixed, 32.0f * s);
                    ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 36.0f * s);
                    ImGui::TableSetupColumn(Loc::Get("UI_DL_COL_TITLE"), ImGuiTableColumnFlags_WidthStretch);
                    ImGui::TableSetupColumn(Loc::Get("UI_DL_COL_DUR"), ImGuiTableColumnFlags_WidthFixed, 72.0f * s);
                    ImGui::TableHeadersRow();

                    for (size_t idx = 0; idx < playlistMeta.items.size(); ++idx) {
                        const auto& item = playlistMeta.items[idx];
                        if (!matchesFilter(item)) continue;

                        ImGui::TableNextRow();
                        ImGui::PushID(static_cast<int>(idx));

                        ImGui::TableSetColumnIndex(0);
                        bool isSel = item.selected;
                        if (ImGui::Checkbox("##itemCheck", &isSel)) {
                            ctx.mainRenderer->m_cloudDownloader.SetPlaylistItemSelection(item.index, isSel);
                        }

                        ImGui::TableSetColumnIndex(1);
                        ImGui::PushFont(monoFont);
                        ImGui::TextDisabled("%d", item.index);
                        ImGui::PopFont();

                        ImGui::TableSetColumnIndex(2);
                        ImVec4 titleCol = isSel ? Constants::Theme::TextPrimary() : Constants::Theme::TextMuted();
                        ImGui::TextColored(titleCol, "%s", item.title.c_str());

                        ImGui::TableSetColumnIndex(3);
                        ImGui::PushFont(monoFont);
                        ImGui::TextColored(Constants::Theme::TextMuted(), "%s", item.duration.empty() ? "--:--" : item.duration.c_str());
                        ImGui::PopFont();

                        ImGui::PopID();
                    }
                    ImGui::EndTable();
                }
                ImGui::EndChild();

                ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

                auto getSelectedUrls = [&]() -> std::vector<std::string> {
                    std::vector<std::string> urls;
                    for (const auto& it : playlistMeta.items) {
                        if (it.selected && !it.url.empty()) {
                            urls.push_back(it.url);
                        }
                    }
                    return urls;
                    };

                ImGui::BeginDisabled(selectedCount == 0);
                ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::Accent());
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::AccentHover());
                ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextOnAccent());
                std::string dlSelectedBtnFmt = std::string(ICON_FA_DOWNLOAD " ") + formatLocCount(Loc::Get("UI_DL_BTN_SEL"), static_cast<size_t>(selectedCount));
                if (ImGui::Button(dlSelectedBtnFmt.c_str(), ImVec2(0, btnH))) {
                    std::vector<std::string> urls = getSelectedUrls();
                    ctx.mainRenderer->m_cloudDownloader.StartDownload(playlistMeta.url, ctx.mainRenderer->m_dlMediaType, ctx.mainRenderer->m_dlFormat, ctx.mainRenderer->m_dlQuality, ctx.mainRenderer->m_dlEmbedCover, ctx.mainRenderer->m_dlEmbedMetadata, ctx.mainRenderer->m_dlEmbedSubtitles, ctx.mainRenderer->m_dlSavePath, urls, playlistMeta.title);
                    ctx.mainRenderer->m_dlPlaylistFilter[0] = '\0';
                }
                ImGui::PopStyleColor(3);
                ImGui::EndDisabled();

                ImGui::SameLine(0, 8.0f * s);
                std::string dlAllBtnFmt = formatLocCount(Loc::Get("UI_DL_BTN_ALL"), static_cast<size_t>(playlistMeta.totalCount));
                if (ImGui::Button(dlAllBtnFmt.c_str(), ImVec2(0, btnH))) {
                    ctx.mainRenderer->m_cloudDownloader.StartDownload(playlistMeta.url, ctx.mainRenderer->m_dlMediaType, ctx.mainRenderer->m_dlFormat, ctx.mainRenderer->m_dlQuality, ctx.mainRenderer->m_dlEmbedCover, ctx.mainRenderer->m_dlEmbedMetadata, ctx.mainRenderer->m_dlEmbedSubtitles, ctx.mainRenderer->m_dlSavePath, {}, playlistMeta.title);
                    ctx.mainRenderer->m_dlPlaylistFilter[0] = '\0';
                }
                ImGui::SameLine(0, 8.0f * s);
                if (ImGui::Button(Loc::Get("UI_BATCH_CANCEL"), ImVec2(0, btnH))) {
                    ctx.mainRenderer->m_cloudDownloader.Reset();
                    ctx.mainRenderer->m_dlPlaylistFilter[0] = '\0';
                }
            }
            else if (dlState == DownloadState::ProbeDone) {
                auto probeMeta = ctx.mainRenderer->m_cloudDownloader.GetProbeMetadata();
                if (!ctx.mainRenderer->m_dlProbeThumbLoaded) {
                    if (!probeMeta.localThumbPath.empty() && ctx.device) {
                        auto bytes = AlbumArtLoader::OptimizeAndResizeImage(CommonUtils::Utf8ToWide(probeMeta.localThumbPath), 240);
                        if (!bytes.empty()) {
                            ctx.mainRenderer->m_dlProbeThumbSRV = AlbumArtLoader::CreateTextureFromMemory(ctx.device, bytes);
                        }
                        std::error_code ec;
                        std::filesystem::remove(CommonUtils::Utf8ToWide(probeMeta.localThumbPath), ec);
                    }
                    ctx.mainRenderer->m_dlProbeThumbLoaded = true;
                    ctx.mainRenderer->m_dlSelectedAudioStreamIdx = 0;
                    ctx.mainRenderer->m_dlSelectedVideoStreamIdx = 0;
                }

                ImGui::BeginGroup();
                ImVec2 imgPos = ImGui::GetCursorScreenPos();
                const float thumbW = 128.0f * s, thumbH = 72.0f * s;
                if (ctx.mainRenderer->m_dlProbeThumbSRV) {
                    ImGui::GetWindowDrawList()->AddImageRounded((ImTextureID)ctx.mainRenderer->m_dlProbeThumbSRV, imgPos, ImVec2(imgPos.x + thumbW, imgPos.y + thumbH), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, 6.0f * s);
                    ImGui::Dummy(ImVec2(thumbW, thumbH));
                }
                else {
                    ImGui::GetWindowDrawList()->AddRectFilled(imgPos, ImVec2(imgPos.x + thumbW, imgPos.y + thumbH), Constants::Theme::ToU32(Constants::Theme::BgRaised()), 6.0f * s);
                    ImGui::Dummy(ImVec2(thumbW, thumbH));
                }
                ImGui::EndGroup();

                ImGui::SameLine(0, 12.0f * s);
                ImGui::BeginGroup();
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextColored(Constants::Theme::TextPrimary(), "%s", probeMeta.title.c_str());
                ImGui::PopTextWrapPos();
                ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", probeMeta.uploader.c_str());
                ImGui::SameLine(0, 8.0f * s);
                ImGui::PushFont(monoFont);
                ImGui::TextColored(Constants::Theme::TextMuted(), "|  %s", probeMeta.durationStr.empty() ? "--:--" : probeMeta.durationStr.c_str());
                ImGui::PopFont();
                ImGui::EndGroup();

                ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_DL_TYPE"));
                ImGui::SameLine(0, 12.0f * s);
                std::string audTab = std::string(Loc::Get("UI_DL_AUDIO")) + " (" + std::to_string(probeMeta.audioStreams.size()) + ")";
                ImGui::RadioButton(audTab.c_str(), &ctx.mainRenderer->m_dlMediaType, 0);
                ImGui::SameLine(0, 16.0f * s);
                std::string vidTab = std::string(Loc::Get("UI_DL_VIDEO")) + " (" + std::to_string(probeMeta.videoStreams.size()) + ")";
                ImGui::RadioButton(vidTab.c_str(), &ctx.mainRenderer->m_dlMediaType, 1);

                ImGui::Spacing();

                size_t activeStreamCount = (ctx.mainRenderer->m_dlMediaType == 0) ? probeMeta.audioStreams.size() : probeMeta.videoStreams.size();
                float streamListH = (std::min)(220.0f * s, (std::max)(72.0f * s, static_cast<float>(activeStreamCount) * 32.0f * s + 16.0f * s));
                ImGui::BeginChild("RealStreamsList", ImVec2(0, streamListH), true, ImGuiWindowFlags_HorizontalScrollbar);
                if (ctx.mainRenderer->m_dlMediaType == 0) {
                    if (probeMeta.audioStreams.empty()) {
                        ImGui::TextDisabled("%s", Loc::Get("UI_DL_NO_STANDALONE_AUD"));
                    }
                    else {
                        for (int i = 0; i < static_cast<int>(probeMeta.audioStreams.size()); ++i) {
                            const auto& st = probeMeta.audioStreams[i];
                            ImGui::PushID(i);
                            bool isSelected = (ctx.mainRenderer->m_dlSelectedAudioStreamIdx == i);
                            ImGui::PushFont(monoFont);
                            if (ImGui::RadioButton(st.displayLabel.c_str(), isSelected)) {
                                ctx.mainRenderer->m_dlSelectedAudioStreamIdx = i;
                            }
                            ImGui::PopFont();
                            if (i == 0) {
                                ImGui::SameLine(0, 8.0f * s);
                                ImGui::TextColored(Constants::Theme::Accent(), "%s", Loc::Get("UI_DL_BEST_NATIVE_AUD"));
                            }
                            ImGui::PopID();
                        }
                    }
                }
                else {
                    if (probeMeta.videoStreams.empty()) {
                        ImGui::TextDisabled("%s", Loc::Get("UI_DL_NO_VID_STREAMS"));
                    }
                    else {
                        for (int i = 0; i < static_cast<int>(probeMeta.videoStreams.size()); ++i) {
                            const auto& st = probeMeta.videoStreams[i];
                            ImGui::PushID(i + 1000);
                            bool isSelected = (ctx.mainRenderer->m_dlSelectedVideoStreamIdx == i);
                            ImGui::PushFont(monoFont);
                            if (ImGui::RadioButton(st.displayLabel.c_str(), isSelected)) {
                                ctx.mainRenderer->m_dlSelectedVideoStreamIdx = i;
                            }
                            ImGui::PopFont();
                            if (i == 0) {
                                ImGui::SameLine(0, 8.0f * s);
                                ImGui::TextColored(Constants::Theme::Accent(), "%s", Loc::Get("UI_DL_HIGHEST_RES"));
                            }
                            ImGui::PopID();
                        }
                    }
                }
                ImGui::EndChild();

                ImGui::Spacing();

                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_DL_AUTO_CONVERT"));
                ImGui::SameLine(0, 12.0f * s);
                ImGui::SetNextItemWidth((std::max)(180.0f * s, ImGui::GetContentRegionAvail().x));
                if (ctx.mainRenderer->m_dlMediaType == 0) {
                    const char* audioConvertOpts[] = {
                        Loc::Get("UI_DL_CONV_AUD_0"),
                        Loc::Get("UI_DL_CONV_AUD_1"),
                        Loc::Get("UI_DL_CONV_AUD_2"),
                        Loc::Get("UI_DL_CONV_AUD_3"),
                        Loc::Get("UI_DL_CONV_AUD_4"),
                        Loc::Get("UI_DL_CONV_AUD_5"),
                        Loc::Get("UI_DL_CONV_AUD_6"),
                        Loc::Get("UI_DL_CONV_AUD_7"),
                        Loc::Get("UI_DL_CONV_AUD_8")
                    };
                    ImGui::Combo("##AutoConvAudio", &ctx.mainRenderer->m_dlAutoConvertAudioIdx, audioConvertOpts, IM_ARRAYSIZE(audioConvertOpts));
                }
                else {
                    const char* videoConvertOpts[] = {
                        Loc::Get("UI_DL_CONV_VID_0"),
                        Loc::Get("UI_DL_CONV_VID_1"),
                        Loc::Get("UI_DL_CONV_VID_2"),
                        Loc::Get("UI_DL_CONV_VID_3"),
                        Loc::Get("UI_DL_CONV_VID_4"),
                        Loc::Get("UI_DL_CONV_VID_5")
                    };
                    ImGui::Combo("##AutoConvVideo", &ctx.mainRenderer->m_dlAutoConvertVideoIdx, videoConvertOpts, IM_ARRAYSIZE(videoConvertOpts));
                }

                ImGui::Spacing();

                if (ImGui::BeginTable("DlProbeOptsRow1", 3, ImGuiTableFlags_SizingStretchSame)) {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::Checkbox(Loc::Get("UI_DL_EMBED_COVER"), &ctx.mainRenderer->m_dlEmbedCover);
                    ImGui::TableSetColumnIndex(1);
                    ImGui::Checkbox(Loc::Get("UI_DL_EMBED_TAGS"), &ctx.mainRenderer->m_dlEmbedMetadata);
                    ImGui::TableSetColumnIndex(2);
                    ImGui::Checkbox(Loc::Get("UI_DL_EMBED_CHAPTERS"), &ctx.mainRenderer->m_dlEmbedChapters);
                    ImGui::EndTable();
                }

                ImGui::Checkbox(Loc::Get("UI_DL_SPONSORBLOCK"), &ctx.mainRenderer->m_dlSponsorBlock);
                if (ctx.mainRenderer->m_dlMediaType == 1) {
                    ImGui::SameLine(0, 20.0f * s);
                    ImGui::Checkbox(Loc::Get("UI_DL_EMBED_SUBS"), &ctx.mainRenderer->m_dlEmbedSubtitles);
                }

                ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

                ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::Accent());
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::AccentHover());
                ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextOnAccent());
                std::string startDlBtn = std::string(ICON_FA_DOWNLOAD " ") + Loc::Get("UI_DL_BTN_START_STREAM");
                if (ImGui::Button(startDlBtn.c_str(), ImVec2(0, btnH))) {
                    DownloadOptions opts;
                    opts.url = probeMeta.webpageUrl;
                    opts.isVideoMode = (ctx.mainRenderer->m_dlMediaType == 1);
                    if (!opts.isVideoMode) {
                        if (!probeMeta.audioStreams.empty() && ctx.mainRenderer->m_dlSelectedAudioStreamIdx < static_cast<int>(probeMeta.audioStreams.size())) {
                            opts.selectedFormatId = probeMeta.audioStreams[ctx.mainRenderer->m_dlSelectedAudioStreamIdx].formatId;
                        }
                        opts.autoConvertIdx = ctx.mainRenderer->m_dlAutoConvertAudioIdx;
                    }
                    else {
                        if (!probeMeta.videoStreams.empty() && ctx.mainRenderer->m_dlSelectedVideoStreamIdx < static_cast<int>(probeMeta.videoStreams.size())) {
                            opts.selectedFormatId = probeMeta.videoStreams[ctx.mainRenderer->m_dlSelectedVideoStreamIdx].formatId;
                        }
                        opts.autoConvertIdx = ctx.mainRenderer->m_dlAutoConvertVideoIdx;
                    }
                    opts.embedCover = ctx.mainRenderer->m_dlEmbedCover;
                    opts.embedMetadata = ctx.mainRenderer->m_dlEmbedMetadata;
                    opts.embedChapters = ctx.mainRenderer->m_dlEmbedChapters;
                    opts.embedSubs = ctx.mainRenderer->m_dlEmbedSubtitles;
                    opts.sponsorBlock = ctx.mainRenderer->m_dlSponsorBlock;
                    opts.savePath = ctx.mainRenderer->m_dlSavePath;

                    cleanupSearchAndProbeTextures();
                    ctx.mainRenderer->m_cloudDownloader.StartDownloadAdvanced(opts);
                }
                ImGui::PopStyleColor(3);

                ImGui::SameLine(0, 8.0f * s);
                std::string backBtn = std::string("< ") + Loc::Get("UI_BACK");
                if (ImGui::Button(backBtn.c_str(), ImVec2(0, btnH))) {
                    if (ctx.mainRenderer->m_dlProbeThumbSRV) {
                        ctx.mainRenderer->m_dlProbeThumbSRV->Release();
                        ctx.mainRenderer->m_dlProbeThumbSRV = nullptr;
                    }
                    ctx.mainRenderer->m_dlProbeThumbLoaded = false;
                    ctx.mainRenderer->m_cloudDownloader.Reset();
                }
            }
            else if (dlState == DownloadState::SearchDone) {
                if (ctx.mainRenderer->m_uiSearchResults.empty()) {
                    auto results = ctx.mainRenderer->m_cloudDownloader.GetSearchResults();
                    for (auto& res : results) {
                        if (!res.localThumbPath.empty()) {
                            auto bytes = AlbumArtLoader::OptimizeAndResizeImage(CommonUtils::Utf8ToWide(res.localThumbPath), 180);
                            if (!bytes.empty() && ctx.device) {
                                res.textureSRV = AlbumArtLoader::CreateTextureFromMemory(ctx.device, bytes);
                            }

                            std::error_code ec;
                            std::filesystem::remove(CommonUtils::Utf8ToWide(res.localThumbPath), ec);
                            res.localThumbPath.clear();
                        }
                        ctx.mainRenderer->m_uiSearchResults.push_back(res);
                    }
                }

                ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_DL_TOP_5"));
                ImGui::Spacing();

                float searchListH = (std::min)(380.0f * s, vp->WorkSize.y * 0.54f);
                ImGui::BeginChild("SearchResults", ImVec2(0, searchListH), true, ImGuiWindowFlags_AlwaysVerticalScrollbar);
                const float thumbW = 112.0f * s, thumbH = 64.0f * s;
                for (size_t i = 0; i < ctx.mainRenderer->m_uiSearchResults.size(); ++i) {
                    auto& res = ctx.mainRenderer->m_uiSearchResults[i];
                    ImGui::PushID(static_cast<int>(i));

                    ImGui::BeginGroup();
                    ImVec2 p = ImGui::GetCursorScreenPos();
                    if (res.textureSRV) {
                        ImGui::GetWindowDrawList()->AddImageRounded((ImTextureID)res.textureSRV, p, ImVec2(p.x + thumbW, p.y + thumbH), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, 6.0f * s);
                        ImGui::Dummy(ImVec2(thumbW, thumbH));
                    }
                    else {
                        ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + thumbW, p.y + thumbH), Constants::Theme::ToU32(Constants::Theme::BgRaised()), 6.0f * s);
                        ImGui::Dummy(ImVec2(thumbW, thumbH));
                    }
                    ImGui::EndGroup();

                    ImGui::SameLine(0, 12.0f * s);

                    ImGui::BeginGroup();
                    ImGui::TextWrapped("%s", res.title.c_str());
                    ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", res.uploader.c_str());
                    ImGui::SameLine(0, 8.0f * s);
                    ImGui::PushFont(monoFont);
                    ImGui::TextColored(Constants::Theme::TextMuted(), "|  %s", res.duration.empty() ? "--:--" : res.duration.c_str());
                    ImGui::PopFont();

                    ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::Accent());
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::AccentHover());
                    ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextOnAccent());
                    std::string analyzeBtn = std::string(ICON_FA_SLIDERS " ") + Loc::Get("UI_DL_INSPECT_STREAMS");
                    if (ImGui::Button(analyzeBtn.c_str(), ImVec2(0, 28.0f * s))) {
                        std::string targetUrl = res.url;
                        cleanupSearchAndProbeTextures();
                        ctx.mainRenderer->m_cloudDownloader.StartProbe(targetUrl);
                    }
                    ImGui::PopStyleColor(3);
                    ImGui::EndGroup();

                    ImGui::PopID();
                    if (i < ctx.mainRenderer->m_uiSearchResults.size() - 1) ImGui::Separator();
                }
                ImGui::EndChild();

                ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();
                std::string cancelBtn2 = std::string("< ") + Loc::Get("UI_BACK");
                if (ImGui::Button(cancelBtn2.c_str(), ImVec2(0, btnH))) {
                    cleanupSearchAndProbeTextures();
                    ctx.mainRenderer->m_cloudDownloader.Reset();
                }
            }
            else if (dlState == DownloadState::Updating) {
                ImGui::TextColored(Constants::Theme::TextPrimary(), ICON_FA_REPEAT " %s", ctx.mainRenderer->m_cloudDownloader.GetStatusText().c_str());
                ImGui::Spacing();
                ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_DL_UPDATING_DESC"));
                ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();
                if (ImGui::Button(Loc::Get("UI_BATCH_CANCEL"), ImVec2(0, btnH))) {
                    ctx.mainRenderer->m_cloudDownloader.Cancel();
                }
            }
            else if (dlState == DownloadState::UpdateDone) {
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextColored(Constants::Theme::SuccessGreen(), ICON_FA_CHECK " %s", ctx.mainRenderer->m_cloudDownloader.GetStatusText().c_str());
                ImGui::PopTextWrapPos();
                ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();
                if (ImGui::Button(Loc::Get("UI_OK"), ImVec2(0, btnH))) {
                    ctx.mainRenderer->m_cloudDownloader.Reset();
                }
            }
            else if (dlState == DownloadState::Searching || dlState == DownloadState::Probing || dlState == DownloadState::Downloading || dlState == DownloadState::Converting) {
                if (dlState == DownloadState::Searching || dlState == DownloadState::Probing) {
                    std::string curQuery = ctx.mainRenderer->m_cloudDownloader.GetSearchQuery();
                    if (curQuery.empty()) curQuery = ctx.mainRenderer->m_dlUrlInput;
                    if (dlState == DownloadState::Probing) {
                        ImGui::TextColored(Constants::Theme::TextPrimary(), "%s", Loc::Get("UI_DL_PROBING_STREAMS"));
                    }
                    else if (CloudDownloader::IsPlaylistUrl(curQuery)) {
                        ImGui::TextColored(Constants::Theme::TextPrimary(), "%s", Loc::Get("UI_DL_SCANNING_PL"));
                    }
                    else {
                        std::string searchMsg = formatLocStr(Loc::Get("UI_DL_SEARCHING_YT"), curQuery.c_str());
                        ImGui::TextColored(Constants::Theme::TextPrimary(), "%s", searchMsg.c_str());
                    }
                    ImGui::Spacing();
                    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, Constants::Theme::Accent());
                    ImGui::ProgressBar(-1.0f * static_cast<float>(ImGui::GetTime()), ImVec2(-1.0f, 18.0f * s), Loc::Get("UI_DL_SCANNING_META"));
                    ImGui::PopStyleColor();
                }
                else {
                    bool isPlaylistMode = ctx.mainRenderer->m_cloudDownloader.IsPlaylistMode();
                    float trackProgress = ctx.mainRenderer->m_cloudDownloader.GetProgress();
                    float overallProgress = ctx.mainRenderer->m_cloudDownloader.GetOverallProgress();
                    int curItem = ctx.mainRenderer->m_cloudDownloader.GetPlaylistCurrent();
                    int totItems = ctx.mainRenderer->m_cloudDownloader.GetPlaylistTotal();
                    std::string pTitle = ctx.mainRenderer->m_cloudDownloader.GetPlaylistTitle();
                    std::string curTrack = ctx.mainRenderer->m_cloudDownloader.GetDownloadTitle();
                    std::string status = ctx.mainRenderer->m_cloudDownloader.GetStatusText();
                    std::string speed = ctx.mainRenderer->m_cloudDownloader.GetSpeed();
                    std::string eta = ctx.mainRenderer->m_cloudDownloader.GetETA();
                    std::string fileSize = ctx.mainRenderer->m_cloudDownloader.GetFileSize();

                    if (isPlaylistMode && totItems > 0) {
                        if (!pTitle.empty()) {
                            ImGui::TextColored(Constants::Theme::TextPrimary(), "%s", pTitle.c_str());
                        }
                        ImGui::TextColored(Constants::Theme::TextSecondary(), Loc::Get("UI_DL_OVERALL_PROG"), (curItem > 0 ? curItem : 1), totItems);

                        char overallBuf[128];
                        snprintf(overallBuf, sizeof(overallBuf), Loc::Get("UI_DL_OVERALL_PCT"), overallProgress * 100.0f, (curItem > 0 ? curItem - 1 : 0), totItems);
                        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, Constants::Theme::SuccessGreen());
                        ImGui::ProgressBar(overallProgress, ImVec2(-1.0f, 20.0f * s), overallBuf);
                        ImGui::PopStyleColor();

                        ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

                        std::string itemDisplay = curTrack.empty() ? (std::string(Loc::Get("UI_TRACKS")) + " " + std::to_string(curItem)) : curTrack;
                        ImGui::TextColored(Constants::Theme::TextPrimary(), Loc::Get("UI_DL_CUR_ITEM"), curItem, totItems, itemDisplay.c_str());

                        char trackBuf[64];
                        if (!fileSize.empty()) snprintf(trackBuf, sizeof(trackBuf), "%.1f%% (%s)", trackProgress * 100.0f, fileSize.c_str());
                        else snprintf(trackBuf, sizeof(trackBuf), "%.1f%%", trackProgress * 100.0f);

                        ImGui::PushFont(monoFont);
                        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, Constants::Theme::Accent());
                        ImGui::ProgressBar(trackProgress, ImVec2(-1.0f, 18.0f * s), trackBuf);
                        ImGui::PopStyleColor();
                        ImGui::PopFont();
                    }
                    else {
                        std::string trackDisplay = curTrack.empty() ? Loc::Get("UI_ONLINE_STREAM") : curTrack;
                        ImGui::TextColored(Constants::Theme::TextPrimary(), Loc::Get("UI_DL_DOWNLOADING"), trackDisplay.c_str());

                        char progBuf[64];
                        if (!fileSize.empty()) snprintf(progBuf, sizeof(progBuf), "%.1f%% (%s)", trackProgress * 100.0f, fileSize.c_str());
                        else snprintf(progBuf, sizeof(progBuf), "%.1f%%", trackProgress * 100.0f);

                        ImGui::PushFont(monoFont);
                        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, Constants::Theme::Accent());
                        ImGui::ProgressBar(trackProgress, ImVec2(-1.0f, 22.0f * s), progBuf);
                        ImGui::PopStyleColor();
                        ImGui::PopFont();
                    }

                    ImGui::Spacing();
                    ImGui::TextColored(Constants::Theme::TextSecondary(), Loc::Get("UI_DL_STATUS"), status.c_str());
                    if (!speed.empty() || !eta.empty()) {
                        ImGui::TextColored(Constants::Theme::TextMuted(), Loc::Get("UI_DL_SPEED_ETA"), speed.empty() ? "--" : speed.c_str(), eta.empty() ? "--" : eta.c_str());
                    }

                    auto files = ctx.mainRenderer->m_cloudDownloader.GetDownloadedFiles();
                    if (!files.empty() && isPlaylistMode) {
                        ImGui::Spacing();
                        std::string compHdr = formatLocCount(Loc::Get("UI_DL_COMPLETED_TRKS"), files.size());
                        ImGui::TextColored(Constants::Theme::SuccessGreen(), ICON_FA_CHECK " %s", compHdr.c_str());
                        ImGui::BeginChild("CompletedFilesPreview", ImVec2(0, 112.0f * s), true);
                        for (size_t fIdx = 0; fIdx < files.size(); ++fIdx) {
                            size_t slash = files[fIdx].find_last_of("\\/");
                            std::string fname = (slash != std::string::npos) ? files[fIdx].substr(slash + 1) : files[fIdx];
                            ImGui::Bullet();
                            ImGui::TextColored(Constants::Theme::TextPrimary(), "%s", fname.c_str());
                        }
                        ImGui::EndChild();
                    }
                }

                ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.898f, 0.282f, 0.302f, 0.16f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.898f, 0.282f, 0.302f, 0.30f));
                ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.898f, 0.282f, 0.302f, 0.45f));
                ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::WarningRed());
                if (ImGui::Button(Loc::Get("UI_DL_CANCEL_TASK_BTN"), ImVec2(0, btnH))) {
                    ctx.mainRenderer->m_cloudDownloader.Cancel();
                }
                ImGui::PopStyleColor(4);
            }
            else {
                if (dlState == DownloadState::Error) {
                    ImGui::PushTextWrapPos(0.0f);
                    ImGui::TextColored(Constants::Theme::WarningRed(), "%s", ctx.mainRenderer->m_cloudDownloader.GetStatusText().c_str());
                    ImGui::PopTextWrapPos();
                }
                else {
                    ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_DL_ENTER_URL"));
                }

                ImGui::Spacing();
                ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
                bool enterPressed = ImGui::InputTextWithHint("##URLInput", Loc::Get("UI_DL_SEARCH_HINT"), ctx.mainRenderer->m_dlUrlInput, sizeof(ctx.mainRenderer->m_dlUrlInput), ImGuiInputTextFlags_EnterReturnsTrue);

                std::string inputStr = ctx.mainRenderer->m_dlUrlInput;
                bool isDirectUrl = (inputStr.find("http://") == 0 || inputStr.find("https://") == 0);
                bool isDetectedPlaylist = CloudDownloader::IsPlaylistUrl(inputStr);

                if (isDetectedPlaylist) {
                    ImGui::TextColored(Constants::Theme::Accent(), ICON_FA_COMPACT_DISC " %s", Loc::Get("UI_DL_PL_DETECTED"));
                }
                else if (isDirectUrl) {
                    ImGui::TextColored(Constants::Theme::SuccessGreen(), ICON_FA_LINK " %s", Loc::Get("UI_DL_DIRECT_URL_TIP"));
                }

                ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_DL_SAVE_TO"));
                ImGui::SameLine(0, 12.0f * s);
                ImGui::SetNextItemWidth((std::max)(120.0f * s, ImGui::GetContentRegionAvail().x - 44.0f * s));
                if (ctx.mainRenderer->m_dlSavePath.empty()) {
                    char docsPath[MAX_PATH];
                    if (SHGetFolderPathA(nullptr, CSIDL_MYMUSIC, nullptr, 0, docsPath) == S_OK) ctx.mainRenderer->m_dlSavePath = docsPath;
                }
                char pathBuf[1024]; strncpy_s(pathBuf, ctx.mainRenderer->m_dlSavePath.c_str(), sizeof(pathBuf) - 1);
                ImGui::InputText("##SavePath", pathBuf, sizeof(pathBuf), ImGuiInputTextFlags_ReadOnly);

                ImGui::SameLine(0, 8.0f * s);
                if (ImGui::Button("...##BrowsePath", ImVec2(36.0f * s, 0))) {
                    BROWSEINFOW bi = { 0 }; bi.hwndOwner = ctx.hwnd;
                    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
                    std::wstring wCurrentPath = CommonUtils::Utf8ToWide(ctx.mainRenderer->m_dlSavePath);
                    bi.lParam = reinterpret_cast<LPARAM>(wCurrentPath.c_str());
                    bi.lpfn = [](HWND hwnd, UINT uMsg, LPARAM lParam, LPARAM lpData) -> int {
                        if (uMsg == BFFM_INITIALIZED && lpData) SendMessageW(hwnd, BFFM_SETSELECTIONW, TRUE, lpData);
                        return 0;
                        };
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
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_DL_BOT_AUTH"));
                ImGui::SameLine(0, 12.0f * s);
                ImGui::SetNextItemWidth((std::min)(240.0f * s, (std::max)(140.0f * s, ImGui::GetContentRegionAvail().x * 0.48f)));
                const char* cookieBrowsers[] = {
                    Loc::Get("UI_DL_AUTH_AUTO"),
                    Loc::Get("UI_DL_AUTH_FIREFOX"),
                    Loc::Get("UI_DL_AUTH_EDGE"),
                    Loc::Get("UI_DL_AUTH_CHROME"),
                    Loc::Get("UI_DL_AUTH_BRAVE")
                };
                int curBrowser = ctx.mainRenderer->m_cloudDownloader.GetCookieBrowser();
                if (ImGui::Combo("##CookieBrowserCombo", &curBrowser, cookieBrowsers, IM_ARRAYSIZE(cookieBrowsers))) {
                    ctx.mainRenderer->m_cloudDownloader.SetCookieBrowser(curBrowser);
                }

                ImGui::SameLine(0, 8.0f * s);
                if (ImGui::Button(Loc::Get("UI_DL_IMPORT_COOKIES"), ImVec2(0, 0))) {
                    wchar_t fileBuf[MAX_PATH] = { 0 };
                    OPENFILENAMEW ofn = { sizeof(ofn) };
                    ofn.hwndOwner = ctx.hwnd;
                    ofn.lpstrFile = fileBuf;
                    ofn.nMaxFile = MAX_PATH;
                    ofn.lpstrFilter = L"Netscape Cookies (cookies.txt)\0*.txt\0All Files (*.*)\0*.*\0";
                    ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
                    if (GetOpenFileNameW(&ofn)) {
                        std::string destCookie = ConfigManager::GetAppDataDirectory() + "\\cookies.txt";
                        std::error_code ec;
                        std::filesystem::copy_file(fileBuf, CommonUtils::Utf8ToWide(destCookie), std::filesystem::copy_options::overwrite_existing, ec);
                        ctx.mainRenderer->m_cloudDownloader.SetCustomCookieFile(destCookie);
                    }
                }
                std::string activeCookie = ctx.mainRenderer->m_cloudDownloader.GetCustomCookieFile();
                if (!activeCookie.empty() || std::filesystem::exists(CommonUtils::Utf8ToWide(ConfigManager::GetAppDataDirectory() + "\\cookies.txt"))) {
                    std::string cookieOkStr = std::string(ICON_FA_CHECK " ") + Loc::Get("UI_DL_COOKIES_ACTIVE");
                    ImGui::SameLine(0, 8.0f * s);
                    if (ImGui::GetContentRegionAvail().x < ImGui::CalcTextSize(cookieOkStr.c_str()).x) {
                        ImGui::NewLine();
                    }
                    ImGui::TextColored(Constants::Theme::SuccessGreen(), "%s", cookieOkStr.c_str());
                }

                auto triggerSearchOrProbe = [&]() {
                    if (strlen(ctx.mainRenderer->m_dlUrlInput) == 0 || ctx.mainRenderer->m_dlSavePath.empty()) return;
                    cleanupSearchAndProbeTextures();
                    if (isDetectedPlaylist) {
                        ctx.mainRenderer->m_cloudDownloader.StartSearch(ctx.mainRenderer->m_dlUrlInput);
                    }
                    else if (isDirectUrl) {
                        ctx.mainRenderer->m_cloudDownloader.StartProbe(ctx.mainRenderer->m_dlUrlInput);
                    }
                    else {
                        ctx.mainRenderer->m_cloudDownloader.StartSearch(ctx.mainRenderer->m_dlUrlInput);
                    }
                    };

                if (enterPressed) {
                    triggerSearchOrProbe();
                }

                ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

                std::string updateBtn = std::string(ICON_FA_REPEAT " ") + Loc::Get("UI_DL_UPDATE");
                if (ImGui::Button(updateBtn.c_str(), ImVec2(0, btnH))) {
                    ctx.mainRenderer->m_cloudDownloader.StartUpdateYtDlp();
                }

                ImGui::SameLine(0, 8.0f * s);
                ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::Accent());
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::AccentHover());
                ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextOnAccent());
                std::string actionBtn = isDirectUrl && !isDetectedPlaylist
                    ? (std::string(ICON_FA_SLIDERS " ") + Loc::Get("UI_DL_ANALYZE_LINK"))
                    : (std::string(ICON_FA_SEARCH " ") + Loc::Get("UI_DL_SEARCH_FETCH"));
                if (ImGui::Button(actionBtn.c_str(), ImVec2(0, btnH))) {
                    triggerSearchOrProbe();
                }
                ImGui::PopStyleColor(3);

                ImGui::SameLine(0, 8.0f * s);
                if (ImGui::Button(Loc::Get("UI_DL_CANCEL"), ImVec2(0, btnH))) {
                    ImGui::CloseCurrentPopup();
                }
            }

            ImGui::EndPopup();
        }
    }
}