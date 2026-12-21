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
//#include "GL/GL.h"
#	include <stdio.h>
#	define GL_SILENCE_DEPRECATION
//#if defined(IMGUI_IMPL_OPENGL_ES2)
//#include <GLES2/gl2.h>
//#endif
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
#	include "Communication.h"
#	include "UserSession.h"
#	include "CommonLib/Permissions.h"

namespace
{
	using CommonLib::UserPermissions;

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
		{ UserPermissions::SubmitUserJobs, "Submit user jobs" },
		{ UserPermissions::SubmitRootJobs, "Submit root jobs" },
		{ UserPermissions::GrantUserPermissions, "Grant user permissions (makes the user an admin)" },
		{ UserPermissions::GrantDevicePermissions, "Grant device permissions" },
	};

	// Checkboxes for the permissions the logged in user could hand out. The server enforces the real rules
	// (only own permissions, GrantUserPermissions only from Administrator); this only hides what cannot work.
	uint64_t PermissionPicker(const ClientN::UserSession::State& state, uint64_t& mask)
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
		return mask;
	}

	void DrawAccountPanel()
	{
		static char user[64] = "";
		static char password[160] = "";
		static char newName[64] = "";
		static char newFullName[160] = "";
		static char newPassword[160] = "";
		static uint64_t newPermissions = 0;
		static char grantName[64] = "";
		static uint64_t grantPermissions = 0;

		auto* comm = ClientN::Communication::GetSingleton();
		const auto state = ClientN::UserSession::GetSingleton()->Get();

		ImGui::TextUnformatted("Account");
		ImGui::Separator();
		if (!state.loggedIn) {
			ImGui::InputText("User", user, sizeof(user));
			ImGui::InputText("Password", password, sizeof(password), ImGuiInputTextFlags_Password);
			ImGui::BeginDisabled(state.busy);
			if (ImGui::Button("Log in")) {
				std::string pw = password;
				comm->Login(user, pw);
				memset(password, 0, sizeof(password));
			}
			ImGui::EndDisabled();
			ImGui::TextDisabled("\"Administrator\" can only log in on the machine the server runs on.");
		} else {
			ImGui::Text("Logged in as %s", state.username.c_str());
			ImGui::BeginDisabled(state.busy);

			if (state.Has(UserPermissions::CreateNewUser)) {
				ImGui::SeparatorText("Create user");
				ImGui::InputText("Name##new", newName, sizeof(newName));
				ImGui::InputText("Full name##new", newFullName, sizeof(newFullName));
				ImGui::InputText("Password##new", newPassword, sizeof(newPassword), ImGuiInputTextFlags_Password);
				if (state.Has(UserPermissions::GrantUserPermissions))
					PermissionPicker(state, newPermissions);
				if (ImGui::Button("Create user")) {
					std::string pw = newPassword;
					if (comm->CreateUser(newName, newFullName, pw, newPermissions)) {
						memset(newPassword, 0, sizeof(newPassword));
						newPermissions = 0;
					}
					memset(newPassword, 0, sizeof(newPassword));
				}
			}

			if (state.Has(UserPermissions::GrantUserPermissions)) {
				ImGui::SeparatorText("Grant permissions");
				ImGui::InputText("User##grant", grantName, sizeof(grantName));
				PermissionPicker(state, grantPermissions);
				if (ImGui::Button("Grant"))
					comm->GrantPermissions(grantName, grantPermissions);
			}
			ImGui::EndDisabled();
		}
		if (!state.status.empty())
			ImGui::TextWrapped("%s", state.status.c_str());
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
		std::string windowtitle = "Client";
		glfwSetErrorCallback(glfw_error_callback);
		if (!glfwInit()) {  // if we cannot open GUI, go into responsive mode as a fallback
			logcritical("Cannot open GUI: Falling back into responsive mode.");
			return MainResult::GLFWInitError;
		}
		// Decide GL+GLSL versions
#if defined(IMGUI_IMPL_OPENGL_ES2)
		// GL ES 2.0 + GLSL 100
		const char* glsl_version = "#version 100";
		glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 2);
		glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
		glfwWindowHint(GLFW_CLIENT_API, GLFW_OPENGL_ES_API);
#elif defined(__APPLE__)
		// GL 3.2 + GLSL 150
		const char* glsl_version = "#version 150";
		glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
		glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
		glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);  // 3.2+ only
		glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);            // Required on Mac
#else
		// GL 3.0 + GLSL 130
		const char* glsl_version = "#version 130";
		glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
		glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
		glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);  // 3.2+ only
																		//glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);            // 3.0+ only
#endif
		GLFWwindow* window = glfwCreateWindow(1920, 1280, windowtitle.c_str(), nullptr, nullptr);
		if (window == nullptr)
			return MainResult::GLFWWindowCreationError;
		glfwMakeContextCurrent(window);
		glfwSetFramebufferSizeCallback(window, framebuffer_size_callback);
		if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress)) {
			std::cout << "Failed to initialize GLAD" << std::endl;
			return MainResult::GLADInitError;
		}
		//glfwSetWindowAspectRatio(window, 16, 9);

		glfwSwapInterval(1);  // Enable vsync

		// Setup Dear ImGui context
		IMGUI_CHECKVERSION();
		auto context = ImGui::CreateContext();
		ImGuiIO& io = ImGui::GetIO();
		(void)io;
		io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;  // Enable Keyboard Controls
		io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;   // Enable Gamepad Controls

		// Setup Dear ImGui style
		ImGui::StyleColorsDark();
		//ImGui::StyleColorsLight();

		// Setup Platform/Renderer backends
		ImGui_ImplGlfw_InitForOpenGL(window, true);
		//ImGui_ImplOpenGL3_Init(glsl_version);
		ImGui_ImplOpenGL3_Init("#version 330");

		bool stop = false;
		
		while (!glfwWindowShouldClose(window) && !stop) {
			// Poll and handle events (inputs, window resize, etc.)
			// You can read the io.WantCaptureMouse, io.WantCaptureKeyboard flags to tell if dear imgui wants to use your inputs.
			// - When io.WantCaptureMouse is true, do not dispatch mouse _input data to your main application, or clear/overwrite your copy of the mouse data.
			// - When io.WantCaptureKeyboard is true, do not dispatch keyboard _input data to your main application, or clear/overwrite your copy of the keyboard data.
			// Generally you may always pass all inputs to dear imgui, and hide them from your application based on those two flags.
			glfwPollEvents();
			if (glfwGetWindowAttrib(window, GLFW_ICONIFIED) != 0) {
				//std::this_thread::sleep_for(std::chrono::milliseconds(10));
				continue;
			}
			// Start the Dear ImGui frame
			ImGui_ImplOpenGL3_NewFrame();
			ImGui_ImplGlfw_NewFrame();
			ImGui::NewFrame();


			DrawAccountPanel();
			
			// Rendering
			ImGui::Render();
			int display_w, display_h;
			glfwGetFramebufferSize(window, &display_w, &display_h);
			glViewport(0, 0, display_w, display_h);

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
