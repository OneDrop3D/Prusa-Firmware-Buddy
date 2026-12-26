/**
 * @file display_helper.h
 * @brief functions designed to be directly used in GUI
 */
#pragma once

#include <align.hpp>
#include <guitypes.hpp>
#include <Rect16.h>
#include <font_flags.hpp>
#include <raster_opfn.hpp>
#include <string_view_utf8.hpp>
#include <fonts.hpp>

/**
 * @brief Calculate text size without knowing the rectangle
 * @param string                    translated string
 * @param font                      used font
 * @param multiline                 how does it handle newline (singleline has '\n' as terminated character)
 * @return size of text rect
 */
size_ui16_t calculate_text_size(const string_view_utf8 &str, const Font font, is_multiline multiline);

/**
 * @brief Renders multiline / singleline text on the display
 * @param rc                Specified rectangle
 * @param reader            reader with translated text
 * @param font              Font
 * @param clr_bg            background color
 * @param clr_fg            font/foreground color
 * @param padding           Padding for the rectangle
 * @param flags             Text flags consist of alignment and multiline
 * @param fill_rect         Redraw text surrounding rectangles
 */
void render_text_align(Rect16 rc, StringReaderUtf8 &text, const Font font, Color clr_bg, Color clr_fg, padding_ui8_t padding = padding_ui8_t(), text_flags flags = text_flags(Align_t::Left()), bool fill_rect = true);

/**
 * @brief Renders multiline / singleline text on the display
 * @param rc                Specified rectangle
 * @param text              translated text
 * @param font              Font
 * @param clr_bg            background color
 * @param clr_fg            font/foreground color
 * @param padding           Padding for the rectangle
 * @param flags             Text flags consist of alignment and multiline
 * @param fill_rect         Redraw text surrounding rectangles
 */
void render_text_align(Rect16 rc, const string_view_utf8 &text, const Font font, Color clr_bg, Color clr_fg, padding_ui8_t padding = padding_ui8_t(), text_flags flags = text_flags(Align_t::Left()), bool fill_rect = true);

/// OneDrop3D: when set, render_text_align(string_view_utf8) lets it draw the text first (our font: prusa_text_od3d.cpp) or take
/// it (the values of the menu items: menu_od3d.cpp); false: not drawn, Prusa's font
inline bool (*render_text_hook)(Rect16 rc, const string_view_utf8 &text, Font font, Color clr_bg, Color clr_fg, padding_ui8_t padding, text_flags flags, bool fill_rect) = nullptr;

void render_icon_align(Rect16 rc, const img::Resource *res, Color clr_back, Align_t align, ropfn raster_flags = {});

void render_rect(Rect16 rc, Color clr); // to prevent direct access to display

// private only
void render_rounded_rect(Rect16 rc, Color bg_clr, Color fg_clr, uint8_t rad, uint8_t flag);
