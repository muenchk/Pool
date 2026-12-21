#include "UI/ComputersTab.h"

#ifdef EnableUI
#	include <algorithm>
#	include <cctype>
#	include <cfloat>
#	include <cstring>
#	include <map>
#	include <string>
#	include <unordered_map>
#	include <unordered_set>
#	include <vector>

#	include "imgui.h"
#	include "Communication.h"
#	include "UnitData.h"
#	include "UI/Theme.h"
#	include "UI/Widgets.h"
#	include "CommonLib/Permissions.h"

namespace ClientN
{
	namespace ComputersTab
	{
		using CommonLib::FormID;
		using CommonLib::UserPermissions;
		using UnitInfo = UnitData::UnitInfo;
		using namespace Widgets;

		namespace
		{
			constexpr const char* kPayload = "POOL_UNIT";

			struct Tab
			{
				/// <summary>
				/// the pool whose content is shown (0: the top level)
				/// </summary>
				FormID selected = 0;
				/// <summary>
				/// last error the server reported for a change, shown until the next change succeeds
				/// </summary>
				std::string error;
				uint64_t answersSeen = 0;

				// dialogs
				bool openName = false;
				bool renaming = false;  // else: creating
				FormID nameTarget = 0;  // the pool to rename, or the pool to create in
				std::string nameInitial;
				bool openMove = false;
				FormID moveUnit = 0;
				bool openDelete = false;
				FormID deleteTarget = 0;
				std::string deleteName;
				/// <summary>
				/// the user signed out: every open dialog closes on its next frame
				/// </summary>
				bool closeAll = false;
			} g;

			// The units of one frame, arranged for drawing.
			struct View
			{
				std::unordered_map<FormID, const UnitInfo*> byId;
				/// <summary>
				/// pools first, then computers, each by name
				/// </summary>
				std::map<FormID, std::vector<const UnitInfo*>> children;
				std::vector<const UnitInfo*> unassigned;
				std::unordered_map<FormID, int> computerCount;  // direct computers per pool

				const UnitInfo* Find(FormID id) const
				{
					auto it = byId.find(id);
					return it == byId.end() ? nullptr : it->second;
				}
				bool IsEmpty(FormID pool) const
				{
					auto it = children.find(pool);
					return it == children.end() || it->second.empty();
				}
			};

			bool Less(const UnitInfo* a, const UnitInfo* b)
			{
				if (a->isPool != b->isPool)
					return a->isPool;
				auto lower = [](std::string s) {
					for (auto& c : s)
						c = (char)tolower((unsigned char)c);
					return s;
				};
				return lower(a->name) < lower(b->name);
			}

			View Arrange(const std::vector<UnitInfo>& units)
			{
				View view;
				for (auto& u : units)
					view.byId[u.id] = &u;
				for (auto& u : units) {
					// a parent that is gone (stale data) counts as no parent
					const FormID parent = (u.parent != 0 && view.Find(u.parent)) ? u.parent : 0;
					view.children[parent].push_back(&u);
					if (!u.isPool) {
						if (parent == 0)
							view.unassigned.push_back(&u);
						else
							view.computerCount[parent]++;
					}
				}
				for (auto& [_, list] : view.children)
					std::sort(list.begin(), list.end(), Less);
				std::sort(view.unassigned.begin(), view.unassigned.end(), Less);
				return view;
			}

			// "A / B / C", the way from the top level to the pool
			std::string PathOf(const View& view, FormID pool)
			{
				std::vector<std::string> names;
				std::unordered_set<FormID> seen;
				for (FormID at = pool; at != 0 && seen.insert(at).second;) {
					auto* u = view.Find(at);
					if (!u)
						break;
					names.push_back(u->name);
					at = u->parent;
				}
				std::string path;
				for (auto it = names.rbegin(); it != names.rend(); ++it)
					path += (path.empty() ? "" : " / ") + *it;
				return path;
			}

			// whether [pool] is [ancestor] or inside it
			bool IsInside(const View& view, FormID pool, FormID ancestor)
			{
				std::unordered_set<FormID> seen;
				for (FormID at = pool; at != 0 && seen.insert(at).second;) {
					if (at == ancestor)
						return true;
					auto* u = view.Find(at);
					if (!u)
						break;
					at = u->parent;
				}
				return false;
			}

			void MoveTo(FormID unit, FormID target)
			{
				Communication::GetSingleton()->MoveUnit(unit, target);
			}

			// Whatever was dropped onto the item drawn last is moved into [target].
			void DropTarget(FormID target, bool canManage)
			{
				if (!canManage || !ImGui::BeginDragDropTarget())
					return;
				if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kPayload)) {
					FormID unit = *static_cast<const FormID*>(payload->Data);
					MoveTo(unit, target);
				}
				ImGui::EndDragDropTarget();
			}

			// The item drawn last can be dragged to a pool.
			void DragSource(const UnitInfo& u, bool canManage)
			{
				if (!canManage || !ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID))
					return;
				ImGui::SetDragDropPayload(kPayload, &u.id, sizeof(FormID));
				ImGui::Text("%s %s", u.isPool ? "Pool" : "Computer", u.name.c_str());
				ImGui::EndDragDropSource();
			}

			void StatusCell(const UnitInfo& u, const View& view)
			{
				const auto& colors = Theme::Colors();
				if (u.isPool) {
					const int n = view.computerCount.contains(u.id) ? view.computerCount.at(u.id) : 0;
					ImGui::PushStyleColor(ImGuiCol_Text, colors.textMuted);
					ImGui::Text("%d computer%s", n, n == 1 ? "" : "s");
					ImGui::PopStyleColor();
				} else {
					ImGui::PushStyleColor(ImGuiCol_Text, u.online ? colors.good : colors.textMuted);
					ImGui::TextUnformatted(u.online ? "\xe2\x97\x8f online" : "\xe2\x97\x8b offline");
					ImGui::PopStyleColor();
				}
			}

			// right click menu of a row
			void RowMenu(const UnitInfo& u, const View& view, bool canManage)
			{
				if (!canManage || !ImGui::BeginPopupContextItem("##rowmenu"))
					return;
				if (ImGui::MenuItem("Move to...")) {
					g.moveUnit = u.id;
					g.openMove = true;
				}
				if (u.isPool) {
					if (ImGui::MenuItem("Rename...")) {
						g.renaming = true;
						g.nameTarget = u.id;
						g.nameInitial = u.name;
						g.openName = true;
					}
					if (ImGui::MenuItem("Delete...")) {
						if (!view.IsEmpty(u.id)) {
							g.error = "The pool \"" + u.name + "\" is not empty: move its computers and pools out first.";
						} else {
							g.deleteTarget = u.id;
							g.deleteName = u.name;
							g.openDelete = true;
						}
					}
				}
				ImGui::EndPopup();
			}

			// ---------------------------------------------------------------------------------------------
			// the tree of pools on the left
			// ---------------------------------------------------------------------------------------------

			void DrawTreeNode(const View& view, const UnitInfo& pool, bool canManage)
			{
				ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen;
				bool hasPools = false;
				if (auto it = view.children.find(pool.id); it != view.children.end())
					for (auto* c : it->second)
						hasPools |= c->isPool;
				if (!hasPools)
					flags |= ImGuiTreeNodeFlags_Leaf;
				if (g.selected == pool.id)
					flags |= ImGuiTreeNodeFlags_Selected;

				ImGui::PushID((const void*)(uintptr_t)pool.id);
				const int computers = view.computerCount.contains(pool.id) ? view.computerCount.at(pool.id) : 0;
				const std::string label = pool.name + (computers > 0 ? "  (" + std::to_string(computers) + ")" : "");
				const bool open = ImGui::TreeNodeEx("##node", flags, "%s", label.c_str());
				if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
					g.selected = pool.id;
				DragSource(pool, canManage);
				DropTarget(pool.id, canManage);
				if (open) {
					if (hasPools)
						for (auto* c : view.children.at(pool.id))
							if (c->isPool)
								DrawTreeNode(view, *c, canManage);
					ImGui::TreePop();
				}
				ImGui::PopID();
			}

			void DrawTree(const View& view, bool canManage)
			{
				Muted("Pools");
				ImGui::Spacing();
				// the top level is a place too: drop something here to take it out of its pool
				ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen;
				if (g.selected == 0)
					flags |= ImGuiTreeNodeFlags_Selected;
				const bool open = ImGui::TreeNodeEx("##root", flags, "All pools");
				if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
					g.selected = 0;
				DropTarget(0, canManage);
				if (open) {
					if (auto it = view.children.find(0); it != view.children.end())
						for (auto* c : it->second)
							if (c->isPool)
								DrawTreeNode(view, *c, canManage);
					ImGui::TreePop();
				}
			}

			// ---------------------------------------------------------------------------------------------
			// the content of the selected pool
			// ---------------------------------------------------------------------------------------------

			void DrawBreadcrumb(const View& view, bool canManage)
			{
				std::vector<const UnitInfo*> chain;
				std::unordered_set<FormID> seen;
				for (FormID at = g.selected; at != 0 && seen.insert(at).second;) {
					auto* u = view.Find(at);
					if (!u)
						break;
					chain.push_back(u);
					at = u->parent;
				}
				std::reverse(chain.begin(), chain.end());

				ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
				if (ImGui::SmallButton("All pools"))
					g.selected = 0;
				DropTarget(0, canManage);
				for (auto* u : chain) {
					ImGui::SameLine(0, 4);
					Muted("/");
					ImGui::SameLine(0, 4);
					ImGui::PushID((const void*)(uintptr_t)u->id);
					if (ImGui::SmallButton(u->name.c_str()))
						g.selected = u->id;
					DropTarget(u->id, canManage);
					ImGui::PopID();
				}
				ImGui::PopStyleColor();
			}

			void DrawContents(const View& view, bool canManage, bool busy)
			{
				const UnitInfo* pool = g.selected != 0 ? view.Find(g.selected) : nullptr;

				// ---- toolbar
				ImGui::BeginDisabled(!canManage || busy);
				if (PrimaryButton("New pool")) {
					g.renaming = false;
					g.nameTarget = g.selected;
					g.nameInitial.clear();
					g.openName = true;
				}
				ImGui::SameLine();
				ImGui::BeginDisabled(!pool);
				if (ImGui::Button("Rename")) {
					g.renaming = true;
					g.nameTarget = pool->id;
					g.nameInitial = pool->name;
					g.openName = true;
				}
				ImGui::SameLine();
				if (ImGui::Button("Move")) {
					g.moveUnit = pool->id;
					g.openMove = true;
				}
				ImGui::SameLine();
				if (ImGui::Button("Delete")) {
					if (!view.IsEmpty(pool->id)) {
						g.error = "The pool \"" + pool->name + "\" is not empty: move its computers and pools out first.";
					} else {
						g.deleteTarget = pool->id;
						g.deleteName = pool->name;
						g.openDelete = true;
					}
				}
				ImGui::EndDisabled();
				ImGui::EndDisabled();
				if (!canManage) {
					ImGui::SameLine();
					Muted("Organizing needs the permission \"Organize computers and pools\".");
				}
				ImGui::Spacing();
				DrawBreadcrumb(view, canManage);
				ImGui::Spacing();

				// ---- members
				const auto it = view.children.find(g.selected);
				const bool any = it != view.children.end() && !it->second.empty();
				if (!any) {
					Muted(g.selected == 0 ? "There are no pools yet. Create one with \"New pool\"." : "This pool is empty. Drag computers here, or use \"Move to...\" in their menu.");
					return;
				}
				const ImGuiTableFlags tableFlags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY;
				if (ImGui::BeginTable("##contents", 4, tableFlags, ImVec2(0, ImGui::GetContentRegionAvail().y))) {
					ImGui::TableSetupScrollFreeze(0, 1);
					ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 2.0f);
					ImGui::TableSetupColumn("System", ImGuiTableColumnFlags_WidthStretch, 1.5f);
					ImGui::TableSetupColumn("Address", ImGuiTableColumnFlags_WidthStretch, 1.2f);
					ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthStretch, 1.0f);
					ImGui::TableHeadersRow();
					for (auto* u : it->second) {
						ImGui::TableNextRow();
						ImGui::TableNextColumn();
						ImGui::PushID((const void*)(uintptr_t)u->id);
						const std::string label = (u->isPool ? "\xe2\x96\xb8 " : "") + u->name;
						if (ImGui::Selectable(label.c_str(), false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick)) {
							if (u->isPool && ImGui::IsMouseDoubleClicked(0))
								g.selected = u->id;
						}
						DragSource(*u, canManage);
						if (u->isPool)
							DropTarget(u->id, canManage);
						RowMenu(*u, view, canManage);
						ImGui::TableNextColumn();
						ImGui::TextUnformatted(u->isPool ? "" : u->os.c_str());
						ImGui::TableNextColumn();
						ImGui::TextUnformatted(u->isPool ? "" : u->address.c_str());
						ImGui::TableNextColumn();
						StatusCell(*u, view);
						ImGui::PopID();
					}
					ImGui::EndTable();
				}
			}

			// ---------------------------------------------------------------------------------------------
			// computers that are in no pool
			// ---------------------------------------------------------------------------------------------

			void DrawUnassigned(const View& view, bool canManage)
			{
				char title[96];
				snprintf(title, sizeof(title), "Computers not in a pool  (%d)", (int)view.unassigned.size());
				Muted(title);
				ImGui::Spacing();
				if (view.unassigned.empty()) {
					Muted("Every computer is in a pool.");
					return;
				}
				const ImGuiTableFlags tableFlags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY;
				if (ImGui::BeginTable("##unassigned", 4, tableFlags, ImVec2(0, ImGui::GetContentRegionAvail().y))) {
					ImGui::TableSetupScrollFreeze(0, 1);
					ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 2.0f);
					ImGui::TableSetupColumn("System", ImGuiTableColumnFlags_WidthStretch, 1.5f);
					ImGui::TableSetupColumn("Address", ImGuiTableColumnFlags_WidthStretch, 1.2f);
					ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthStretch, 1.0f);
					ImGui::TableHeadersRow();
					for (auto* u : view.unassigned) {
						ImGui::TableNextRow();
						ImGui::TableNextColumn();
						ImGui::PushID((const void*)(uintptr_t)u->id);
						ImGui::Selectable(u->name.c_str(), false, ImGuiSelectableFlags_SpanAllColumns);
						DragSource(*u, canManage);
						RowMenu(*u, view, canManage);
						ImGui::TableNextColumn();
						ImGui::TextUnformatted(u->os.c_str());
						ImGui::TableNextColumn();
						ImGui::TextUnformatted(u->address.c_str());
						ImGui::TableNextColumn();
						StatusCell(*u, view);
						ImGui::PopID();
					}
					ImGui::EndTable();
				}
			}
		}

		void Draw(const UserSession::State& state)
		{
			auto* data = UnitData::GetSingleton();
			const bool canView = state.Has(UserPermissions::ViewDevices);
			const bool canManage = state.Has(UserPermissions::ManageUnits);

			HeadingText("Computers");
			if (!canView) {
				ImGui::Spacing();
				Muted("Looking at the computers needs the permission \"View devices\".");
				return;
			}
			// keep the list fresh
			if (ImGui::IsKeyPressed(ImGuiKey_F5, false) || data->UnitsDue(std::chrono::seconds(3)))
				Communication::GetSingleton()->RequestUnits();

			// an answer to a change arrived: show its error, or clear the old one
			const auto action = data->GetAction();
			if (action.answers != g.answersSeen) {
				g.answersSeen = action.answers;
				g.error = action.error;
			}

			const auto units = data->GetUnits();
			if (!units.valid) {
				Muted(units.status.empty() ? "waiting for the server..." : units.status.c_str());
				return;
			}
			const View view = Arrange(units.units);
			if (g.selected != 0 && !view.Find(g.selected))
				g.selected = 0;  // the pool is gone

			const auto& colors = Theme::Colors();
			if (!g.error.empty()) {
				ImGui::PushTextWrapPos(0.0f);
				ImGui::TextColored(colors.bad, "%s", g.error.c_str());
				ImGui::PopTextWrapPos();
			} else if (!units.status.empty()) {
				Muted(units.status.c_str());
			} else {
				Muted(canManage ? "Drag computers and pools onto a pool to move them; drop on \"All pools\" to take them out of their pool. Right click a row for more."
				                : "");
			}
			ImGui::Spacing();

			const float treeWidth = std::max(ImGui::GetFontSize() * 14.0f, ImGui::GetContentRegionAvail().x * 0.26f);
			if (ImGui::BeginChild("##tree", ImVec2(treeWidth, 0), ImGuiChildFlags_Borders)) {
				DrawTree(view, canManage);
			}
			ImGui::EndChild();
			ImGui::SameLine();

			ImGui::BeginGroup();
			const float spacing = ImGui::GetStyle().ItemSpacing.y;
			const float avail = ImGui::GetContentRegionAvail().y;
			const float upper = std::max(avail * 0.58f - spacing, ImGui::GetFontSize() * 8.0f);
			if (ImGui::BeginChild("##contents_pane", ImVec2(0, upper), ImGuiChildFlags_Borders))
				DrawContents(view, canManage, action.busy);
			ImGui::EndChild();
			if (ImGui::BeginChild("##unassigned_pane", ImVec2(0, 0), ImGuiChildFlags_Borders))
				DrawUnassigned(view, canManage);
			ImGui::EndChild();
			ImGui::EndGroup();
		}

		// -------------------------------------------------------------------------------------------------
		// dialogs
		// -------------------------------------------------------------------------------------------------

		namespace
		{
			void DrawNameDialog()
			{
				static char name[80] = "";
				if (g.openName) {
					memset(name, 0, sizeof(name));
					strncpy(name, g.nameInitial.c_str(), sizeof(name) - 1);
					ImGui::OpenPopup(g.renaming ? "Rename pool" : "New pool");
					g.openName = false;
				}
				const char* title = g.renaming ? "Rename pool" : "New pool";
				CenterNextWindow(26);
				bool open = true;
				if (!ImGui::BeginPopupModal(title, &open, ImGuiWindowFlags_NoSavedSettings))
					return;
				if (g.closeAll) {
					ImGui::CloseCurrentPopup();
					ImGui::EndPopup();
					return;
				}
				bool requestClose = !open || EscapePressed();
				if (ImGui::IsWindowAppearing())
					ImGui::SetKeyboardFocusHere();
				ImGui::TextUnformatted("Name");
				ImGui::SetNextItemWidth(-FLT_MIN);
				const bool enter = ImGui::InputText("##poolname", name, sizeof(name), ImGuiInputTextFlags_EnterReturnsTrue);
				const bool valid = name[0] != '\0';
				ImGui::Spacing();
				ImGui::BeginDisabled(!valid);
				if (PrimaryButton(g.renaming ? "Rename" : "Create") || (enter && valid)) {
					if (g.renaming)
						Communication::GetSingleton()->RenamePool(g.nameTarget, name);
					else
						Communication::GetSingleton()->CreatePool(g.nameTarget, name);
					memset(name, 0, sizeof(name));
					ImGui::CloseCurrentPopup();
				}
				ImGui::EndDisabled();
				ImGui::SameLine();
				if (ImGui::Button("Cancel"))
					requestClose = true;
				const bool dirty = g.nameInitial != name;
				if (CloseGuard(dirty, requestClose)) {
					memset(name, 0, sizeof(name));
					ImGui::CloseCurrentPopup();
				}
				ImGui::EndPopup();
			}

			void DrawMoveDialog(const View& view)
			{
				static FormID destination = 0;
				if (g.openMove) {
					const auto* u = view.Find(g.moveUnit);
					destination = u ? u->parent : 0;
					ImGui::OpenPopup("Move");
					g.openMove = false;
				}
				CenterNextWindow(30);
				bool open = true;
				if (!ImGui::BeginPopupModal("Move", &open, ImGuiWindowFlags_NoSavedSettings))
					return;
				const auto* unit = view.Find(g.moveUnit);
				if (!unit || !open || EscapePressed() || g.closeAll) {
					ImGui::CloseCurrentPopup();
					ImGui::EndPopup();
					return;
				}
				ImGui::PushTextWrapPos(0.0f);
				ImGui::Text("Move %s \"%s\" to:", unit->isPool ? "the pool" : "the computer", unit->name.c_str());
				ImGui::PopTextWrapPos();

				// every pool, except the unit itself and the pools inside it
				std::vector<std::pair<std::string, FormID>> places;
				places.push_back({ unit->isPool ? "(top level)" : "(not in a pool)", 0 });
				std::vector<std::pair<std::string, FormID>> pools;
				for (auto& [id, u] : view.byId)
					if (u->isPool && !(unit->isPool && IsInside(view, id, unit->id)))
						pools.push_back({ PathOf(view, id), id });
				std::sort(pools.begin(), pools.end());
				places.insert(places.end(), pools.begin(), pools.end());

				std::string current = "(unknown)";
				for (auto& [label, id] : places)
					if (id == destination)
						current = label;
				ImGui::SetNextItemWidth(-FLT_MIN);
				if (ImGui::BeginCombo("##destination", current.c_str())) {
					for (auto& [label, id] : places) {
						ImGui::PushID((const void*)(uintptr_t)id);
						if (ImGui::Selectable(label.c_str(), id == destination))
							destination = id;
						ImGui::PopID();
					}
					ImGui::EndCombo();
				}
				ImGui::Spacing();
				const bool unchanged = destination == unit->parent;
				ImGui::BeginDisabled(unchanged);
				if (PrimaryButton("Move")) {
					MoveTo(unit->id, destination);
					ImGui::CloseCurrentPopup();
				}
				ImGui::EndDisabled();
				ImGui::SameLine();
				if (ImGui::Button("Cancel"))
					ImGui::CloseCurrentPopup();
				ImGui::EndPopup();
			}

			void DrawDeleteDialog()
			{
				if (g.openDelete) {
					ImGui::OpenPopup("Delete pool");
					g.openDelete = false;
				}
				CenterNextWindow(26);
				if (!ImGui::BeginPopupModal("Delete pool", nullptr, ImGuiWindowFlags_NoSavedSettings))
					return;
				if (EscapePressed() || g.closeAll)
					ImGui::CloseCurrentPopup();  // same as Cancel
				ImGui::PushTextWrapPos(0.0f);
				ImGui::Text("Delete the pool \"%s\"?", g.deleteName.c_str());
				Muted("Only the pool is removed; it is empty, so no computer is affected.");
				ImGui::PopTextWrapPos();
				ImGui::Spacing();
				if (DangerButton("Delete pool")) {
					Communication::GetSingleton()->DeletePool(g.deleteTarget);
					ImGui::CloseCurrentPopup();
				}
				ImGui::SameLine();
				if (ImGui::Button("Cancel"))
					ImGui::CloseCurrentPopup();
				ImGui::EndPopup();
			}
		}

		void DrawDialogs(const UserSession::State& state)
		{
			const auto units = UnitData::GetSingleton()->GetUnits();
			const View view = Arrange(units.units);
			DrawNameDialog();
			DrawMoveDialog(view);
			DrawDeleteDialog();
			g.closeAll = false;
		}

		void Reset()
		{
			g = Tab();
			g.closeAll = true;
		}
	}
}
#endif
