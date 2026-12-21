#include "UI/Widgets.h"

#ifdef EnableUI
#	include "UI/Theme.h"

namespace ClientN
{
	namespace Widgets
	{
		void WithFont(ImFont* font, float size, const std::function<void()>& draw)
		{
			if (font)
				ImGui::PushFont(font, size);
			draw();
			if (font)
				ImGui::PopFont();
		}

		void HeadingText(const char* text)
		{
			WithFont(Theme::HeadingFont(), Theme::kHeadingSize, [&] { ImGui::TextUnformatted(text); });
		}

		void Muted(const char* text)
		{
			ImGui::PushStyleColor(ImGuiCol_Text, Theme::Colors().textMuted);
			ImGui::TextUnformatted(text);
			ImGui::PopStyleColor();
		}

		bool PrimaryButton(const char* label, ImVec2 size)
		{
			const auto& c = Theme::Colors();
			ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(c.accent.x, c.accent.y, c.accent.z, 0.85f));
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(c.accent.x, c.accent.y, c.accent.z, 1.0f));
			ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(c.accent.x * 0.8f, c.accent.y * 0.8f, c.accent.z * 0.8f, 1.0f));
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.06f, 0.09f, 1.0f));
			const bool pressed = ImGui::Button(label, size);
			ImGui::PopStyleColor(4);
			return pressed;
		}

		bool DangerButton(const char* label, ImVec2 size)
		{
			const auto& c = Theme::Colors();
			ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(c.bad.x, c.bad.y, c.bad.z, 0.80f));
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(c.bad.x, c.bad.y, c.bad.z, 1.0f));
			ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(c.bad.x * 0.8f, c.bad.y * 0.8f, c.bad.z * 0.8f, 1.0f));
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
			const bool pressed = ImGui::Button(label, size);
			ImGui::PopStyleColor(4);
			return pressed;
		}

		void CenterNextWindow(float widthInFonts)
		{
			const ImGuiViewport* vp = ImGui::GetMainViewport();
			ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
			ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * widthInFonts, 0), ImGuiCond_Always);
		}

		bool EscapePressed()
		{
			return ImGui::IsWindowFocused() && ImGui::IsKeyPressed(ImGuiKey_Escape, false);
		}

		bool CloseGuard(bool dirty, bool requestClose)
		{
			if (requestClose) {
				if (!dirty)
					return true;
				ImGui::OpenPopup("Discard changes?");
			}
			bool close = false;
			CenterNextWindow(24);
			if (ImGui::BeginPopupModal("Discard changes?", nullptr, ImGuiWindowFlags_NoSavedSettings)) {
				ImGui::TextUnformatted("Close this dialog and discard what you entered?");
				ImGui::Spacing();
				if (DangerButton("Discard")) {
					close = true;
					ImGui::CloseCurrentPopup();
				}
				ImGui::SameLine();
				// the Escape that opened this confirmation is still down on the first frame: it must not close it again
				if (ImGui::Button("Keep editing") || (!ImGui::IsWindowAppearing() && EscapePressed()))
					ImGui::CloseCurrentPopup();
				ImGui::EndPopup();
			}
			return close;
		}
	}
}
#endif
