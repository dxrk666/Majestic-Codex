#pragma once

#include <imgui.h>

#include <string_view>

namespace mcodex {

// Final "Obsidian Monochrome + Muted Crimson" visual palette (Raycast / Linear grade)
namespace Palette {
// Base surfaces
inline constexpr ImVec4 kWindowBg         = ImVec4(0.051f, 0.059f, 0.078f, 1.00f);  // #0D0F14
inline constexpr ImVec4 kWindowOuterRim   = ImVec4(1.000f, 1.000f, 1.000f, 0.10f);  // rgba(255,255,255,0.10)
inline constexpr ImVec4 kCardBg           = ImVec4(0.078f, 0.090f, 0.122f, 1.00f);  // #14171F
inline constexpr ImVec4 kCardBorder       = ImVec4(1.000f, 1.000f, 1.000f, 0.07f);  // rgba(255,255,255,0.07)
inline constexpr ImVec4 kControlBg        = ImVec4(0.106f, 0.122f, 0.165f, 1.00f);  // #1B1F2A
inline constexpr ImVec4 kControlHover     = ImVec4(0.141f, 0.161f, 0.220f, 1.00f);  // #242938
inline constexpr ImVec4 kControlBorder    = ImVec4(1.000f, 1.000f, 1.000f, 0.08f);  // rgba(255,255,255,0.08)
inline constexpr ImVec4 kPillBg           = ImVec4(0.110f, 0.125f, 0.169f, 1.00f);  // #1C202B
inline constexpr ImVec4 kPillBorder       = ImVec4(1.000f, 1.000f, 1.000f, 0.08f);  // rgba(255,255,255,0.08)

// Elevated neutral selection (left article card — zero color bleed)
inline constexpr ImVec4 kSelectedCardBg   = ImVec4(0.114f, 0.129f, 0.176f, 1.00f);  // #1D212D
inline constexpr ImVec4 kSelectedCardRim  = ImVec4(1.000f, 1.000f, 1.000f, 0.32f);  // rgba(255,255,255,0.32)

// High-contrast light active pill (code tabs & jurisdiction filter)
inline constexpr ImVec4 kActivePillBg     = ImVec4(0.925f, 0.933f, 0.949f, 1.00f);  // #ECEEF2
inline constexpr ImVec4 kActivePillHover  = ImVec4(1.000f, 1.000f, 1.000f, 1.00f);  // #FFFFFF
inline constexpr ImVec4 kActivePillText   = ImVec4(0.051f, 0.059f, 0.078f, 1.00f);  // #0D0F14

// Typography
inline constexpr ImVec4 kPureWhite        = ImVec4(1.000f, 1.000f, 1.000f, 1.00f);  // #FFFFFF
inline constexpr ImVec4 kTextPrimary      = ImVec4(0.925f, 0.933f, 0.949f, 1.00f);  // #ECEEF2
inline constexpr ImVec4 kTextPill         = ImVec4(0.827f, 0.847f, 0.886f, 1.00f);  // #D3D8E2
inline constexpr ImVec4 kTextSecondary    = ImVec4(0.553f, 0.584f, 0.647f, 1.00f);  // #8D95A5
inline constexpr ImVec4 kTextMuted        = ImVec4(0.369f, 0.400f, 0.463f, 1.00f);  // #5E6676

// Muted Crimson accent — STRICTLY ONLY for:
//   1) "+ В калькулятор" primary button
//   2) 4-5★ wanted stars
//   3) Critical badges "Судимость" & "Без залога"
inline constexpr ImVec4 kAccent           = ImVec4(0.761f, 0.255f, 0.333f, 1.00f);  // #C24155
inline constexpr ImVec4 kAccentHover      = ImVec4(0.820f, 0.310f, 0.388f, 1.00f);  // #D14F63
inline constexpr ImVec4 kCriticalBg       = ImVec4(0.180f, 0.098f, 0.122f, 1.00f);  // #2E191F
inline constexpr ImVec4 kCriticalText     = ImVec4(0.937f, 0.651f, 0.698f, 1.00f);  // #EFA6B2
inline constexpr ImVec4 kCriticalRim      = ImVec4(0.761f, 0.255f, 0.333f, 0.34f);

// Stars 1-3★ (no criminal record) — muted warm gold
inline constexpr ImVec4 kStarWarm         = ImVec4(0.722f, 0.608f, 0.369f, 1.00f);  // #B89B5E

// Muted Sage — STRICTLY ONLY for DB status dot & copy toast
inline constexpr ImVec4 kSuccess          = ImVec4(0.302f, 0.620f, 0.478f, 1.00f);  // #4D9E7A
inline constexpr ImVec4 kSuccessSoft      = ImVec4(0.302f, 0.620f, 0.478f, 0.14f);

// Muted Amber — STRICTLY ONLY for active timer with < 30s remaining
inline constexpr ImVec4 kTimerUrgent      = ImVec4(0.812f, 0.627f, 0.322f, 1.00f);  // #CFA052

// Calm monochrome callout surface
inline constexpr ImVec4 kCalloutBg        = ImVec4(0.094f, 0.106f, 0.141f, 1.00f);  // #181B24
}  // namespace Palette

class Theme {
public:
    static void Apply(float dpiScale, float bgAlpha);
    static float CardAlphaFor(float bgAlpha);

    // Compact rounded pill badge with thin border
    static void DrawBadge(
        const char* text,
        const ImVec4& fgColor,
        const ImVec4& bgColor,
        const ImVec4& borderColor,
        float dpiScale);

    // Quiet matte callout box with thin 2px left accent stripe (Примечание / Исключение)
    static void DrawCalloutBox(
        const char* title,
        std::string_view body,
        const ImVec4& accentColor,
        const ImVec4& bgTint,
        float dpiScale);
};

}  // namespace mcodex
