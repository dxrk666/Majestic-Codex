#include "ui/Theme.h"

#include <algorithm>
#include <string>

namespace mcodex {

float Theme::CardAlphaFor(float bgAlpha) {
    const float alpha = std::clamp(bgAlpha, 0.60f, 0.98f);
    // Keep inner cards and status strip notably denser than the outer window
    // so bright wallpapers and game chat never bleed through readable text.
    return std::clamp(alpha + 0.06f, 0.90f, 0.995f);
}

void Theme::Apply(float dpiScale, float bgAlpha) {
    ImGuiStyle style;
    ImGui::StyleColorsDark(&style);

    const float alpha = std::clamp(bgAlpha, 0.60f, 0.98f);
    const float cardAlpha = CardAlphaFor(alpha);

    style.WindowRounding = 12.0f;
    style.ChildRounding = 8.0f;
    style.FrameRounding = 6.0f;
    style.PopupRounding = 8.0f;
    style.ScrollbarRounding = 6.0f;
    style.GrabRounding = 6.0f;
    style.TabRounding = 6.0f;

    style.WindowBorderSize = 1.0f;
    style.ChildBorderSize = 1.0f;
    style.FrameBorderSize = 1.0f;
    style.WindowPadding = ImVec2(14.0f, 11.0f);
    style.FramePadding = ImVec2(9.0f, 5.0f);
    style.ItemSpacing = ImVec2(7.0f, 6.0f);
    style.ItemInnerSpacing = ImVec2(6.0f, 4.0f);
    style.ScrollbarSize = 8.0f;

    ImVec4* c = style.Colors;
    c[ImGuiCol_Text] = Palette::kTextPrimary;
    c[ImGuiCol_TextDisabled] = Palette::kTextMuted;
    c[ImGuiCol_WindowBg] = ImVec4(Palette::kWindowBg.x, Palette::kWindowBg.y, Palette::kWindowBg.z, alpha);
    c[ImGuiCol_ChildBg] = ImVec4(Palette::kCardBg.x, Palette::kCardBg.y, Palette::kCardBg.z, cardAlpha);
    c[ImGuiCol_PopupBg] = ImVec4(Palette::kCardBg.x, Palette::kCardBg.y, Palette::kCardBg.z, 0.99f);
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0.02f, 0.025f, 0.035f, 0.66f);
    c[ImGuiCol_Border] = Palette::kCardBorder;
    c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);

    c[ImGuiCol_FrameBg] = Palette::kControlBg;
    c[ImGuiCol_FrameBgHovered] = Palette::kControlHover;
    c[ImGuiCol_FrameBgActive] = Palette::kSelectedCardBg;

    c[ImGuiCol_Button] = Palette::kControlBg;
    c[ImGuiCol_ButtonHovered] = Palette::kControlHover;
    c[ImGuiCol_ButtonActive] = Palette::kSelectedCardBg;

    // Pure monochrome controls (zero stray crimson/neon on sliders/checkboxes/scrollbars)
    c[ImGuiCol_SliderGrab] = Palette::kTextSecondary;
    c[ImGuiCol_SliderGrabActive] = Palette::kTextPrimary;
    c[ImGuiCol_CheckMark] = Palette::kTextPrimary;

    c[ImGuiCol_Header] = Palette::kSelectedCardBg;
    c[ImGuiCol_HeaderHovered] = Palette::kControlHover;
    c[ImGuiCol_HeaderActive] = Palette::kSelectedCardBg;

    c[ImGuiCol_Separator] = Palette::kCardBorder;
    c[ImGuiCol_ScrollbarBg] = ImVec4(0.051f, 0.059f, 0.078f, 0.24f);
    c[ImGuiCol_ScrollbarGrab] = ImVec4(0.22f, 0.25f, 0.33f, 0.80f);
    c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.32f, 0.36f, 0.46f, 0.92f);
    c[ImGuiCol_ScrollbarGrabActive] = Palette::kTextSecondary;

    style.ScaleAllSizes(std::clamp(dpiScale, 0.75f, 3.0f));
    ImGui::GetStyle() = style;
}

void Theme::DrawBadge(
    const char* text,
    const ImVec4& fgColor,
    const ImVec4& bgColor,
    const ImVec4& borderColor,
    float dpiScale) {
    const ImVec2 textSz = ImGui::CalcTextSize(text);
    const float padX = 7.0f * dpiScale;
    const float padY = 2.0f * dpiScale;
    const ImVec2 pMin = ImGui::GetCursorScreenPos();
    const ImVec2 pMax(pMin.x + textSz.x + padX * 2.0f, pMin.y + textSz.y + padY * 2.0f);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pMin, pMax, ImGui::GetColorU32(bgColor), 5.0f * dpiScale);
    dl->AddRect(pMin, pMax, ImGui::GetColorU32(borderColor), 5.0f * dpiScale, 0, 1.0f);
    dl->AddText(ImVec2(pMin.x + padX, pMin.y + padY), ImGui::GetColorU32(fgColor), text);

    ImGui::Dummy(ImVec2(pMax.x - pMin.x, pMax.y - pMin.y));
}

void Theme::DrawCalloutBox(
    const char* title,
    std::string_view body,
    const ImVec4& accentColor,
    const ImVec4& bgTint,
    float dpiScale) {
    const float availW = ImGui::GetContentRegionAvail().x;
    const float padX = 10.0f * dpiScale;
    const float padY = 6.0f * dpiScale;
    const float stripeW = 2.0f * dpiScale;
    const float textW = std::max(40.0f, availW - padX * 2.0f - stripeW - 4.0f * dpiScale);

    const std::string bodyStr(body);
    const ImVec2 titleSz = ImGui::CalcTextSize(title);
    const ImVec2 bodySz = ImGui::CalcTextSize(bodyStr.c_str(), bodyStr.c_str() + bodyStr.size(), false, textW);
    const float totalH = padY * 2.0f + titleSz.y + 3.0f * dpiScale + bodySz.y;

    const ImVec2 pMin = ImGui::GetCursorScreenPos();
    const ImVec2 pMax(pMin.x + availW, pMin.y + totalH);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(pMin, pMax, ImGui::GetColorU32(bgTint), 6.0f * dpiScale);
    dl->AddRect(pMin, pMax, ImGui::GetColorU32(Palette::kCardBorder), 6.0f * dpiScale, 0, 1.0f);
    dl->AddRectFilled(
        pMin,
        ImVec2(pMin.x + stripeW, pMax.y),
        ImGui::GetColorU32(accentColor),
        6.0f * dpiScale,
        ImDrawFlags_RoundCornersLeft);

    const float tx = pMin.x + stripeW + padX;
    float ty = pMin.y + padY;
    dl->AddText(ImVec2(tx, ty), ImGui::GetColorU32(accentColor), title);
    ty += titleSz.y + 3.0f * dpiScale;
    dl->AddText(
        ImGui::GetFont(),
        ImGui::GetFontSize(),
        ImVec2(tx, ty),
        ImGui::GetColorU32(Palette::kTextPill),
        bodyStr.c_str(),
        bodyStr.c_str() + bodyStr.size(),
        textW);

    ImGui::Dummy(ImVec2(availW, totalH));
}

}  // namespace mcodex
