#pragma once

namespace ClientN
{
	class UI
	{
	private:

	public:
		enum class MainResult
		{
			GLFWInitError,
			GLADInitError,
			GLFWWindowCreationError,
			Done,
		};

		static UI* GetSingleton();

		MainResult Main();
	};
}
