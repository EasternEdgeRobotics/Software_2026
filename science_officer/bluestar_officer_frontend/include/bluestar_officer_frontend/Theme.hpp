#pragma once

// Visual theme for the officer GUI.
//
// Everything worth tweaking lives in the block at the top of src/Theme.cpp --
// colours, spacing, rounding and the UI font size are all in one place there.
// Call this once after ImGui::CreateContext(), instead of StyleColorsDark().
void applyBlueStarTheme();

#if defined(BLUESTAR_THEME_EDITOR)

// Live colour editor, compiled in via -DBLUESTAR_THEME_EDITOR=ON (the default)
// and toggled at runtime with F10. Call once per frame between NewFrame() and
// Render().
//
// Style colours are read by ImGui every frame, so edits apply instantly -- no
// restart needed. Fonts are the exception: they bake into a texture atlas at
// load, so kFontSizePx still needs a rebuild.
//
// "Copy values to clipboard" emits the constexpr block to paste back into
// src/Theme.cpp, which is the only way to make changes persist.
void drawThemeEditor(bool* open);

#endif