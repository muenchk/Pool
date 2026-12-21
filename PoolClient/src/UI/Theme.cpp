#include "UI/Theme.h"

#ifdef EnableUI
#	include <filesystem>
#	include <fstream>

#	include "Settings.h"

namespace ClientN::Theme
{
	namespace
	{
		ImFont* g_heading = nullptr;
		ImFont* g_mono = nullptr;
		Preset g_current = Preset::Midnight;
		Palette g_palette;

		ImVec4 Rgb(int r, int g, int b, float a = 1.0f)
		{
			return ImVec4(r / 255.0f, g / 255.0f, b / 255.0f, a);
		}
		ImVec4 Alpha(ImVec4 c, float a)
		{
			c.w = a;
			return c;
		}
		ImVec4 Mix(ImVec4 a, ImVec4 b, float t)
		{
			return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t);
		}

		Palette MakePalette(Preset preset)
		{
			Palette p;
			switch (preset) {
			case Preset::Graphite:
				// neutral charcoal, a single warm amber accent
				p.background = Rgb(24, 25, 27);
				p.panel = Rgb(33, 34, 37);
				p.panelRaised = Rgb(44, 46, 50);
				p.border = Rgb(62, 64, 69);
				p.text = Rgb(228, 229, 231);
				p.textMuted = Rgb(144, 147, 153);
				p.accent = Rgb(232, 154, 62);
				p.good = Rgb(120, 190, 130);
				p.warning = Rgb(235, 190, 80);
				p.bad = Rgb(226, 98, 92);
				break;
			case Preset::Midnight:
			default:
				// deep blue-black, cool electric blue accent
				p.background = Rgb(10, 14, 26);
				p.panel = Rgb(17, 23, 40);
				p.panelRaised = Rgb(26, 34, 58);
				p.border = Rgb(42, 54, 90);
				p.text = Rgb(224, 230, 245);
				p.textMuted = Rgb(128, 141, 176);
				p.accent = Rgb(92, 138, 255);
				p.good = Rgb(86, 204, 160);
				p.warning = Rgb(244, 196, 88);
				p.bad = Rgb(240, 98, 110);
				break;
			}
			return p;
		}

		std::filesystem::path ChoiceFile()
		{
			return Settings().GetCertificatePath() / "ui_theme.txt";
		}

		// first existing file wins
		std::string FindFont(std::initializer_list<const char*> candidates)
		{
			std::error_code ec;
			for (const char* c : candidates)
				if (std::filesystem::exists(c, ec))
					return c;
			return {};
		}
	}

	const char* Name(Preset preset)
	{
		return preset == Preset::Graphite ? "Graphite" : "Midnight";
	}

	const char* Description(Preset preset)
	{
		return preset == Preset::Graphite ? "Charcoal greys with a warm amber accent" : "Deep blue-black with an electric blue accent";
	}

	const Palette& Colors()
	{
		return g_palette;
	}

	Preset Current()
	{
		return g_current;
	}

	void Apply(Preset preset, float dpiScale)
	{
		g_current = preset;
		g_palette = MakePalette(preset);
		const Palette& p = g_palette;

		// a fresh style each time: ScaleAllSizes must not accumulate
		ImGuiStyle style;
		style.WindowPadding = ImVec2(16, 14);
		style.FramePadding = ImVec2(12, 7);
		style.CellPadding = ImVec2(10, 7);
		style.ItemSpacing = ImVec2(12, 9);
		style.ItemInnerSpacing = ImVec2(8, 6);
		style.IndentSpacing = 22;
		style.ScrollbarSize = 13;
		style.GrabMinSize = 12;

		style.WindowBorderSize = 1;
		style.ChildBorderSize = 1;
		style.PopupBorderSize = 1;
		style.FrameBorderSize = 0;
		style.TabBorderSize = 0;

		style.WindowRounding = 10;
		style.ChildRounding = 10;
		style.FrameRounding = 7;
		style.PopupRounding = 8;
		style.ScrollbarRounding = 10;
		style.GrabRounding = 6;
		style.TabRounding = 7;

		style.WindowTitleAlign = ImVec2(0.5f, 0.5f);
		style.SeparatorTextBorderSize = 1;
		style.SeparatorTextAlign = ImVec2(0.0f, 0.5f);
		style.SeparatorTextPadding = ImVec2(0, 4);
		style.SelectableTextAlign = ImVec2(0.0f, 0.5f);

		ImVec4* c = style.Colors;
		const ImVec4 accentSoft = Alpha(p.accent, 0.22f);
		c[ImGuiCol_Text] = p.text;
		c[ImGuiCol_TextDisabled] = p.textMuted;
		c[ImGuiCol_WindowBg] = p.background;
		c[ImGuiCol_ChildBg] = p.panel;
		c[ImGuiCol_PopupBg] = p.panel;
		c[ImGuiCol_Border] = Alpha(p.border, 0.8f);
		c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
		c[ImGuiCol_FrameBg] = p.panelRaised;
		c[ImGuiCol_FrameBgHovered] = Mix(p.panelRaised, p.accent, 0.14f);
		c[ImGuiCol_FrameBgActive] = Mix(p.panelRaised, p.accent, 0.24f);
		c[ImGuiCol_TitleBg] = p.background;
		c[ImGuiCol_TitleBgActive] = p.panel;
		c[ImGuiCol_TitleBgCollapsed] = p.background;
		c[ImGuiCol_MenuBarBg] = p.panel;
		c[ImGuiCol_ScrollbarBg] = Alpha(p.background, 0.0f);
		c[ImGuiCol_ScrollbarGrab] = p.border;
		c[ImGuiCol_ScrollbarGrabHovered] = Mix(p.border, p.accent, 0.4f);
		c[ImGuiCol_ScrollbarGrabActive] = p.accent;
		c[ImGuiCol_CheckMark] = p.accent;
		c[ImGuiCol_SliderGrab] = p.accent;
		c[ImGuiCol_SliderGrabActive] = Mix(p.accent, p.text, 0.3f);
		c[ImGuiCol_Button] = Mix(p.panelRaised, p.accent, 0.10f);
		c[ImGuiCol_ButtonHovered] = Mix(p.panelRaised, p.accent, 0.38f);
		c[ImGuiCol_ButtonActive] = Mix(p.panelRaised, p.accent, 0.60f);
		c[ImGuiCol_Header] = accentSoft;
		c[ImGuiCol_HeaderHovered] = Alpha(p.accent, 0.34f);
		c[ImGuiCol_HeaderActive] = Alpha(p.accent, 0.50f);
		c[ImGuiCol_Separator] = Alpha(p.border, 0.7f);
		c[ImGuiCol_SeparatorHovered] = Alpha(p.accent, 0.7f);
		c[ImGuiCol_SeparatorActive] = p.accent;
		c[ImGuiCol_ResizeGrip] = Alpha(p.border, 0.5f);
		c[ImGuiCol_ResizeGripHovered] = Alpha(p.accent, 0.6f);
		c[ImGuiCol_ResizeGripActive] = p.accent;
		c[ImGuiCol_Tab] = p.panel;
		c[ImGuiCol_TabHovered] = Alpha(p.accent, 0.5f);
		c[ImGuiCol_TabSelected] = Mix(p.panel, p.accent, 0.35f);
		c[ImGuiCol_TableHeaderBg] = p.panelRaised;
		c[ImGuiCol_TableBorderStrong] = p.border;
		c[ImGuiCol_TableBorderLight] = Alpha(p.border, 0.5f);
		c[ImGuiCol_TableRowBg] = ImVec4(0, 0, 0, 0);
		c[ImGuiCol_TableRowBgAlt] = Alpha(p.panelRaised, 0.35f);
		c[ImGuiCol_TextSelectedBg] = Alpha(p.accent, 0.35f);
		c[ImGuiCol_PlotLines] = p.accent;
		c[ImGuiCol_PlotHistogram] = p.accent;
		c[ImGuiCol_NavCursor] = p.accent;
		c[ImGuiCol_ModalWindowDimBg] = Alpha(p.background, 0.62f);

		style.ScaleAllSizes(dpiScale);
		style.FontScaleDpi = dpiScale;
		ImGui::GetStyle() = style;
	}

	void LoadFonts()
	{
		ImGuiIO& io = ImGui::GetIO();
		// Windows ships Segoe UI and Consolas; the Linux lists cover the common distributions.
		const std::string body = FindFont({
			"C:/Windows/Fonts/segoeui.ttf",
			"/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
			"/usr/share/fonts/noto/NotoSans-Regular.ttf",
			"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
			"/usr/share/fonts/TTF/DejaVuSans.ttf",
			"/Library/Fonts/Arial.ttf",
		});
		const std::string heading = FindFont({
			"C:/Windows/Fonts/segoeuisb.ttf",
			"C:/Windows/Fonts/seguisb.ttf",
			"C:/Windows/Fonts/segoeuib.ttf",
			"/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf",
			"/usr/share/fonts/noto/NotoSans-Bold.ttf",
			"/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
			"/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
		});
		const std::string mono = FindFont({
			"C:/Windows/Fonts/consola.ttf",
			"/usr/share/fonts/truetype/noto/NotoSansMono-Regular.ttf",
			"/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
			"/usr/share/fonts/TTF/DejaVuSansMono.ttf",
		});

		if (!body.empty())
			io.Fonts->AddFontFromFileTTF(body.c_str(), kBodySize);
		else
			io.Fonts->AddFontDefault();  // stays the default font

		g_heading = heading.empty() ? nullptr : io.Fonts->AddFontFromFileTTF(heading.c_str(), kHeadingSize);
		g_mono = mono.empty() ? nullptr : io.Fonts->AddFontFromFileTTF(mono.c_str(), kMonoSize);
	}

	ImFont* HeadingFont()
	{
		return g_heading;
	}

	ImFont* MonoFont()
	{
		return g_mono;
	}

	Preset LoadChoice()
	{
		std::ifstream in(ChoiceFile());
		std::string name;
		if (in && std::getline(in, name)) {
			while (!name.empty() && (name.back() == '\r' || name.back() == ' '))
				name.pop_back();
			for (Preset p : kPresets)
				if (name == Name(p))
					return p;
		}
		return Preset::Midnight;
	}

	void SaveChoice(Preset preset)
	{
		std::error_code ec;
		const auto file = ChoiceFile();
		std::filesystem::create_directories(file.parent_path(), ec);
		std::ofstream out(file, std::ios::trunc);
		if (out)
			out << Name(preset) << "\n";
	}
}
#endif
