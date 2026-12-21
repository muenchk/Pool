#pragma once

#ifdef EnableUI
#	include "UserSession.h"

namespace ClientN
{
	/// <summary>
	/// The "Computers" tab: the pools and computers the server knows, navigation through the pools, and the means to
	/// organize them (create / rename / delete pools, move computers and pools, by dialog or by drag and drop).
	/// The server decides what is allowed; the buttons only follow the permissions the user has.
	/// </summary>
	namespace ComputersTab
	{
		/// <summary>
		/// Draws the content of the tab (call between BeginTabItem and EndTabItem). Also keeps the list up to date.
		/// </summary>
		void Draw(const UserSession::State& state);

		/// <summary>
		/// Draws the dialogs of the tab. Call once per frame, outside of any window.
		/// </summary>
		void DrawDialogs(const UserSession::State& state);

		/// <summary>
		/// Close the dialogs and forget the selection (the user signed out).
		/// </summary>
		void Reset();
	}
}
#endif
