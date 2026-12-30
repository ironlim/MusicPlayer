#include "LibraryView.h"
#include "../UIRenderer.h"
#include "../../Core/LocalizationManager.h"
#include "../../Core/AppConstants.h"
#include "../../Utils/CommonUtils.h"
#include "../../Utils/AlbumArtLoader.h"
#include "../../Utils/MetadataReader.h"
#include <imgui.h>
#include <filesystem>
#include <imgui_internal.h>
#include <taglib/fileref.h>
#include <taglib/tag.h>
#include <shlobj.h>
#include <algorithm>
#include <cmath>

namespace {
    static inline void LockPopupNoMove() {
        if (ImGuiWindow* win = ImGui::GetCurrentWindow()) {
            win->Flags |= ImGuiWindowFlags_NoMove;
        }
    }

    static float CalculatePingPongOffset(float textWidth, float maxWidth, float elapsedTime, float speed = 45.0f) {
        float maxScroll = textWidth - maxWidth;
        if (maxScroll <= 0.0f) return 0.0f;

        float scrollDuration = maxScroll / speed;
        float pauseEnd = 0.8f;
        float pauseReturn = 0.3f;
        float totalPeriod = scrollDuration + pauseEnd + scrollDuration + pauseReturn;

        float t = fmodf(elapsedTime, totalPeriod);
        if (t < scrollDuration) {
            float p = t / scrollDuration;
            return maxScroll * p;
        }
        else if (t < scrollDuration + pauseEnd) {
            return maxScroll;
        }
        else if (t < scrollDuration + pauseEnd + scrollDuration) {
            float p = (t - (scrollDuration + pauseEnd)) / scrollDuration;
            return maxScroll * (1.0f - p);
        }
        else {
            return 0.0f;
        }
    }
}

namespace Audio {

    void LibraryView::Render(const UIContext& ctx) {
        auto formatTime = CommonUtils::FormatTime;

        ImGui::BeginChild("LibraryPanel", ImVec2(0, 0), true);

        const float s = ctx.mainRenderer->GetDpiScale();
        ImFont* titleFont = Constants::GetUiFonts().SafeTitle();
        ImFont* monoFont = Constants::GetUiFonts().SafeMono();
        ImFont* iconLargeFont = Constants::GetUiFonts().SafeIconLarge();

        std::string curPlayingPathSnap = ctx.mainRenderer->GetCurrentPlayingFilePath();

        float availWidth = ImGui::GetContentRegionAvail().x;
        float searchBarWidth = 220.0f * s;
        const float tabBtnH = 28.0f * s;

        const ImGuiStyle& libStyle = ImGui::GetStyle();
        const float tabLineStartX = ImGui::GetCursorPosX();
        const float tabLineMaxX = tabLineStartX + availWidth;
        float curTabX = tabLineStartX;
        bool isFirstTab = true;

        auto placeNextTab = [&](const std::string& label, float gap = -1.0f) {
            if (gap < 0.0f) gap = 4.0f * s;
            float btnW = ImGui::CalcTextSize(label.c_str(), nullptr, true).x + libStyle.FramePadding.x * 2.0f;
            if (isFirstTab) {
                isFirstTab = false;
                curTabX = tabLineStartX + btnW;
            }
            else if (curTabX + gap + btnW > tabLineMaxX) {
                curTabX = tabLineStartX + btnW;
            }
            else {
                ImGui::SameLine(0.0f, gap);
                curTabX += gap + btnW;
            }
            };

        auto renderNavTab = [&](const std::string& label, bool isActive, float gap = -1.0f) -> bool {
            if (gap < 0.0f) gap = 4.0f * s;
            placeNextTab(label, gap);
            if (isActive) {
                ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::BgRaised());
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::BgHover());
                ImGui::PushStyleColor(ImGuiCol_Border, Constants::Theme::HairlineStrong());
                ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextPrimary());
            }
            else {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::BgHover());
                ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
                ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextSecondary());
            }
            bool clicked = ImGui::Button(label.c_str(), ImVec2(0, tabBtnH));
            ImGui::PopStyleColor(4);

            if (isActive) {
                ImVec2 rMin = ImGui::GetItemRectMin();
                ImVec2 rMax = ImGui::GetItemRectMax();
                ImGui::GetWindowDrawList()->AddRectFilled(
                    ImVec2(rMin.x + 8.0f * s, rMax.y - 2.0f * s),
                    ImVec2(rMax.x - 8.0f * s, rMax.y),
                    Constants::Theme::ToU32(Constants::Theme::Accent()), 1.0f);
            }
            return clicked;
            };

        bool isAll = (ctx.mainRenderer->m_activePlaylistTab == TabAllTracks);
        std::string allBtn = std::string(Loc::Get("UI_TAB_ALL")) + "##TabAll";
        if (renderNavTab(allBtn, isAll)) {
            ctx.mainRenderer->m_activePlaylistTab = TabAllTracks;
            ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
            ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
        }

        if (ImGui::BeginPopupContextItem("AllTracksContextMenu", ImGuiPopupFlags_MouseButtonRight)) {
            LockPopupNoMove();
            std::string clearAllStr = std::string(ICON_FA_TRASH_CAN "  ") + Loc::Get("UI_CTX_CLEAR_ALL");
            if (ImGui::MenuItem(clearAllStr.c_str())) {
                ctx.db->ClearAll();
                ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
            }
            ImGui::EndPopup();
        }

        bool isAlbums = (ctx.mainRenderer->m_activePlaylistTab == -7);
        std::string albumBtn = std::string(Loc::Get("UI_TAB_ALBUMS")) + "##TabAlbums";
        if (renderNavTab(albumBtn, isAlbums)) {
            if (ctx.mainRenderer->m_activePlaylistTab != -7) {
                ctx.mainRenderer->m_activePlaylistTab = -7;
                ctx.mainRenderer->m_libraryViewMode = ctx.mainRenderer->m_lastAlbumViewMode;
                if (ctx.mainRenderer->m_libraryViewMode == LibraryViewMode::AlbumGrid) {
                    if (ctx.db) ctx.mainRenderer->m_albumList = ctx.db->GetAlbums();
                }
                else {
                    if (ctx.db) ctx.mainRenderer->m_trackList = ctx.db->GetTracksByAlbum(ctx.mainRenderer->m_selectedAlbum.albumName);
                }
                {
                    std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_coverMutex);
                    ctx.mainRenderer->m_coverLoadQueue.clear();
                    ctx.mainRenderer->m_pendingCovers.clear();
                }
                ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
            }
            else if (ctx.mainRenderer->m_libraryViewMode == LibraryViewMode::AlbumDetail) {
                ctx.mainRenderer->m_libraryViewMode = LibraryViewMode::AlbumGrid;
                ctx.mainRenderer->m_lastAlbumViewMode = LibraryViewMode::AlbumGrid;
                if (ctx.db) ctx.mainRenderer->m_albumList = ctx.db->GetAlbums();
            }
        }

        bool isArtists = (ctx.mainRenderer->m_activePlaylistTab == -8);
        std::string artistsBtn = std::string(Loc::Get("UI_TAB_ARTISTS")) + "##TabArtists";
        if (renderNavTab(artistsBtn, isArtists)) {
            if (ctx.mainRenderer->m_activePlaylistTab != -8) {
                ctx.mainRenderer->m_activePlaylistTab = -8;
                ctx.mainRenderer->m_libraryViewMode = ctx.mainRenderer->m_lastArtistViewMode;
                if (ctx.mainRenderer->m_libraryViewMode == LibraryViewMode::ArtistGrid) {
                    if (ctx.db) ctx.mainRenderer->m_artistList = ctx.db->GetArtists();
                }
                else {
                    if (ctx.db) ctx.mainRenderer->m_trackList = ctx.db->GetTracksByArtist(ctx.mainRenderer->m_selectedArtist.artistName);
                }
                {
                    std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_coverMutex);
                    ctx.mainRenderer->m_artistCoverLoadQueue.clear();
                    ctx.mainRenderer->m_pendingArtistCovers.clear();
                }
                ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
            }
            else if (ctx.mainRenderer->m_libraryViewMode == LibraryViewMode::ArtistDetail) {
                ctx.mainRenderer->m_libraryViewMode = LibraryViewMode::ArtistGrid;
                ctx.mainRenderer->m_lastArtistViewMode = LibraryViewMode::ArtistGrid;
                if (ctx.db) ctx.mainRenderer->m_artistList = ctx.db->GetArtists();
            }
        }

        bool isFav = (ctx.mainRenderer->m_activePlaylistTab == TabFavorites);
        std::string favBtn = std::string(Loc::Get("UI_TAB_FAVORITES")) + "##TabFav";
        if (renderNavTab(favBtn, isFav)) {
            ctx.mainRenderer->m_activePlaylistTab = TabFavorites;
            ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
            ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
        }

        bool isRecent = (ctx.mainRenderer->m_activePlaylistTab == TabRecent);
        std::string recBtn = std::string(Loc::Get("UI_TAB_RECENT")) + "##TabRecent";
        if (renderNavTab(recBtn, isRecent)) {
            ctx.mainRenderer->m_activePlaylistTab = TabRecent;
            ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
            ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
        }

        bool isHist = (ctx.mainRenderer->m_activePlaylistTab == TabHistory);
        std::string histBtn = std::string(Loc::Get("UI_TAB_HISTORY")) + "##TabHistory";
        if (renderNavTab(histBtn, isHist)) {
            ctx.mainRenderer->m_activePlaylistTab = TabHistory;
            ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
            ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
        }

        if (ImGui::BeginPopupContextItem("HistoryContextMenu", ImGuiPopupFlags_MouseButtonRight)) {
            LockPopupNoMove();
            std::string clearHistStr = std::string(ICON_FA_TRASH_CAN "  ") + Loc::Get("UI_CTX_CLEAR_HIST");
            if (ImGui::MenuItem(clearHistStr.c_str())) {
                ctx.db->ClearHistory();
                ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
            }
            ImGui::EndPopup();
        }

        bool isQueue = (ctx.mainRenderer->m_activePlaylistTab == TabQueue);
        std::string qBtnLabel = std::string(Loc::Get("UI_TAB_QUEUE"));
        if (!ctx.mainRenderer->m_playQueue.empty()) qBtnLabel += " " + std::to_string(ctx.mainRenderer->m_playQueue.size());
        qBtnLabel += "##TabQueue";
        if (renderNavTab(qBtnLabel, isQueue)) {
            ctx.mainRenderer->m_activePlaylistTab = TabQueue;
            ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
            ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
        }
        if (ImGui::BeginPopupContextItem("QueueTabContextMenu", ImGuiPopupFlags_MouseButtonRight)) {
            LockPopupNoMove();
            std::string clearQueueStr = std::string(ICON_FA_TRASH_CAN "  ") + Loc::Get("UI_CTX_CLEAR_QUEUE");
            if (ImGui::MenuItem(clearQueueStr.c_str())) {
                ctx.mainRenderer->m_playQueue.clear();
                ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
                ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
            }
            ImGui::EndPopup();
        }

        std::string folderBtnLabel = std::string(Loc::Get("UI_TAB_FOLDERS")) + "##TabFolders";
        float sepW = ImGui::CalcTextSize("|").x;
        float folderBtnW = ImGui::CalcTextSize(folderBtnLabel.c_str(), nullptr, true).x + libStyle.FramePadding.x * 2.0f;
        bool folderActive = (ctx.mainRenderer->m_activePlaylistTab == -9 || ctx.mainRenderer->m_activePlaylistTab <= TabMonitoredFolderBase);
        float folderGap = 4.0f * s;
        if (curTabX + 16.0f * s + sepW + folderBtnW <= tabLineMaxX) {
            ImGui::SameLine(0, 8.0f * s);
            ImGui::TextColored(Constants::Theme::HairlineStrong(), "|");
            curTabX += 8.0f * s + sepW;
            folderGap = 8.0f * s;
        }
        else {
            isFirstTab = true;
        }

        if (renderNavTab(folderBtnLabel, folderActive, folderGap)) {
            if (ctx.mainRenderer->m_activePlaylistTab != -9) {
                ctx.mainRenderer->m_activePlaylistTab = -9;
                ctx.mainRenderer->m_libraryViewMode = ctx.mainRenderer->m_lastFolderViewMode;
                ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
                ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
            }
            else if (ctx.mainRenderer->m_libraryViewMode == LibraryViewMode::Tracks || ctx.mainRenderer->m_libraryViewMode == LibraryViewMode::FolderDetail) {
                ctx.mainRenderer->m_libraryViewMode = LibraryViewMode::FolderGrid;
                ctx.mainRenderer->m_lastFolderViewMode = LibraryViewMode::FolderGrid;
            }
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Loc::Get("UI_TT_BROWSE_FOLDERS"));

        bool isPlActive = (ctx.mainRenderer->m_activePlaylistTab == -10 || ctx.mainRenderer->m_activePlaylistTab > 0);
        std::string plBtnLabel = std::string(Loc::Get("UI_TAB_PLAYLISTS")) + "##TabPlaylists";
        if (renderNavTab(plBtnLabel, isPlActive)) {
            if (ctx.mainRenderer->m_activePlaylistTab != -10) {
                ctx.mainRenderer->m_activePlaylistTab = -10;
                ctx.mainRenderer->m_libraryViewMode = ctx.mainRenderer->m_lastPlaylistViewMode;
                ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
                ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
            }
            else if (ctx.mainRenderer->m_libraryViewMode == LibraryViewMode::Tracks || ctx.mainRenderer->m_libraryViewMode == LibraryViewMode::PlaylistDetail) {
                ctx.mainRenderer->m_libraryViewMode = LibraryViewMode::PlaylistGrid;
                ctx.mainRenderer->m_lastPlaylistViewMode = LibraryViewMode::PlaylistGrid;
            }
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Loc::Get("UI_TT_BROWSE_PLAYLISTS"));

        if (ctx.mainRenderer->m_showNewPlaylistModal) {
            ImGui::OpenPopup(Loc::Get("UI_MODAL_CREATE_PL_TITLE"));
            ctx.mainRenderer->m_showNewPlaylistModal = false;
        }
        if (ImGui::BeginPopupModal(Loc::Get("UI_MODAL_CREATE_PL_TITLE"), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize)) {
            LockPopupNoMove();
            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_MODAL_ENTER_PL_NAME"));
            ImGui::SetNextItemWidth(260.0f * s);
            ImGui::InputText("##NewPLName", ctx.mainRenderer->m_playlistNameInput, sizeof(ctx.mainRenderer->m_playlistNameInput));
            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::Accent());
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::AccentHover());
            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextOnAccent());
            if (ImGui::Button(Loc::Get("UI_MODAL_CREATE"), ImVec2(0, 32.0f * s))) {
                if (strlen(ctx.mainRenderer->m_playlistNameInput) > 0) {
                    ctx.db->CreatePlaylist(ctx.mainRenderer->m_playlistNameInput);
                    ctx.mainRenderer->m_playlists = ctx.db->GetAllPlaylists();
                }
                ImGui::CloseCurrentPopup();
            }
            ImGui::PopStyleColor(3);
            ImGui::SameLine(0, 8.0f * s);
            if (ImGui::Button(Loc::Get("UI_MODAL_CANCEL"), ImVec2(0, 32.0f * s))) {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }

        if (ctx.mainRenderer->m_showRenamePlaylistModal) {
            ImGui::OpenPopup(Loc::Get("UI_MODAL_RENAME_PL_TITLE"));
            ctx.mainRenderer->m_showRenamePlaylistModal = false;
        }
        if (ImGui::BeginPopupModal(Loc::Get("UI_MODAL_RENAME_PL_TITLE"), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize)) {
            LockPopupNoMove();
            ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_MODAL_ENTER_NEW_NAME"));
            ImGui::SetNextItemWidth(260.0f * s);
            ImGui::InputText("##RenamePLName", ctx.mainRenderer->m_playlistNameInput, sizeof(ctx.mainRenderer->m_playlistNameInput));
            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::Accent());
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::AccentHover());
            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextOnAccent());
            if (ImGui::Button(Loc::Get("UI_MODAL_SAVE"), ImVec2(0, 32.0f * s))) {
                if (strlen(ctx.mainRenderer->m_playlistNameInput) > 0 && ctx.mainRenderer->m_playlistToRenameId != -1) {
                    ctx.db->RenamePlaylist(ctx.mainRenderer->m_playlistToRenameId, ctx.mainRenderer->m_playlistNameInput);
                    ctx.mainRenderer->m_playlists = ctx.db->GetAllPlaylists();
                }
                ImGui::CloseCurrentPopup();
            }
            ImGui::PopStyleColor(3);
            ImGui::SameLine(0, 8.0f * s);
            if (ImGui::Button(Loc::Get("UI_MODAL_CANCEL"), ImVec2(0, 32.0f * s))) {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }

        ImGui::SameLine();
        float leftEndX = ImGui::GetCursorPosX();

        float comboWidth = 136.0f * s;
        float sortComboWidth = 136.0f * s;
        float sortLabelWidth = ImGui::CalcTextSize(Loc::Get("UI_SORT_BY")).x + 8.0f * s;

        bool showSort = (ctx.mainRenderer->m_activePlaylistTab != TabRecent &&
            ctx.mainRenderer->m_activePlaylistTab != TabHistory &&
            ctx.mainRenderer->m_activePlaylistTab != TabQueue);

        bool isDetailMode = (ctx.mainRenderer->m_libraryViewMode == LibraryViewMode::AlbumDetail || ctx.mainRenderer->m_libraryViewMode == LibraryViewMode::ArtistDetail || ctx.mainRenderer->m_libraryViewMode == LibraryViewMode::PlaylistDetail || ctx.mainRenderer->m_libraryViewMode == LibraryViewMode::FolderDetail);
        float backBtnWidth = isDetailMode ? (ImGui::CalcTextSize(Loc::Get("UI_BACK")).x + 32.0f * s) : 0.0f;

        float fixedRightW = (showSort ? (sortLabelWidth + sortComboWidth + 16.0f * s) : 0.0f)
            + (ctx.mainRenderer->m_activePlaylistTab == TabHistory ? (comboWidth + 8.0f * s) : 0.0f);
        if (fixedRightW + searchBarWidth + backBtnWidth + 12.0f * s > availWidth) {
            searchBarWidth = (std::max)(100.0f * s, availWidth - fixedRightW - backBtnWidth - 16.0f * s);
        }
        float rightBlockWidth = fixedRightW + searchBarWidth;

        auto renderBackBtn = [&]() {
            if (!isDetailMode) return;
            if (ImGui::Button((std::string("< ") + Loc::Get("UI_BACK") + "##GlobalBack").c_str(), ImVec2(0, tabBtnH))) {
                if (ctx.mainRenderer->m_libraryViewMode == LibraryViewMode::AlbumDetail) { ctx.mainRenderer->m_libraryViewMode = LibraryViewMode::AlbumGrid; ctx.mainRenderer->m_lastAlbumViewMode = LibraryViewMode::AlbumGrid; if (ctx.db) ctx.mainRenderer->m_albumList = ctx.db->GetAlbums(); }
                else if (ctx.mainRenderer->m_libraryViewMode == LibraryViewMode::ArtistDetail) { ctx.mainRenderer->m_libraryViewMode = LibraryViewMode::ArtistGrid; ctx.mainRenderer->m_lastArtistViewMode = LibraryViewMode::ArtistGrid; if (ctx.db) ctx.mainRenderer->m_artistList = ctx.db->GetArtists(); }
                else if (ctx.mainRenderer->m_libraryViewMode == LibraryViewMode::PlaylistDetail) { ctx.mainRenderer->m_activePlaylistTab = -10; ctx.mainRenderer->m_libraryViewMode = LibraryViewMode::PlaylistGrid; ctx.mainRenderer->m_lastPlaylistViewMode = LibraryViewMode::PlaylistGrid; ctx.mainRenderer->m_selectedPlaylistId = 0; }
                else if (ctx.mainRenderer->m_libraryViewMode == LibraryViewMode::FolderDetail) { ctx.mainRenderer->m_activePlaylistTab = -9; ctx.mainRenderer->m_libraryViewMode = LibraryViewMode::FolderGrid; ctx.mainRenderer->m_lastFolderViewMode = LibraryViewMode::FolderGrid; ctx.mainRenderer->m_selectedFolderId = 0; }
                ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
            }
            ImGui::SameLine(0, 8.0f * s);
            };

        if (leftEndX + 12.0f * s + backBtnWidth + rightBlockWidth > tabLineMaxX) {
            ImGui::NewLine();
            renderBackBtn();
            ImGui::SetCursorPosX((std::max)(ImGui::GetCursorPosX(), tabLineMaxX - rightBlockWidth));
        }
        else {
            renderBackBtn();
            ImGui::SetCursorPosX((std::max)(ImGui::GetCursorPosX(), tabLineMaxX - rightBlockWidth));
        }

        if (ctx.mainRenderer->m_activePlaylistTab == TabHistory) {
            ImGui::SetNextItemWidth(comboWidth);
            const char* historyFilters[] = { Loc::Get("UI_HIST_ALL"), Loc::Get("UI_HIST_LOCAL"), Loc::Get("UI_HIST_ONLINE") };
            ImGui::Combo("##HistoryFilter", &ctx.mainRenderer->m_historyFilterMode, historyFilters, IM_ARRAYSIZE(historyFilters));
            ImGui::SameLine(0, 8.0f * s);
        }

        if (showSort) {
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(Constants::Theme::TextMuted(), "%s", Loc::Get("UI_SORT_BY"));
            ImGui::SameLine(0, 8.0f * s);

            ImGui::SetNextItemWidth(sortComboWidth);
            const char* sortOptions[] = { Loc::Get("UI_SORT_AZ"), Loc::Get("UI_SORT_ARTIST"), Loc::Get("UI_SORT_ALBUM"), Loc::Get("UI_SORT_DURATION"), Loc::Get("UI_SORT_DATE_ADDED") };
            int currentSort = ctx.mainRenderer->GetCurrentSortMode();
            if (ImGui::Combo("##LibrarySortCombo", &currentSort, sortOptions, IM_ARRAYSIZE(sortOptions))) {
                ctx.mainRenderer->SetCurrentSortMode(currentSort);
                if (currentSort == 4) {
                    ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
                }
                else {
                    ctx.mainRenderer->ApplyLibrarySort();
                }
                ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
            }
            ImGui::SameLine(0, 8.0f * s);
        }

        ImGui::SetNextItemWidth(searchBarWidth);
        std::string searchHint = std::string(ICON_FA_SEARCH " ") + Loc::Get("UI_SEARCH_LIBRARY");
        ImGui::InputTextWithHint("##Search", searchHint.c_str(), ctx.mainRenderer->m_searchBuffer, sizeof(ctx.mainRenderer->m_searchBuffer));

        std::string query = CommonUtils::ToLowerUtf8(CommonUtils::TrimAsciiWhitespace(ctx.mainRenderer->m_searchBuffer));

        int trackToDelete = -1;
        int trackToEdit = -1;

        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 8.0f * s);

        if (ctx.mainRenderer->m_activePlaylistTab >= -6 && ctx.mainRenderer->m_activePlaylistTab <= 0 && ctx.mainRenderer->m_libraryViewMode != LibraryViewMode::Tracks) {
            ctx.mainRenderer->m_libraryViewMode = LibraryViewMode::Tracks;
        }

        auto renderClippedCardText = [](ImDrawList* drawList, ImVec2 pos, float maxW, ImU32 col, const std::string& text, bool centered = false) -> bool {
            std::string disp = text;
            bool truncated = false;
            if (ImGui::CalcTextSize(disp.c_str()).x > maxW) {
                truncated = true;
                const std::string ellipsis = "...";
                float ellipsisW = ImGui::CalcTextSize(ellipsis.c_str()).x;
                float targetW = (std::max)(0.0f, maxW - ellipsisW);
                size_t len = text.size(), bestLen = 0, idx = 0;
                while (idx < len) {
                    unsigned char c = static_cast<unsigned char>(text[idx]);
                    size_t charLen = 1;
                    if ((c & 0x80) == 0) charLen = 1;
                    else if ((c & 0xE0) == 0xC0) charLen = 2;
                    else if ((c & 0xF0) == 0xE0) charLen = 3;
                    else if ((c & 0xF8) == 0xF0) charLen = 4;
                    if (idx + charLen > len) break;
                    if (ImGui::CalcTextSize(text.c_str(), text.c_str() + idx + charLen).x > targetW) break;
                    bestLen = idx + charLen;
                    idx += charLen;
                }
                disp = text.substr(0, bestLen) + ellipsis;
            }
            float textW = ImGui::CalcTextSize(disp.c_str()).x;
            float drawX = centered ? (pos.x + (std::max)(0.0f, (maxW - textW) * 0.5f)) : pos.x;
            float lineH = ImGui::GetTextLineHeight();
            drawList->PushClipRect(pos, ImVec2(pos.x + maxW, pos.y + lineH + 2.0f), true);
            drawList->AddText(ImVec2(drawX, pos.y), col, disp.c_str());
            drawList->PopClipRect();
            return truncated;
            };

        auto renderDetailTitle = [&](const std::string& title) {
            ImGui::PushFont(titleFont);
            float maxW = (std::max)(80.0f * s, ImGui::GetContentRegionAvail().x - 8.0f * s);
            ImVec2 tPos = ImGui::GetCursorScreenPos();
            float lineH = ImGui::GetTextLineHeight();
            bool trunc = renderClippedCardText(ImGui::GetWindowDrawList(), tPos, maxW, Constants::Theme::ToU32(Constants::Theme::TextPrimary()), title, false);
            ImGui::Dummy(ImVec2(maxW, lineH));
            ImGui::PopFont();
            if (trunc && ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", title.c_str());
            }
            };

        std::string detailPlayLabel = std::string(ICON_FA_PLAY " ") + Loc::Get("UI_PLAY") + "##DetailPlayAll";
        float detailPlayBtnW = (std::max)(88.0f * s, ImGui::CalcTextSize(detailPlayLabel.c_str(), nullptr, true).x + libStyle.FramePadding.x * 2.0f);
        if (ctx.mainRenderer->m_libraryViewMode == LibraryViewMode::ArtistGrid) {
            ImGui::BeginChild("ArtistGridRegion", ImVec2(0, 0), false);
            float availW = ImGui::GetContentRegionAvail().x;
            float padding = 20.0f * s;
            float cellSize = 152.0f * s;
            float cellWidth = cellSize + padding;
            int columns = (std::max)(1, static_cast<int>(availW / cellWidth));

            std::vector<int> visibleArtists;
            for (size_t i = 0; i < ctx.mainRenderer->m_artistList.size(); ++i) {
                if (!query.empty()) {
                    if (!CommonUtils::ContainsIgnoreCaseUtf8(ctx.mainRenderer->m_artistList[i].artistName, query)) continue;
                }
                visibleArtists.push_back(static_cast<int>(i));
            }
            int currentSort = ctx.mainRenderer->GetCurrentSortMode();
            if (currentSort != 4) {
                std::stable_sort(visibleArtists.begin(), visibleArtists.end(), [&](int a, int b) {
                    const auto& artA = ctx.mainRenderer->m_artistList[a];
                    const auto& artB = ctx.mainRenderer->m_artistList[b];
                    if (currentSort == 3) return artA.totalDuration > artB.totalDuration;
                    std::string nameA = CommonUtils::ToLowerUtf8(artA.artistName);
                    std::string nameB = CommonUtils::ToLowerUtf8(artB.artistName);
                    return nameA < nameB;
                    });
            }

            if (ImGui::BeginTable("ArtistGridTable", columns, ImGuiTableFlags_NoBordersInBody)) {
                for (int idx : visibleArtists) {
                    ImGui::TableNextColumn();
                    auto& artist = ctx.mainRenderer->m_artistList[idx];
                    ImGui::PushID(idx + 10000);

                    ImVec2 cursorPos = ImGui::GetCursorScreenPos();
                    bool isVisible = ImGui::IsRectVisible(cursorPos, ImVec2(cursorPos.x + cellSize, cursorPos.y + cellSize + 36.0f * s));

                    ID3D11ShaderResourceView* coverSrv = nullptr;
                    bool isLoaded = false;
                    if (isVisible) {
                        std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_coverMutex);
                        auto it = ctx.mainRenderer->m_artistCovers.find(artist.artistName);
                        if (it != ctx.mainRenderer->m_artistCovers.end()) {
                            coverSrv = it->second;
                            isLoaded = true;
                        }
                        else if (ctx.mainRenderer->m_pendingArtistCovers.find(artist.artistName) == ctx.mainRenderer->m_pendingArtistCovers.end()) {
                            ctx.mainRenderer->m_pendingArtistCovers.insert(artist.artistName);
                            ctx.mainRenderer->m_artistCoverLoadQueue.push_back(artist);
                            ctx.mainRenderer->m_coverCv.notify_one();
                        }
                    }

                    ImDrawList* drawList = ImGui::GetWindowDrawList();

                    ImGui::SetCursorScreenPos(cursorPos);
                    ImGui::InvisibleButton((std::string("##ArtistBtn_") + std::to_string(idx)).c_str(), ImVec2(cellSize, cellSize + 36.0f * s));
                    bool isHovered = ImGui::IsItemHovered();
                    bool isClicked = ImGui::IsItemClicked();

                    ImGui::SetCursorScreenPos(cursorPos);

                    if (isHovered) {
                        drawList->AddRectFilled(ImVec2(cursorPos.x - 8.0f * s, cursorPos.y - 8.0f * s), ImVec2(cursorPos.x + cellSize + 8.0f * s, cursorPos.y + cellSize + 36.0f * s), Constants::Theme::ToU32(Constants::Theme::BgHover(), 0.55f), 12.0f * s);
                        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                        if (isClicked) {
                            ctx.mainRenderer->m_selectedArtist = artist;
                            ctx.mainRenderer->m_libraryViewMode = LibraryViewMode::ArtistDetail;
                            ctx.mainRenderer->m_lastArtistViewMode = LibraryViewMode::ArtistDetail;
                            if (ctx.db) ctx.mainRenderer->m_trackList = ctx.db->GetTracksByArtist(artist.artistName);
                        }
                    }

                    ImVec2 center(cursorPos.x + cellSize * 0.5f, cursorPos.y + cellSize * 0.5f);
                    if (isLoaded && coverSrv) {
                        drawList->AddImageRounded((ImTextureID)coverSrv, cursorPos, ImVec2(cursorPos.x + cellSize, cursorPos.y + cellSize), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, cellSize * 0.5f);
                        drawList->AddCircle(center, cellSize * 0.5f, Constants::Theme::ToU32(Constants::Theme::HairlineStrong()), 36, 1.0f);
                    }
                    else {
                        drawList->AddCircleFilled(center, cellSize * 0.5f, Constants::Theme::ToU32(Constants::Theme::BgRaised()), 36);
                        drawList->AddCircle(center, cellSize * 0.5f, Constants::Theme::ToU32(Constants::Theme::Hairline()), 36, 1.0f);
                        drawList->AddCircleFilled(center, cellSize * 0.18f, Constants::Theme::ToU32(Constants::Theme::BgCard()), 24);
                        if (!isLoaded) {
                            const char* loadingTxt = Loc::Get("UI_LOADING");
                            float txtW = ImGui::CalcTextSize(loadingTxt).x;
                            drawList->AddText(ImVec2(center.x - txtW * 0.5f, center.y - ImGui::GetTextLineHeight() * 0.5f), Constants::Theme::ToU32(Constants::Theme::TextMuted()), loadingTxt);
                        }
                    }

                    ImGui::Dummy(ImVec2(cellSize, cellSize));
                    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 8.0f * s);

                    ImVec2 textPos = ImGui::GetCursorScreenPos();
                    bool nameTrunc = renderClippedCardText(drawList, textPos, cellSize, Constants::Theme::ToU32(Constants::Theme::TextPrimary()), artist.artistName, true);
                    if (isHovered && nameTrunc) ImGui::SetTooltip("%s", artist.artistName.c_str());
                    ImGui::Dummy(ImVec2(cellSize, ImGui::GetTextLineHeight()));

                    ImGui::Spacing();
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            ImGui::EndChild();
        }
        else if (ctx.mainRenderer->m_libraryViewMode == LibraryViewMode::AlbumGrid) {
            ImGui::BeginChild("AlbumGridRegion", ImVec2(0, 0), false);
            float availW = ImGui::GetContentRegionAvail().x;
            float padding = 20.0f * s;
            float cellSize = 152.0f * s;
            float cellWidth = cellSize + padding;
            int columns = (std::max)(1, static_cast<int>(availW / cellWidth));

            std::vector<int> visibleAlbums;
            for (size_t i = 0; i < ctx.mainRenderer->m_albumList.size(); ++i) {
                if (!query.empty()) {
                    if (!CommonUtils::ContainsIgnoreCaseUtf8(ctx.mainRenderer->m_albumList[i].albumName, query) &&
                        !CommonUtils::ContainsIgnoreCaseUtf8(ctx.mainRenderer->m_albumList[i].artist, query)) continue;
                }
                visibleAlbums.push_back(static_cast<int>(i));
            }
            int currentSort = ctx.mainRenderer->GetCurrentSortMode();
            if (currentSort != 4) {
                std::stable_sort(visibleAlbums.begin(), visibleAlbums.end(), [&](int a, int b) {
                    const auto& albA = ctx.mainRenderer->m_albumList[a];
                    const auto& albB = ctx.mainRenderer->m_albumList[b];
                    if (currentSort == 3) return albA.totalDuration > albB.totalDuration;
                    std::string nameA = CommonUtils::ToLowerUtf8(albA.albumName);
                    std::string nameB = CommonUtils::ToLowerUtf8(albB.albumName);
                    std::string artA = CommonUtils::ToLowerUtf8(albA.artist);
                    std::string artB = CommonUtils::ToLowerUtf8(albB.artist);
                    if (currentSort == 1) {
                        if (artA == artB) return nameA < nameB;
                        return artA < artB;
                    }
                    return nameA < nameB;
                    });
            }

            if (ImGui::BeginTable("AlbumGridTable", columns, ImGuiTableFlags_NoBordersInBody)) {
                for (int idx : visibleAlbums) {
                    ImGui::TableNextColumn();
                    auto& album = ctx.mainRenderer->m_albumList[idx];
                    ImGui::PushID(idx);

                    ImVec2 cursorPos = ImGui::GetCursorScreenPos();
                    bool isVisible = ImGui::IsRectVisible(cursorPos, ImVec2(cursorPos.x + cellSize, cursorPos.y + cellSize + 52.0f * s));

                    ID3D11ShaderResourceView* coverSrv = nullptr;
                    bool isLoaded = false;
                    if (isVisible) {
                        std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_coverMutex);
                        auto it = ctx.mainRenderer->m_albumCovers.find(album.albumName);
                        if (it != ctx.mainRenderer->m_albumCovers.end()) {
                            coverSrv = it->second;
                            isLoaded = true;
                        }
                        else if (ctx.mainRenderer->m_pendingCovers.find(album.albumName) == ctx.mainRenderer->m_pendingCovers.end()) {
                            ctx.mainRenderer->m_pendingCovers.insert(album.albumName);
                            ctx.mainRenderer->m_coverLoadQueue.push_back(album);
                            ctx.mainRenderer->m_coverCv.notify_one();
                        }
                    }

                    ImDrawList* drawList = ImGui::GetWindowDrawList();

                    ImGui::SetCursorScreenPos(cursorPos);
                    ImGui::InvisibleButton((std::string("##AlbumBtn_") + std::to_string(idx)).c_str(), ImVec2(cellSize, cellSize + 52.0f * s));
                    bool isHovered = ImGui::IsItemHovered();
                    bool isClicked = ImGui::IsItemClicked();

                    ImGui::SetCursorScreenPos(cursorPos);

                    if (isHovered) {
                        drawList->AddRectFilled(ImVec2(cursorPos.x - 8.0f * s, cursorPos.y - 8.0f * s), ImVec2(cursorPos.x + cellSize + 8.0f * s, cursorPos.y + cellSize + 52.0f * s), Constants::Theme::ToU32(Constants::Theme::BgHover(), 0.55f), 12.0f * s);
                        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

                        if (isClicked) {
                            ctx.mainRenderer->m_selectedAlbum = album;
                            ctx.mainRenderer->m_libraryViewMode = LibraryViewMode::AlbumDetail;
                            ctx.mainRenderer->m_lastAlbumViewMode = LibraryViewMode::AlbumDetail;
                            if (ctx.db) {
                                ctx.mainRenderer->m_trackList = ctx.db->GetTracksByAlbum(album.albumName);
                            }
                        }
                    }

                    const float covR = 8.0f * s;
                    if (isLoaded && coverSrv) {
                        drawList->AddImageRounded((ImTextureID)coverSrv, cursorPos, ImVec2(cursorPos.x + cellSize, cursorPos.y + cellSize), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, covR);
                        drawList->AddRect(cursorPos, ImVec2(cursorPos.x + cellSize, cursorPos.y + cellSize), Constants::Theme::ToU32(Constants::Theme::HairlineStrong()), covR, 0, 1.0f);
                    }
                    else {
                        drawList->AddRectFilled(cursorPos, ImVec2(cursorPos.x + cellSize, cursorPos.y + cellSize), Constants::Theme::ToU32(Constants::Theme::BgRaised()), covR);
                        drawList->AddRect(cursorPos, ImVec2(cursorPos.x + cellSize, cursorPos.y + cellSize), Constants::Theme::ToU32(Constants::Theme::Hairline()), covR, 0, 1.0f);
                        drawList->AddCircleFilled(ImVec2(cursorPos.x + cellSize * 0.5f, cursorPos.y + cellSize * 0.5f), cellSize * 0.24f, Constants::Theme::ToU32(Constants::Theme::BgCard()));
                        if (!isLoaded) {
                            const char* loadingTxt = Loc::Get("UI_LOADING");
                            float txtW = ImGui::CalcTextSize(loadingTxt).x;
                            drawList->AddText(ImVec2(cursorPos.x + cellSize * 0.5f - txtW * 0.5f, cursorPos.y + cellSize * 0.5f - ImGui::GetTextLineHeight() * 0.5f), Constants::Theme::ToU32(Constants::Theme::TextMuted()), loadingTxt);
                        }
                    }

                    ImGui::Dummy(ImVec2(cellSize, cellSize));
                    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 8.0f * s);

                    ImVec2 textPos = ImGui::GetCursorScreenPos();
                    bool albTrunc = renderClippedCardText(drawList, textPos, cellSize, Constants::Theme::ToU32(Constants::Theme::TextPrimary()), album.albumName, false);
                    ImGui::Dummy(ImVec2(cellSize, ImGui::GetTextLineHeight()));

                    textPos = ImGui::GetCursorScreenPos();
                    bool artTrunc = renderClippedCardText(drawList, textPos, cellSize, Constants::Theme::ToU32(Constants::Theme::TextSecondary()), album.artist, false);
                    ImGui::Dummy(ImVec2(cellSize, ImGui::GetTextLineHeight()));
                    if (isHovered && (albTrunc || artTrunc)) ImGui::SetTooltip("%s\n%s", album.albumName.c_str(), album.artist.c_str());

                    ImGui::Spacing();
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            ImGui::EndChild();
        }
        else if (ctx.mainRenderer->m_libraryViewMode == LibraryViewMode::PlaylistGrid) {
            ImGui::BeginChild("PlaylistGridRegion", ImVec2(0, 0), false);
            float availW = ImGui::GetContentRegionAvail().x;
            float padding = 20.0f * s;
            float cellSize = 152.0f * s;
            int columns = (std::max)(1, static_cast<int>(availW / (cellSize + padding)));

            std::vector<int> visiblePlaylists;
            for (size_t i = 0; i < ctx.mainRenderer->m_playlists.size(); ++i) {
                if (!query.empty()) {
                    if (!CommonUtils::ContainsIgnoreCaseUtf8(ctx.mainRenderer->m_playlists[i].name, query)) continue;
                }
                visiblePlaylists.push_back(static_cast<int>(i));
            }
            int currentSort = ctx.mainRenderer->GetCurrentSortMode();
            if (currentSort != 4) {
                std::stable_sort(visiblePlaylists.begin(), visiblePlaylists.end(), [&](int a, int b) {
                    std::string nameA = CommonUtils::ToLowerUtf8(ctx.mainRenderer->m_playlists[a].name);
                    std::string nameB = CommonUtils::ToLowerUtf8(ctx.mainRenderer->m_playlists[b].name);
                    return nameA < nameB;
                    });
            }

            if (ImGui::BeginTable("PlaylistGridTable", columns, ImGuiTableFlags_NoBordersInBody)) {
                ImGui::TableNextColumn();
                ImVec2 curPos = ImGui::GetCursorScreenPos();
                ImDrawList* drawList = ImGui::GetWindowDrawList();
                const float cardR = 8.0f * s;

                ImGui::SetCursorScreenPos(curPos);
                ImGui::InvisibleButton("##AddNewPlaylistCard", ImVec2(cellSize, cellSize + 36.0f * s));
                bool addPlHovered = ImGui::IsItemHovered();
                if (addPlHovered) {
                    drawList->AddRectFilled(ImVec2(curPos.x - 8.0f * s, curPos.y - 8.0f * s), ImVec2(curPos.x + cellSize + 8.0f * s, curPos.y + cellSize + 36.0f * s), Constants::Theme::ToU32(Constants::Theme::BgHover(), 0.55f), 12.0f * s);
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    if (ImGui::IsMouseClicked(0)) {
                        snprintf(ctx.mainRenderer->m_playlistNameInput, sizeof(ctx.mainRenderer->m_playlistNameInput), "%s %zu", Loc::Get("UI_PLAYLIST_PREFIX"), ctx.mainRenderer->m_playlists.size() + 1);
                        ctx.mainRenderer->m_showNewPlaylistModal = true;
                    }
                }
                drawList->AddRectFilled(curPos, ImVec2(curPos.x + cellSize, curPos.y + cellSize), Constants::Theme::ToU32(Constants::Theme::BgRaised()), cardR);
                drawList->AddRect(curPos, ImVec2(curPos.x + cellSize, curPos.y + cellSize), Constants::Theme::ToU32(addPlHovered ? Constants::Theme::Accent() : Constants::Theme::HairlineStrong()), cardR, 0, 1.0f);

                ImGui::PushFont(iconLargeFont);
                ImVec2 plusSz = ImGui::CalcTextSize(ICON_FA_PLUS);
                drawList->AddText(ImVec2(curPos.x + (cellSize - plusSz.x) * 0.5f, curPos.y + (cellSize - plusSz.y) * 0.5f), Constants::Theme::ToU32(addPlHovered ? Constants::Theme::Accent() : Constants::Theme::TextSecondary()), ICON_FA_PLUS);
                ImGui::PopFont();

                ImVec2 addPlTextPos(curPos.x, curPos.y + cellSize + 8.0f * s);
                renderClippedCardText(drawList, addPlTextPos, cellSize, Constants::Theme::ToU32(addPlHovered ? Constants::Theme::TextPrimary() : Constants::Theme::TextSecondary()), Loc::Get("UI_MENU_CREATE_PLAYLIST"), false);
                ImGui::SetCursorScreenPos(addPlTextPos);
                ImGui::Dummy(ImVec2(cellSize, ImGui::GetTextLineHeight()));

                int playlistToDelete = -1;
                for (int idx : visiblePlaylists) {
                    ImGui::TableNextColumn();
                    auto& pl = ctx.mainRenderer->m_playlists[idx];
                    ImGui::PushID(pl.id);

                    if (!pl.coverPath.empty() && ctx.device && ctx.mainRenderer->m_playlistCovers.find(pl.id) == ctx.mainRenderer->m_playlistCovers.end()) {
                        auto bytes = AlbumArtLoader::OptimizeAndResizeImage(CommonUtils::Utf8ToWide(pl.coverPath), 400);
                        ctx.mainRenderer->m_playlistCovers[pl.id] = bytes.empty() ? nullptr : AlbumArtLoader::CreateTextureFromMemory(ctx.device, bytes);
                    }
                    ID3D11ShaderResourceView* coverSrv = ctx.mainRenderer->m_playlistCovers.count(pl.id) ? ctx.mainRenderer->m_playlistCovers[pl.id] : nullptr;

                    ImVec2 pPos = ImGui::GetCursorScreenPos();
                    ImGui::SetCursorScreenPos(pPos);
                    ImGui::InvisibleButton("##PlCardBtn", ImVec2(cellSize, cellSize + 36.0f * s));
                    bool isPlCardHovered = ImGui::IsItemHovered();
                    if (isPlCardHovered) {
                        drawList->AddRectFilled(ImVec2(pPos.x - 8.0f * s, pPos.y - 8.0f * s), ImVec2(pPos.x + cellSize + 8.0f * s, pPos.y + cellSize + 36.0f * s), Constants::Theme::ToU32(Constants::Theme::BgHover(), 0.55f), 12.0f * s);
                        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                        if (ImGui::IsMouseClicked(0)) {
                            ctx.mainRenderer->m_activePlaylistTab = pl.id;
                            ctx.mainRenderer->m_selectedPlaylistId = pl.id;
                            ctx.mainRenderer->m_libraryViewMode = LibraryViewMode::PlaylistDetail;
                            ctx.mainRenderer->m_lastPlaylistViewMode = LibraryViewMode::PlaylistDetail;
                            ctx.mainRenderer->m_trackList = ctx.db->GetPlaylistTracks(pl.id);
                            ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
                            ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                        }
                    }

                    if (ImGui::BeginPopupContextItem("##PlCtxMenu")) {
                        LockPopupNoMove();
                        if (ImGui::MenuItem(Loc::Get("UI_MENU_RENAME_PLAYLIST"))) {
                            ctx.mainRenderer->m_playlistToRenameId = pl.id;
                            strncpy_s(ctx.mainRenderer->m_playlistNameInput, pl.name.c_str(), sizeof(ctx.mainRenderer->m_playlistNameInput) - 1);
                            ctx.mainRenderer->m_showRenamePlaylistModal = true;
                        }
                        if (ImGui::MenuItem(Loc::Get("UI_MENU_SET_COVER"))) {
                            wchar_t imgFileBuf[MAX_PATH] = { 0 };
                            OPENFILENAMEW ofn = { 0 };
                            ofn.lStructSize = sizeof(ofn); ofn.hwndOwner = ctx.hwnd; ofn.lpstrFile = imgFileBuf; ofn.nMaxFile = MAX_PATH;
                            ofn.lpstrFilter = L"Image Files\0*.jpg;*.png;*.bmp;*.webp\0";
                            ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
                            if (GetOpenFileNameW(&ofn)) {
                                char utf8Path[MAX_PATH * 3];
                                WideCharToMultiByte(CP_UTF8, 0, imgFileBuf, -1, utf8Path, sizeof(utf8Path), nullptr, nullptr);
                                if (ctx.db && ctx.db->SetPlaylistCover(pl.id, utf8Path)) {
                                    ctx.mainRenderer->m_playlists = ctx.db->GetAllPlaylists();
                                    auto covIt = ctx.mainRenderer->m_playlistCovers.find(pl.id);
                                    if (covIt != ctx.mainRenderer->m_playlistCovers.end()) {
                                        if (covIt->second) covIt->second->Release();
                                        ctx.mainRenderer->m_playlistCovers.erase(covIt);
                                    }
                                }
                            }
                        }
                        if (!pl.coverPath.empty() && ImGui::MenuItem(Loc::Get("UI_MENU_REMOVE_COVER"))) {
                            if (ctx.db && ctx.db->SetPlaylistCover(pl.id, "")) {
                                ctx.mainRenderer->m_playlists = ctx.db->GetAllPlaylists();
                                auto covIt = ctx.mainRenderer->m_playlistCovers.find(pl.id);
                                if (covIt != ctx.mainRenderer->m_playlistCovers.end()) {
                                    if (covIt->second) covIt->second->Release();
                                    ctx.mainRenderer->m_playlistCovers.erase(covIt);
                                }
                            }
                        }
                        if (ImGui::MenuItem(Loc::Get("UI_MENU_CUSTOM_COLOR_HEX"))) {
                            ctx.mainRenderer->m_isColoringFolder = false; ctx.mainRenderer->m_tabColorTargetId = pl.id;
                            strncpy_s(ctx.mainRenderer->m_tabColorTargetName, pl.name.c_str(), sizeof(ctx.mainRenderer->m_tabColorTargetName) - 1);
                            if (pl.color != 0) { ImVec4 c = ImGui::ColorConvertU32ToFloat4(pl.color); ctx.mainRenderer->m_customColorEdit[0] = c.x; ctx.mainRenderer->m_customColorEdit[1] = c.y; ctx.mainRenderer->m_customColorEdit[2] = c.z; snprintf(ctx.mainRenderer->m_hexColorInput, sizeof(ctx.mainRenderer->m_hexColorInput), "#%02X%02X%02X", static_cast<int>(c.x * 255), static_cast<int>(c.y * 255), static_cast<int>(c.z * 255)); }
                            else { ctx.mainRenderer->m_customColorEdit[0] = Constants::Theme::Accent().x; ctx.mainRenderer->m_customColorEdit[1] = Constants::Theme::Accent().y; ctx.mainRenderer->m_customColorEdit[2] = Constants::Theme::Accent().z; snprintf(ctx.mainRenderer->m_hexColorInput, sizeof(ctx.mainRenderer->m_hexColorInput), "#3BAEDB"); }
                            ctx.mainRenderer->m_showTabColorModal = true;
                        }
                        if (pl.color != 0 && ImGui::MenuItem(Loc::Get("UI_MENU_RESET_COLOR"))) { ctx.db->SetPlaylistColor(pl.id, 0); ctx.mainRenderer->m_playlists = ctx.db->GetAllPlaylists(); }
                        if (ImGui::MenuItem(Loc::Get("UI_MENU_EXPORT_M3U"))) {
                            wchar_t saveFileBuf[MAX_PATH] = { 0 };
                            std::wstring defName = CommonUtils::Utf8ToWide(pl.name) + L".m3u";
                            wcsncpy_s(saveFileBuf, defName.c_str(), _TRUNCATE);
                            OPENFILENAMEW ofn = { sizeof(ofn) };
                            ofn.hwndOwner = ctx.hwnd;
                            ofn.lpstrFile = saveFileBuf;
                            ofn.nMaxFile = MAX_PATH;
                            ofn.lpstrFilter = L"M3U Playlist (*.m3u)\0*.m3u\0All Files (*.*)\0*.*\0";
                            ofn.lpstrDefExt = L"m3u";
                            ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
                            if (GetSaveFileNameW(&ofn)) {
                                std::string exportPath = CommonUtils::WideToUtf8(saveFileBuf);
                                if (ctx.db && ctx.db->ExportPlaylistM3U(pl.id, exportPath)) {
                                    ctx.mainRenderer->m_toastMessage = Loc::Get("UI_TOAST_M3U_EXPORTED");
                                    ctx.mainRenderer->m_toastTimer = 2.5f;
                                }
                            }
                        }
                        ImGui::Separator();
                        if (ImGui::MenuItem(Loc::Get("UI_MENU_DELETE_PLAYLIST"))) playlistToDelete = pl.id;
                        ImGui::EndPopup();
                    }

                    if (coverSrv) {
                        drawList->AddImageRounded((ImTextureID)coverSrv, pPos, ImVec2(pPos.x + cellSize, pPos.y + cellSize), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, cardR);
                        drawList->AddRect(pPos, ImVec2(pPos.x + cellSize, pPos.y + cellSize), Constants::Theme::ToU32(Constants::Theme::HairlineStrong()), cardR, 0, 1.0f);
                    }
                    else {
                        drawList->AddRectFilled(pPos, ImVec2(pPos.x + cellSize, pPos.y + cellSize), Constants::Theme::ToU32(Constants::Theme::BgRaised()), cardR);
                        drawList->AddRect(pPos, ImVec2(pPos.x + cellSize, pPos.y + cellSize), Constants::Theme::ToU32(Constants::Theme::Hairline()), cardR, 0, 1.0f);
                        if (pl.color != 0) {
                            drawList->AddRectFilled(ImVec2(pPos.x + 12.0f * s, pPos.y + 12.0f * s), ImVec2(pPos.x + 15.0f * s, pPos.y + 36.0f * s), pl.color, 1.5f);
                        }
                        ImGui::PushFont(iconLargeFont);
                        ImVec2 iconSz = ImGui::CalcTextSize(ICON_FA_MUSIC);
                        drawList->AddText(ImVec2(pPos.x + (cellSize - iconSz.x) * 0.5f, pPos.y + (cellSize - iconSz.y) * 0.5f), Constants::Theme::ToU32(Constants::Theme::TextMuted()), ICON_FA_MUSIC);
                        ImGui::PopFont();
                    }

                    ImVec2 plNamePos(pPos.x, pPos.y + cellSize + 8.0f * s);
                    bool plTrunc = renderClippedCardText(drawList, plNamePos, cellSize, Constants::Theme::ToU32(Constants::Theme::TextPrimary()), pl.name, false);
                    if (isPlCardHovered && plTrunc) ImGui::SetTooltip("%s", pl.name.c_str());
                    ImGui::SetCursorScreenPos(plNamePos);
                    ImGui::Dummy(ImVec2(cellSize, ImGui::GetTextLineHeight()));
                    ImGui::PopID();
                }
                if (playlistToDelete != -1) {
                    ctx.db->DeletePlaylist(playlistToDelete);
                    auto covIt = ctx.mainRenderer->m_playlistCovers.find(playlistToDelete);
                    if (covIt != ctx.mainRenderer->m_playlistCovers.end()) {
                        if (covIt->second) covIt->second->Release();
                        ctx.mainRenderer->m_playlistCovers.erase(covIt);
                    }
                    if (ctx.mainRenderer->m_activePlaylistTab == playlistToDelete) { ctx.mainRenderer->m_activePlaylistTab = 0; ctx.mainRenderer->m_libraryViewMode = LibraryViewMode::Tracks; }
                    ctx.mainRenderer->m_playlists = ctx.db->GetAllPlaylists();
                    ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
                    ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                }
                ImGui::EndTable();
            }
            ImGui::EndChild();
        }
        else if (ctx.mainRenderer->m_libraryViewMode == LibraryViewMode::FolderGrid) {
            ImGui::BeginChild("FolderGridRegion", ImVec2(0, 0), false);
            float availW = ImGui::GetContentRegionAvail().x;
            float padding = 20.0f * s;
            float cellSize = 152.0f * s;
            int columns = (std::max)(1, static_cast<int>(availW / (cellSize + padding)));

            std::vector<FolderTabInfo> folderSnapshot;
            {
                std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_folderMutex);
                for (const auto& f : ctx.mainRenderer->m_monitoredFolders) {
                    if (!query.empty()) {
                        if (!CommonUtils::ContainsIgnoreCaseUtf8(f.name, query)) continue;
                    }
                    folderSnapshot.push_back(f);
                }
            }
            int currentSort = ctx.mainRenderer->GetCurrentSortMode();
            if (currentSort != 4) {
                std::stable_sort(folderSnapshot.begin(), folderSnapshot.end(), [](const FolderTabInfo& a, const FolderTabInfo& b) {
                    std::string nameA = CommonUtils::ToLowerUtf8(a.name);
                    std::string nameB = CommonUtils::ToLowerUtf8(b.name);
                    return nameA < nameB;
                    });
            }

            if (ImGui::BeginTable("FolderGridTable", columns, ImGuiTableFlags_NoBordersInBody)) {
                ImGui::TableNextColumn();
                ImVec2 curPos = ImGui::GetCursorScreenPos();
                ImDrawList* drawList = ImGui::GetWindowDrawList();
                const float cardR = 8.0f * s;

                ImGui::SetCursorScreenPos(curPos);
                ImGui::InvisibleButton("##AddNewFolderCard", ImVec2(cellSize, cellSize + 36.0f * s));
                bool addFldHovered = ImGui::IsItemHovered();
                if (addFldHovered) {
                    drawList->AddRectFilled(ImVec2(curPos.x - 8.0f * s, curPos.y - 8.0f * s), ImVec2(curPos.x + cellSize + 8.0f * s, curPos.y + cellSize + 36.0f * s), Constants::Theme::ToU32(Constants::Theme::BgHover(), 0.55f), 12.0f * s);
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    if (ImGui::IsMouseClicked(0)) {
                        BROWSEINFOW bi = { 0 }; bi.hwndOwner = ctx.hwnd; bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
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
                }
                drawList->AddRectFilled(curPos, ImVec2(curPos.x + cellSize, curPos.y + cellSize), Constants::Theme::ToU32(Constants::Theme::BgRaised()), cardR);
                drawList->AddRect(curPos, ImVec2(curPos.x + cellSize, curPos.y + cellSize), Constants::Theme::ToU32(addFldHovered ? Constants::Theme::Accent() : Constants::Theme::HairlineStrong()), cardR, 0, 1.0f);

                ImGui::PushFont(iconLargeFont);
                ImVec2 plusSz = ImGui::CalcTextSize(ICON_FA_PLUS);
                drawList->AddText(ImVec2(curPos.x + (cellSize - plusSz.x) * 0.5f, curPos.y + (cellSize - plusSz.y) * 0.5f), Constants::Theme::ToU32(addFldHovered ? Constants::Theme::Accent() : Constants::Theme::TextSecondary()), ICON_FA_PLUS);
                ImGui::PopFont();

                ImVec2 addFldTextPos(curPos.x, curPos.y + cellSize + 8.0f * s);
                renderClippedCardText(drawList, addFldTextPos, cellSize, Constants::Theme::ToU32(addFldHovered ? Constants::Theme::TextPrimary() : Constants::Theme::TextSecondary()), Loc::Get("UI_MENU_ADD_NEW_FOLDER"), false);
                ImGui::SetCursorScreenPos(addFldTextPos);
                ImGui::Dummy(ImVec2(cellSize, ImGui::GetTextLineHeight()));

                int folderToRemove = 0;
                int folderToToggleSubId = 0;
                bool folderToToggleSubVal = false;
                std::string folderToRescanPath;
                bool folderToRescanRecursive = false;
                int folderToSetCoverId = 0;
                std::string folderToSetCoverPath;
                int folderToResetColorId = 0;
                bool needSaveFolderCfg = false;

                for (const auto& fld : folderSnapshot) {
                    ImGui::TableNextColumn();
                    ImGui::PushID(fld.id);

                    if (!fld.coverPath.empty() && ctx.device && ctx.mainRenderer->m_folderCovers.find(fld.id) == ctx.mainRenderer->m_folderCovers.end()) {
                        auto bytes = AlbumArtLoader::OptimizeAndResizeImage(CommonUtils::Utf8ToWide(fld.coverPath), 400);
                        ctx.mainRenderer->m_folderCovers[fld.id] = bytes.empty() ? nullptr : AlbumArtLoader::CreateTextureFromMemory(ctx.device, bytes);
                    }
                    ID3D11ShaderResourceView* coverSrv = ctx.mainRenderer->m_folderCovers.count(fld.id) ? ctx.mainRenderer->m_folderCovers[fld.id] : nullptr;

                    ImVec2 pPos = ImGui::GetCursorScreenPos();
                    ImGui::SetCursorScreenPos(pPos);
                    ImGui::InvisibleButton("##FldCardBtn", ImVec2(cellSize, cellSize + 36.0f * s));
                    bool isFldCardHovered = ImGui::IsItemHovered();
                    if (isFldCardHovered) {
                        drawList->AddRectFilled(ImVec2(pPos.x - 8.0f * s, pPos.y - 8.0f * s), ImVec2(pPos.x + cellSize + 8.0f * s, pPos.y + cellSize + 36.0f * s), Constants::Theme::ToU32(Constants::Theme::BgHover(), 0.55f), 12.0f * s);
                        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                        if (ImGui::IsMouseClicked(0)) {
                            ctx.mainRenderer->m_activePlaylistTab = fld.id;
                            ctx.mainRenderer->m_selectedFolderId = fld.id;
                            ctx.mainRenderer->m_libraryViewMode = LibraryViewMode::FolderDetail;
                            ctx.mainRenderer->m_lastFolderViewMode = LibraryViewMode::FolderDetail;

                            auto allTracks = ctx.db->GetAllTracks();
                            std::vector<TrackMetadata> filtered;
                            for (const auto& t : allTracks) {
                                if (UIRenderer::IsTrackInFolder(t.filepath, fld.path, fld.includeSubfolders)) {
                                    filtered.push_back(t);
                                }
                            }
                            ctx.mainRenderer->m_trackList = filtered;

                            ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
                            needSaveFolderCfg = true;
                        }
                    }

                    if (ImGui::BeginPopupContextItem("##FldCtxMenu")) {
                        LockPopupNoMove();
                        if (ImGui::MenuItem(Loc::Get("UI_MENU_OPEN_EXPLORER"))) { ShellExecuteW(nullptr, L"open", CommonUtils::Utf8ToWide(fld.path).c_str(), nullptr, nullptr, SW_SHOW); }
                        if (ImGui::MenuItem(Loc::Get("UI_MENU_RESCAN_FOLDER"))) { folderToRescanPath = fld.path; folderToRescanRecursive = fld.includeSubfolders; }
                        bool incSub = fld.includeSubfolders;
                        if (ImGui::MenuItem(Loc::Get("UI_MENU_INCLUDE_SUBFOLDERS"), nullptr, &incSub)) {
                            folderToToggleSubId = fld.id;
                            folderToToggleSubVal = incSub;
                            if (incSub) {
                                folderToRescanPath = fld.path;
                                folderToRescanRecursive = true;
                            }
                        }
                        ImGui::Separator();
                        if (ImGui::MenuItem(Loc::Get("UI_MENU_SET_COVER"))) {
                            wchar_t imgFileBuf[MAX_PATH] = { 0 }; OPENFILENAMEW ofn = { 0 };
                            ofn.lStructSize = sizeof(ofn); ofn.hwndOwner = ctx.hwnd; ofn.lpstrFile = imgFileBuf; ofn.nMaxFile = MAX_PATH;
                            ofn.lpstrFilter = L"Image Files\0*.jpg;*.png;*.bmp;*.webp\0"; ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
                            if (GetOpenFileNameW(&ofn)) {
                                char utf8Path[MAX_PATH * 3]; WideCharToMultiByte(CP_UTF8, 0, imgFileBuf, -1, utf8Path, sizeof(utf8Path), nullptr, nullptr);
                                folderToSetCoverId = fld.id;
                                folderToSetCoverPath = utf8Path;
                            }
                        }
                        if (!fld.coverPath.empty() && ImGui::MenuItem(Loc::Get("UI_MENU_REMOVE_COVER"))) {
                            folderToSetCoverId = fld.id;
                            folderToSetCoverPath.clear();
                        }
                        if (ImGui::MenuItem(Loc::Get("UI_MENU_CUSTOM_COLOR_HEX"))) {
                            ctx.mainRenderer->m_isColoringFolder = true; ctx.mainRenderer->m_tabColorTargetId = fld.id; strncpy_s(ctx.mainRenderer->m_tabColorTargetName, fld.name.c_str(), sizeof(ctx.mainRenderer->m_tabColorTargetName) - 1);
                            if (fld.color != 0) { ImVec4 c = ImGui::ColorConvertU32ToFloat4(fld.color); ctx.mainRenderer->m_customColorEdit[0] = c.x; ctx.mainRenderer->m_customColorEdit[1] = c.y; ctx.mainRenderer->m_customColorEdit[2] = c.z; snprintf(ctx.mainRenderer->m_hexColorInput, sizeof(ctx.mainRenderer->m_hexColorInput), "#%02X%02X%02X", static_cast<int>(c.x * 255), static_cast<int>(c.y * 255), static_cast<int>(c.z * 255)); }
                            else { ctx.mainRenderer->m_customColorEdit[0] = Constants::Theme::Accent().x; ctx.mainRenderer->m_customColorEdit[1] = Constants::Theme::Accent().y; ctx.mainRenderer->m_customColorEdit[2] = Constants::Theme::Accent().z; snprintf(ctx.mainRenderer->m_hexColorInput, sizeof(ctx.mainRenderer->m_hexColorInput), "#3BAEDB"); }
                            ctx.mainRenderer->m_showTabColorModal = true;
                        }
                        if (fld.color != 0 && ImGui::MenuItem(Loc::Get("UI_MENU_RESET_COLOR"))) { folderToResetColorId = fld.id; }
                        ImGui::Separator();
                        if (ImGui::MenuItem(Loc::Get("UI_MENU_REMOVE_FOLDER"))) folderToRemove = fld.id;
                        ImGui::EndPopup();
                    }

                    if (coverSrv) {
                        drawList->AddImageRounded((ImTextureID)coverSrv, pPos, ImVec2(pPos.x + cellSize, pPos.y + cellSize), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, cardR);
                        drawList->AddRect(pPos, ImVec2(pPos.x + cellSize, pPos.y + cellSize), Constants::Theme::ToU32(Constants::Theme::HairlineStrong()), cardR, 0, 1.0f);
                    }
                    else {
                        drawList->AddRectFilled(pPos, ImVec2(pPos.x + cellSize, pPos.y + cellSize), Constants::Theme::ToU32(Constants::Theme::BgRaised()), cardR);
                        drawList->AddRect(pPos, ImVec2(pPos.x + cellSize, pPos.y + cellSize), Constants::Theme::ToU32(Constants::Theme::Hairline()), cardR, 0, 1.0f);
                        if (fld.color != 0) {
                            drawList->AddRectFilled(ImVec2(pPos.x + 12.0f * s, pPos.y + 12.0f * s), ImVec2(pPos.x + 15.0f * s, pPos.y + 36.0f * s), fld.color, 1.5f);
                        }
                        ImGui::PushFont(iconLargeFont);
                        ImVec2 iconSz = ImGui::CalcTextSize(ICON_FA_FOLDER_OPEN);
                        drawList->AddText(ImVec2(pPos.x + (cellSize - iconSz.x) * 0.5f, pPos.y + (cellSize - iconSz.y) * 0.5f), Constants::Theme::ToU32(Constants::Theme::TextMuted()), ICON_FA_FOLDER_OPEN);
                        ImGui::PopFont();
                    }

                    ImVec2 fldNamePos(pPos.x, pPos.y + cellSize + 8.0f * s);
                    bool fldTrunc = renderClippedCardText(drawList, fldNamePos, cellSize, Constants::Theme::ToU32(Constants::Theme::TextPrimary()), fld.name, false);
                    if (isFldCardHovered && fldTrunc) ImGui::SetTooltip("%s", fld.name.c_str());
                    ImGui::SetCursorScreenPos(fldNamePos);
                    ImGui::Dummy(ImVec2(cellSize, ImGui::GetTextLineHeight()));
                    ImGui::PopID();
                }

                if (folderToToggleSubId != 0) {
                    {
                        std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_folderMutex);
                        for (auto& f : ctx.mainRenderer->m_monitoredFolders) {
                            if (f.id == folderToToggleSubId) { f.includeSubfolders = folderToToggleSubVal; break; }
                        }
                    }
                    needSaveFolderCfg = true;
                    if (!folderToToggleSubVal) ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
                }
                if (folderToSetCoverId != 0) {
                    {
                        std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_folderMutex);
                        for (auto& f : ctx.mainRenderer->m_monitoredFolders) {
                            if (f.id == folderToSetCoverId) { f.coverPath = folderToSetCoverPath; break; }
                        }
                    }
                    auto covIt = ctx.mainRenderer->m_folderCovers.find(folderToSetCoverId);
                    if (covIt != ctx.mainRenderer->m_folderCovers.end()) {
                        if (covIt->second) covIt->second->Release();
                        ctx.mainRenderer->m_folderCovers.erase(covIt);
                    }
                    needSaveFolderCfg = true;
                }
                if (folderToResetColorId != 0) {
                    ctx.mainRenderer->SetFolderColor(folderToResetColorId, 0);
                    needSaveFolderCfg = true;
                }
                if (folderToRemove != 0) {
                    ctx.mainRenderer->RemoveMonitoredFolder(folderToRemove);
                    auto covIt = ctx.mainRenderer->m_folderCovers.find(folderToRemove);
                    if (covIt != ctx.mainRenderer->m_folderCovers.end()) {
                        if (covIt->second) covIt->second->Release();
                        ctx.mainRenderer->m_folderCovers.erase(covIt);
                    }
                    if (ctx.mainRenderer->m_activePlaylistTab == folderToRemove) { ctx.mainRenderer->m_activePlaylistTab = 0; ctx.mainRenderer->m_libraryViewMode = LibraryViewMode::Tracks; }
                    ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
                    needSaveFolderCfg = true;
                }
                if (!folderToRescanPath.empty()) {
                    ctx.mainRenderer->StartAsyncDirectoryScan(folderToRescanPath, ctx.db, folderToRescanRecursive);
                }
                if (needSaveFolderCfg) {
                    ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                }

                ImGui::EndTable();
            }
            ImGui::EndChild();
        }
        else {
            auto renderDetailPrimaryPlayBtn = [&]() {
                ImGui::PushStyleColor(ImGuiCol_Button, Constants::Theme::Accent());
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::AccentHover());
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, Constants::Theme::AccentActive());
                ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextOnAccent());
                ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
                if (ImGui::Button(detailPlayLabel.c_str(), ImVec2(detailPlayBtnW, 32.0f * s)) && !ctx.mainRenderer->m_trackList.empty()) {
                    ctx.mainRenderer->StartPlaybackFromUI(0, ctx.engine, ctx.decoder, ctx.device);
                }
                ImGui::PopStyleColor(5);
                };

            auto renderDetailMeta = [&](int count, int totalDurSec) {
                ImGui::PushFont(monoFont);
                ImGui::TextColored(Constants::Theme::TextSecondary(), "%d", count);
                ImGui::PopFont();
                ImGui::SameLine(0, 4.0f * s);
                ImGui::TextColored(Constants::Theme::TextSecondary(), "%s", Loc::Get("UI_TRACKS"));
                ImGui::SameLine(0, 8.0f * s);
                ImGui::PushFont(monoFont);
                ImGui::TextColored(Constants::Theme::TextMuted(), "|  %s", formatTime(totalDurSec).c_str());
                ImGui::PopFont();
                };

            if (ctx.mainRenderer->m_libraryViewMode == LibraryViewMode::ArtistDetail) {
                ID3D11ShaderResourceView* coverSrv = nullptr;
                { std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_coverMutex); auto it = ctx.mainRenderer->m_artistCovers.find(ctx.mainRenderer->m_selectedArtist.artistName); if (it != ctx.mainRenderer->m_artistCovers.end()) coverSrv = it->second; }

                ImVec2 hPos = ImGui::GetCursorScreenPos(); float cSize = 80.0f * s; ImDrawList* dList = ImGui::GetWindowDrawList();
                ImVec2 center(hPos.x + cSize * 0.5f, hPos.y + cSize * 0.5f);
                if (coverSrv) {
                    dList->AddImageRounded((ImTextureID)coverSrv, hPos, ImVec2(hPos.x + cSize, hPos.y + cSize), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, cSize * 0.5f);
                    dList->AddCircle(center, cSize * 0.5f, Constants::Theme::ToU32(Constants::Theme::HairlineStrong()), 36, 1.0f);
                }
                else {
                    dList->AddCircleFilled(center, cSize * 0.5f, Constants::Theme::ToU32(Constants::Theme::BgRaised()), 36);
                    dList->AddCircle(center, cSize * 0.5f, Constants::Theme::ToU32(Constants::Theme::Hairline()), 36, 1.0f);
                    dList->AddCircleFilled(center, cSize * 0.18f, Constants::Theme::ToU32(Constants::Theme::BgCard()), 24);
                }
                ImGui::Dummy(ImVec2(cSize, cSize)); ImGui::SameLine(0, 16.0f * s); ImGui::BeginGroup();

                renderDetailTitle(ctx.mainRenderer->m_selectedArtist.artistName);
                renderDetailMeta(ctx.mainRenderer->m_selectedArtist.trackCount, ctx.mainRenderer->m_selectedArtist.totalDuration);

                ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4.0f * s);
                renderDetailPrimaryPlayBtn();
                ImGui::EndGroup(); ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();
            }
            else if (ctx.mainRenderer->m_libraryViewMode == LibraryViewMode::PlaylistDetail) {
                PlaylistInfo* curPl = nullptr;
                for (auto& p : ctx.mainRenderer->m_playlists) { if (p.id == ctx.mainRenderer->m_selectedPlaylistId) { curPl = &p; break; } }
                if (curPl) {
                    int tCount = static_cast<int>(ctx.mainRenderer->m_trackList.size()); int tDur = 0; for (const auto& t : ctx.mainRenderer->m_trackList) tDur += t.durationSeconds;
                    if (!curPl->coverPath.empty() && ctx.device && ctx.mainRenderer->m_playlistCovers.find(curPl->id) == ctx.mainRenderer->m_playlistCovers.end()) {
                        auto bytes = AlbumArtLoader::OptimizeAndResizeImage(CommonUtils::Utf8ToWide(curPl->coverPath), 200);
                        ctx.mainRenderer->m_playlistCovers[curPl->id] = bytes.empty() ? nullptr : AlbumArtLoader::CreateTextureFromMemory(ctx.device, bytes);
                    }
                    ID3D11ShaderResourceView* coverSrv = ctx.mainRenderer->m_playlistCovers.count(curPl->id) ? ctx.mainRenderer->m_playlistCovers[curPl->id] : nullptr;

                    ImVec2 hPos = ImGui::GetCursorScreenPos(); float cSize = 80.0f * s; ImDrawList* dList = ImGui::GetWindowDrawList();
                    if (coverSrv) {
                        dList->AddImageRounded((ImTextureID)coverSrv, hPos, ImVec2(hPos.x + cSize, hPos.y + cSize), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, 8.0f * s);
                        dList->AddRect(hPos, ImVec2(hPos.x + cSize, hPos.y + cSize), Constants::Theme::ToU32(Constants::Theme::HairlineStrong()), 8.0f * s, 0, 1.0f);
                    }
                    else {
                        dList->AddRectFilled(hPos, ImVec2(hPos.x + cSize, hPos.y + cSize), Constants::Theme::ToU32(Constants::Theme::BgRaised()), 8.0f * s);
                        dList->AddRect(hPos, ImVec2(hPos.x + cSize, hPos.y + cSize), Constants::Theme::ToU32(Constants::Theme::Hairline()), 8.0f * s, 0, 1.0f);
                        if (curPl->color != 0) {
                            dList->AddRectFilled(ImVec2(hPos.x + 8.0f * s, hPos.y + 8.0f * s), ImVec2(hPos.x + 11.0f * s, hPos.y + 28.0f * s), curPl->color, 1.5f);
                        }
                        ImGui::PushFont(iconLargeFont);
                        ImVec2 iconSz = ImGui::CalcTextSize(ICON_FA_MUSIC);
                        dList->AddText(ImVec2(hPos.x + (cSize - iconSz.x) * 0.5f, hPos.y + (cSize - iconSz.y) * 0.5f), Constants::Theme::ToU32(Constants::Theme::TextMuted()), ICON_FA_MUSIC);
                        ImGui::PopFont();
                    }
                    ImGui::Dummy(ImVec2(cSize, cSize)); ImGui::SameLine(0, 16.0f * s); ImGui::BeginGroup();

                    renderDetailTitle(curPl->name);
                    renderDetailMeta(tCount, tDur);

                    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4.0f * s);
                    renderDetailPrimaryPlayBtn();
                    ImGui::EndGroup(); ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();
                }
            }
            else if (ctx.mainRenderer->m_libraryViewMode == LibraryViewMode::FolderDetail) {
                FolderTabInfo curFldCopy;
                bool hasCurFld = false;
                {
                    std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_folderMutex);
                    for (const auto& f : ctx.mainRenderer->m_monitoredFolders) {
                        if (f.id == ctx.mainRenderer->m_selectedFolderId) { curFldCopy = f; hasCurFld = true; break; }
                    }
                }
                if (hasCurFld) {
                    int tCount = static_cast<int>(ctx.mainRenderer->m_trackList.size()); int tDur = 0; for (const auto& t : ctx.mainRenderer->m_trackList) tDur += t.durationSeconds;
                    if (!curFldCopy.coverPath.empty() && ctx.device && ctx.mainRenderer->m_folderCovers.find(curFldCopy.id) == ctx.mainRenderer->m_folderCovers.end()) {
                        auto bytes = AlbumArtLoader::OptimizeAndResizeImage(CommonUtils::Utf8ToWide(curFldCopy.coverPath), 200);
                        ctx.mainRenderer->m_folderCovers[curFldCopy.id] = bytes.empty() ? nullptr : AlbumArtLoader::CreateTextureFromMemory(ctx.device, bytes);
                    }
                    ID3D11ShaderResourceView* coverSrv = ctx.mainRenderer->m_folderCovers.count(curFldCopy.id) ? ctx.mainRenderer->m_folderCovers[curFldCopy.id] : nullptr;

                    ImVec2 hPos = ImGui::GetCursorScreenPos(); float cSize = 80.0f * s; ImDrawList* dList = ImGui::GetWindowDrawList();
                    if (coverSrv) {
                        dList->AddImageRounded((ImTextureID)coverSrv, hPos, ImVec2(hPos.x + cSize, hPos.y + cSize), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, 8.0f * s);
                        dList->AddRect(hPos, ImVec2(hPos.x + cSize, hPos.y + cSize), Constants::Theme::ToU32(Constants::Theme::HairlineStrong()), 8.0f * s, 0, 1.0f);
                    }
                    else {
                        dList->AddRectFilled(hPos, ImVec2(hPos.x + cSize, hPos.y + cSize), Constants::Theme::ToU32(Constants::Theme::BgRaised()), 8.0f * s);
                        dList->AddRect(hPos, ImVec2(hPos.x + cSize, hPos.y + cSize), Constants::Theme::ToU32(Constants::Theme::Hairline()), 8.0f * s, 0, 1.0f);
                        if (curFldCopy.color != 0) {
                            dList->AddRectFilled(ImVec2(hPos.x + 8.0f * s, hPos.y + 8.0f * s), ImVec2(hPos.x + 11.0f * s, hPos.y + 28.0f * s), curFldCopy.color, 1.5f);
                        }
                        ImGui::PushFont(iconLargeFont);
                        ImVec2 iconSz = ImGui::CalcTextSize(ICON_FA_FOLDER_OPEN);
                        dList->AddText(ImVec2(hPos.x + (cSize - iconSz.x) * 0.5f, hPos.y + (cSize - iconSz.y) * 0.5f), Constants::Theme::ToU32(Constants::Theme::TextMuted()), ICON_FA_FOLDER_OPEN);
                        ImGui::PopFont();
                    }
                    ImGui::Dummy(ImVec2(cSize, cSize)); ImGui::SameLine(0, 16.0f * s); ImGui::BeginGroup();

                    renderDetailTitle(curFldCopy.name);
                    renderDetailMeta(tCount, tDur);

                    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4.0f * s);
                    renderDetailPrimaryPlayBtn();
                    ImGui::SameLine(0, 16.0f * s);
                    bool incSub = curFldCopy.includeSubfolders;
                    if (ImGui::Checkbox(Loc::Get("UI_MENU_INCLUDE_SUBFOLDERS"), &incSub)) {
                        {
                            std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_folderMutex);
                            for (auto& f : ctx.mainRenderer->m_monitoredFolders) {
                                if (f.id == curFldCopy.id) { f.includeSubfolders = incSub; break; }
                            }
                        }
                        ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                        if (incSub) {
                            ctx.mainRenderer->StartAsyncDirectoryScan(curFldCopy.path, ctx.db, true);
                        }
                        else {
                            ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
                        }
                    }
                    ImGui::EndGroup(); ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();
                }
            }
            else if (ctx.mainRenderer->m_libraryViewMode == LibraryViewMode::AlbumDetail) {
                ID3D11ShaderResourceView* coverSrv = nullptr;
                { std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_coverMutex); auto it = ctx.mainRenderer->m_albumCovers.find(ctx.mainRenderer->m_selectedAlbum.albumName); if (it != ctx.mainRenderer->m_albumCovers.end()) coverSrv = it->second; }

                ImVec2 hPos = ImGui::GetCursorScreenPos(); float cSize = 80.0f * s; ImDrawList* dList = ImGui::GetWindowDrawList();
                if (coverSrv) {
                    dList->AddImageRounded((ImTextureID)coverSrv, hPos, ImVec2(hPos.x + cSize, hPos.y + cSize), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, 8.0f * s);
                    dList->AddRect(hPos, ImVec2(hPos.x + cSize, hPos.y + cSize), Constants::Theme::ToU32(Constants::Theme::HairlineStrong()), 8.0f * s, 0, 1.0f);
                }
                else {
                    dList->AddRectFilled(hPos, ImVec2(hPos.x + cSize, hPos.y + cSize), Constants::Theme::ToU32(Constants::Theme::BgRaised()), 8.0f * s);
                    dList->AddRect(hPos, ImVec2(hPos.x + cSize, hPos.y + cSize), Constants::Theme::ToU32(Constants::Theme::Hairline()), 8.0f * s, 0, 1.0f);
                    dList->AddCircleFilled(ImVec2(hPos.x + cSize * 0.5f, hPos.y + cSize * 0.5f), cSize * 0.24f, Constants::Theme::ToU32(Constants::Theme::BgCard()));
                }
                ImGui::Dummy(ImVec2(cSize, cSize)); ImGui::SameLine(0, 16.0f * s); ImGui::BeginGroup();

                renderDetailTitle(ctx.mainRenderer->m_selectedAlbum.albumName);
                renderDetailMeta(ctx.mainRenderer->m_selectedAlbum.trackCount, ctx.mainRenderer->m_selectedAlbum.totalDuration);

                ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4.0f * s);
                renderDetailPrimaryPlayBtn();
                ImGui::EndGroup(); ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();
            }

            if (ImGui::BeginTable("TracksTable", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Sortable | ImGuiTableFlags_Resizable)) {
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableSetupColumn("##FavHeaderCol", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize, 38.0f * s);
                ImGui::TableSetupColumn(Loc::Get("UI_COL_TITLE"), ImGuiTableColumnFlags_WidthStretch, 3.6f);
                ImGui::TableSetupColumn(Loc::Get("UI_COL_ARTIST"), ImGuiTableColumnFlags_WidthStretch, 1.3f);
                ImGui::TableSetupColumn(Loc::Get("UI_COL_ALBUM"), ImGuiTableColumnFlags_WidthStretch, 1.3f);
                ImGui::TableSetupColumn(Loc::Get("UI_COL_DURATION"), ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize, 86.0f * s);

                ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
                for (int column = 0; column < 5; column++) {
                    ImGui::TableSetColumnIndex(column);
                    const char* column_name = ImGui::TableGetColumnName(column);
                    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 3.0f);
                    ImGui::TableHeader(column_name);
                }

                if (ImGuiTableSortSpecs* sorts_specs = ImGui::TableGetSortSpecs()) {
                    if (sorts_specs->SpecsDirty && !ctx.mainRenderer->m_trackList.empty()) {
                        const auto& spec = sorts_specs->Specs[0];
                        bool asc = (spec.SortDirection == ImGuiSortDirection_Ascending);

                        std::sort(ctx.mainRenderer->m_trackList.begin(), ctx.mainRenderer->m_trackList.end(), [spec, asc](const TrackMetadata& a, const TrackMetadata& b) {
                            int delta = 0;
                            if (spec.ColumnIndex == 0) delta = static_cast<int>(a.isFavorite) - static_cast<int>(b.isFavorite);
                            else if (spec.ColumnIndex == 1) delta = a.title.compare(b.title);
                            else if (spec.ColumnIndex == 2) delta = a.artist.compare(b.artist);
                            else if (spec.ColumnIndex == 3) delta = a.album.compare(b.album);
                            else if (spec.ColumnIndex == 4) delta = a.durationSeconds - b.durationSeconds;
                            return asc ? (delta < 0) : (delta > 0);
                            });
                        sorts_specs->SpecsDirty = false;

                        ctx.mainRenderer->m_selectedTrackIndex = -1;
                        ctx.mainRenderer->m_selectedTrackIndices.clear();
                        ctx.mainRenderer->m_selectionAnchorIndex = -1;

                        if (!ctx.mainRenderer->m_currentPlayingFilePath.empty()) {
                            for (int j = 0; j < static_cast<int>(ctx.mainRenderer->m_trackList.size()); ++j) {
                                if (ctx.mainRenderer->m_trackList[j].filepath == ctx.mainRenderer->m_currentPlayingFilePath) {
                                    ctx.mainRenderer->m_selectedTrackIndex = j;
                                    break;
                                }
                            }
                        }

                        bool isSamePlaybackCtx = (ctx.mainRenderer->m_activePlaylistTab == ctx.mainRenderer->m_playbackTabId) && (ctx.mainRenderer->m_libraryViewMode == ctx.mainRenderer->m_playbackViewMode);
                        if (ctx.mainRenderer->m_libraryViewMode == LibraryViewMode::AlbumDetail) {
                            isSamePlaybackCtx = isSamePlaybackCtx && (ctx.mainRenderer->m_selectedAlbum.albumName == ctx.mainRenderer->m_playbackAlbumName);
                        }
                        else if (ctx.mainRenderer->m_libraryViewMode == LibraryViewMode::ArtistDetail) {
                            isSamePlaybackCtx = isSamePlaybackCtx && (ctx.mainRenderer->m_selectedArtist.artistName == ctx.mainRenderer->m_playbackArtistName);
                        }
                        if (isSamePlaybackCtx && ctx.mainRenderer->m_activePlaylistTab != TabQueue) {
                            ctx.mainRenderer->m_playbackList = ctx.mainRenderer->m_trackList;
                            ctx.mainRenderer->m_playbackIndex = ctx.mainRenderer->m_selectedTrackIndex;
                        }
                    }
                }

                std::vector<int> visibleIndices;
                visibleIndices.reserve(ctx.mainRenderer->m_trackList.size());
                for (int i = 0; i < static_cast<int>(ctx.mainRenderer->m_trackList.size()); i++) {
                    if (ctx.mainRenderer->m_activePlaylistTab == TabHistory && ctx.mainRenderer->m_historyFilterMode != 0) {
                        bool isNet = (ctx.mainRenderer->m_trackList[i].filepath.rfind("http", 0) == 0);
                        if (ctx.mainRenderer->m_historyFilterMode == 1 && isNet) continue;
                        if (ctx.mainRenderer->m_historyFilterMode == 2 && !isNet) continue;
                    }

                    if (!query.empty()) {
                        if (!CommonUtils::ContainsIgnoreCaseUtf8(ctx.mainRenderer->m_trackList[i].title, query) &&
                            !CommonUtils::ContainsIgnoreCaseUtf8(ctx.mainRenderer->m_trackList[i].artist, query) &&
                            !CommonUtils::ContainsIgnoreCaseUtf8(ctx.mainRenderer->m_trackList[i].album, query)) {
                            continue;
                        }
                    }
                    visibleIndices.push_back(i);
                }

                float dt = ImGui::GetIO().DeltaTime;
                bool anyRowHovered = false;

                ImGuiListClipper clipper;
                clipper.Begin(static_cast<int>(visibleIndices.size()));
                while (clipper.Step()) {
                    for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; row++) {
                        int i = visibleIndices[row];
                        auto& track = ctx.mainRenderer->m_trackList[i];

                        ImGui::PushID(i);
                        ImGui::TableNextRow();

                        ImGui::TableSetColumnIndex(0);

                        if (ctx.mainRenderer->m_activePlaylistTab == TabQueue) {
                            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
                            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0, 0, 0, 0));
                            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0, 0, 0, 0));
                            ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::TextMuted());
                            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.898f, 0.282f, 0.302f, 0.18f));

                            if (ImGui::Button(ICON_FA_XMARK "##delQ", ImVec2(28.0f * s, 24.0f * s))) {
                                if (i >= 0 && i < static_cast<int>(ctx.mainRenderer->m_playQueue.size())) {
                                    ctx.mainRenderer->m_playQueue.erase(ctx.mainRenderer->m_playQueue.begin() + i);
                                    ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
                                    ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                                }
                            }
                            ImGui::PopStyleColor(5);
                            if (ImGui::IsItemHovered()) {
                                ImGui::SetTooltip("%s", Loc::Get("UI_TT_REMOVE_QUEUE"));
                            }
                        }
                        else {
                            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
                            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0, 0, 0, 0));
                            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0, 0, 0, 0));

                            if (track.isFavorite) {
                                ImGui::PushStyleColor(ImGuiCol_Text, Constants::Theme::WarningRed());
                                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.898f, 0.282f, 0.302f, 0.16f));
                            }
                            else {
                                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(Constants::Theme::TextMuted().x, Constants::Theme::TextMuted().y, Constants::Theme::TextMuted().z, 0.45f));
                                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Constants::Theme::BgHover());
                            }

                            if (ImGui::Button(ICON_FA_HEART "##fav", ImVec2(28.0f * s, 24.0f * s))) {
                                track.isFavorite = !track.isFavorite;
                                ctx.db->SetTrackFavorite(track.filepath, track.isFavorite);
                                {
                                    std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_trackStateMutex);
                                    if (track.filepath == ctx.mainRenderer->m_currentPlayingFilePath) {
                                        ctx.mainRenderer->m_currentPlayingTrack.isFavorite = track.isFavorite;
                                    }
                                }
                            }

                            ImGui::PopStyleColor(5);

                            if (ImGui::IsItemHovered()) {
                                ImGui::SetTooltip("%s", track.isFavorite ? Loc::Get("UI_TT_REMOVE_FAV") : Loc::Get("UI_TT_ADD_FAV"));
                            }
                        }

                        ImGui::TableSetColumnIndex(1);
                        ImVec2 cellPos1 = ImGui::GetCursorScreenPos();

                        bool isSelected = (ctx.mainRenderer->m_selectedTrackIndices.find(i) != ctx.mainRenderer->m_selectedTrackIndices.end() || ctx.mainRenderer->m_selectedTrackIndex == i);
                        bool isCorrupted = (track.status != 0);

                        if (isCorrupted) {
                            ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0.898f, 0.282f, 0.302f, 0.20f));
                            ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImVec4(0.898f, 0.282f, 0.302f, 0.35f));
                        }

                        if (ImGui::Selectable("##rowSel", isSelected, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick)) {
                            if (isCorrupted) {
                                trackToDelete = i;
                            }
                            else if (ImGui::IsMouseDoubleClicked(0)) {
                                ctx.mainRenderer->m_selectedTrackIndex = -1;
                                ctx.mainRenderer->m_selectedTrackIndices.clear();
                                ctx.mainRenderer->m_selectedTrackIndices.insert(i);
                                ctx.mainRenderer->m_selectionAnchorIndex = i;
                                ctx.mainRenderer->StartPlaybackFromUI(i, ctx.engine, ctx.decoder, ctx.device);
                            }
                            else {
                                bool isCtrlDown = ImGui::GetIO().KeyCtrl;
                                bool isShiftDown = ImGui::GetIO().KeyShift;

                                ctx.mainRenderer->m_selectedTrackIndex = -1;

                                if (isCtrlDown) {
                                    if (ctx.mainRenderer->m_selectedTrackIndices.find(i) != ctx.mainRenderer->m_selectedTrackIndices.end()) {
                                        ctx.mainRenderer->m_selectedTrackIndices.erase(i);
                                    }
                                    else {
                                        ctx.mainRenderer->m_selectedTrackIndices.insert(i);
                                    }
                                    ctx.mainRenderer->m_selectionAnchorIndex = i;
                                }
                                else if (isShiftDown && ctx.mainRenderer->m_selectionAnchorIndex != -1) {
                                    ctx.mainRenderer->m_selectedTrackIndices.clear();
                                    int startIdx = (std::min)(ctx.mainRenderer->m_selectionAnchorIndex, i);
                                    int endIdx = (std::max)(ctx.mainRenderer->m_selectionAnchorIndex, i);
                                    for (int k = startIdx; k <= endIdx; ++k) {
                                        ctx.mainRenderer->m_selectedTrackIndices.insert(k);
                                    }
                                }
                                else {
                                    ctx.mainRenderer->m_selectedTrackIndices.clear();
                                    ctx.mainRenderer->m_selectedTrackIndices.insert(i);
                                    ctx.mainRenderer->m_selectionAnchorIndex = i;
                                }
                            }
                        }

                        if (isCorrupted) {
                            ImGui::PopStyleColor(2);
                        }

                        if ((ctx.mainRenderer->m_activePlaylistTab == TabQueue || ctx.mainRenderer->m_activePlaylistTab > 0) && ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
                            ImGui::SetDragDropPayload("DND_TRACK_ROW", &i, sizeof(int));
                            ImGui::Text("%s", track.title.c_str());
                            ImGui::EndDragDropSource();
                        }
                        if ((ctx.mainRenderer->m_activePlaylistTab == TabQueue || ctx.mainRenderer->m_activePlaylistTab > 0) && ImGui::BeginDragDropTarget()) {
                            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("DND_TRACK_ROW")) {
                                IM_ASSERT(payload->DataSize == sizeof(int));
                                int sourceIdx = *(const int*)payload->Data;
                                int targetIdx = i;

                                if (sourceIdx != targetIdx && sourceIdx >= 0 && targetIdx >= 0) {
                                    if (ctx.mainRenderer->m_activePlaylistTab == TabQueue && sourceIdx < static_cast<int>(ctx.mainRenderer->m_playQueue.size()) && targetIdx < static_cast<int>(ctx.mainRenderer->m_playQueue.size())) {
                                        TrackMetadata temp = ctx.mainRenderer->m_playQueue[sourceIdx];
                                        ctx.mainRenderer->m_playQueue.erase(ctx.mainRenderer->m_playQueue.begin() + sourceIdx);
                                        if (targetIdx > sourceIdx) targetIdx--;
                                        ctx.mainRenderer->m_playQueue.insert(ctx.mainRenderer->m_playQueue.begin() + targetIdx, temp);
                                        ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
                                        ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                                    }
                                    else if (ctx.mainRenderer->m_activePlaylistTab > 0 && sourceIdx < static_cast<int>(ctx.mainRenderer->m_trackList.size()) && targetIdx < static_cast<int>(ctx.mainRenderer->m_trackList.size())) {
                                        TrackMetadata temp = ctx.mainRenderer->m_trackList[sourceIdx];
                                        ctx.mainRenderer->m_trackList.erase(ctx.mainRenderer->m_trackList.begin() + sourceIdx);
                                        if (targetIdx > sourceIdx) targetIdx--;
                                        ctx.mainRenderer->m_trackList.insert(ctx.mainRenderer->m_trackList.begin() + targetIdx, temp);

                                        std::vector<std::string> newOrder;
                                        for (const auto& t : ctx.mainRenderer->m_trackList) newOrder.push_back(t.filepath);
                                        ctx.db->UpdatePlaylistOrder(ctx.mainRenderer->m_activePlaylistTab, newOrder);
                                        ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
                                    }
                                }
                            }
                            ImGui::EndDragDropTarget();
                        }
                        float rowContentH = ImGui::GetItemRectSize().y;
                        bool isRowHovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenOverlappedByItem);

                        if (isRowHovered) {
                            anyRowHovered = true;
                            if (ctx.mainRenderer->m_hoveredTrackRow != i) {
                                ctx.mainRenderer->m_hoveredTrackRow = i;
                                ctx.mainRenderer->m_hoveredTrackTimer = 0.0f;
                            }
                            else {
                                ctx.mainRenderer->m_hoveredTrackTimer += dt;
                            }
                        }

                        auto renderHoverMarquee = [&ctx, isRowHovered, rowContentH](const char* text, ImVec4 color, float maxWidth, float speed = 35.0f) {
                            if (!text || text[0] == '\0') return;
                            float textWidth = ImGui::CalcTextSize(text).x;
                            float lineHeight = ImGui::GetTextLineHeight();
                            ImVec2 pos = ImGui::GetCursorScreenPos();
                            ImDrawList* drawList = ImGui::GetWindowDrawList();

                            float yOff = (std::max)(0.0f, (rowContentH - lineHeight) * 0.5f);
                            pos.y += yOff;

                            if (textWidth <= maxWidth || !isRowHovered) {
                                drawList->PushClipRect(pos, ImVec2(pos.x + maxWidth, pos.y + lineHeight + 2.0f), true);
                                drawList->AddText(pos, ImGui::ColorConvertFloat4ToU32(color), text);
                                drawList->PopClipRect();
                                ImGui::Dummy(ImVec2(maxWidth, rowContentH));
                                return;
                            }

                            float offset = CalculatePingPongOffset(textWidth, maxWidth, ctx.mainRenderer->m_hoveredTrackTimer, speed);

                            drawList->PushClipRect(pos, ImVec2(pos.x + maxWidth, pos.y + lineHeight + 2.0f), true);
                            ImU32 uColor = ImGui::ColorConvertFloat4ToU32(color);
                            drawList->AddText(ImVec2(pos.x - offset, pos.y), uColor, text);
                            drawList->PopClipRect();

                            ImGui::Dummy(ImVec2(maxWidth, rowContentH));
                            };

                        if (ImGui::BeginPopupContextItem("##RowCtxMenu")) {
                            LockPopupNoMove();

                            if (ctx.mainRenderer->m_selectedTrackIndices.find(i) == ctx.mainRenderer->m_selectedTrackIndices.end()) {
                                ctx.mainRenderer->m_selectedTrackIndex = -1;
                                ctx.mainRenderer->m_selectedTrackIndices.clear();
                                ctx.mainRenderer->m_selectedTrackIndices.insert(i);
                                ctx.mainRenderer->m_selectionAnchorIndex = i;
                            }

                            if (ctx.mainRenderer->m_selectedTrackIndices.size() > 1) {
                                std::string batchTitle = std::string(ICON_FA_SLIDERS "  ") + Loc::Get("UI_CTX_BATCH_EDIT") + " (" + std::to_string(ctx.mainRenderer->m_selectedTrackIndices.size()) + ")";
                                if (ImGui::MenuItem(batchTitle.c_str())) {
                                    ctx.mainRenderer->m_batchApplyArtist = false;
                                    ctx.mainRenderer->m_batchApplyAlbum = false;
                                    ctx.mainRenderer->m_batchApplyGenre = false;
                                    ctx.mainRenderer->m_batchApplyYear = false;
                                    ctx.mainRenderer->m_batchAutoRenumber = false;
                                    ctx.mainRenderer->m_batchArtist[0] = '\0';
                                    ctx.mainRenderer->m_batchAlbum[0] = '\0';
                                    ctx.mainRenderer->m_batchGenre[0] = '\0';
                                    ctx.mainRenderer->m_batchYear[0] = '\0';
                                    ctx.mainRenderer->m_showBatchTagEditorModal = true;
                                }
                                ImGui::Separator();
                            }

                            if (ImGui::MenuItem((std::string(ICON_FA_PLAY "  ") + Loc::Get("UI_CTX_PLAY_TRACK")).c_str())) {
                                ctx.mainRenderer->StartPlaybackFromUI(i, ctx.engine, ctx.decoder, ctx.device);
                            }
                            if (ctx.mainRenderer->m_activePlaylistTab == TabQueue) {
                                if (ImGui::MenuItem((std::string(ICON_FA_TRASH_CAN "  ") + Loc::Get("UI_CTX_REMOVE_QUEUE")).c_str())) {
                                    std::vector<int> sel(ctx.mainRenderer->m_selectedTrackIndices.begin(), ctx.mainRenderer->m_selectedTrackIndices.end());
                                    std::sort(sel.rbegin(), sel.rend());
                                    for (int idx : sel) {
                                        if (idx >= 0 && idx < static_cast<int>(ctx.mainRenderer->m_playQueue.size())) {
                                            ctx.mainRenderer->m_playQueue.erase(ctx.mainRenderer->m_playQueue.begin() + idx);
                                        }
                                    }
                                    ctx.mainRenderer->m_selectedTrackIndices.clear();
                                    ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
                                    ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                                }
                                if (i > 0 && ImGui::MenuItem((std::string(ICON_FA_CARET_UP "  ") + Loc::Get("UI_CTX_MOVE_UP")).c_str())) {
                                    std::swap(ctx.mainRenderer->m_playQueue[i], ctx.mainRenderer->m_playQueue[i - 1]);
                                    ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
                                    ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                                }
                                if (i + 1 < static_cast<int>(ctx.mainRenderer->m_playQueue.size()) && ImGui::MenuItem((std::string(ICON_FA_CARET_DOWN "  ") + Loc::Get("UI_CTX_MOVE_DOWN")).c_str())) {
                                    std::swap(ctx.mainRenderer->m_playQueue[i], ctx.mainRenderer->m_playQueue[i + 1]);
                                    ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
                                    ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                                }
                            }
                            else {
                                if (ImGui::MenuItem((std::string(ICON_FA_FORWARD_STEP "  ") + Loc::Get("UI_CTX_PLAY_NEXT")).c_str())) {
                                    std::vector<int> sel(ctx.mainRenderer->m_selectedTrackIndices.begin(), ctx.mainRenderer->m_selectedTrackIndices.end());
                                    std::sort(sel.rbegin(), sel.rend());
                                    for (int idx : sel) {
                                        if (idx >= 0 && idx < static_cast<int>(ctx.mainRenderer->m_trackList.size())) {
                                            ctx.mainRenderer->m_playQueue.insert(ctx.mainRenderer->m_playQueue.begin(), ctx.mainRenderer->m_trackList[idx]);
                                        }
                                    }
                                    ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                                    ctx.mainRenderer->m_toastMessage = Loc::Get("UI_TOAST_ADDED_QUEUE");
                                    ctx.mainRenderer->m_toastTimer = 2.0f;
                                }
                                if (ImGui::MenuItem((std::string(ICON_FA_COMPACT_DISC "  ") + Loc::Get("UI_CTX_ADD_QUEUE")).c_str())) {
                                    std::vector<int> sel(ctx.mainRenderer->m_selectedTrackIndices.begin(), ctx.mainRenderer->m_selectedTrackIndices.end());
                                    std::sort(sel.begin(), sel.end());
                                    for (int idx : sel) {
                                        if (idx >= 0 && idx < static_cast<int>(ctx.mainRenderer->m_trackList.size())) {
                                            ctx.mainRenderer->m_playQueue.push_back(ctx.mainRenderer->m_trackList[idx]);
                                        }
                                    }
                                    ctx.mainRenderer->SaveConfig(ctx.engine, ctx.decoder);
                                    ctx.mainRenderer->m_toastMessage = Loc::Get("UI_TOAST_ADDED_QUEUE");
                                    ctx.mainRenderer->m_toastTimer = 2.0f;
                                }
                            }
                            bool isNet = (track.filepath.rfind("http", 0) == 0);

                            if (!isNet) {
                                if (ImGui::MenuItem((std::string(ICON_FA_FOLDER_OPEN "  ") + Loc::Get("UI_CTX_SHOW_EXPLORER")).c_str())) {
                                    std::string actualPath = track.filepath;
                                    size_t cuePos = actualPath.find("?cue_start=");
                                    if (cuePos != std::string::npos) actualPath = actualPath.substr(0, cuePos);
                                    std::wstring wPath = CommonUtils::Utf8ToWide(actualPath);
                                    std::wstring param = L"/select,\"" + wPath + L"\"";
                                    ShellExecuteW(nullptr, L"open", L"explorer.exe", param.c_str(), nullptr, SW_SHOW);
                                }
                            }
                            else {
                                if (ImGui::MenuItem((std::string(ICON_FA_LINK "  ") + Loc::Get("UI_CTX_COPY_URL")).c_str())) {
                                    ImGui::SetClipboardText(track.filepath.c_str());
                                    ctx.mainRenderer->m_toastMessage = Loc::Get("UI_TOAST_URL_COPIED");
                                    ctx.mainRenderer->m_toastTimer = 2.5f;
                                }
                                ImGui::Separator();
                            }

                            if (ImGui::MenuItem((std::string(ICON_FA_SLIDERS "  ") + Loc::Get("UI_CTX_EDIT_ID3")).c_str())) {
                                trackToEdit = i;
                            }

                            if (!isNet) {
                                if (ImGui::MenuItem((std::string(ICON_FA_FILE_AUDIO "  ") + Loc::Get("UI_CTX_RENAME_FILE")).c_str())) {
                                    std::string actualPath = track.filepath;
                                    size_t cuePos = actualPath.find("?cue_start=");
                                    if (cuePos != std::string::npos) actualPath = actualPath.substr(0, cuePos);

                                    try {
                                        std::filesystem::path p(CommonUtils::Utf8ToWide(actualPath));
                                        std::string stemName = CommonUtils::WideToUtf8(p.stem().wstring());
                                        ctx.mainRenderer->m_renameTargetFilePath = actualPath;
                                        strncpy_s(ctx.mainRenderer->m_newFileNameInput, stemName.c_str(), sizeof(ctx.mainRenderer->m_newFileNameInput) - 1);
                                        ctx.mainRenderer->m_renameErrorMsg.clear();
                                        ctx.mainRenderer->m_showRealRenameModal = true;
                                    }
                                    catch (...) {}
                                }
                            }

                            if (ImGui::MenuItem((std::string(ICON_FA_FILE_AUDIO "  ") + Loc::Get("UI_CTX_PROPERTIES")).c_str())) {
                                std::string actualPath = track.filepath;
                                size_t cuePos = actualPath.find("?cue_start=");
                                if (cuePos != std::string::npos) actualPath = actualPath.substr(0, cuePos);
                                ctx.mainRenderer->m_currentProperties = MetadataReader::ReadExtendedProperties(actualPath);
                                ctx.mainRenderer->m_showPropertiesModal = true;
                            }

                            if (!isNet) {
                                ImGui::BeginDisabled(!ctx.mainRenderer->m_hasFfmpeg);
                                if (ImGui::MenuItem((std::string(ICON_FA_COMPACT_DISC "  ") + Loc::Get("UI_CTX_CONVERT")).c_str())) {
                                    std::string actualPath = track.filepath;
                                    size_t cuePos = actualPath.find("?cue_start=");
                                    if (cuePos != std::string::npos) actualPath = actualPath.substr(0, cuePos);
                                    ctx.mainRenderer->m_converterSourcePath = actualPath;
                                    ctx.mainRenderer->m_converterStatus = "";
                                    ctx.mainRenderer->m_showConverterModal = true;
                                }
                                ImGui::EndDisabled();

                                ImGui::BeginDisabled(!ctx.mainRenderer->m_hasFfmpeg || !ctx.mainRenderer->m_hasDemucs || ctx.mainRenderer->m_isAiSeparating.load());
                                std::string aiMenuLabel = std::string(ICON_FA_SLIDERS "  ") + Loc::Get("UI_CTX_AI_SEPARATE");
                                if (ImGui::MenuItem(aiMenuLabel.c_str())) {
                                    std::string actualPath = track.filepath;
                                    size_t cuePos = actualPath.find("?cue_start=");
                                    if (cuePos != std::string::npos) actualPath = actualPath.substr(0, cuePos);
                                    ctx.mainRenderer->m_aiSepSourcePath = actualPath;
                                    ctx.mainRenderer->m_aiSepSourceTitle = track.title;
                                    {
                                        std::lock_guard<std::mutex> lock(ctx.mainRenderer->m_aiSepMutex);
                                        ctx.mainRenderer->m_aiSepStatus.clear();
                                        ctx.mainRenderer->m_aiSepOutputFiles.clear();
                                    }
                                    ctx.mainRenderer->m_aiSepProgress.store(0.0f);
                                    ctx.mainRenderer->m_showAiSeparatorModal = true;
                                }
                                ImGui::EndDisabled();
                                if (ImGui::MenuItem((std::string(ICON_FA_TRASH_CAN "  ") + Loc::Get("UI_CTX_DELETE_FILE")).c_str())) {
                                    std::string actualPath = track.filepath;
                                    size_t cuePos = actualPath.find("?cue_start=");
                                    if (cuePos != std::string::npos) actualPath = actualPath.substr(0, cuePos);

                                    ctx.mainRenderer->m_deleteTargetFilePath = actualPath;
                                    ctx.mainRenderer->m_deleteTargetTitle = track.title;
                                    ctx.mainRenderer->m_deleteErrorMsg.clear();
                                    ctx.mainRenderer->m_showRealDeleteModal = true;
                                }
                            }
                            if (ImGui::BeginMenu((std::string(ICON_FA_MUSIC "  ") + Loc::Get("UI_CTX_ADD_PLAYLIST")).c_str())) {
                                for (const auto& pl : ctx.mainRenderer->m_playlists) {
                                    ImGui::PushID(pl.id);
                                    if (ImGui::MenuItem(pl.name.c_str())) {
                                        std::vector<int> sel(ctx.mainRenderer->m_selectedTrackIndices.begin(), ctx.mainRenderer->m_selectedTrackIndices.end());
                                        std::sort(sel.begin(), sel.end());
                                        for (int idx : sel) {
                                            if (idx >= 0 && idx < static_cast<int>(ctx.mainRenderer->m_trackList.size())) {
                                                ctx.db->AddTrackToPlaylist(pl.id, ctx.mainRenderer->m_trackList[idx].filepath);
                                            }
                                        }
                                    }
                                    ImGui::PopID();
                                }
                                ImGui::EndMenu();
                            }
                            if (ctx.mainRenderer->m_libraryViewMode == LibraryViewMode::PlaylistDetail && ctx.mainRenderer->m_selectedPlaylistId > 0) {
                                if (ImGui::MenuItem((std::string(ICON_FA_XMARK "  ") + Loc::Get("UI_CTX_REMOVE_PLAYLIST")).c_str())) {
                                    std::vector<int> sel(ctx.mainRenderer->m_selectedTrackIndices.begin(), ctx.mainRenderer->m_selectedTrackIndices.end());
                                    for (int idx : sel) {
                                        if (idx >= 0 && idx < static_cast<int>(ctx.mainRenderer->m_trackList.size())) {
                                            ctx.db->RemoveTrackFromPlaylist(ctx.mainRenderer->m_selectedPlaylistId, ctx.mainRenderer->m_trackList[idx].filepath);
                                        }
                                    }
                                    ctx.mainRenderer->m_selectedTrackIndices.clear();
                                    ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
                                }
                            }
                            ImGui::Separator();
                            if (ImGui::MenuItem((std::string(ICON_FA_TRASH_CAN "  ") + Loc::Get("UI_CTX_REMOVE_LIBRARY")).c_str())) {
                                trackToDelete = i;
                            }
                            ImGui::EndPopup();
                        }

                        if (isCorrupted && isRowHovered) {
                            ImGui::BeginTooltip();
                            ImGui::TextColored(Constants::Theme::WarningRed(), "%s", Loc::Get("UI_LIB_PLAYBACK_ERROR"));
                            ImGui::TextUnformatted(track.errorMsg.c_str());
                            ImGui::Separator();
                            ImGui::TextColored(Constants::Theme::TextMuted(), "%s", Loc::Get("UI_LIB_REMOVE_HINT"));
                            ImGui::EndTooltip();
                        }

                        ImGui::SetCursorScreenPos(cellPos1);
                        float col1Width = ImGui::GetContentRegionAvail().x;

                        bool isContextMatch = (ctx.mainRenderer->m_activePlaylistTab == ctx.mainRenderer->m_playbackTabId) && (ctx.mainRenderer->m_libraryViewMode == ctx.mainRenderer->m_playbackViewMode);
                        if (ctx.mainRenderer->m_libraryViewMode == LibraryViewMode::AlbumDetail) {
                            isContextMatch = isContextMatch && (ctx.mainRenderer->m_selectedAlbum.albumName == ctx.mainRenderer->m_playbackAlbumName);
                        }
                        else if (ctx.mainRenderer->m_libraryViewMode == LibraryViewMode::ArtistDetail) {
                            isContextMatch = isContextMatch && (ctx.mainRenderer->m_selectedArtist.artistName == ctx.mainRenderer->m_playbackArtistName);
                        }
                        bool isPlayingThisRow = isContextMatch && (track.filepath == curPlayingPathSnap);

                        ImVec4 titleCol = isPlayingThisRow ? Constants::Theme::Accent() : Constants::Theme::TextPrimary();
                        ImVec4 subCol = Constants::Theme::TextSecondary();
                        ImVec4 durCol = Constants::Theme::TextMuted();

                        if (isCorrupted) {
                            titleCol = Constants::Theme::WarningRed();
                            subCol = ImVec4(Constants::Theme::WarningRed().x, Constants::Theme::WarningRed().y, Constants::Theme::WarningRed().z, 0.72f);
                            durCol = subCol;
                        }

                        ImDrawList* dList = ImGui::GetWindowDrawList();
                        const float gutterW = 10.0f * s;
                        if (isPlayingThisRow) {
                            dList->AddRectFilled(
                                ImVec2(cellPos1.x, cellPos1.y + 3.0f * s),
                                ImVec2(cellPos1.x + 2.0f * s, cellPos1.y + rowContentH - 3.0f * s),
                                Constants::Theme::ToU32(Constants::Theme::Accent()), 1.0f);
                        }
                        else if (isCorrupted) {
                            dList->AddRectFilled(
                                ImVec2(cellPos1.x, cellPos1.y + 3.0f * s),
                                ImVec2(cellPos1.x + 2.0f * s, cellPos1.y + rowContentH - 3.0f * s),
                                Constants::Theme::ToU32(Constants::Theme::WarningRed()), 1.0f);
                        }

                        std::string fmtTag = "AUDIO";
                        std::string aPath = track.filepath;
                        bool isNetStream = (aPath.rfind("http", 0) == 0);

                        if (isNetStream) {
                            fmtTag = "RADIO";
                        }
                        else if (aPath.find("?cue_start=") != std::string::npos) {
                            fmtTag = "CUE";
                        }
                        else {
                            size_t dPos = aPath.find_last_of('.');
                            if (dPos != std::string::npos && (aPath.length() - dPos - 1) <= 5) {
                                fmtTag = aPath.substr(dPos + 1);
                                for (auto& c : fmtTag) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
                            }
                        }

                        char idxBuf[16];
                        snprintf(idxBuf, sizeof(idxBuf), "%3d", row + 1);
                        ImGui::PushFont(monoFont);
                        float idxW = ImGui::CalcTextSize("999").x;
                        float fmtTextW = ImGui::CalcTextSize(fmtTag.c_str()).x;
                        float monoH = ImGui::GetFontSize();
                        dList->AddText(ImVec2(cellPos1.x + gutterW, cellPos1.y + (rowContentH - monoH) * 0.5f),
                            Constants::Theme::ToU32(isPlayingThisRow ? Constants::Theme::Accent() : Constants::Theme::TextMuted()), idxBuf);

                        float tagBoxW = fmtTextW + 10.0f * s;
                        float tagX = cellPos1.x + col1Width - tagBoxW;
                        float tagY = cellPos1.y + (rowContentH - 18.0f * s) * 0.5f;
                        ImU32 tagBg = Constants::Theme::ToU32(Constants::Theme::BgRaised(), 0.75f);
                        ImU32 tagTextCol = (fmtTag == "RADIO") ? Constants::Theme::ToU32(Constants::Theme::Accent(), 0.90f) : Constants::Theme::ToU32(Constants::Theme::TextMuted());
                        dList->AddRectFilled(ImVec2(tagX, tagY), ImVec2(tagX + tagBoxW, tagY + 18.0f * s), tagBg, 4.0f * s);
                        dList->AddText(ImVec2(tagX + (tagBoxW - fmtTextW) * 0.5f, tagY + (18.0f * s - monoH) * 0.5f), tagTextCol, fmtTag.c_str());
                        ImGui::PopFont();

                        float titleStartX = cellPos1.x + gutterW + idxW + 12.0f * s;
                        float titleAvailW = (std::max)(40.0f * s, tagX - titleStartX - 8.0f * s);
                        ImGui::SetCursorScreenPos(ImVec2(titleStartX, cellPos1.y));
                        renderHoverMarquee(track.title.c_str(), titleCol, titleAvailW, 40.0f);

                        ImGui::TableSetColumnIndex(2);
                        float col2Width = ImGui::GetContentRegionAvail().x;
                        renderHoverMarquee(track.artist.c_str(), subCol, col2Width, 30.0f);

                        ImGui::TableSetColumnIndex(3);
                        float col3Width = ImGui::GetContentRegionAvail().x;
                        renderHoverMarquee(track.album.c_str(), subCol, col3Width, 30.0f);

                        ImGui::TableSetColumnIndex(4);
                        ImGui::PushFont(monoFont);
                        std::string durStr = formatTime(track.durationSeconds);
                        float durW = ImGui::CalcTextSize(durStr.c_str()).x;
                        float availDurW = ImGui::GetContentRegionAvail().x;
                        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (std::max)(0.0f, (rowContentH - ImGui::GetTextLineHeight()) * 0.5f));
                        if (availDurW > durW) {
                            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (availDurW - durW) - 4.0f * s);
                        }
                        ImGui::TextColored(durCol, "%s", durStr.c_str());
                        ImGui::PopFont();

                        ImGui::PopID();
                    }
                }
                if (!anyRowHovered) {
                    ctx.mainRenderer->m_hoveredTrackRow = -1;
                    ctx.mainRenderer->m_hoveredTrackTimer = 0.0f;
                }
                ImGui::EndTable();
            }
        }

        if (trackToEdit >= 0 && trackToEdit < static_cast<int>(ctx.mainRenderer->m_trackList.size())) {
            const auto& t = ctx.mainRenderer->m_trackList[trackToEdit];
            ctx.mainRenderer->m_editFilePath = t.filepath;
            strncpy_s(ctx.mainRenderer->m_editTitle, t.title.c_str(), sizeof(ctx.mainRenderer->m_editTitle) - 1);
            strncpy_s(ctx.mainRenderer->m_editArtist, t.artist.c_str(), sizeof(ctx.mainRenderer->m_editArtist) - 1);
            strncpy_s(ctx.mainRenderer->m_editAlbum, t.album.c_str(), sizeof(ctx.mainRenderer->m_editAlbum) - 1);
            ctx.mainRenderer->m_showTagEditor = true;
        }

        if (trackToDelete >= 0 && trackToDelete < static_cast<int>(ctx.mainRenderer->m_trackList.size())) {
            ctx.db->DeleteTrack(ctx.mainRenderer->m_trackList[trackToDelete].filepath);
            ctx.mainRenderer->m_needsLibraryRefresh.store(true, std::memory_order_release);
        }

        ImGui::EndChild();
    }
}