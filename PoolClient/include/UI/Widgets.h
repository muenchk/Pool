#pragma once

#ifdef EnableUI
#	include <functional>
#	include "imgui.h"

namespace ClientN
{
	/// <summary>
	/// Small building blocks shared by the windows of the UI client (they follow the current Theme).
	/// </summary>
	namespace Widgets
	{
		void WithFont(ImFont* font, float size, const std::function<void()>& draw);
		void HeadingText(const char* text);
		void Muted(const char* text);

		/// <summary>
		/// A button in the accent colour for the one action a dialog is about.
		/// </summary>
		bool PrimaryButton(const char* label, ImVec2 size = ImVec2(0, 0));
		bool DangerButton(const char* label, ImVec2 size = ImVec2(0, 0));

		/// <summary>
		/// Place the next window in the middle of the screen, [widthInFonts] wide.
		/// </summary>
		void CenterNextWindow(float widthInFonts);

		/// <summary>
		/// Escape asked to close: only counts while this dialog, not one of its popups (combo box), has the focus.
		/// </summary>
		bool EscapePressed();

		/// <summary>
		/// Closing a dialog that has unsaved input asks first. Call inside the dialog (between BeginPopupModal and EndPopup).
		/// Returns true when the dialog should close now (the caller resets its fields and calls CloseCurrentPopup).
		/// </summary>
		bool CloseGuard(bool dirty, bool requestClose);
	}
}
#endif
