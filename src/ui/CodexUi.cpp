#include "ui/CodexUi.h"

#include "ui/Theme.h"

#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <sstream>

namespace mcodex {

namespace {

std::string FormatShortDateDdMm(const std::string& iso) {
    if (iso.size() >= 10 && iso[4] == '-' && iso[7] == '-') {
        return iso.substr(8, 2) + "." + iso.substr(5, 2);
    }
    return {};
}

std::string BuildStarString(int stars) {
    stars = std::clamp(stars, 0, 5);
    std::string out;
    out.reserve(static_cast<size_t>(stars) * 3);
    for (int i = 0; i < stars; ++i) {
        out += "\xE2\x98\x85";  // ★
    }
    return out;
}

std::string FormatCompactFine(int fineMin, int fineMax) {
    if (fineMax <= 0) return {};
    if (fineMin > 0 && fineMin != fineMax) {
        return DetentionCalculator::FormatMoneyUsd(fineMin) + "–" + DetentionCalculator::FormatMoneyUsd(fineMax);
    }
    if (fineMin == 0) {
        return "до " + DetentionCalculator::FormatMoneyUsd(fineMax);
    }
    return DetentionCalculator::FormatMoneyUsd(fineMax);
}

std::string FormatRpTerm(const Punishment& p, const CalcRules& rules) {
    std::string out;
    if (p.prisonYears > 0) {
        const char* unit = "лет";
        const int mod100 = p.prisonYears % 100;
        const int mod10 = p.prisonYears % 10;
        if (mod100 < 11 || mod100 > 14) {
            if (mod10 == 1) unit = "год";
            else if (mod10 >= 2 && mod10 <= 4) unit = "года";
        }
        out += std::to_string(p.prisonYears) + " " + unit;
    }
    if (p.prisonMonths > 0) {
        if (!out.empty()) out += " ";
        out += std::to_string(p.prisonMonths) + " мес.";
    }
    const int mins = p.prisonYears * rules.yearToMinutes + p.prisonMonths * rules.monthToMinutes;
    if (mins > 0) {
        if (!out.empty()) out += " (" + std::to_string(mins) + " мин)";
        else out = std::to_string(mins) + " мин";
    }
    return out;
}

// Clean UTF-8 word-boundary truncation with "..." so titles never clip mid-word or mid-codepoint.
std::string TruncateUtf8WithEllipsis(std::string_view text, float maxWidthPx, ImFont* font, float fontSize) {
    if (text.empty() || maxWidthPx <= 8.0f || font == nullptr) {
        return std::string(text);
    }
    const ImVec2 fullSz = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text.data(), text.data() + text.size());
    if (fullSz.x <= maxWidthPx) {
        return std::string(text);
    }

    static constexpr std::string_view kEllipsis = "...";
    const float ellW = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, kEllipsis.data(), kEllipsis.data() + kEllipsis.size()).x;
    const float budget = std::max(4.0f, maxWidthPx - ellW);

    // Collect valid UTF-8 codepoint end offsets
    std::vector<size_t> boundaries;
    boundaries.reserve(text.size() / 2 + 1);
    size_t pos = 0;
    while (pos < text.size()) {
        const unsigned char c = static_cast<unsigned char>(text[pos]);
        size_t step = 1;
        if ((c & 0xE0) == 0xC0) step = 2;
        else if ((c & 0xF0) == 0xE0) step = 3;
        else if ((c & 0xF8) == 0xF0) step = 4;
        pos = std::min(text.size(), pos + step);
        boundaries.push_back(pos);
    }

    // Binary search largest prefix that fits within budget
    size_t lo = 0;
    size_t hi = boundaries.size();
    while (lo < hi) {
        const size_t mid = lo + (hi - lo) / 2;
        const size_t endByte = boundaries[mid];
        const float w = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text.data(), text.data() + endByte).x;
        if (w <= budget) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }

    if (lo == 0) {
        return std::string(kEllipsis);
    }

    size_t cutByte = boundaries[lo - 1];
    // Step back to a word boundary if one exists within the trailing 40% of the prefix
    if (cutByte < text.size() && text[cutByte] != ' ') {
        const size_t minWordCut = cutByte * 3 / 5;
        size_t sp = text.rfind(' ', cutByte);
        if (sp != std::string_view::npos && sp >= minWordCut) {
            cutByte = sp;
        }
    }

    std::string out(text.substr(0, cutByte));
    while (!out.empty() && (out.back() == ' ' || out.back() == ',' || out.back() == '.' ||
                            out.back() == ';' || out.back() == ':' || out.back() == '-')) {
        out.pop_back();
    }
    out += kEllipsis;
    return out;
}

std::string FormatPartForClipboard(const LawDatabase& db, const Article& art, const ArticlePart& part) {
    const CodeInfo* ci = db.FindCode(art.code);
    const std::string codeShort = ci ? ci->shortName : art.code;
    std::ostringstream oss;
    oss << codeShort << " " << art.number;
    if (!part.part.empty()) oss << " " << part.part;
    if (!part.jurisdiction.empty()) oss << " (" << part.jurisdiction << ")";
    if (!art.title.empty()) oss << " — " << art.title;
    if (!part.text.empty() && part.text != art.title) {
        oss << "\n" << part.text;
    }
    if (!part.punishment.raw.empty()) {
        oss << "\n" << part.punishment.raw;
    }
    return oss.str();
}

std::string UrlEncode(const std::string& input) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(input.size() * 2);
    for (unsigned char c : input) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(kHex[c >> 4]);
            out.push_back(kHex[c & 0x0F]);
        }
    }
    return out;
}

std::string BuildReportIssueUrl(const UpdateStatus& st, const LawDatabase& db, const Article& art) {
    std::string repoBase = "https://github.com/dxrk666/Majestic-Codex";
    if (!st.releasesUrl.empty()) {
        const size_t pos = st.releasesUrl.find("/releases");
        if (pos != std::string::npos) {
            repoBase = st.releasesUrl.substr(0, pos);
        }
    }
    const CodeInfo* ci = db.FindCode(art.code);
    const std::string codeShort = ci ? ci->shortName : art.code;
    const std::string title = "[" + db.server.name + "] Правка: " + codeShort + " " + art.number;

    std::string url = repoBase + "/issues/new?template=law_update.yml";
    url += "&title=" + UrlEncode(title);
    url += "&server=" + UrlEncode(db.server.name);
    url += "&code=" + UrlEncode(codeShort);
    url += "&article=" + UrlEncode(art.number);
    if (ci && !ci->sourceUrl.empty()) {
        url += "&source_url=" + UrlEncode(ci->sourceUrl);
    }
    return url;
}

void DrawGearIcon(ImDrawList* dl, ImVec2 center, float radius, ImU32 color) {
    dl->AddCircle(center, radius * 0.56f, color, 16, std::max(1.3f, radius * 0.21f));
    dl->AddCircle(center, radius * 0.22f, color, 12, std::max(1.1f, radius * 0.16f));
    constexpr int kTeeth = 8;
    constexpr float kTwoPi = 6.2831853f;
    for (int i = 0; i < kTeeth; ++i) {
        const float a = (kTwoPi * static_cast<float>(i)) / static_cast<float>(kTeeth);
        const float ca = std::cos(a);
        const float sa = std::sin(a);
        dl->AddLine(
            ImVec2(center.x + ca * radius * 0.62f, center.y + sa * radius * 0.62f),
            ImVec2(center.x + ca * radius * 0.94f, center.y + sa * radius * 0.94f),
            color,
            std::max(1.4f, radius * 0.23f));
    }
}

std::string CompactSecondaryTimerName(const TimerPreset& preset) {
    if (preset.id == "conf_talk") return "Беседа";
    return preset.label;
}

struct SearchInputCbData {
    bool* selectAllFlag = nullptr;
};

int SearchInputCallback(ImGuiInputTextCallbackData* data) {
    auto* cb = static_cast<SearchInputCbData*>(data->UserData);
    if (cb != nullptr && cb->selectAllFlag != nullptr && *cb->selectAllFlag) {
        data->SelectAll();
        *cb->selectAllFlag = false;
    }
    return 0;
}

}  // namespace

void CodexUi::OnDatabaseReloaded(const LawDatabase& db, const SearchEngine& search) {
    if (activeTab_ == ActiveTab::Code && db.FindCode(selectedCodeId_) == nullptr) {
        activeTab_ = ActiveTab::All;
        selectedCodeId_.clear();
    }
    RefreshSearch(db, search);
}

void CodexUi::OnOverlayShown() {
    focusSearchNextFrame_ = true;
    selectAllSearchNextFrame_ = true;
}

bool CodexUi::CloseActiveModalIfAny() {
    if (showSettingsModal_) {
        showSettingsModal_ = false;
        return true;
    }
    if (showMirandaModal_) {
        showMirandaModal_ = false;
        return true;
    }
    return false;
}

void CodexUi::RefreshSearch(const LawDatabase& db, const SearchEngine& search) {
    std::string codeFilter;
    if (activeTab_ == ActiveTab::Code) {
        codeFilter = selectedCodeId_;
    }

    bool allowJurFilter = (activeTab_ == ActiveTab::All);
    if (activeTab_ == ActiveTab::Code) {
        if (const CodeInfo* ci = db.FindCode(selectedCodeId_); ci != nullptr && ci->hasJurisdiction) {
            allowJurFilter = true;
        }
    }
    const JurisdictionFilter effJur = allowJurFilter ? jurFilter_ : JurisdictionFilter::All;

    searchResult_ = search.Search(searchBuf_, codeFilter, effJur, 0);
    if (searchResult_.hits.empty()) {
        selectedResultIdx_ = 0;
    } else if (selectedResultIdx_ >= static_cast<int>(searchResult_.hits.size())) {
        selectedResultIdx_ = 0;
    }
}

void CodexUi::RenderHeaderBar(
    AppConfig& cfg,
    const UiContext& ctx,
    const LawDatabase& db,
    UiActions& actions) {
    const float s = ctx.dpiScale;
    const float barH = 34.0f * s;
    const ImVec2 barMin = ImGui::GetCursorScreenPos();
    const float barW = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // Left: Crisp mipmapped D3D11 PNG logo texture (24px) strictly from RCDATA logo_128.png via WIC
    const float logoSz = 24.0f * s;
    const ImVec2 logoMin(barMin.x, barMin.y + (barH - logoSz) * 0.5f);
    const ImVec2 logoMax(logoMin.x + logoSz, logoMin.y + logoSz);
    if (ctx.logoTexture != nullptr) {
        dl->AddImage(reinterpret_cast<ImTextureID>(ctx.logoTexture), logoMin, logoMax);
    }

    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + logoSz + 10.0f * s);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4.0f * s);
    if (ctx.titleFont != nullptr) ImGui::PushFont(ctx.titleFont);
    ImGui::TextColored(Palette::kTextPrimary, "MAJESTIC CODEX");
    if (ctx.titleFont != nullptr) ImGui::PopFont();

    ImGui::SameLine(0.0f, 7.0f * s);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(Palette::kTextMuted, "v%s", MCODEX_VERSION_STR);

    // Right-side controls (strictly calm Obsidian Monochrome pills; sage dot ONLY for DB status)
    const std::string ddmm = FormatShortDateDdMm(db.server.updatedAt);
    std::string dbBadgeText = "База обновлена";
    ImVec4 dbDotColor = Palette::kSuccess;
    if (ctx.updateStatus.state == UpdateState::Checking) {
        dbBadgeText = "Проверка...";
        dbDotColor = Palette::kTextSecondary;
    } else if (!ddmm.empty()) {
        dbBadgeText = "База • " + ddmm;
    }
    // Leading spacing inside button leaves clean room for status dot
    const std::string dbBtnLabel = "   " + dbBadgeText + "##DbStatusBtn";

    const std::string appUpdLabel =
        ctx.updateStatus.appUpdateAvailable ? ("v" + ctx.updateStatus.latestAppVersion + " ↑") : "";
    const char* pinLabel = ctx.pinnedClickThrough ? "Сквозной" : (cfg.pinned ? "Pin ●" : "Pin");

    const float btnH = 26.0f * s;
    const float gap = 6.0f * s;
    const float serverComboW = 114.0f * s;
    const float dbBtnW = ImGui::CalcTextSize(dbBadgeText.c_str()).x + 28.0f * s;
    const float appUpdW = appUpdLabel.empty() ? 0.0f : (ImGui::CalcTextSize(appUpdLabel.c_str()).x + 16.0f * s + gap);
    const float hkBtnW = ImGui::CalcTextSize(ctx.hotkeyLabel.c_str()).x + 16.0f * s;
    const float pinBtnW = (ctx.pinnedClickThrough ? 78.0f : 56.0f) * s;
    const float gearBtnW = 28.0f * s;
    const float closeBtnW = 28.0f * s;

    const float totalRightW =
        serverComboW + gap + dbBtnW + gap + appUpdW + hkBtnW + gap + pinBtnW + gap + gearBtnW + gap + closeBtnW;
    const float rightStartX = std::max(ImGui::GetCursorPosX() + 12.0f * s, barW - totalRightW);

    // Native drag zone across empty titlebar area
    const ImVec2 mouse = ImGui::GetMousePos();
    const bool inDragZone =
        !HasOpenModal() &&
        mouse.x >= barMin.x && mouse.x < (barMin.x + rightStartX - 4.0f * s) &&
        mouse.y >= barMin.y && mouse.y <= (barMin.y + barH);
    if (inDragZone && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsAnyItemHovered()) {
        actions.startTitlebarDrag = true;
    }

    ImGui::SameLine();
    ImGui::SetCursorPosX(rightStartX);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - 1.0f * s);

    // 1. Server selector
    ImGui::SetNextItemWidth(serverComboW);
    const char* curServerName = db.server.name.empty() ? cfg.serverId.c_str() : db.server.name.c_str();
    if (ImGui::BeginCombo("##ServerSelect", curServerName, ImGuiComboFlags_HeightSmall)) {
        if (ctx.updateStatus.availableServers.empty()) {
            ImGui::Selectable(curServerName, true);
        } else {
            for (const auto& srv : ctx.updateStatus.availableServers) {
                const bool isSel = (srv.id == cfg.serverId);
                if (ImGui::Selectable(srv.name.c_str(), isSel) && !isSel) {
                    actions.switchServerId = srv.id;
                }
            }
        }
        ImGui::EndCombo();
    }

    // 2. Neutral clickable DB status badge with quiet sage/amber status dot
    ImGui::SameLine(0.0f, gap);
    const ImVec2 dbPos = ImGui::GetCursorScreenPos();
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::kTextPill);
    if (ImGui::Button(dbBtnLabel.c_str(), ImVec2(dbBtnW, btnH))) {
        actions.requestCheckUpdates = true;
    }
    ImGui::PopStyleColor();
    dl->AddCircleFilled(
        ImVec2(dbPos.x + 11.0f * s, dbPos.y + btnH * 0.5f),
        3.2f * s,
        ImGui::GetColorU32(dbDotColor));
    if (ImGui::IsItemHovered()) {
        ImGui::BeginTooltip();
        ImGui::Text("Сервер: %s (%zu статей)", db.server.name.c_str(), db.articles.size());
        if (!db.server.updatedAt.empty()) {
            ImGui::TextColored(Palette::kTextSecondary, "Обновлено: %s", db.server.updatedAt.c_str());
        }
        ImGui::TextColored(Palette::kTextSecondary, "Источник: %s", ctx.dbSourceLabel.c_str());
        if (!ctx.updateStatus.message.empty()) {
            ImGui::TextColored(Palette::kTextPill, "Статус: %s", ctx.updateStatus.message.c_str());
        }
        ImGui::TextColored(Palette::kTextSecondary, "Кликните, чтобы проверить обновления базы");
        ImGui::EndTooltip();
    }

    // 3. Passive app update badge (only when newer version exists)
    if (!appUpdLabel.empty()) {
        ImGui::SameLine(0.0f, gap);
        ImGui::PushStyleColor(ImGuiCol_Button, Palette::kPillBg);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Palette::kControlHover);
        ImGui::PushStyleColor(ImGuiCol_Border, Palette::kSelectedCardRim);
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::kTextPrimary);
        if (ImGui::Button(appUpdLabel.c_str(), ImVec2(appUpdW - gap, btnH))) {
            actions.openUrl = ctx.updateStatus.releasesUrl;
        }
        ImGui::PopStyleColor(4);
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Доступна новая версия %s — открыть GitHub Releases", ctx.updateStatus.latestAppVersion.c_str());
        }
    }

    // 4. Calm hotkey badge
    ImGui::SameLine(0.0f, gap);
    ImGui::PushStyleColor(ImGuiCol_Text, ctx.hotkeyRegistered ? Palette::kTextSecondary : Palette::kTextPrimary);
    if (ImGui::Button(ctx.hotkeyLabel.c_str(), ImVec2(hkBtnW, btnH))) {
        showSettingsModal_ = true;
    }
    ImGui::PopStyleColor();
    if (ImGui::IsItemHovered()) {
        if (ctx.hotkeyRegistered) {
            ImGui::SetTooltip("Глобальная клавиша (RU/EN): %s — нажмите, чтобы изменить", ctx.hotkeyLabel.c_str());
        } else {
            ImGui::SetTooltip("Конфликт регистрации клавиши (код %u) — нажмите, чтобы переназначить", ctx.hotkeyError);
        }
    }

    // 5. Calm Pin toggle (neutral elevated pill when pinned — zero extra crimson/green)
    ImGui::SameLine(0.0f, gap);
    if (cfg.pinned) {
        ImGui::PushStyleColor(ImGuiCol_Button, Palette::kSelectedCardBg);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Palette::kControlHover);
        ImGui::PushStyleColor(ImGuiCol_Border, Palette::kSelectedCardRim);
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::kPureWhite);
    }
    if (ImGui::Button(pinLabel, ImVec2(pinBtnW, btnH))) {
        actions.requestTogglePin = true;
    }
    if (cfg.pinned) {
        ImGui::PopStyleColor(4);
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Закрепить поверх игры (клик в игру или Esc переводит в сквозной режим)");
    }

    // 6. Settings gear button
    ImGui::SameLine(0.0f, gap);
    const ImVec2 gearPos = ImGui::GetCursorScreenPos();
    if (ImGui::Button("##SettingsGear", ImVec2(gearBtnW, btnH))) {
        showSettingsModal_ = !showSettingsModal_;
        if (showSettingsModal_) showMirandaModal_ = false;
    }
    DrawGearIcon(
        dl,
        ImVec2(gearPos.x + gearBtnW * 0.5f, gearPos.y + btnH * 0.5f),
        6.2f * s,
        ImGui::GetColorU32(showSettingsModal_ ? Palette::kTextPrimary : Palette::kTextSecondary));
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Настройки");
    }

    // 7. Close / hide to tray button
    ImGui::SameLine(0.0f, gap);
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::kTextSecondary);
    if (ImGui::Button("✕##HideBtn", ImVec2(closeBtnW, btnH))) {
        actions.requestHideRestoreFocus = true;
    }
    ImGui::PopStyleColor();
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Свернуть в трей (Esc / %s)", ctx.hotkeyLabel.c_str());
    }
}

void CodexUi::RenderSearchAndTabs(
    const UiContext& ctx,
    const LawDatabase& db,
    const SearchEngine& search) {
    const float s = ctx.dpiScale;
    const ImGuiIO& io = ImGui::GetIO();

    if (!HasOpenModal() && !ctx.listeningForHotkey && io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F)) {
        focusSearchNextFrame_ = true;
        selectAllSearchNextFrame_ = true;
        if (activeTab_ == ActiveTab::Cheatsheets) {
            activeTab_ = ActiveTab::All;
        }
    }

    if (!HasOpenModal() && !ctx.listeningForHotkey && activeTab_ != ActiveTab::Cheatsheets &&
        !searchResult_.hits.empty()) {
        const int maxIdx = static_cast<int>(searchResult_.hits.size()) - 1;
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) {
            selectedResultIdx_ = std::min(maxIdx, selectedResultIdx_ + 1);
            scrollSelectedIntoView_ = true;
        } else if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) {
            selectedResultIdx_ = std::max(0, selectedResultIdx_ - 1);
            scrollSelectedIntoView_ = true;
        }
    }

    // Full-width Spotlight search bar
    const bool hasQuery = (searchBuf_[0] != '\0');
    const float clearBtnW = hasQuery ? (28.0f * s) : 0.0f;
    const float searchW = ImGui::GetContentRegionAvail().x - (hasQuery ? (clearBtnW + 6.0f * s) : 0.0f);

    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(11.0f * s, 8.0f * s));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, Palette::kControlBg);
    ImGui::PushStyleColor(ImGuiCol_Border, Palette::kPillBorder);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);

    if (focusSearchNextFrame_ && !HasOpenModal() && !ctx.listeningForHotkey) {
        ImGui::SetKeyboardFocusHere();
        focusSearchNextFrame_ = false;
    }

    SearchInputCbData cbData{&selectAllSearchNextFrame_};
    const ImVec2 inputPos = ImGui::GetCursorScreenPos();
    ImGui::SetNextItemWidth(searchW);
    const bool edited = ImGui::InputTextWithHint(
        "##SpotlightSearch",
        "Поиск по номеру (17.1, 12.8 ч2), названию или синониму (дефик, броник, встречка, оск)...",
        searchBuf_,
        sizeof(searchBuf_),
        ImGuiInputTextFlags_CallbackAlways,
        &SearchInputCallback,
        &cbData);

    const ImVec2 inputMax = ImGui::GetItemRectMax();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);

    // Calm neutral EN->RU layout hint pill (#1C202B, text #D3D8E2)
    if (searchResult_.usedLayoutConversion && !searchResult_.convertedQuery.empty()) {
        const std::string hint = "→ " + searchResult_.convertedQuery;
        const ImVec2 hintSz = ImGui::CalcTextSize(hint.c_str());
        const float hx = inputMax.x - hintSz.x - 10.0f * s;
        const float hy = inputPos.y + ((inputMax.y - inputPos.y) - hintSz.y) * 0.5f;
        if (hx > inputPos.x + 120.0f * s) {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(
                ImVec2(hx - 6.0f * s, hy - 2.0f * s),
                ImVec2(hx + hintSz.x + 6.0f * s, hy + hintSz.y + 2.0f * s),
                ImGui::GetColorU32(Palette::kPillBg),
                4.0f * s);
            dl->AddRect(
                ImVec2(hx - 6.0f * s, hy - 2.0f * s),
                ImVec2(hx + hintSz.x + 6.0f * s, hy + hintSz.y + 2.0f * s),
                ImGui::GetColorU32(Palette::kPillBorder),
                4.0f * s);
            dl->AddText(ImVec2(hx, hy), ImGui::GetColorU32(Palette::kTextPill), hint.c_str());
        }
    }

    bool needRefresh = edited;
    if (edited && activeTab_ == ActiveTab::Cheatsheets && searchBuf_[0] != '\0') {
        activeTab_ = ActiveTab::All;
    }

    if (hasQuery) {
        ImGui::SameLine(0.0f, 6.0f * s);
        const float inputH = inputMax.y - inputPos.y;
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::kTextSecondary);
        if (ImGui::Button("✕##ClearSearch", ImVec2(clearBtnW, inputH))) {
            searchBuf_[0] = '\0';
            needRefresh = true;
            focusSearchNextFrame_ = true;
        }
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Очистить поиск");
        }
    }

    ImGui::Spacing();

    // Dynamic tabs: high-contrast light pill #ECEEF2 with #0D0F14 dark text when active
    auto drawTabButton = [&](const char* label, bool active) -> bool {
        ImGui::PushStyleColor(ImGuiCol_Button, active ? Palette::kActivePillBg : Palette::kCardBg);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, active ? Palette::kActivePillHover : Palette::kControlHover);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, active ? Palette::kActivePillBg : Palette::kSelectedCardBg);
        ImGui::PushStyleColor(ImGuiCol_Border, active ? Palette::kActivePillBg : Palette::kCardBorder);
        ImGui::PushStyleColor(ImGuiCol_Text, active ? Palette::kActivePillText : Palette::kTextSecondary);
        const bool clicked = ImGui::Button(label);
        ImGui::PopStyleColor(5);
        return clicked;
    };

    if (drawTabButton("Все##tab", activeTab_ == ActiveTab::All)) {
        activeTab_ = ActiveTab::All;
        selectedCodeId_.clear();
        selectedResultIdx_ = 0;
        needRefresh = true;
    }

    for (const auto& code : db.codes) {
        ImGui::SameLine(0.0f, 5.0f * s);
        const bool isAct = (activeTab_ == ActiveTab::Code && selectedCodeId_ == code.id);
        const std::string lbl = code.shortName + "##tab_" + code.id;
        if (drawTabButton(lbl.c_str(), isAct)) {
            activeTab_ = ActiveTab::Code;
            selectedCodeId_ = code.id;
            selectedResultIdx_ = 0;
            needRefresh = true;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", code.name.c_str());
        }
    }

    ImGui::SameLine(0.0f, 5.0f * s);
    if (drawTabButton("Шпаргалка##tab", activeTab_ == ActiveTab::Cheatsheets)) {
        activeTab_ = ActiveTab::Cheatsheets;
    }

    // Compact neutral Jurisdiction filter [Все | R | F]
    bool showJurFilter = (activeTab_ == ActiveTab::All);
    if (activeTab_ == ActiveTab::Code) {
        if (const CodeInfo* ci = db.FindCode(selectedCodeId_); ci != nullptr && ci->hasJurisdiction) {
            showJurFilter = true;
        }
    }

    if (showJurFilter) {
        const float jurBlockW = 148.0f * s;
        const float rightEdge = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
        if (rightEdge > jurBlockW + 8.0f * s) {
            ImGui::SameLine();
            ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX() + 8.0f * s, rightEdge - jurBlockW));

            auto jurPill = [&](const char* label, JurisdictionFilter f) {
                const bool sel = (jurFilter_ == f);
                ImGui::PushStyleColor(ImGuiCol_Button, sel ? Palette::kActivePillBg : Palette::kCardBg);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, sel ? Palette::kActivePillHover : Palette::kControlHover);
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, sel ? Palette::kActivePillBg : Palette::kSelectedCardBg);
                ImGui::PushStyleColor(ImGuiCol_Border, sel ? Palette::kActivePillBg : Palette::kCardBorder);
                ImGui::PushStyleColor(ImGuiCol_Text, sel ? Palette::kActivePillText : Palette::kTextSecondary);
                if (ImGui::Button(label)) {
                    jurFilter_ = f;
                    selectedResultIdx_ = 0;
                    needRefresh = true;
                }
                ImGui::PopStyleColor(5);
            };

            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(Palette::kTextMuted, "Юрисд.:");
            ImGui::SameLine(0.0f, 5.0f * s);
            jurPill("Все##jf", JurisdictionFilter::All);
            ImGui::SameLine(0.0f, 3.0f * s);
            jurPill("R##jf", JurisdictionFilter::Regional);
            ImGui::SameLine(0.0f, 3.0f * s);
            jurPill("F##jf", JurisdictionFilter::Federal);
        }
    }

    if (needRefresh) {
        selectedResultIdx_ = 0;
        RefreshSearch(db, search);
    }
}

void CodexUi::RenderResultsColumn(
    float width,
    float height,
    const UiContext& ctx,
    const LawDatabase& db) {
    const float s = ctx.dpiScale;

    ImGui::BeginChild("##ResultsList", ImVec2(width, height), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar);

    const bool hasQuery = (searchBuf_[0] != '\0');
    const size_t shownCount = searchResult_.hits.size();
    const size_t totalCount = std::max(searchResult_.totalMatches, shownCount);
    if (shownCount < totalCount) {
        ImGui::TextColored(Palette::kTextMuted, "Показано %zu из %zu", shownCount, totalCount);
    } else if (hasQuery) {
        ImGui::TextColored(Palette::kTextMuted, "Найдено статей: %zu", totalCount);
    } else {
        ImGui::TextColored(Palette::kTextMuted, "Всего статей: %zu", totalCount);
    }
    ImGui::Separator();

    if (searchResult_.hits.empty()) {
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::kTextSecondary);
        ImGui::TextWrapped("По запросу ничего не найдено. Попробуйте номер статьи (17.1, 12.8) или разговорный синоним (дефик, броник, оск, встречка).");
        ImGui::PopStyleColor();
        ImGui::EndChild();
        return;
    }

    // Virtualized scrollable list (ImGuiListClipper) so all 424+ articles render smoothly at O(visible) cost
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::BeginChild("##ResultsScroll", ImVec2(-1.0f, -1.0f), ImGuiChildFlags_None);
    ImGui::PopStyleColor();

    const float itemAvailW = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* font = ImGui::GetFont();
    const float baseFontSz = ImGui::GetFontSize();
    const float titleFontSz = baseFontSz * 0.94f;
    const float cardH = 52.0f * s;
    const float cardGap = 6.0f * s;
    const float itemStep = cardH + cardGap;

    if (scrollSelectedIntoView_ && selectedResultIdx_ >= 0 &&
        selectedResultIdx_ < static_cast<int>(searchResult_.hits.size())) {
        const float targetY = static_cast<float>(selectedResultIdx_) * itemStep;
        const float scrollY = ImGui::GetScrollY();
        const float viewH = ImGui::GetWindowHeight();
        if (targetY < scrollY) {
            ImGui::SetScrollY(targetY);
        } else if (targetY + cardH > scrollY + viewH) {
            ImGui::SetScrollY(std::max(0.0f, targetY + cardH - viewH));
        }
        scrollSelectedIntoView_ = false;
    }

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, cardGap));
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(searchResult_.hits.size()), itemStep);
    while (clipper.Step()) {
        for (int idx = clipper.DisplayStart; idx < clipper.DisplayEnd; ++idx) {
            const size_t i = static_cast<size_t>(idx);
            const auto& hit = searchResult_.hits[i];
            const Article& art = db.articles[hit.articleIndex];
            const CodeInfo* ci = db.FindCode(art.code);
            const std::string codeShort = ci ? ci->shortName : art.code;
            const bool selected = (idx == selectedResultIdx_);

            int maxStars = 0;
            int minFine = 0;
            int maxFine = 0;
            for (const auto& p : art.parts) {
                maxStars = std::max(maxStars, p.punishment.stars);
                if (p.punishment.fineMax > maxFine) {
                    minFine = p.punishment.fineMin;
                    maxFine = p.punishment.fineMax;
                }
            }

            const ImVec2 pMin = ImGui::GetCursorScreenPos();
            const ImVec2 pMax(pMin.x + itemAvailW, pMin.y + cardH);

            ImGui::PushID(idx);
            if (ImGui::InvisibleButton("##artCard", ImVec2(itemAvailW, cardH))) {
                selectedResultIdx_ = idx;
            }
            const bool hovered = ImGui::IsItemHovered();
            ImGui::PopID();

            // Elevated neutral selected card (#1D212D + crisp rgba(255,255,255,0.32) border, zero color tint)
            const ImVec4 bgCol = selected ? Palette::kSelectedCardBg : (hovered ? Palette::kControlBg : Palette::kCardBg);
            dl->AddRectFilled(pMin, pMax, ImGui::GetColorU32(bgCol), 7.0f * s);
            dl->AddRect(
                pMin,
                pMax,
                ImGui::GetColorU32(selected ? Palette::kSelectedCardRim : Palette::kCardBorder),
                7.0f * s,
                0,
                1.0f);

            const float padX = 10.0f * s;
            const float topY = pMin.y + 6.0f * s;
            const std::string headerTag = codeShort + " " + art.number;
            dl->AddText(
                ImVec2(pMin.x + padX, topY),
                ImGui::GetColorU32(selected ? Palette::kPureWhite : Palette::kTextPrimary),
                headerTag.c_str());

            // Right-aligned indicator: 4-5★ crimson (#C24155), 1-3★ muted warm (#B89B5E),
            // AK/DK fines in calm neutral pill (#1C202B / #D3D8E2)
            if (maxStars > 0) {
                const std::string starStr = BuildStarString(maxStars);
                const ImVec4 starCol = (maxStars >= 4) ? Palette::kAccent : Palette::kStarWarm;
                const ImVec2 bSz = ImGui::CalcTextSize(starStr.c_str());
                dl->AddText(ImVec2(pMax.x - bSz.x - padX, topY), ImGui::GetColorU32(starCol), starStr.c_str());
            } else if (maxFine > 0) {
                const std::string fineStr = FormatCompactFine(minFine, maxFine);
                const ImVec2 bSz = ImGui::CalcTextSize(fineStr.c_str());
                const float px = 6.0f * s;
                const float py = 1.5f * s;
                const ImVec2 pillMax(pMax.x - padX, topY + bSz.y + py);
                const ImVec2 pillMin(pillMax.x - bSz.x - px * 2.0f, topY - py);
                dl->AddRectFilled(pillMin, pillMax, ImGui::GetColorU32(Palette::kPillBg), 4.5f * s);
                dl->AddRect(pillMin, pillMax, ImGui::GetColorU32(Palette::kPillBorder), 4.5f * s, 0, 1.0f);
                dl->AddText(ImVec2(pillMin.x + px, topY), ImGui::GetColorU32(Palette::kTextPill), fineStr.c_str());
            } else if (art.parts.size() > 1) {
                const std::string partsStr = std::to_string(art.parts.size()) + " ч.";
                const ImVec2 bSz = ImGui::CalcTextSize(partsStr.c_str());
                dl->AddText(ImVec2(pMax.x - bSz.x - padX, topY), ImGui::GetColorU32(Palette::kTextMuted), partsStr.c_str());
            }

            // Clean UTF-8 word-boundary ellipsis truncation (selected title pure white #FFFFFF)
            const float titleY = topY + ImGui::GetTextLineHeight() + 3.0f * s;
            const float maxTitleW = std::max(40.0f, (pMax.x - pMin.x) - padX * 2.0f);
            const std::string clippedTitle = TruncateUtf8WithEllipsis(art.title, maxTitleW, font, titleFontSz);
            dl->AddText(
                font,
                titleFontSz,
                ImVec2(pMin.x + padX, titleY),
                ImGui::GetColorU32(selected ? Palette::kPureWhite : Palette::kTextSecondary),
                clippedTitle.c_str());
        }
    }
    clipper.End();
    ImGui::PopStyleVar();

    ImGui::EndChild();  // ##ResultsScroll
    ImGui::EndChild();  // ##ResultsList
}

void CodexUi::RenderArticleDetailCard(
    float height,
    const UiContext& ctx,
    const LawDatabase& db,
    DetentionCalculator& calculator,
    UiActions& actions) {
    const float s = ctx.dpiScale;

    ImGui::BeginChild("##ArticleDetail", ImVec2(-1.0f, height), ImGuiChildFlags_Borders);

    if (searchResult_.hits.empty() ||
        selectedResultIdx_ < 0 ||
        selectedResultIdx_ >= static_cast<int>(searchResult_.hits.size())) {
        ImGui::TextColored(Palette::kTextSecondary, "Выберите статью слева для просмотра деталей.");
        ImGui::EndChild();
        return;
    }

    const auto& hit = searchResult_.hits[static_cast<size_t>(selectedResultIdx_)];
    const Article& art = db.articles[hit.articleIndex];
    const CodeInfo* ci = db.FindCode(art.code);
    const std::string codeShort = ci ? ci->shortName : art.code;
    const CalcRules& rules = db.server.calcRules;

    const float footerH = 31.0f * s;
    const float bodyScrollH = std::max(48.0f * s, ImGui::GetContentRegionAvail().y - footerH);

    // Scrollable article body (transparent inner child so outer card surface stays seamless)
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::BeginChild("##ArticleDetailBody", ImVec2(-1.0f, bodyScrollH), ImGuiChildFlags_None);
    ImGui::PopStyleColor();

    // Clean article title header
    if (ctx.titleFont != nullptr) ImGui::PushFont(ctx.titleFont);
    ImGui::TextColored(Palette::kPureWhite, "%s %s", codeShort.c_str(), art.number.c_str());
    if (ctx.titleFont != nullptr) ImGui::PopFont();

    if (!art.chapter.empty()) {
        ImGui::SameLine(0.0f, 10.0f * s);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(Palette::kTextMuted, "%s", art.chapter.c_str());
    }

    if (!art.title.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::kTextPill);
        ImGui::TextWrapped("%s", art.title.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // Parts list
    for (size_t pi = 0; pi < art.parts.size(); ++pi) {
        const ArticlePart& part = art.parts[pi];
        const Punishment& pun = part.punishment;
        const bool isMatchedPart = (hit.matchedPartIndex == static_cast<int>(pi));

        ImGui::PushID(static_cast<int>(pi));

        // Semantic badge hierarchy:
        // Neutral pills (#1C202B / #D3D8E2) for part, (R/F), term, bail, fine;
        // 4-5★ in muted crimson (#C24155), 1-3★ in muted warm (#B89B5E);
        // Critical tags ONLY ("Судимость", "Без залога") in #2E191F / #EFA6B2.
        bool hasAnyBadge = false;
        if (!part.part.empty()) {
            Theme::DrawBadge(
                part.part.c_str(),
                isMatchedPart ? Palette::kPureWhite : Palette::kTextPill,
                isMatchedPart ? Palette::kSelectedCardBg : Palette::kPillBg,
                isMatchedPart ? Palette::kSelectedCardRim : Palette::kPillBorder,
                s);
            hasAnyBadge = true;
        }
        if (!part.jurisdiction.empty()) {
            if (hasAnyBadge) ImGui::SameLine(0.0f, 5.0f * s);
            Theme::DrawBadge(part.jurisdiction.c_str(), Palette::kTextPill, Palette::kPillBg, Palette::kPillBorder, s);
            hasAnyBadge = true;
        }
        if (pun.stars > 0) {
            if (hasAnyBadge) ImGui::SameLine(0.0f, 5.0f * s);
            const std::string starStr = BuildStarString(pun.stars);
            Theme::DrawBadge(
                starStr.c_str(),
                pun.stars >= 4 ? Palette::kAccent : Palette::kStarWarm,
                Palette::kPillBg,
                Palette::kPillBorder,
                s);
            hasAnyBadge = true;
        }
        if (pun.HasPrison()) {
            const std::string termStr = FormatRpTerm(pun, rules);
            if (!termStr.empty()) {
                if (hasAnyBadge) ImGui::SameLine(0.0f, 5.0f * s);
                Theme::DrawBadge(termStr.c_str(), Palette::kTextPill, Palette::kPillBg, Palette::kPillBorder, s);
                hasAnyBadge = true;
            }
            const bool cr = pun.criminalRecord || (pun.stars >= rules.criminalRecordMinStars);
            if (cr) {
                ImGui::SameLine(0.0f, 5.0f * s);
                Theme::DrawBadge("Судимость", Palette::kCriticalText, Palette::kCriticalBg, Palette::kCriticalRim, s);
            }
            if (pun.stars > 0) {
                std::string bailLbl;
                bool denied = false;
                if (!pun.bailAllowed) {
                    bailLbl = "Без залога";
                    denied = true;
                } else if (pun.bail.has_value()) {
                    bailLbl = "Залог " + DetentionCalculator::FormatMoneyUsd(*pun.bail);
                } else {
                    const auto bit = rules.bailByStars.find(pun.stars);
                    if (bit != rules.bailByStars.end()) {
                        if (!bit->second.has_value()) {
                            bailLbl = "Без залога";
                            denied = true;
                        } else {
                            bailLbl = "Залог " + DetentionCalculator::FormatMoneyUsd(*bit->second);
                        }
                    } else {
                        bailLbl = "Залог " + DetentionCalculator::FormatMoneyUsd(pun.stars * rules.bailPerStar);
                    }
                }
                ImGui::SameLine(0.0f, 5.0f * s);
                Theme::DrawBadge(
                    bailLbl.c_str(),
                    denied ? Palette::kCriticalText : Palette::kTextPill,
                    denied ? Palette::kCriticalBg : Palette::kPillBg,
                    denied ? Palette::kCriticalRim : Palette::kPillBorder,
                    s);
            }
        }
        if (pun.HasFine()) {
            if (hasAnyBadge) ImGui::SameLine(0.0f, 5.0f * s);
            const std::string fineLbl =
                (pun.fineIsAlternative ? "или " : "") + FormatCompactFine(pun.fineMin, pun.fineMax);
            Theme::DrawBadge(fineLbl.c_str(), Palette::kTextPill, Palette::kPillBg, Palette::kPillBorder, s);
            hasAnyBadge = true;
        }

        // Primary CTA ("+ В калькулятор") — ONLY filled muted crimson button (#C24155 + #FFFFFF)
        if (hasAnyBadge) ImGui::Spacing();
        const bool canCalc = pun.HasStructuredSanction();
        if (canCalc) {
            ImGui::PushStyleColor(ImGuiCol_Button, Palette::kAccent);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Palette::kAccentHover);
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, Palette::kAccent);
            ImGui::PushStyleColor(ImGuiCol_Border, Palette::kAccent);
            ImGui::PushStyleColor(ImGuiCol_Text, Palette::kPureWhite);
            if (ImGui::SmallButton("+ В калькулятор")) {
                calculator.AddItem(db, art, pi);
            }
            ImGui::PopStyleColor(5);
            ImGui::SameLine(0.0f, 6.0f * s);
        }
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::kTextPill);
        if (ImGui::SmallButton("Копировать")) {
            actions.copyToClipboard = FormatPartForClipboard(db, art, part);
        }
        ImGui::PopStyleColor();

        // Part body text
        if (!part.text.empty() && (art.parts.size() > 1 || part.text != art.title)) {
            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Text, Palette::kTextSecondary);
            ImGui::TextWrapped("%s", part.text.c_str());
            ImGui::PopStyleColor();
        }

        // Fallback raw sanction text when unstructured or carrying extra sanctions
        if (!pun.raw.empty() && (!pun.HasStructuredSanction() ||
                                 pun.raw.find("Дополнительное") != std::string::npos ||
                                 pun.raw.find("эвакуация") != std::string::npos ||
                                 pun.raw.find("изъятие лицензии") != std::string::npos ||
                                 pun.raw.find("x2") != std::string::npos ||
                                 pun.raw.find("трёхкратном") != std::string::npos)) {
            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Text, Palette::kTextPill);
            ImGui::TextWrapped("%s", pun.raw.c_str());
            ImGui::PopStyleColor();
        }

        // Calm monochrome callout boxes for Примечание and Исключение
        for (const auto& note : part.notes) {
            ImGui::Spacing();
            Theme::DrawCalloutBox("Примечание", note, Palette::kTextSecondary, Palette::kCalloutBg, s);
        }
        for (const auto& exc : part.exceptions) {
            ImGui::Spacing();
            Theme::DrawCalloutBox("Исключение", exc, Palette::kTextPill, Palette::kCalloutBg, s);
        }

        ImGui::PopID();
        if (pi + 1 < art.parts.size()) {
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
        }
    }

    ImGui::EndChild();  // ##ArticleDetailBody

    // Bottom-pinned card footer (always anchored cleanly at bottom, even on short articles)
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0.0f, 2.0f * s));
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::kTextSecondary);
    if (ci != nullptr && !ci->sourceUrl.empty()) {
        if (ImGui::SmallButton("На форуме ↗")) {
            actions.openUrl = ci->sourceUrl;
        }
        ImGui::SameLine(0.0f, 8.0f * s);
    }
    if (ImGui::SmallButton("Сообщить о правке")) {
        actions.openUrl = BuildReportIssueUrl(ctx.updateStatus, db, art);
    }
    ImGui::PopStyleColor();
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Откроет предзаполненный GitHub Issue для обновления статьи");
    }

    ImGui::EndChild();
}

void CodexUi::RenderCalculatorPanel(
    float width,
    float height,
    const UiContext& ctx,
    const LawDatabase& db,
    DetentionCalculator& calculator,
    UiActions& actions) {
    const float s = ctx.dpiScale;

    ImGui::BeginChild("##CalcPanel", ImVec2(width, height), ImGuiChildFlags_Borders);
    // Calm gray section header (#8D95A5)
    ImGui::TextColored(Palette::kTextSecondary, "КАЛЬКУЛЯТОР");

    if (!calculator.Empty()) {
        const float clearW = 68.0f * s;
        const float rightEdge = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
        ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 6.0f * s, rightEdge - clearW));
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::kTextSecondary);
        if (ImGui::SmallButton("Очистить")) {
            calculator.Clear();
        }
        ImGui::PopStyleColor();
    }
    ImGui::Separator();

    if (calculator.Empty()) {
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::kTextMuted);
        ImGui::TextWrapped("Добавьте статьи кнопкой «+ В калькулятор» в карточке сверху для автоматического расчёта срока, судимости, залога и штрафа.");
        ImGui::PopStyleColor();
        ImGui::EndChild();
        return;
    }

    const float summaryFooterH = 74.0f * s;
    const float listH = std::max(44.0f * s, ImGui::GetContentRegionAvail().y - summaryFooterH);

    ImGui::BeginChild("##CalcItemsList", ImVec2(-1.0f, listH), ImGuiChildFlags_None);
    int removeId = -1;
    for (const auto& item : calculator.Items()) {
        ImGui::PushID(item.entryId);

        std::string itemRef = item.articleNumber;
        if (!item.partLabel.empty()) itemRef += " " + item.partLabel;
        itemRef += " " + item.codeShortName;

        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(Palette::kTextPrimary, "%s", itemRef.c_str());

        const float delW = 22.0f * s;
        const float altW = item.punishment.fineIsAlternative ? (68.0f * s) : 0.0f;
        const float rightEdge = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
        ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 4.0f * s, rightEdge - delW - altW - 4.0f * s));

        if (item.punishment.fineIsAlternative) {
            const bool isFine = item.useAlternativeFine;
            ImGui::PushStyleColor(ImGuiCol_Button, Palette::kPillBg);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Palette::kControlHover);
            ImGui::PushStyleColor(ImGuiCol_Text, Palette::kTextPill);
            if (ImGui::SmallButton(isFine ? "Штраф" : "Срок")) {
                calculator.SetUseAlternativeFine(item.entryId, !isFine);
            }
            ImGui::PopStyleColor(3);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Переключить альтернативное наказание: Срок / Штраф");
            }
            ImGui::SameLine(0.0f, 4.0f * s);
        }

        ImGui::PushStyleColor(ImGuiCol_Text, Palette::kTextMuted);
        if (ImGui::SmallButton("✕")) {
            removeId = item.entryId;
        }
        ImGui::PopStyleColor();
        ImGui::PopID();
    }
    if (removeId >= 0) {
        calculator.RemoveItem(removeId);
    }
    ImGui::EndChild();

    ImGui::Separator();
    const CalculatorSummary sum = calculator.Compute(db.server.calcRules);

    bool anyMetric = false;
    if (sum.totalStars > 0) {
        const std::string st = BuildStarString(sum.totalStars);
        ImGui::TextColored(sum.totalStars >= 4 ? Palette::kAccent : Palette::kStarWarm, "%s", st.c_str());
        anyMetric = true;
    }
    if (sum.totalMinutes > 0) {
        if (anyMetric) ImGui::SameLine(0.0f, 6.0f * s);
        ImGui::TextColored(Palette::kTextPrimary, "%d мин", sum.totalMinutes);
        anyMetric = true;
    }
    if (sum.hasPrisonTerm) {
        if (anyMetric) ImGui::SameLine(0.0f, 6.0f * s);
        ImGui::TextColored(sum.criminalRecord ? Palette::kCriticalText : Palette::kTextSecondary,
                           "Суд.: %s", sum.criminalRecord ? "Да" : "Нет");
        if (sum.hasBail) {
            ImGui::SameLine(0.0f, 6.0f * s);
            if (!sum.bailAllowed) {
                ImGui::TextColored(Palette::kCriticalText, "Залог: Нет");
            } else {
                ImGui::TextColored(Palette::kTextPill, "Залог: %s", DetentionCalculator::FormatMoneyUsd(sum.bailAmount).c_str());
            }
        }
    }
    if (sum.fineMax > 0) {
        ImGui::TextColored(Palette::kTextPill, "Штраф: %s", FormatCompactFine(sum.fineMin, sum.fineMax).c_str());
    }

    ImGui::Spacing();
    const float halfBtnW = (ImGui::GetContentRegionAvail().x - 6.0f * s) * 0.5f;
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::kTextPill);
    if (ImGui::Button("Копировать статьи", ImVec2(halfBtnW, 0))) {
        actions.copyToClipboard = sum.articlesText;
    }
    ImGui::PopStyleColor();
    ImGui::SameLine(0.0f, 6.0f * s);
    ImGui::PushStyleColor(ImGuiCol_Button, Palette::kSelectedCardBg);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Palette::kControlHover);
    ImGui::PushStyleColor(ImGuiCol_Border, Palette::kSelectedCardRim);
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::kPureWhite);
    if (ImGui::Button("Копировать сводку", ImVec2(halfBtnW, 0))) {
        actions.copyToClipboard = sum.fullSummaryText;
    }
    ImGui::PopStyleColor(4);

    ImGui::EndChild();
}

void CodexUi::RenderTimersPanel(
    float width,
    float height,
    const UiContext& ctx,
    const LawDatabase& db,
    TimerManager& timerManager,
    UiActions& actions) {
    const float s = ctx.dpiScale;

    ImGui::BeginChild("##TimersPanel", ImVec2(width, height), ImGuiChildFlags_Borders);
    // Calm gray section header (#8D95A5)
    ImGui::TextColored(Palette::kTextSecondary, "ТАЙМЕРЫ ПК");
    if (timerManager.HasAnyTimers()) {
        const float stopAllW = 68.0f * s;
        const float rightEdge = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
        ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 6.0f * s, rightEdge - stopAllW));
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::kTextSecondary);
        if (ImGui::SmallButton("Сбросить")) {
            timerManager.Clear();
            actions.timersChanged = true;
        }
        ImGui::PopStyleColor();
    }
    ImGui::Separator();

    auto findActiveByPreset = [&](const std::string& presetId) -> const ActiveTimer* {
        for (const auto& t : timerManager.Timers()) {
            if (t.presetId == presetId) return &t;
        }
        return nullptr;
    };

    const float rowBtnH = 21.0f * s;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f * s, 3.5f * s));

    auto renderActiveRow = [&](const ActiveTimer& active, const std::string& label) {
        // Muted amber (#CFA052) STRICTLY for active timer with < 30s remaining (including expired 00:00)
        const bool urgent = active.expired || (!active.paused && active.remainingSec < 30);
        const ImVec4 timeCol = urgent
                                   ? Palette::kTimerUrgent
                                   : (active.paused ? Palette::kTextMuted : Palette::kTextPrimary);
        const std::string timeStr = active.expired ? "00:00" : TimerManager::FormatMmSs(active.remainingSec);

        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(timeCol, "%s", timeStr.c_str());
        ImGui::SameLine(0.0f, 6.0f * s);
        ImGui::TextColored(active.paused ? Palette::kTextMuted : Palette::kTextPill, "%s", label.c_str());

        const float ctrlW = 84.0f * s;
        const float rightEdge = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
        ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 4.0f * s, rightEdge - ctrlW));

        ImGui::PushStyleColor(ImGuiCol_Text, Palette::kTextSecondary);
        if (ImGui::SmallButton(active.paused ? "▶" : "||")) {
            timerManager.TogglePause(active.instanceId);
            actions.timersChanged = true;
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(active.paused ? "Продолжить" : "Пауза");

        ImGui::SameLine(0.0f, 3.0f * s);
        if (ImGui::SmallButton("↺")) {
            timerManager.Reset(active.instanceId);
            actions.timersChanged = true;
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Сбросить");

        ImGui::SameLine(0.0f, 3.0f * s);
        if (ImGui::SmallButton("✕")) {
            timerManager.Remove(active.instanceId);
            actions.timersChanged = true;
        }
        ImGui::PopStyleColor();
    };

    // 1. Primary timers (5 crisp rows)
    for (const auto& preset : db.timers) {
        if (preset.group != "primary") continue;
        ImGui::PushID(preset.id.c_str());
        const ActiveTimer* active = findActiveByPreset(preset.id);
        if (active == nullptr) {
            char btnLbl[96] = {};
            snprintf(btnLbl, sizeof(btnLbl), "%s (%dм)", preset.label.c_str(), preset.durationSec / 60);
            ImGui::PushStyleColor(ImGuiCol_Text, Palette::kTextPill);
            if (ImGui::Button(btnLbl, ImVec2(-1.0f, rowBtnH))) {
                timerManager.StartPreset(preset);
                actions.timersChanged = true;
            }
            ImGui::PopStyleColor();
        } else {
            renderActiveRow(*active, preset.label);
        }
        ImGui::PopID();
    }

    // 2. Secondary quick timers (Звонок 3м / Беседа 5м) cleanly in 1 single 2-column row — zero clipping!
    std::vector<const TimerPreset*> secondaryPresets;
    for (const auto& preset : db.timers) {
        if (preset.group != "primary") {
            secondaryPresets.push_back(&preset);
        }
    }

    if (!secondaryPresets.empty()) {
        ImGui::Dummy(ImVec2(0.0f, 1.0f * s));
        ImGui::Separator();
        ImGui::Dummy(ImVec2(0.0f, 1.0f * s));

        // Any active secondary timer gets a full clean countdown row; idle ones share a 2-column row
        std::vector<const TimerPreset*> idleSecondary;
        for (const TimerPreset* preset : secondaryPresets) {
            const ActiveTimer* active = findActiveByPreset(preset->id);
            if (active != nullptr) {
                ImGui::PushID(preset->id.c_str());
                renderActiveRow(*active, CompactSecondaryTimerName(*preset));
                ImGui::PopID();
            } else {
                idleSecondary.push_back(preset);
            }
        }

        if (!idleSecondary.empty()) {
            const float avail = ImGui::GetContentRegionAvail().x;
            const float colGap = 6.0f * s;
            const size_t cols = std::min<size_t>(2, idleSecondary.size());
            const float cellW = (avail - colGap * static_cast<float>(cols - 1)) / static_cast<float>(cols);

            for (size_t i = 0; i < idleSecondary.size(); ++i) {
                const TimerPreset* preset = idleSecondary[i];
                if (i % 2 == 1) {
                    ImGui::SameLine(0.0f, colGap);
                }
                ImGui::PushID(preset->id.c_str());
                const std::string shortName = CompactSecondaryTimerName(*preset);
                char btnLbl[64] = {};
                snprintf(btnLbl, sizeof(btnLbl), "%s (%dм)", shortName.c_str(), preset->durationSec / 60);
                ImGui::PushStyleColor(ImGuiCol_Text, Palette::kTextSecondary);
                if (ImGui::Button(btnLbl, ImVec2(cellW, rowBtnH))) {
                    timerManager.StartPreset(*preset);
                    actions.timersChanged = true;
                }
                ImGui::PopStyleColor();
                ImGui::PopID();
            }
        }
    }

    ImGui::PopStyleVar();
    ImGui::EndChild();
}

void CodexUi::RenderCheatsheetsView(
    float height,
    const UiContext& ctx,
    const LawDatabase& db,
    UiActions& actions) {
    const float s = ctx.dpiScale;

    ImGui::BeginChild("##CheatsheetsView", ImVec2(-1.0f, height), ImGuiChildFlags_Borders);
    if (db.cheatsheets.empty()) {
        ImGui::TextColored(Palette::kTextSecondary, "Для этого сервера пока нет добавленных шпаргалок.");
        ImGui::EndChild();
        return;
    }

    for (size_t i = 0; i < db.cheatsheets.size(); ++i) {
        const auto& cs = db.cheatsheets[i];
        ImGui::PushID(static_cast<int>(i));

        if (ctx.titleFont != nullptr) ImGui::PushFont(ctx.titleFont);
        ImGui::TextColored(Palette::kPureWhite, "%s", cs.title.c_str());
        if (ctx.titleFont != nullptr) ImGui::PopFont();

        if (cs.copyable) {
            const float btnW = 96.0f * s;
            const float rightEdge = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
            ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 8.0f * s, rightEdge - btnW));
            ImGui::PushStyleColor(ImGuiCol_Text, Palette::kTextPill);
            if (ImGui::SmallButton("Копировать")) {
                actions.copyToClipboard = cs.content;
            }
            ImGui::PopStyleColor();
        }

        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::kTextSecondary);
        ImGui::TextWrapped("%s", cs.content.c_str());
        ImGui::PopStyleColor();

        ImGui::PopID();
        if (i + 1 < db.cheatsheets.size()) {
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
        }
    }

    ImGui::EndChild();
}

void CodexUi::RenderStatusBar(const AppConfig& cfg, const UiContext& ctx, UiActions& actions) {
    const float s = ctx.dpiScale;
    const float barH = 27.0f * s;
    const float stripAlpha = Theme::CardAlphaFor(cfg.backgroundOpacity);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f * s, 5.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6.0f * s);
    ImGui::PushStyleColor(
        ImGuiCol_ChildBg,
        ImVec4(Palette::kCardBg.x, Palette::kCardBg.y, Palette::kCardBg.z, stripAlpha));
    ImGui::BeginChild(
        "##StatusBarStrip",
        ImVec2(-1.0f, barH),
        ImGuiChildFlags_Borders,
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    const float availW = ImGui::GetContentRegionAvail().x;
    if (ctx.pinnedClickThrough) {
        ImGui::TextColored(
            Palette::kTextPill,
            "Сквозной Pin активен • %s — вернуть управление",
            ctx.hotkeyLabel.c_str());
    } else {
        ImGui::TextColored(Palette::kTextMuted, "Автономный оверлей • Esc — скрыть • ↑/↓ выбор • Ctrl+F поиск");
    }

    if (!ctx.toastMessage.empty()) {
        ImGui::SameLine(0.0f, 10.0f * s);
        Theme::DrawBadge(
            ctx.toastMessage.c_str(),
            Palette::kSuccess,
            Palette::kSuccessSoft,
            ImVec4(Palette::kSuccess.x, Palette::kSuccess.y, Palette::kSuccess.z, 0.30f),
            s);
    }

    // Right: calm neutral "Миранда" pill (#1C202B / #D3D8E2) + subtle corner resize grip
    const float mirBtnW = 84.0f * s;
    const float gripW = 16.0f * s;
    ImGui::SameLine();
    ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX() + 8.0f * s, availW - mirBtnW - gripW));

    ImGui::PushStyleColor(ImGuiCol_Button, showMirandaModal_ ? Palette::kSelectedCardBg : Palette::kPillBg);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Palette::kControlHover);
    ImGui::PushStyleColor(ImGuiCol_Border, showMirandaModal_ ? Palette::kSelectedCardRim : Palette::kPillBorder);
    ImGui::PushStyleColor(ImGuiCol_Text, showMirandaModal_ ? Palette::kPureWhite : Palette::kTextPill);
    if (ImGui::SmallButton("Миранда")) {
        showMirandaModal_ = !showMirandaModal_;
        if (showMirandaModal_) showSettingsModal_ = false;
    }
    ImGui::PopStyleColor(4);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Быстрый текст Правила Миранды и ордера AS");
    }

    // Native corner resize grip
    ImGui::SameLine(0.0f, 4.0f * s);
    const ImVec2 gPos = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##ResizeGrip", ImVec2(gripW, 18.0f * s));
    if (ImGui::IsItemHovered()) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNWSE);
    }
    if (ImGui::IsItemActive() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        actions.startCornerResize = true;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 gCol = ImGui::GetColorU32(ImGui::IsItemHovered() ? Palette::kTextSecondary : Palette::kWindowOuterRim);
    dl->AddLine(ImVec2(gPos.x + 4.0f * s, gPos.y + 15.0f * s), ImVec2(gPos.x + 15.0f * s, gPos.y + 4.0f * s), gCol, 1.3f);
    dl->AddLine(ImVec2(gPos.x + 9.0f * s, gPos.y + 15.0f * s), ImVec2(gPos.x + 15.0f * s, gPos.y + 9.0f * s), gCol, 1.3f);

    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

void CodexUi::RenderSettingsModal(
    AppConfig& cfg,
    const UiContext& ctx,
    UiActions& actions) {
    if (!showSettingsModal_) return;

    const float s = ctx.dpiScale;
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 modalSz(455.0f * s, 405.0f * s);
    ImGui::SetNextWindowPos(
        ImVec2((io.DisplaySize.x - modalSz.x) * 0.5f, (io.DisplaySize.y - modalSz.y) * 0.5f),
        ImGuiCond_Always);
    ImGui::SetNextWindowSize(modalSz, ImGuiCond_Always);

    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(Palette::kCardBg.x, Palette::kCardBg.y, Palette::kCardBg.z, 0.99f));
    ImGui::PushStyleColor(ImGuiCol_Border, Palette::kWindowOuterRim);
    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoSavedSettings;

    if (ImGui::Begin("##SettingsOverlay", nullptr, flags)) {
        if (ctx.titleFont != nullptr) ImGui::PushFont(ctx.titleFont);
        ImGui::TextColored(Palette::kPureWhite, "Настройки");
        if (ctx.titleFont != nullptr) ImGui::PopFont();

        const float closeW = 26.0f * s;
        ImGui::SameLine(ImGui::GetContentRegionAvail().x - closeW + ImGui::GetCursorPosX());
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::kTextSecondary);
        if (ImGui::SmallButton("✕##CloseSettings")) {
            showSettingsModal_ = false;
            if (ctx.listeningForHotkey) actions.requestCancelHotkeyListen = true;
        }
        ImGui::PopStyleColor();
        ImGui::Separator();
        ImGui::Spacing();

        ImGui::TextColored(Palette::kTextSecondary, "Глобальная клавиша (RU/EN):");
        ImGui::SameLine();
        if (ctx.hotkeyRegistered) {
            ImGui::TextColored(Palette::kTextPrimary, "%s (активно)", ctx.hotkeyLabel.c_str());
        } else {
            ImGui::TextColored(Palette::kTextSecondary, "%s (конфликт, код %u)", ctx.hotkeyLabel.c_str(), ctx.hotkeyError);
        }

        if (!ctx.listeningForHotkey) {
            if (ImGui::Button("Изменить клавишу", ImVec2(170.0f * s, 0))) {
                actions.requestBeginHotkeyListen = true;
            }
        } else {
            ImGui::PushStyleColor(ImGuiCol_Button, Palette::kSelectedCardBg);
            ImGui::PushStyleColor(ImGuiCol_Border, Palette::kSelectedCardRim);
            ImGui::PushStyleColor(ImGuiCol_Text, Palette::kPureWhite);
            if (ImGui::Button("Нажмите новую комбинацию... (Esc — отмена)", ImVec2(-1.0f, 0))) {
                actions.requestCancelHotkeyListen = true;
            }
            ImGui::PopStyleColor(3);
        }

        ImGui::Spacing();
        int opacityPct = static_cast<int>(cfg.backgroundOpacity * 100.0f + 0.5f);
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::SliderInt("##SetOpacity", &opacityPct, 60, 98, "Непрозрачность окна: %d%%")) {
            cfg.backgroundOpacity = static_cast<float>(opacityPct) / 100.0f;
            actions.configChanged = true;
        }

        ImGui::Spacing();
        ImGui::TextColored(Palette::kTextSecondary, "Позиция мини-HUD таймеров:");
        const char* corners[] = {"Верх-право", "Верх-лево", "Низ-право", "Низ-лево"};
        int cornerIdx = static_cast<int>(cfg.hudCorner);
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::Combo("##SetHudCorner", &cornerIdx, corners, 4)) {
            cfg.hudCorner = static_cast<HudCorner>(cornerIdx);
            actions.configChanged = true;
        }

        ImGui::Spacing();
        if (ImGui::Checkbox("Звуковой сигнал по завершении таймера", &cfg.timerSoundEnabled)) {
            actions.configChanged = true;
        }
        if (ImGui::Checkbox("Автозапуск с Windows (тихо в трей)", &cfg.autostartEnabled)) {
            actions.autostartToggled = true;
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        const float halfW = (ImGui::GetContentRegionAvail().x - 8.0f * s) * 0.5f;
        if (ImGui::Button("Проверить обновления базы", ImVec2(halfW, 0))) {
            actions.requestCheckUpdates = true;
        }
        ImGui::SameLine(0.0f, 8.0f * s);
        if (ImGui::Button("Сбросить позицию окна", ImVec2(halfW, 0))) {
            actions.requestResetPosition = true;
        }

        if (!ctx.updateStatus.message.empty()) {
            ImGui::TextColored(Palette::kTextSecondary, "Статус базы: %s", ctx.updateStatus.message.c_str());
        }

        ImGui::Spacing();
        Theme::DrawCalloutBox(
            "Режим игры и права доступа (UIPI)",
            "Оверлей работает поверх игры в режиме «Оконный без рамки» (Borderless) без вмешательства в процесс игры. "
            "Если глобальная клавиша не срабатывает внутри игры, проверьте, не запущен ли лаунчер от имени администратора.",
            Palette::kTextSecondary,
            Palette::kCalloutBg,
            s);

        ImGui::Spacing();
        ImGui::TextColored(
            Palette::kTextMuted,
            "DPI: %u (%d%%) • Хранение: %s",
            ctx.dpi,
            static_cast<int>(ctx.dpiScale * 100.0f + 0.5f),
            ctx.isPortable ? "Portable" : "LocalAppData");
        ImGui::SameLine();
        const float exitW = 96.0f * s;
        ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX() + 8.0f * s, ImGui::GetContentRegionAvail().x + ImGui::GetCursorPosX() - exitW));
        ImGui::PushStyleColor(ImGuiCol_Button, Palette::kControlBg);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Palette::kControlHover);
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::kTextPrimary);
        if (ImGui::Button("Выход##ExitApp", ImVec2(exitW, 0))) {
            actions.requestExit = true;
        }
        ImGui::PopStyleColor(3);
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
}

void CodexUi::RenderMirandaModal(
    const UiContext& ctx,
    const LawDatabase& db,
    UiActions& actions) {
    if (!showMirandaModal_) return;

    const float s = ctx.dpiScale;
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 modalSz(540.0f * s, 320.0f * s);
    ImGui::SetNextWindowPos(
        ImVec2((io.DisplaySize.x - modalSz.x) * 0.5f, (io.DisplaySize.y - modalSz.y) * 0.5f),
        ImGuiCond_Always);
    ImGui::SetNextWindowSize(modalSz, ImGuiCond_Always);

    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(Palette::kCardBg.x, Palette::kCardBg.y, Palette::kCardBg.z, 0.99f));
    ImGui::PushStyleColor(ImGuiCol_Border, Palette::kWindowOuterRim);
    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoSavedSettings;

    if (ImGui::Begin("##MirandaOverlay", nullptr, flags)) {
        if (ctx.titleFont != nullptr) ImGui::PushFont(ctx.titleFont);
        ImGui::TextColored(Palette::kPureWhite, "Правило Миранды");
        if (ctx.titleFont != nullptr) ImGui::PopFont();

        const float closeW = 26.0f * s;
        ImGui::SameLine(ImGui::GetContentRegionAvail().x - closeW + ImGui::GetCursorPosX());
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::kTextSecondary);
        if (ImGui::SmallButton("✕##CloseMiranda")) {
            showMirandaModal_ = false;
        }
        ImGui::PopStyleColor();
        ImGui::Separator();
        ImGui::Spacing();

        int shown = 0;
        for (const auto& cs : db.cheatsheets) {
            if (cs.id != "miranda" && cs.id != "miranda_as") continue;
            ImGui::PushID(cs.id.c_str());
            ImGui::TextColored(Palette::kTextPrimary, "%s", cs.title.c_str());
            const float copyW = 92.0f * s;
            ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 8.0f * s, ImGui::GetContentRegionAvail().x + ImGui::GetCursorPosX() - copyW));
            ImGui::PushStyleColor(ImGuiCol_Text, Palette::kTextPill);
            if (ImGui::SmallButton("Копировать")) {
                actions.copyToClipboard = cs.content;
            }
            ImGui::PopStyleColor();

            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Text, Palette::kTextSecondary);
            ImGui::TextWrapped("%s", cs.content.c_str());
            ImGui::PopStyleColor();
            ImGui::Spacing();
            if (shown == 0) {
                ImGui::Separator();
                ImGui::Spacing();
            }
            ++shown;
            ImGui::PopID();
        }
        if (shown == 0) {
            ImGui::TextColored(Palette::kTextSecondary, "Текст Миранды не найден в текущей базе сервера.");
        }
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
}

UiActions CodexUi::Render(
    AppConfig& cfg,
    const UiContext& ctx,
    const LawDatabase& db,
    const SearchEngine& search,
    DetentionCalculator& calculator,
    TimerManager& timerManager) {
    UiActions actions;
    const float s = ctx.dpiScale;
    const ImGuiIO& io = ImGui::GetIO();

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(io.DisplaySize, ImGuiCond_Always);

    const ImGuiWindowFlags rootFlags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoBringToFrontOnFocus |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar;

    // Outer window gets crisp subtle rgba(255,255,255,0.10) rim; inner cards use rgba(255,255,255,0.06)
    ImGui::PushStyleColor(ImGuiCol_Border, Palette::kWindowOuterRim);
    ImGui::Begin("##MajesticCodexMain", nullptr, rootFlags);
    ImGui::PopStyleColor();

    // 1. Header bar
    RenderHeaderBar(cfg, ctx, db, actions);
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // 2. Spotlight search + dynamic tabs
    RenderSearchAndTabs(ctx, db, search);
    ImGui::Spacing();

    // 3. Main body area
    const float statusBarH = 33.0f * s;
    const float bodyH = std::max(160.0f * s, ImGui::GetContentRegionAvail().y - statusBarH);
    const float availW = ImGui::GetContentRegionAvail().x;

    if (activeTab_ == ActiveTab::Cheatsheets) {
        RenderCheatsheetsView(bodyH, ctx, db, actions);
    } else {
        const float gap = 8.0f * s;
        const float leftW = std::floor(availW * 0.42f) - gap * 0.5f;
        const float rightW = availW - leftW - gap;

        RenderResultsColumn(leftW, bodyH, ctx, db);

        ImGui::SameLine(0.0f, gap);

        ImGui::BeginGroup();
        {
            const float vGap = 8.0f * s;
            const float topCardH = std::floor(bodyH * 0.54f) - vGap * 0.5f;
            const float bottomH = bodyH - topCardH - vGap;

            RenderArticleDetailCard(topCardH, ctx, db, calculator, actions);
            ImGui::Dummy(ImVec2(0.0f, vGap - ImGui::GetStyle().ItemSpacing.y));

            const float hGap = 8.0f * s;
            const float calcW = std::floor(rightW * 0.52f) - hGap * 0.5f;
            const float timersW = rightW - calcW - hGap;

            RenderCalculatorPanel(calcW, bottomH, ctx, db, calculator, actions);
            ImGui::SameLine(0.0f, hGap);
            RenderTimersPanel(timersW, bottomH, ctx, db, timerManager, actions);
        }
        ImGui::EndGroup();
    }

    // 4. Bottom status bar
    ImGui::Spacing();
    RenderStatusBar(cfg, ctx, actions);

    ImGui::End();

    // 5. Optional floating modals
    RenderSettingsModal(cfg, ctx, actions);
    RenderMirandaModal(ctx, db, actions);

    return actions;
}

}  // namespace mcodex
