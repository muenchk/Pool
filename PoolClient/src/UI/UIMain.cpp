#include "UI/UIMain.h"


#ifdef EnableUI
#	include "shader/learnopengl_shader_s.h"

#	define STB_IMAGE_IMPLEMENTATION
#	include <stb_image.h>

// The openGL texture and drawing stuff (the background) are adapted from code published on
// learnopengl.com by JOEY DE VRIES and is available under
// the following license: https://creativecommons.org/licenses/by-nc/4.0/legalcode

// The imgui stuff is adapted from the official examples of the repository https://github.com/ocornut/imgui which is available under MIT license
// date: [2024/10/23]

#	include "glad/glad.h"
#	include "imgui.h"
#	include "imgui_impl_glfw.h"
#	include "imgui_impl_opengl3.h"
#	include <stdio.h>
#	define GL_SILENCE_DEPRECATION
#	include <GLFW/glfw3.h>  // Will drag system OpenGL headers

static void glfw_error_callback(int error, const char* description)
{
	fprintf(stderr, "GLFW Error %d: %s\n", error, description);
}

// glfw: whenever the window size changed (by OS or user resize) this _callback function executes
// ---------------------------------------------------------------------------------------------
void framebuffer_size_callback(GLFWwindow* /*window*/, int width, int height)
{
	// make sure the viewport matches the new window dimensions; note that width and
	// height will be significantly larger than specified on retina displays.
	glViewport(0, 0, width, height);
}

#endif

#ifdef EnableUI
#	include <algorithm>
#	include <cstdio>
#	include <functional>
#	include <optional>
#	include <thread>

#	include "Communication.h"
#	include "ServerData.h"
#	include "UI/Theme.h"
#	include "UserSession.h"
#	include "CommonLib/Permissions.h"

namespace
{
	using CommonLib::UserPermissions;
	using ClientN::ServerData;
	using ClientN::UserSession;
	namespace Theme = ClientN::Theme;

	// ------------------------------------------------------------------------------------------------
	// helpers
	// ------------------------------------------------------------------------------------------------

	struct PermissionEntry
	{
		uint64_t bit;
		const char* name;
	};
	// Root is not listed: it can never be granted.
	constexpr PermissionEntry kPermissions[] = {
		{ UserPermissions::ViewDevices, "View devices" },
		{ UserPermissions::ViewDeviceStatus, "View device status" },
		{ UserPermissions::EnrollDevice, "Enroll devices" },
		{ UserPermissions::CreateNewUser, "Create new users" },
		{ UserPermissions::ChangeUserCredentials, "Change user credentials" },
		{ UserPermissions::DeleteUser, "Delete users" },
		{ UserPermissions::SubmitUserJobs, "Submit user jobs" },
		{ UserPermissions::SubmitRootJobs, "Submit root jobs" },
		{ UserPermissions::GrantUserPermissions, "Grant user permissions (makes the user an admin)" },
		{ UserPermissions::GrantDevicePermissions, "Grant device permissions" },
	};

	std::string FormatDuration(uint64_t seconds)
	{
		const uint64_t d = seconds / 86400, h = (seconds / 3600) % 24, m = (seconds / 60) % 60, s = seconds % 60;
		char buf[64];
		if (d > 0)
			snprintf(buf, sizeof(buf), "%llud %02lluh %02llum", (unsigned long long)d, (unsigned long long)h, (unsigned long long)m);
		else if (h > 0)
			snprintf(buf, sizeof(buf), "%lluh %02llum %02llus", (unsigned long long)h, (unsigned long long)m, (unsigned long long)s);
		else
			snprintf(buf, sizeof(buf), "%llum %02llus", (unsigned long long)m, (unsigned long long)s);
		return buf;
	}

	std::string FormatBytes(uint64_t bytes)
	{
		char buf[32];
		snprintf(buf, sizeof(buf), "%.1f GiB", (double)bytes / (1024.0 * 1024.0 * 1024.0));
		return buf;
	}

	std::string PermissionSummary(uint64_t permissions)
	{
		if (permissions & UserPermissions::Root)
			return "everything";
		std::string out;
		for (const auto& p : kPermissions) {
			if (permissions & p.bit) {
				if (!out.empty())
					out += ", ";
				out += p.name;
			}
		}
		return out.empty() ? "log in only" : out;
	}

	ImVec4 LoadColor(double fraction)
	{
		const auto& c = Theme::Colors();
		return fraction < 0.6 ? c.good : (fraction < 0.85 ? c.warning : c.bad);
	}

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

	// A button in the accent colour for the one action a dialog is about.
	bool PrimaryButton(const char* label, ImVec2 size = ImVec2(0, 0))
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

	bool DangerButton(const char* label, ImVec2 size = ImVec2(0, 0))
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

	// Checkboxes for the permissions the logged in user could hand out. The server enforces the real rules
	// (only own permissions, GrantUserPermissions only from Administrator); this only hides what cannot work.
	void PermissionPicker(const UserSession::State& state, uint64_t& mask)
	{
		for (const auto& p : kPermissions) {
			if (!state.Has(p.bit))
				continue;
			if (p.bit == UserPermissions::GrantUserPermissions && !state.IsAdministrator())
				continue;
			bool on = (mask & p.bit) != 0;
			if (ImGui::Checkbox(p.name, &on))
				mask = on ? (mask | p.bit) : (mask & ~p.bit);
		}
	}

	bool CanListUsers(const UserSession::State& state)
	{
		return state.Has(UserPermissions::CreateNewUser) || state.Has(UserPermissions::GrantUserPermissions) ||
		       state.Has(UserPermissions::DeleteUser) || state.Has(UserPermissions::ChangeUserCredentials);
	}

	// ------------------------------------------------------------------------------------------------
	// UI state
	// ------------------------------------------------------------------------------------------------

	struct UiState
	{
		bool autoRefresh = true;
		bool refreshNow = false;
		std::optional<Theme::Preset> pendingTheme;

		bool openCreate = false;
		bool openGrant = false;
		bool openDelete = false;
		bool openList = false;
		bool openConfirmDelete = false;
		std::string deleteTarget;

		bool wasBusy = false;
		bool signOut = false;
	} g;

	void CenterNextWindow(float widthInFonts)
	{
		const ImGuiViewport* vp = ImGui::GetMainViewport();
		ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
		ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * widthInFonts, 0), ImGuiCond_Always);
	}

	// A combo box over the users the server told us about. The Administrator and [skipName] (the own account) can be hidden.
	bool UserCombo(const char* label, std::string& selected, bool skipAdministrator, const std::string& skipName = "")
	{
		bool changed = false;
		const auto users = ServerData::GetSingleton()->GetUsers();
		ImGui::SetNextItemWidth(-FLT_MIN);
		if (ImGui::BeginCombo(label, selected.empty() ? "choose a user..." : selected.c_str())) {
			for (const auto& u : users.users) {
				if (skipAdministrator && u.isAdministrator)
					continue;
				if (!skipName.empty() && u.name == skipName)
					continue;
				const bool isSelected = (u.name == selected);
				std::string line = u.name;
				if (!u.fullname.empty())
					line += "  -  " + u.fullname;
				if (ImGui::Selectable(line.c_str(), isSelected)) {
					selected = u.name;
					changed = true;
				}
			}
			ImGui::EndCombo();
		}
		if (users.users.empty() && !users.status.empty())
			Muted(users.status.c_str());
		return changed;
	}

	// ------------------------------------------------------------------------------------------------
	// menu bar
	// ------------------------------------------------------------------------------------------------

	void DrawMenuBar(const UserSession::State& state)
	{
		if (!ImGui::BeginMainMenuBar())
			return;
		const auto& colors = Theme::Colors();

		WithFont(Theme::HeadingFont(), Theme::kSubheadingSize, [&] {
			ImGui::PushStyleColor(ImGuiCol_Text, colors.accent);
			ImGui::TextUnformatted("POOL");
			ImGui::PopStyleColor();
		});
		ImGui::Dummy(ImVec2(ImGui::GetFontSize() * 0.4f, 0));

		if (ImGui::BeginMenu("Tools")) {
			if (ImGui::MenuItem("Refresh overview", "F5", false, state.loggedIn))
				g.refreshNow = true;
			ImGui::MenuItem("Refresh automatically", nullptr, &g.autoRefresh, state.loggedIn);
			ImGui::Separator();
			if (ImGui::BeginMenu("Appearance")) {
				for (Theme::Preset p : Theme::kPresets) {
					if (ImGui::MenuItem(Theme::Name(p), nullptr, Theme::Current() == p))
						g.pendingTheme = p;
					if (ImGui::IsItemHovered())
						ImGui::SetTooltip("%s", Theme::Description(p));
				}
				ImGui::EndMenu();
			}
			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Users")) {
			if (ImGui::MenuItem("Create user...", nullptr, false, state.Has(UserPermissions::CreateNewUser)))
				g.openCreate = true;
			if (ImGui::MenuItem("Grant permissions...", nullptr, false, state.Has(UserPermissions::GrantUserPermissions)))
				g.openGrant = true;
			if (ImGui::MenuItem("Delete user...", nullptr, false, state.Has(UserPermissions::DeleteUser)))
				g.openDelete = true;
			ImGui::Separator();
			if (ImGui::MenuItem("User list...", nullptr, false, CanListUsers(state)))
				g.openList = true;
			if (!state.loggedIn) {
				ImGui::Separator();
				Muted("sign in to manage users");
			}
			ImGui::EndMenu();
		}

		// account on the right: a menu with the way to sign out
		std::string who = state.loggedIn ? ("Signed in as " + state.username) : std::string("Not signed in");
		const float width = ImGui::CalcTextSize(who.c_str()).x + ImGui::GetFontSize() * 3.4f;
		ImGui::SameLine(ImGui::GetWindowWidth() - width - ImGui::GetStyle().WindowPadding.x);
		ImGui::PushStyleColor(ImGuiCol_Text, state.loggedIn ? colors.good : colors.textMuted);
		ImGui::TextUnformatted("\xe2\x97\x8f");  // filled circle
		ImGui::PopStyleColor();
		ImGui::SameLine(0, ImGui::GetFontSize() * 0.3f);
		if (state.loggedIn) {
			if (ImGui::BeginMenu(who.c_str())) {
				if (ImGui::MenuItem("Sign out"))
					g.signOut = true;
				ImGui::EndMenu();
			}
		} else {
			ImGui::TextUnformatted(who.c_str());
		}
		ImGui::EndMainMenuBar();
	}

	// ------------------------------------------------------------------------------------------------
	// login
	// ------------------------------------------------------------------------------------------------

	void DrawLogin(const UserSession::State& state)
	{
		static char user[64] = "";
		static char password[160] = "";
		auto* comm = ClientN::Communication::GetSingleton();

		const float width = std::min(ImGui::GetFontSize() * 24.0f, ImGui::GetContentRegionAvail().x - 24.0f);
		const ImVec2 avail = ImGui::GetContentRegionAvail();
		ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + (avail.x - width) * 0.5f, ImGui::GetCursorPosY() + avail.y * 0.16f));

		ImGui::BeginChild("##login", ImVec2(width, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
		HeadingText("Sign in");
		Muted("Manage the pool server and its machines.");
		ImGui::Spacing();

		ImGui::TextUnformatted("User");
		ImGui::SetNextItemWidth(-FLT_MIN);
		bool enter = ImGui::InputText("##user", user, sizeof(user), ImGuiInputTextFlags_EnterReturnsTrue);
		ImGui::TextUnformatted("Password");
		ImGui::SetNextItemWidth(-FLT_MIN);
		enter |= ImGui::InputText("##password", password, sizeof(password), ImGuiInputTextFlags_Password | ImGuiInputTextFlags_EnterReturnsTrue);
		ImGui::Spacing();

		ImGui::BeginDisabled(state.busy || user[0] == '\0');
		if (PrimaryButton("Sign in", ImVec2(-FLT_MIN, 0)) || (enter && !state.busy && user[0] != '\0')) {
			std::string pw = password;
			comm->Login(user, pw);
			memset(password, 0, sizeof(password));
		}
		ImGui::EndDisabled();

		if (state.busy)
			Muted("waiting for the server...");
		else if (state.status == "signed out")
			Muted("You have been signed out.");
		else if (!state.status.empty())
			ImGui::TextColored(Theme::Colors().bad, "%s", state.status.c_str());
		ImGui::Spacing();
		ImGui::PushTextWrapPos(0.0f);
		Muted("\"Administrator\" can only sign in on the machine the server runs on.");
		ImGui::PopTextWrapPos();
		ImGui::EndChild();
	}

	// ------------------------------------------------------------------------------------------------
	// overview
	// ------------------------------------------------------------------------------------------------

	void StatCard(const char* id, const char* label, const std::string& value, const std::string& sub, const ImVec4& valueColor, float width)
	{
		ImGui::BeginChild(id, ImVec2(width, ImGui::GetFontSize() * 6.0f), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
		Muted(label);
		WithFont(Theme::HeadingFont(), Theme::kHeadingSize, [&] {
			ImGui::PushStyleColor(ImGuiCol_Text, valueColor);
			ImGui::TextUnformatted(value.c_str());
			ImGui::PopStyleColor();
		});
		Muted(sub.c_str());
		ImGui::EndChild();
	}

	void LoadBar(const char* label, double fraction, const std::string& text)
	{
		ImGui::TextUnformatted(label);
		ImGui::PushStyleColor(ImGuiCol_PlotHistogram, LoadColor(fraction));
		ImGui::ProgressBar((float)std::clamp(fraction, 0.0, 1.0), ImVec2(-FLT_MIN, ImGui::GetFontSize() * 1.3f), text.c_str());
		ImGui::PopStyleColor();
	}

	void DrawOverview()
	{
		const auto overview = ServerData::GetSingleton()->GetOverview();
		const auto& colors = Theme::Colors();

		HeadingText("Server overview");
		if (overview.valid) {
			const auto age = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - overview.received).count();
			char buf[64];
			snprintf(buf, sizeof(buf), "updated %llds ago%s", (long long)age, g.autoRefresh ? "" : "  (automatic refresh off)");
			Muted(buf);
		}
		ImGui::Spacing();

		if (!overview.valid) {
			Muted(overview.status.empty() ? "waiting for the server..." : overview.status.c_str());
			return;
		}
		const auto& d = overview.data;

		// ---- cards
		const float spacing = ImGui::GetStyle().ItemSpacing.x;
		const float cardWidth = (ImGui::GetContentRegionAvail().x - spacing * 3.0f) / 4.0f;
		StatCard("##uptime", "UPTIME", FormatDuration(d.uptimeSeconds), "since the server started", colors.text, cardWidth);
		ImGui::SameLine();
		if (d.hasDeviceInfo)
			StatCard("##agents", "AGENTS ONLINE", std::to_string(d.agentsOnline), "of " + std::to_string(d.computersKnown) + " known machines", d.agentsOnline > 0 ? colors.good : colors.textMuted, cardWidth);
		else
			StatCard("##agents", "AGENTS ONLINE", "-", "needs the View devices permission", colors.textMuted, cardWidth);
		ImGui::SameLine();
		StatCard("##clients", "UI CLIENTS", std::to_string(d.uiClientsOnline), "connected right now", colors.accent, cardWidth);
		ImGui::SameLine();
		StatCard("##users", "USER ACCOUNTS", std::to_string(d.usersTotal), "registered on the server", colors.text, cardWidth);

		// ---- server machine load
		ImGui::Spacing();
		ImGui::BeginChild("##load", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
		ImGui::TextUnformatted("Server machine");
		ImGui::Spacing();
		if (d.cpuLoad >= 0.0) {
			char text[32];
			snprintf(text, sizeof(text), "%.0f %%", d.cpuLoad);
			LoadBar("Processor", d.cpuLoad / 100.0, text);
		} else {
			ImGui::TextUnformatted("Processor");
			Muted("not available");
		}
		const uint64_t totalMem = d.usedPhysicalMemory + d.availablePhysicalMemory;
		if (totalMem > 0) {
			const double fraction = (double)d.usedPhysicalMemory / (double)totalMem;
			LoadBar("Memory", fraction, FormatBytes(d.usedPhysicalMemory) + " of " + FormatBytes(totalMem));
		} else {
			ImGui::TextUnformatted("Memory");
			Muted("not available");
		}
		ImGui::EndChild();

		// ---- agents
		ImGui::Spacing();
		ImGui::BeginChild("##agentlist", ImVec2(0, 0), ImGuiChildFlags_Borders);
		ImGui::TextUnformatted("Connected agents");
		if (d.hasDeviceInfo) {
			ImGui::SameLine();
			Muted(("(" + std::to_string(d.agents.size()) + ")").c_str());
		}
		ImGui::Spacing();
		if (!d.hasDeviceInfo) {
			Muted("You need the \"View devices\" permission to see machines.");
		} else if (d.agents.empty()) {
			Muted("No agent is connected right now.");
		} else if (ImGui::BeginTable("##agents", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_ScrollY | ImGuiTableFlags_PadOuterX)) {
			ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 1.2f);
			ImGui::TableSetupColumn("Address", ImGuiTableColumnFlags_WidthStretch, 1.2f);
			ImGui::TableSetupColumn("Device key", ImGuiTableColumnFlags_WidthStretch, 1.6f);
			ImGui::TableSetupColumn("Connected for", ImGuiTableColumnFlags_WidthStretch, 1.0f);
			ImGui::TableSetupScrollFreeze(0, 1);
			ImGui::TableHeadersRow();
			for (const auto& a : d.agents) {
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(a.name.c_str());
				ImGui::TableNextColumn();
				WithFont(Theme::MonoFont(), Theme::kMonoSize, [&] { ImGui::TextUnformatted(a.address.c_str()); });
				ImGui::TableNextColumn();
				const bool attested = a.trust.find("attested") != std::string::npos && a.trust.find("unattested") == std::string::npos;
				const bool tpm = a.trust.rfind("tpm", 0) == 0;
				ImGui::TextColored(attested ? colors.good : (tpm ? colors.warning : colors.textMuted), "%s", a.trust.c_str());
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(FormatDuration(a.connectedSeconds).c_str());
			}
			ImGui::EndTable();
		}
		ImGui::EndChild();
	}

	// ------------------------------------------------------------------------------------------------
	// user management dialogs
	// ------------------------------------------------------------------------------------------------

	void StatusLine(const UserSession::State& state)
	{
		if (state.busy)
			Muted("waiting for the server...");
		else if (!state.status.empty() && state.status != "logged in") {
			ImGui::PushTextWrapPos(0.0f);
			ImGui::TextUnformatted(state.status.c_str());
			ImGui::PopTextWrapPos();
		}
	}

	// Escape asked to close: only counts while this dialog, not one of its popups (combo box), has the focus.
	bool EscapePressed()
	{
		return ImGui::IsWindowFocused() && ImGui::IsKeyPressed(ImGuiKey_Escape, false);
	}

	// Closing a dialog that has unsaved input asks first. Call inside the dialog (between BeginPopupModal and EndPopup).
	// Returns true when the dialog should close now (the caller resets its fields and calls CloseCurrentPopup).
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


	void DrawCreateUser(const UserSession::State& state)
	{
		static char name[64] = "", fullName[160] = "", password[160] = "", repeat[160] = "";
		static uint64_t permissions = 0;
		auto* comm = ClientN::Communication::GetSingleton();

		if (g.openCreate) {
			ImGui::OpenPopup("Create user");
			g.openCreate = false;
			memset(password, 0, sizeof(password));
			memset(repeat, 0, sizeof(repeat));
		}
		CenterNextWindow(30);
		bool open = true;
		if (!ImGui::BeginPopupModal("Create user", &open, ImGuiWindowFlags_NoSavedSettings))
			return;
		bool requestClose = !open || EscapePressed();
		const bool mismatch = strcmp(password, repeat) != 0;
		const bool valid = name[0] != '\0' && strlen(password) >= 8 && !mismatch;

		ImGui::TextUnformatted("Name");
		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::InputText("##name", name, sizeof(name));
		ImGui::TextUnformatted("Full name");
		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::InputText("##fullname", fullName, sizeof(fullName));
		ImGui::TextUnformatted("Password");
		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::InputText("##password", password, sizeof(password), ImGuiInputTextFlags_Password);
		ImGui::TextUnformatted("Repeat password");
		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::InputText("##repeat", repeat, sizeof(repeat), ImGuiInputTextFlags_Password);
		if (password[0] != '\0' && strlen(password) < 8)
			ImGui::TextColored(Theme::Colors().warning, "at least 8 characters");
		else if (repeat[0] != '\0' && mismatch)
			ImGui::TextColored(Theme::Colors().warning, "the passwords do not match");

		if (state.Has(UserPermissions::GrantUserPermissions)) {
			ImGui::SeparatorText("Permissions");
			PermissionPicker(state, permissions);
		}
		ImGui::Spacing();
		StatusLine(state);
		ImGui::Spacing();

		ImGui::BeginDisabled(state.busy || !valid);
		if (PrimaryButton("Create user")) {
			std::string pw = password;
			comm->CreateUser(name, fullName, pw, permissions);
			memset(password, 0, sizeof(password));
			memset(repeat, 0, sizeof(repeat));
			permissions = 0;
			g.wasBusy = true;
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("Close"))
			requestClose = true;

		const bool dirty = name[0] != '\0' || fullName[0] != '\0' || password[0] != '\0' || repeat[0] != '\0' || permissions != 0;
		if (CloseGuard(dirty, requestClose)) {
			memset(name, 0, sizeof(name));
			memset(fullName, 0, sizeof(fullName));
			memset(password, 0, sizeof(password));
			memset(repeat, 0, sizeof(repeat));
			permissions = 0;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}

	void DrawGrant(const UserSession::State& state)
	{
		static std::string selected;
		static uint64_t permissions = 0;
		auto* comm = ClientN::Communication::GetSingleton();

		if (g.openGrant) {
			ImGui::OpenPopup("Grant permissions");
			g.openGrant = false;
			selected.clear();
			permissions = 0;
			comm->RequestUsers();
		}
		CenterNextWindow(30);
		bool open = true;
		if (!ImGui::BeginPopupModal("Grant permissions", &open, ImGuiWindowFlags_NoSavedSettings))
			return;
		bool requestClose = !open || EscapePressed();
		ImGui::TextUnformatted("User");
		// not oneself: nobody raises their own permissions (the server refuses it as well)
		UserCombo("##grantuser", selected, true, state.username);
		ImGui::SeparatorText("Permissions to add");
		PermissionPicker(state, permissions);
		ImGui::Spacing();
		StatusLine(state);
		ImGui::Spacing();

		ImGui::BeginDisabled(state.busy || selected.empty() || permissions == 0);
		if (PrimaryButton("Grant")) {
			comm->GrantPermissions(selected, permissions);
			permissions = 0;
			g.wasBusy = true;
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("Close"))
			requestClose = true;

		if (CloseGuard(permissions != 0, requestClose)) {
			selected.clear();
			permissions = 0;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}

	void DrawDelete(const UserSession::State& state)
	{
		static std::string selected;
		auto* comm = ClientN::Communication::GetSingleton();

		if (g.openDelete) {
			ImGui::OpenPopup("Delete user");
			g.openDelete = false;
			selected.clear();
			comm->RequestUsers();
		}
		CenterNextWindow(28);
		bool open = true;
		if (!ImGui::BeginPopupModal("Delete user", &open, ImGuiWindowFlags_NoSavedSettings))
			return;
		if (!open || EscapePressed())
			ImGui::CloseCurrentPopup();
		ImGui::TextUnformatted("User to delete");
		UserCombo("##deleteuser", selected, true, state.username);
		ImGui::Spacing();
		StatusLine(state);
		ImGui::Spacing();

		ImGui::BeginDisabled(state.busy || selected.empty());
		if (DangerButton("Delete...")) {
			// the confirmation is its own dialog at the top level
			g.deleteTarget = selected;
			g.openConfirmDelete = true;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("Close"))
			ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}

	void DrawConfirmDelete(const UserSession::State& state)
	{
		auto* comm = ClientN::Communication::GetSingleton();
		if (g.openConfirmDelete) {
			ImGui::OpenPopup("Confirm deletion");
			g.openConfirmDelete = false;
		}
		CenterNextWindow(28);
		if (!ImGui::BeginPopupModal("Confirm deletion", nullptr, ImGuiWindowFlags_NoSavedSettings))
			return;
		if (EscapePressed())
			ImGui::CloseCurrentPopup();  // same as Cancel
		ImGui::PushTextWrapPos(0.0f);
		ImGui::Text("Delete the user \"%s\"?", g.deleteTarget.c_str());
		Muted("Their logins end immediately and the account cannot be restored.");
		ImGui::PopTextWrapPos();
		ImGui::Spacing();
		ImGui::BeginDisabled(state.busy);
		if (DangerButton("Delete user")) {
			comm->DeleteUser(g.deleteTarget);
			g.wasBusy = true;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("Cancel"))
			ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}

	void DrawUserList(const UserSession::State& state)
	{
		auto* comm = ClientN::Communication::GetSingleton();
		if (g.openList) {
			ImGui::OpenPopup("Users");
			g.openList = false;
			comm->RequestUsers();
		}
		CenterNextWindow(52);
		bool open = true;
		if (!ImGui::BeginPopupModal("Users", &open, ImGuiWindowFlags_NoSavedSettings))
			return;
		if (!open || EscapePressed())
			ImGui::CloseCurrentPopup();
		const auto users = ServerData::GetSingleton()->GetUsers();
		if (!users.valid) {
			Muted(users.status.empty() ? "loading users..." : users.status.c_str());
		} else if (ImGui::BeginTable("##users", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_ScrollY, ImVec2(0, ImGui::GetFontSize() * 16))) {
			ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 1.0f);
			ImGui::TableSetupColumn("Full name", ImGuiTableColumnFlags_WidthStretch, 1.2f);
			ImGui::TableSetupColumn("Permissions", ImGuiTableColumnFlags_WidthStretch, 2.4f);
			ImGui::TableSetupColumn("##actions", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 5.5f);
			ImGui::TableSetupScrollFreeze(0, 1);
			ImGui::TableHeadersRow();
			int row = 0;
			for (const auto& u : users.users) {
				ImGui::PushID(row++);
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(u.name.c_str());
				if (u.isAdministrator) {
					ImGui::SameLine();
					ImGui::TextColored(Theme::Colors().accent, "admin");
				}
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(u.fullname.c_str());
				ImGui::TableNextColumn();
				ImGui::PushTextWrapPos(0.0f);
				ImGui::TextUnformatted(PermissionSummary(u.permissions).c_str());
				ImGui::PopTextWrapPos();
				ImGui::TableNextColumn();
				const bool canDelete = state.Has(UserPermissions::DeleteUser) && !u.isAdministrator && u.name != state.username;
				ImGui::BeginDisabled(!canDelete || state.busy);
				if (ImGui::SmallButton("Delete...")) {
					g.deleteTarget = u.name;
					g.openConfirmDelete = true;
					ImGui::CloseCurrentPopup();
				}
				ImGui::EndDisabled();
				ImGui::PopID();
			}
			ImGui::EndTable();
		}
		ImGui::Spacing();
		StatusLine(state);
		if (ImGui::Button("Close") || !open)
			ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}

	// ------------------------------------------------------------------------------------------------
	// frame
	// ------------------------------------------------------------------------------------------------

	void DrawUi()
	{
		auto* comm = ClientN::Communication::GetSingleton();
		auto* data = ServerData::GetSingleton();
		const auto state = UserSession::GetSingleton()->Get();

		if (ImGui::IsKeyPressed(ImGuiKey_F5, false))
			g.refreshNow = true;

		// keep the overview fresh while signed in
		if (state.loggedIn) {
			if (g.refreshNow || (g.autoRefresh && data->OverviewDue(std::chrono::seconds(2)))) {
				comm->RequestOverview();
				g.refreshNow = false;
			}
		}
		// something about the accounts changed: the lists are out of date
		if (g.wasBusy && !state.busy) {
			g.wasBusy = false;
			if (state.loggedIn && CanListUsers(state))
				comm->RequestUsers();
		}

		DrawMenuBar(state);
		if (g.signOut) {
			g.signOut = false;
			// back to the sign-in screen: nothing of the old session stays open
			g.openCreate = g.openGrant = g.openDelete = g.openList = g.openConfirmDelete = false;
			g.deleteTarget.clear();
			g.wasBusy = false;
			comm->Logout();
			return;
		}

		const ImGuiViewport* vp = ImGui::GetMainViewport();
		ImGui::SetNextWindowPos(vp->WorkPos);
		ImGui::SetNextWindowSize(vp->WorkSize);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ImGui::GetFontSize() * 1.4f, ImGui::GetFontSize() * 1.1f));
		ImGui::Begin("##main", nullptr,
			ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNav);
		ImGui::PopStyleVar(3);

		if (!state.loggedIn)
			DrawLogin(state);
		else
			DrawOverview();
		ImGui::End();

		DrawCreateUser(state);
		DrawGrant(state);
		DrawDelete(state);
		DrawUserList(state);
		DrawConfirmDelete(state);
	}
}
#endif

namespace ClientN
{

	UI* UI::GetSingleton()
	{
		static UI ui;
		return std::addressof(ui);
	}
	UI::MainResult UI::Main()
	{
#ifndef EnableUI
		// built without the UI feature
		return MainResult::GLFWInitError;
#else
		std::string windowtitle = "Pool";
		glfwSetErrorCallback(glfw_error_callback);
		if (!glfwInit()) {  // if we cannot open GUI, go into responsive mode as a fallback
			logcritical("Cannot open GUI: Falling back into responsive mode.");
			return MainResult::GLFWInitError;
		}
		// Decide GL+GLSL versions
#if defined(IMGUI_IMPL_OPENGL_ES2)
		// GL ES 2.0 + GLSL 100
		glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 2);
		glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
		glfwWindowHint(GLFW_CLIENT_API, GLFW_OPENGL_ES_API);
#elif defined(__APPLE__)
		// GL 3.2 + GLSL 150
		glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
		glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
		glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);  // 3.2+ only
		glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);            // Required on Mac
#else
		// GL 3.0 + GLSL 130
		glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
		glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
		glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);  // 3.2+ only
#endif
		GLFWwindow* window = glfwCreateWindow(1440, 900, windowtitle.c_str(), nullptr, nullptr);
		if (window == nullptr)
			return MainResult::GLFWWindowCreationError;
		glfwMakeContextCurrent(window);
		glfwSetFramebufferSizeCallback(window, framebuffer_size_callback);
		if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress)) {
			std::cout << "Failed to initialize GLAD" << std::endl;
			return MainResult::GLADInitError;
		}

		glfwSwapInterval(1);  // Enable vsync

		// Setup Dear ImGui context
		IMGUI_CHECKVERSION();
		ImGui::CreateContext();
		ImGuiIO& io = ImGui::GetIO();
		io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;  // Enable Keyboard Controls
		io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;   // Enable Gamepad Controls
		io.IniFilename = nullptr;                              // the layout is fixed, nothing to remember

		// Look: fonts and the colour preset chosen last time
		float xscale = 1.0f, yscale = 1.0f;
		glfwGetWindowContentScale(window, &xscale, &yscale);
		const float dpi = std::max(1.0f, xscale);
		Theme::LoadFonts();
		Theme::Apply(Theme::LoadChoice(), dpi);

		// Setup Platform/Renderer backends
		ImGui_ImplGlfw_InitForOpenGL(window, true);
		ImGui_ImplOpenGL3_Init("#version 330");

		bool stop = false;

		while (!glfwWindowShouldClose(window) && !stop) {
			glfwPollEvents();
			if (glfwGetWindowAttrib(window, GLFW_ICONIFIED) != 0) {
				std::this_thread::sleep_for(std::chrono::milliseconds(20));
				continue;
			}
			// a theme change takes effect between frames
			if (g.pendingTheme) {
				Theme::Apply(*g.pendingTheme, dpi);
				Theme::SaveChoice(*g.pendingTheme);
				g.pendingTheme.reset();
			}

			// Start the Dear ImGui frame
			ImGui_ImplOpenGL3_NewFrame();
			ImGui_ImplGlfw_NewFrame();
			ImGui::NewFrame();

			DrawUi();

			// Rendering
			ImGui::Render();
			int display_w, display_h;
			glfwGetFramebufferSize(window, &display_w, &display_h);
			glViewport(0, 0, display_w, display_h);

			const auto& bg = Theme::Colors().background;
			glClearColor(bg.x, bg.y, bg.z, 1.0f);
			glClear(GL_COLOR_BUFFER_BIT);

			ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

			glfwSwapBuffers(window);
		}
		// Cleanup
		ImGui_ImplOpenGL3_Shutdown();
		ImGui_ImplGlfw_Shutdown();
		ImGui::DestroyContext();

		glfwDestroyWindow(window);
		glfwTerminate();

		return MainResult::Done;
#endif
	}
}
