#include "Theme.hpp"

#include "imgui.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <string>

// ---------------------------------------------------------------------------
// TWEAK ME
//
// Everything below this block is just plumbing that maps these values onto
// ImGui's ~55 individual style colours. Change numbers here, rebuild, look.
//
// Or use the live editor (drawThemeEditor) to fiddle at runtime and paste the
// results back into this block.
// ---------------------------------------------------------------------------
namespace theme {

// Colours are 0xRRGGBB. Alpha is separate where it matters.
constexpr unsigned kBgWindow    = 0x14161B; // outermost background
constexpr unsigned kBgPanel     = 0x1B1E25; // child windows, popups, menus
constexpr unsigned kBgFrame     = 0x232732; // inputs, buttons, sliders at rest
constexpr unsigned kBgFrameHot  = 0x021FB3; // ...hovered
constexpr unsigned kBgFrameOn   = 0x4256C9; // ...held or active
constexpr unsigned kBorder      = 0x2A2F3A;

constexpr unsigned kText        = 0xE6E9EF;
constexpr unsigned kTextDim     = 0x98A1B0; // disabled text, hints

constexpr unsigned kAccent      = 0x021FB3; // selection, checks, active tab
constexpr unsigned kAccentHot   = 0x021FB3;
constexpr unsigned kAccentDim   = 0x4256C9;

constexpr unsigned kWarning     = 0xE5A54B;
constexpr unsigned kDanger      = 0xE05C5C;

// Type. Set to 0 to keep ImGui's built-in ProggyClean and see the difference.
// Note: fonts bake into a texture atlas at load, so unlike colours this is
// NOT live-editable -- changing it needs a rebuild.
constexpr float kFontSizePx     = 16.0f;

// Spacing. ImGui's defaults are much tighter than a normal desktop app --
// most of the "designed" feeling comes from these three, not the colours.
constexpr ImVec2 kWindowPadding = ImVec2(16.0f, 14.0f);
constexpr ImVec2 kFramePadding  = ImVec2(12.0f,  7.0f);
constexpr ImVec2 kItemSpacing   = ImVec2(10.0f,  8.0f);
constexpr ImVec2 kInnerSpacing  = ImVec2( 8.0f,  6.0f);

// Rounding. 0 everywhere is the stock ImGui look.
constexpr float kRoundFrame     = 6.0f;
constexpr float kRoundWindow    = 8.0f;
constexpr float kRoundChild     = 8.0f;
constexpr float kRoundPopup     = 8.0f;
constexpr float kRoundGrab      = 6.0f;
constexpr float kRoundScrollbar = 8.0f;
constexpr float kRoundTab       = 6.0f;

// Borders. ImGui draws 1px lines around nearly everything by default;
// modern UI separates with background tone instead. 0 disables.
constexpr float kBorderWindow   = 0.0f;
constexpr float kBorderFrame    = 0.0f;
constexpr float kBorderChild    = 1.0f;
constexpr float kBorderPopup    = 1.0f;

constexpr float kScrollbarSize  = 12.0f;
constexpr float kGrabMinSize    = 12.0f;

} // namespace theme
// ---------------------------------------------------------------------------
// End of tweakables.
// ---------------------------------------------------------------------------

namespace {

ImVec4 rgb(unsigned hex, float alpha = 1.0f) {
    return ImVec4(
        static_cast<float>((hex >> 16) & 0xFF) / 255.0f,
        static_cast<float>((hex >>  8) & 0xFF) / 255.0f,
        static_cast<float>((hex      ) & 0xFF) / 255.0f,
        alpha);
}

ImVec4 withAlpha(ImVec4 colour, float alpha) {
    colour.w = alpha;
    return colour;
}

#if defined(BLUESTAR_THEME_EDITOR)
unsigned toHex(const ImVec4& colour) {
    auto channel = [](float v) {
        return static_cast<unsigned>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f);
    };

    return (channel(colour.x) << 16) | (channel(colour.y) << 8) | channel(colour.z);
}
#endif

// Runtime mirror of the palette above. ImGui reads style.Colors[] every frame,
// so mutating this and re-applying takes effect on the next frame -- that is
// what makes the live editor possible.
struct LiveColours {
    ImVec4 bgWindow;
    ImVec4 bgPanel;
    ImVec4 bgFrame;
    ImVec4 bgFrameHot;
    ImVec4 bgFrameOn;
    ImVec4 border;
    ImVec4 text;
    ImVec4 textDim;
    ImVec4 accent;
    ImVec4 accentHot;
    ImVec4 accentDim;
    ImVec4 warning;
    ImVec4 danger;
};

LiveColours g_colours;

void seedFromConstants() {
    using namespace theme;

    g_colours.bgWindow   = rgb(kBgWindow);
    g_colours.bgPanel    = rgb(kBgPanel);
    g_colours.bgFrame    = rgb(kBgFrame);
    g_colours.bgFrameHot = rgb(kBgFrameHot);
    g_colours.bgFrameOn  = rgb(kBgFrameOn);
    g_colours.border     = rgb(kBorder);
    g_colours.text       = rgb(kText);
    g_colours.textDim    = rgb(kTextDim);
    g_colours.accent     = rgb(kAccent);
    g_colours.accentHot  = rgb(kAccentHot);
    g_colours.accentDim  = rgb(kAccentDim);
    g_colours.warning    = rgb(kWarning);
    g_colours.danger     = rgb(kDanger);
}

void applyColours(const LiveColours& t) {
    ImVec4* c = ImGui::GetStyle().Colors;

    c[ImGuiCol_Text]                  = t.text;
    c[ImGuiCol_TextDisabled]          = t.textDim;

    c[ImGuiCol_WindowBg]              = t.bgWindow;
    c[ImGuiCol_ChildBg]               = t.bgPanel;
    c[ImGuiCol_PopupBg]               = t.bgPanel;
    c[ImGuiCol_MenuBarBg]             = t.bgPanel;

    c[ImGuiCol_Border]                = t.border;
    c[ImGuiCol_BorderShadow]          = rgb(0x000000, 0.0f);

    c[ImGuiCol_FrameBg]               = t.bgFrame;
    c[ImGuiCol_FrameBgHovered]        = t.bgFrameHot;
    c[ImGuiCol_FrameBgActive]         = t.bgFrameOn;

    c[ImGuiCol_TitleBg]               = t.bgPanel;
    c[ImGuiCol_TitleBgActive]         = t.bgPanel;
    c[ImGuiCol_TitleBgCollapsed]      = withAlpha(t.bgPanel, 0.75f);

    c[ImGuiCol_ScrollbarBg]           = withAlpha(t.bgWindow, 0.0f);
    c[ImGuiCol_ScrollbarGrab]         = t.bgFrameHot;
    c[ImGuiCol_ScrollbarGrabHovered]  = t.bgFrameOn;
    c[ImGuiCol_ScrollbarGrabActive]   = t.accentDim;

    c[ImGuiCol_CheckMark]             = t.accent;
    c[ImGuiCol_SliderGrab]            = t.accentDim;
    c[ImGuiCol_SliderGrabActive]      = t.accent;

    c[ImGuiCol_Button]                = t.bgFrame;
    c[ImGuiCol_ButtonHovered]         = t.bgFrameHot;
    c[ImGuiCol_ButtonActive]          = t.bgFrameOn;

    c[ImGuiCol_Header]                = withAlpha(t.accentDim, 0.35f);
    c[ImGuiCol_HeaderHovered]         = withAlpha(t.accentDim, 0.55f);
    c[ImGuiCol_HeaderActive]          = withAlpha(t.accentDim, 0.75f);

    c[ImGuiCol_Separator]             = t.border;
    c[ImGuiCol_SeparatorHovered]      = t.accentDim;
    c[ImGuiCol_SeparatorActive]       = t.accent;

    c[ImGuiCol_ResizeGrip]            = withAlpha(t.bgFrameHot, 0.6f);
    c[ImGuiCol_ResizeGripHovered]     = t.accentDim;
    c[ImGuiCol_ResizeGripActive]      = t.accent;

    c[ImGuiCol_Tab]                   = t.bgPanel;
    c[ImGuiCol_TabHovered]            = t.bgFrameHot;
    c[ImGuiCol_TabSelected]           = t.bgFrameOn;
    c[ImGuiCol_TabSelectedOverline]   = t.accent;
    c[ImGuiCol_TabDimmed]             = t.bgPanel;
    c[ImGuiCol_TabDimmedSelected]     = t.bgFrame;

    c[ImGuiCol_PlotLines]             = t.accent;
    c[ImGuiCol_PlotLinesHovered]      = t.accentHot;
    c[ImGuiCol_PlotHistogram]         = t.warning;
    c[ImGuiCol_PlotHistogramHovered]  = t.danger;

    c[ImGuiCol_TableHeaderBg]         = t.bgFrame;
    c[ImGuiCol_TableBorderStrong]     = t.border;
    c[ImGuiCol_TableBorderLight]      = withAlpha(t.border, 0.5f);
    c[ImGuiCol_TableRowBg]            = rgb(0x000000, 0.0f);
    c[ImGuiCol_TableRowBgAlt]         = rgb(0xFFFFFF, 0.02f);

    c[ImGuiCol_TextSelectedBg]        = withAlpha(t.accent, 0.35f);
    c[ImGuiCol_DragDropTarget]        = t.accent;
    c[ImGuiCol_NavCursor]             = t.accent;
    c[ImGuiCol_NavWindowingHighlight] = withAlpha(t.accent, 0.7f);
    c[ImGuiCol_NavWindowingDimBg]     = rgb(0x000000, 0.5f);
    c[ImGuiCol_ModalWindowDimBg]      = rgb(0x000000, 0.6f);
}

void applyMetrics() {
    using namespace theme;

    ImGuiStyle& s = ImGui::GetStyle();

    s.WindowPadding     = kWindowPadding;
    s.FramePadding      = kFramePadding;
    s.ItemSpacing       = kItemSpacing;
    s.ItemInnerSpacing  = kInnerSpacing;
    s.CellPadding       = kInnerSpacing;

    s.WindowRounding    = kRoundWindow;
    s.ChildRounding     = kRoundChild;
    s.FrameRounding     = kRoundFrame;
    s.PopupRounding     = kRoundPopup;
    s.GrabRounding      = kRoundGrab;
    s.ScrollbarRounding = kRoundScrollbar;
    s.TabRounding       = kRoundTab;

    s.WindowBorderSize  = kBorderWindow;
    s.FrameBorderSize   = kBorderFrame;
    s.ChildBorderSize   = kBorderChild;
    s.PopupBorderSize   = kBorderPopup;

    s.ScrollbarSize     = kScrollbarSize;
    s.GrabMinSize       = kGrabMinSize;

    s.WindowTitleAlign  = ImVec2(0.0f, 0.5f);
}

// Load a reasonable UI font from the system. ImGui's built-in ProggyClean is
// a 13px bitmap-style face designed for debug overlays, and it is by far the
// strongest visual signal that something is "an ImGui app". Falls back to the
// default silently if nothing here is present.
void loadUiFont() {
    if (theme::kFontSizePx <= 0.0f) {
        return;
    }

    const char* candidates[] = {
#if defined(__APPLE__)
        "/System/Library/Fonts/SFNS.ttf",
        "/System/Library/Fonts/SFNSDisplay.ttf",
        "/System/Library/Fonts/Supplemental/Arial.ttf",
#elif defined(_WIN32)
        "C:\\Windows\\Fonts\\segoeui.ttf",
        "C:\\Windows\\Fonts\\arial.ttf",
#else
        "/usr/share/fonts/truetype/inter/Inter-Regular.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
        "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
#endif
    };

    for (const char* path : candidates) {
        if (!std::filesystem::exists(path)) {
            continue;
        }

        if (ImGui::GetIO().Fonts->AddFontFromFileTTF(path, theme::kFontSizePx)) {
            return;
        }
    }

    std::cerr << "Theme: no system UI font found, using ImGui default"
              << std::endl;
}

#if defined(BLUESTAR_THEME_EDITOR)

// One row of the live editor.
void colourRow(const char* label, const char* comment, ImVec4& target) {
    ImGui::ColorEdit3(
        label,
        &target.x,
        ImGuiColorEditFlags_DisplayHex | ImGuiColorEditFlags_NoAlpha);

    if (comment && ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", comment);
    }
}

std::string exportConstants() {
    struct Row { const char* name; const ImVec4* colour; };

    const Row rows[] = {
        { "kBgWindow   ", &g_colours.bgWindow   },
        { "kBgPanel    ", &g_colours.bgPanel    },
        { "kBgFrame    ", &g_colours.bgFrame    },
        { "kBgFrameHot ", &g_colours.bgFrameHot },
        { "kBgFrameOn  ", &g_colours.bgFrameOn  },
        { "kBorder     ", &g_colours.border     },
        { "kText       ", &g_colours.text       },
        { "kTextDim    ", &g_colours.textDim    },
        { "kAccent     ", &g_colours.accent     },
        { "kAccentHot  ", &g_colours.accentHot  },
        { "kAccentDim  ", &g_colours.accentDim  },
        { "kWarning    ", &g_colours.warning    },
        { "kDanger     ", &g_colours.danger     },
    };

    std::string out;
    char line[128];

    for (const Row& row : rows) {
        std::snprintf(
            line,
            sizeof(line),
            "constexpr unsigned %s = 0x%06X;\n",
            row.name,
            toHex(*row.colour));

        out += line;
    }

    return out;
}

#endif // BLUESTAR_THEME_EDITOR

} // namespace

void applyBlueStarTheme() {
    loadUiFont();
    seedFromConstants();
    applyMetrics();
    applyColours(g_colours);
}

#if defined(BLUESTAR_THEME_EDITOR)

void drawThemeEditor(bool* open) {
    if (open && !*open) {
        return;
    }

    ImGui::SetNextWindowSize(ImVec2(340.0f, 0.0f), ImGuiCond_FirstUseEver);

    if (!ImGui::Begin("Theme", open)) {
        ImGui::End();
        return;
    }

    ImGui::TextDisabled("Edits apply instantly. Paste back to persist.");
    ImGui::Spacing();

    colourRow("Window bg",   "Outermost background",            g_colours.bgWindow);
    colourRow("Panel bg",    "Child windows, popups, menus",    g_colours.bgPanel);
    colourRow("Frame",       "Inputs and buttons at rest",      g_colours.bgFrame);
    colourRow("Frame hover", "Inputs and buttons hovered",      g_colours.bgFrameHot);
    colourRow("Frame active","Inputs and buttons held",         g_colours.bgFrameOn);
    colourRow("Border",      "Separators, child window edges",  g_colours.border);

    ImGui::Spacing();

    colourRow("Text",        "Primary text",                    g_colours.text);
    colourRow("Text dim",    "Disabled text and hints",         g_colours.textDim);

    ImGui::Spacing();

    colourRow("Accent",      "Checks, selection, active tab",   g_colours.accent);
    colourRow("Accent hot",  "Accent, hovered",                 g_colours.accentHot);
    colourRow("Accent dim",  "Accent, recessed (headers)",      g_colours.accentDim);

    ImGui::Spacing();

    colourRow("Warning",     "Currently only plot histograms",  g_colours.warning);
    colourRow("Danger",      "Currently only plot histograms",  g_colours.danger);

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    if (ImGui::Button("Copy values to clipboard")) {
        ImGui::SetClipboardText(exportConstants().c_str());
    }

    ImGui::SameLine();

    if (ImGui::Button("Reset")) {
        seedFromConstants();
    }

    ImGui::Spacing();
    ImGui::TextDisabled("Paste into the TWEAK ME block in src/Theme.cpp.");

    // Cheap enough to just re-apply every frame rather than track dirtiness.
    applyColours(g_colours);

    ImGui::End();
}

#endif // BLUESTAR_THEME_EDITOR