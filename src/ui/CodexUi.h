#pragma once

#include "app/AppConfig.h"
#include "core/Calculator.h"
#include "core/DatabaseUpdater.h"
#include "core/LawDatabase.h"
#include "core/SearchEngine.h"
#include "core/TimerManager.h"

#include <cstdint>
#include <string>

struct ImFont;

namespace mcodex {

struct UiContext {
    float dpiScale = 1.0f;
    uint32_t dpi = 96;
    std::string hotkeyLabel;
    bool hotkeyRegistered = false;
    uint32_t hotkeyError = 0;
    bool listeningForHotkey = false;
    bool pinnedClickThrough = false;
    bool isPortable = false;
    std::string dbSourceLabel;
    UpdateStatus updateStatus;
    std::string toastMessage;
    ImFont* titleFont = nullptr;
    ImFont* timerFont = nullptr;
    void* logoTexture = nullptr;
};

struct UiActions {
    bool startTitlebarDrag = false;
    bool startCornerResize = false;
    bool requestHideRestoreFocus = false;
    bool requestTogglePin = false;
    bool requestBeginHotkeyListen = false;
    bool requestCancelHotkeyListen = false;
    bool requestCheckUpdates = false;
    bool requestResetPosition = false;
    bool requestExit = false;
    bool configChanged = false;
    bool autostartToggled = false;
    bool timersChanged = false;
    std::string switchServerId;
    std::string copyToClipboard;
    std::string openUrl;
};

class CodexUi {
public:
    void OnDatabaseReloaded(const LawDatabase& db, const SearchEngine& search);
    void OnOverlayShown();

    // Returns true if an internal modal (Settings / Quick Miranda) was closed on Esc
    bool CloseActiveModalIfAny();
    bool HasOpenModal() const { return showSettingsModal_ || showMirandaModal_; }

    UiActions Render(
        AppConfig& cfg,
        const UiContext& ctx,
        const LawDatabase& db,
        const SearchEngine& search,
        DetentionCalculator& calculator,
        TimerManager& timerManager);

private:
    enum class ActiveTab {
        All,
        Code,
        Cheatsheets,
    };

    void RefreshSearch(const LawDatabase& db, const SearchEngine& search);
    void RenderHeaderBar(
        AppConfig& cfg,
        const UiContext& ctx,
        const LawDatabase& db,
        UiActions& actions);
    void RenderSearchAndTabs(
        const UiContext& ctx,
        const LawDatabase& db,
        const SearchEngine& search);
    void RenderResultsColumn(
        float width,
        float height,
        const UiContext& ctx,
        const LawDatabase& db);
    void RenderArticleDetailCard(
        float height,
        const UiContext& ctx,
        const LawDatabase& db,
        DetentionCalculator& calculator,
        UiActions& actions);
    void RenderCalculatorPanel(
        float width,
        float height,
        const UiContext& ctx,
        const LawDatabase& db,
        DetentionCalculator& calculator,
        UiActions& actions);
    void RenderTimersPanel(
        float width,
        float height,
        const UiContext& ctx,
        const LawDatabase& db,
        TimerManager& timerManager,
        UiActions& actions);
    void RenderCheatsheetsView(
        float height,
        const UiContext& ctx,
        const LawDatabase& db,
        UiActions& actions);
    void RenderStatusBar(
        const AppConfig& cfg,
        const UiContext& ctx,
        UiActions& actions);
    void RenderSettingsModal(
        AppConfig& cfg,
        const UiContext& ctx,
        UiActions& actions);
    void RenderMirandaModal(
        const UiContext& ctx,
        const LawDatabase& db,
        UiActions& actions);

    char searchBuf_[256] = {};
    bool focusSearchNextFrame_ = false;
    bool selectAllSearchNextFrame_ = false;

    ActiveTab activeTab_ = ActiveTab::All;
    std::string selectedCodeId_;
    JurisdictionFilter jurFilter_ = JurisdictionFilter::All;

    SearchResponse searchResult_;
    int selectedResultIdx_ = 0;
    bool scrollSelectedIntoView_ = false;

    bool showSettingsModal_ = false;
    bool showMirandaModal_ = false;
};

}  // namespace mcodex
