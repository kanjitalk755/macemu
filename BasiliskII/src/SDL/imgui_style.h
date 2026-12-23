/*
 *  imgui_style.h - Shared Dear ImGui theme palettes, geometry, and embedded font loader
 *
 *  Shared by both imgui_backend_sdl3.cpp and imgui_backend_sdl2.cpp.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

#ifndef IMGUI_STYLE_H
#define IMGUI_STYLE_H

#include "imgui_backend.h"
#ifdef MACEMU_UI_LOAD_EMBEDDED_FONT
#include "imgui_font_roboto.h"
#endif
#include "imgui.h"

namespace macemu_ui {

#ifdef MACEMU_UI_LOAD_EMBEDDED_FONT
inline void LoadEmbeddedFont(ImGuiIO &io)
{
	io.Fonts->Clear();
	ImFontConfig font_cfg;
	font_cfg.OversampleH = 2;
	font_cfg.OversampleV = 2;
	font_cfg.PixelSnapH = true;
	io.Fonts->AddFontFromMemoryCompressedTTF(
		RobotoMedium_compressed_data,
		RobotoMedium_compressed_size,
		15.0f,
		&font_cfg);
}
#endif

inline void ConfigureStyleGeometry(ImGuiStyle &style, float ui_scale)
{
	style.WindowPadding = ImVec2(14.0f, 12.0f);
	style.FramePadding = ImVec2(10.0f, 6.0f);
	style.CellPadding = ImVec2(8.0f, 5.0f);
	style.ItemSpacing = ImVec2(10.0f, 8.0f);
	style.ItemInnerSpacing = ImVec2(6.0f, 5.0f);
	style.IndentSpacing = 18.0f;
	style.ScrollbarSize = 12.0f;
	style.GrabMinSize = 10.0f;

	style.WindowRounding = 0.0f;
	style.ChildRounding = 6.0f;
	style.FrameRounding = 5.0f;
	style.PopupRounding = 6.0f;
	style.ScrollbarRounding = 6.0f;
	style.GrabRounding = 5.0f;
	style.TabRounding = 5.0f;

	style.WindowBorderSize = 0.0f;
	style.ChildBorderSize = 1.0f;
	style.PopupBorderSize = 1.0f;
	style.FrameBorderSize = 1.0f;

	if (ui_scale > 0.0f && ui_scale != 1.0f) {
		style.ScaleAllSizes(ui_scale);
	}
	style.FontScaleDpi = (ui_scale > 0.0f) ? ui_scale : 1.0f;
}

inline void ApplyDarkPalette(ImGuiStyle &style)
{
	ImGui::StyleColorsDark(&style);
	ImVec4 *c = style.Colors;

	c[ImGuiCol_Text]                 = ImVec4(0.93f, 0.94f, 0.96f, 1.00f);
	c[ImGuiCol_TextDisabled]         = ImVec4(0.52f, 0.55f, 0.60f, 1.00f);
	c[ImGuiCol_WindowBg]             = ImVec4(0.11f, 0.12f, 0.14f, 1.00f);
	c[ImGuiCol_ChildBg]              = ImVec4(0.14f, 0.15f, 0.18f, 1.00f);
	c[ImGuiCol_PopupBg]              = ImVec4(0.15f, 0.16f, 0.19f, 0.98f);
	c[ImGuiCol_Border]               = ImVec4(0.24f, 0.26f, 0.30f, 0.85f);
	c[ImGuiCol_BorderShadow]         = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);

	c[ImGuiCol_FrameBg]              = ImVec4(0.18f, 0.19f, 0.23f, 1.00f);
	c[ImGuiCol_FrameBgHovered]       = ImVec4(0.22f, 0.24f, 0.29f, 1.00f);
	c[ImGuiCol_FrameBgActive]        = ImVec4(0.25f, 0.28f, 0.34f, 1.00f);

	c[ImGuiCol_TitleBg]              = ImVec4(0.10f, 0.11f, 0.13f, 1.00f);
	c[ImGuiCol_TitleBgActive]        = ImVec4(0.12f, 0.13f, 0.16f, 1.00f);
	c[ImGuiCol_TitleBgCollapsed]     = ImVec4(0.10f, 0.11f, 0.13f, 0.75f);
	c[ImGuiCol_MenuBarBg]            = ImVec4(0.13f, 0.14f, 0.17f, 1.00f);

	c[ImGuiCol_ScrollbarBg]          = ImVec4(0.11f, 0.12f, 0.14f, 0.50f);
	c[ImGuiCol_ScrollbarGrab]        = ImVec4(0.30f, 0.33f, 0.39f, 1.00f);
	c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.38f, 0.42f, 0.49f, 1.00f);
	c[ImGuiCol_ScrollbarGrabActive]  = ImVec4(0.45f, 0.50f, 0.58f, 1.00f);

	c[ImGuiCol_CheckMark]            = ImVec4(0.31f, 0.62f, 1.00f, 1.00f);
	c[ImGuiCol_SliderGrab]           = ImVec4(0.26f, 0.56f, 0.94f, 1.00f);
	c[ImGuiCol_SliderGrabActive]     = ImVec4(0.36f, 0.66f, 1.00f, 1.00f);

	c[ImGuiCol_Button]               = ImVec4(0.21f, 0.23f, 0.28f, 1.00f);
	c[ImGuiCol_ButtonHovered]        = ImVec4(0.27f, 0.30f, 0.36f, 1.00f);
	c[ImGuiCol_ButtonActive]         = ImVec4(0.22f, 0.47f, 0.84f, 1.00f);

	c[ImGuiCol_Header]               = ImVec4(0.22f, 0.47f, 0.84f, 0.45f);
	c[ImGuiCol_HeaderHovered]        = ImVec4(0.26f, 0.54f, 0.92f, 0.65f);
	c[ImGuiCol_HeaderActive]         = ImVec4(0.26f, 0.54f, 0.92f, 0.85f);

	c[ImGuiCol_Separator]            = ImVec4(0.25f, 0.27f, 0.32f, 0.85f);
	c[ImGuiCol_SeparatorHovered]     = ImVec4(0.31f, 0.62f, 1.00f, 0.78f);
	c[ImGuiCol_SeparatorActive]      = ImVec4(0.31f, 0.62f, 1.00f, 1.00f);

	c[ImGuiCol_Tab]                  = ImVec4(0.16f, 0.17f, 0.21f, 1.00f);
	c[ImGuiCol_TabHovered]           = ImVec4(0.26f, 0.54f, 0.92f, 0.75f);
	c[ImGuiCol_TabSelected]          = ImVec4(0.22f, 0.47f, 0.84f, 1.00f);

	c[ImGuiCol_TableHeaderBg]        = ImVec4(0.17f, 0.18f, 0.22f, 1.00f);
	c[ImGuiCol_TableBorderStrong]    = ImVec4(0.25f, 0.27f, 0.32f, 1.00f);
	c[ImGuiCol_TableBorderLight]     = ImVec4(0.20f, 0.22f, 0.26f, 1.00f);
	c[ImGuiCol_TableRowBg]           = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
	c[ImGuiCol_TableRowBgAlt]        = ImVec4(1.00f, 1.00f, 1.00f, 0.03f);

	c[ImGuiCol_TextSelectedBg]       = ImVec4(0.26f, 0.54f, 0.92f, 0.35f);
	c[ImGuiCol_DragDropTarget]       = ImVec4(0.31f, 0.62f, 1.00f, 0.95f);
	c[ImGuiCol_ModalWindowDimBg]     = ImVec4(0.00f, 0.00f, 0.00f, 0.55f);
}

inline void ApplyLightPalette(ImGuiStyle &style)
{
	ImGui::StyleColorsLight(&style);
	ImVec4 *c = style.Colors;

	c[ImGuiCol_Text]                 = ImVec4(0.12f, 0.13f, 0.16f, 1.00f);
	c[ImGuiCol_TextDisabled]         = ImVec4(0.42f, 0.45f, 0.51f, 1.00f);
	c[ImGuiCol_WindowBg]             = ImVec4(0.95f, 0.96f, 0.97f, 1.00f);
	c[ImGuiCol_ChildBg]              = ImVec4(0.98f, 0.98f, 0.99f, 1.00f);
	c[ImGuiCol_PopupBg]              = ImVec4(1.00f, 1.00f, 1.00f, 0.98f);
	c[ImGuiCol_Border]               = ImVec4(0.80f, 0.82f, 0.86f, 0.90f);
	c[ImGuiCol_BorderShadow]         = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);

	c[ImGuiCol_FrameBg]              = ImVec4(1.00f, 1.00f, 1.00f, 1.00f);
	c[ImGuiCol_FrameBgHovered]       = ImVec4(0.92f, 0.95f, 0.99f, 1.00f);
	c[ImGuiCol_FrameBgActive]        = ImVec4(0.86f, 0.92f, 0.99f, 1.00f);

	c[ImGuiCol_TitleBg]              = ImVec4(0.91f, 0.92f, 0.94f, 1.00f);
	c[ImGuiCol_TitleBgActive]        = ImVec4(0.88f, 0.90f, 0.93f, 1.00f);
	c[ImGuiCol_TitleBgCollapsed]     = ImVec4(0.91f, 0.92f, 0.94f, 0.75f);
	c[ImGuiCol_MenuBarBg]            = ImVec4(0.93f, 0.94f, 0.96f, 1.00f);

	c[ImGuiCol_ScrollbarBg]          = ImVec4(0.94f, 0.95f, 0.96f, 0.60f);
	c[ImGuiCol_ScrollbarGrab]        = ImVec4(0.73f, 0.76f, 0.80f, 1.00f);
	c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.62f, 0.66f, 0.72f, 1.00f);
	c[ImGuiCol_ScrollbarGrabActive]  = ImVec4(0.50f, 0.55f, 0.62f, 1.00f);

	c[ImGuiCol_CheckMark]            = ImVec4(0.14f, 0.46f, 0.88f, 1.00f);
	c[ImGuiCol_SliderGrab]           = ImVec4(0.14f, 0.46f, 0.88f, 1.00f);
	c[ImGuiCol_SliderGrabActive]     = ImVec4(0.10f, 0.38f, 0.78f, 1.00f);

	c[ImGuiCol_Button]               = ImVec4(0.89f, 0.91f, 0.94f, 1.00f);
	c[ImGuiCol_ButtonHovered]        = ImVec4(0.83f, 0.86f, 0.91f, 1.00f);
	c[ImGuiCol_ButtonActive]         = ImVec4(0.76f, 0.82f, 0.91f, 1.00f);

	c[ImGuiCol_Header]               = ImVec4(0.14f, 0.46f, 0.88f, 0.20f);
	c[ImGuiCol_HeaderHovered]        = ImVec4(0.14f, 0.46f, 0.88f, 0.32f);
	c[ImGuiCol_HeaderActive]         = ImVec4(0.14f, 0.46f, 0.88f, 0.45f);

	c[ImGuiCol_Separator]            = ImVec4(0.82f, 0.84f, 0.88f, 1.00f);
	c[ImGuiCol_SeparatorHovered]     = ImVec4(0.14f, 0.46f, 0.88f, 0.78f);
	c[ImGuiCol_SeparatorActive]      = ImVec4(0.14f, 0.46f, 0.88f, 1.00f);

	c[ImGuiCol_Tab]                  = ImVec4(0.89f, 0.91f, 0.94f, 1.00f);
	c[ImGuiCol_TabHovered]           = ImVec4(0.20f, 0.52f, 0.92f, 0.85f);
	c[ImGuiCol_TabSelected]          = ImVec4(0.16f, 0.46f, 0.86f, 1.00f);

	c[ImGuiCol_TableHeaderBg]        = ImVec4(0.92f, 0.93f, 0.95f, 1.00f);
	c[ImGuiCol_TableBorderStrong]    = ImVec4(0.78f, 0.80f, 0.84f, 1.00f);
	c[ImGuiCol_TableBorderLight]     = ImVec4(0.86f, 0.88f, 0.91f, 1.00f);
	c[ImGuiCol_TableRowBg]           = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
	c[ImGuiCol_TableRowBgAlt]        = ImVec4(0.00f, 0.00f, 0.00f, 0.025f);

	c[ImGuiCol_TextSelectedBg]       = ImVec4(0.14f, 0.46f, 0.88f, 0.25f);
	c[ImGuiCol_DragDropTarget]       = ImVec4(0.14f, 0.46f, 0.88f, 0.95f);
	c[ImGuiCol_ModalWindowDimBg]     = ImVec4(0.10f, 0.12f, 0.15f, 0.38f);
}

struct SemanticColors {
	ImVec4 error;
	ImVec4 warning;
	ImVec4 success;
};

struct ArchBadgeColors {
	ImVec4 bg;
	ImVec4 fg;
	ImVec4 border;
};

inline bool IsCurrentStyleDark()
{
	const ImVec4 &bg = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
	return (bg.x + bg.y + bg.z) < 1.5f;
}

inline SemanticColors GetSemanticColors(bool is_dark = IsCurrentStyleDark())
{
	if (is_dark) {
		return {
			ImVec4(0.95f, 0.42f, 0.42f, 1.00f),
			ImVec4(0.95f, 0.72f, 0.25f, 1.00f),
			ImVec4(0.38f, 0.82f, 0.52f, 1.00f),
		};
	}
	return {
		ImVec4(0.76f, 0.15f, 0.15f, 1.00f),
		ImVec4(0.66f, 0.42f, 0.00f, 1.00f),
		ImVec4(0.11f, 0.52f, 0.24f, 1.00f),
	};
}

inline ArchBadgeColors GetArchBadgeColors(bool is_68k, bool is_dark = IsCurrentStyleDark())
{
	if (is_dark) {
		if (is_68k) {
			return {
				ImVec4(0.18f, 0.44f, 0.72f, 0.30f),
				ImVec4(0.45f, 0.76f, 1.00f, 1.00f),
				ImVec4(0.30f, 0.58f, 0.88f, 0.55f),
			};
		}
		return {
			ImVec4(0.54f, 0.28f, 0.72f, 0.30f),
			ImVec4(0.82f, 0.62f, 1.00f, 1.00f),
			ImVec4(0.64f, 0.40f, 0.84f, 0.55f),
		};
	}
	if (is_68k) {
		return {
			ImVec4(0.86f, 0.92f, 0.99f, 1.00f),
			ImVec4(0.10f, 0.35f, 0.72f, 1.00f),
			ImVec4(0.64f, 0.78f, 0.95f, 1.00f),
		};
	}
	return {
		ImVec4(0.93f, 0.88f, 0.98f, 1.00f),
		ImVec4(0.43f, 0.16f, 0.66f, 1.00f),
		ImVec4(0.78f, 0.66f, 0.91f, 1.00f),
	};
}

inline void ApplyPalette(ImGuiStyle &style, ImGuiTheme theme)
{
	if (theme == ImGuiTheme::Dark) {
		ApplyDarkPalette(style);
	} else {
		ApplyLightPalette(style);
	}
}

} // namespace macemu_ui

#endif // IMGUI_STYLE_H
