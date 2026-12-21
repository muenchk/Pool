#pragma once

#ifdef EnableUI
#	include <string>
#	include "imgui.h"

namespace ClientN
{
	/// <summary>
	/// Look of the UI client: colour presets and fonts.
	/// </summary>
	namespace Theme
	{
		enum class Preset
		{
			Midnight,
			Graphite,
		};

		constexpr Preset kPresets[] = { Preset::Midnight, Preset::Graphite };
		const char* Name(Preset preset);
		const char* Description(Preset preset);

		/// <summary>
		/// Colours the UI code uses for its own drawing (the rest is set through ImGuiStyle).
		/// </summary>
		struct Palette
		{
			ImVec4 background;
			ImVec4 panel;
			ImVec4 panelRaised;
			ImVec4 border;
			ImVec4 text;
			ImVec4 textMuted;
			ImVec4 accent;
			ImVec4 good;
			ImVec4 warning;
			ImVec4 bad;
		};

		/// <summary>
		/// Fills ImGuiStyle for [preset]. [dpiScale] scales paddings and rounding. Call before a frame is started.
		/// </summary>
		void Apply(Preset preset, float dpiScale);
		const Palette& Colors();
		Preset Current();

		/// <summary>
		/// Loads the fonts (system fonts, falls back to ImGui's built in font). Call once, before the first frame.
		/// </summary>
		void LoadFonts();
		/// <summary>
		/// Fonts for headings and for numbers / identifiers; null if no system font could be loaded (then the default font is used).
		/// </summary>
		ImFont* HeadingFont();
		ImFont* MonoFont();
		constexpr float kBodySize = 17.0f;
		constexpr float kHeadingSize = 26.0f;
		constexpr float kSubheadingSize = 20.0f;
		constexpr float kMonoSize = 16.0f;

		/// <summary>
		/// The preset chosen last time (stored next to the client's keys), Midnight by default.
		/// </summary>
		Preset LoadChoice();
		void SaveChoice(Preset preset);
	}
}
#endif
