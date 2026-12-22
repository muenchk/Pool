#pragma once

#include <atomic>

namespace ServerN
{
	/// <summary>
	/// "The data has changed and should be saved." UnitManager and UserManager set it after every change; the
	/// Supervisor (the loop in main) takes it at most a second later and saves. The save never runs on the TaskController,
	/// and never while a manager holds its own lock. Several requests before the next check lead to one save.
	/// </summary>
	class PersistFlag
	{
	public:
		static PersistFlag* GetSingleton()
		{
			static PersistFlag flag;
			return std::addressof(flag);
		}

		/// <summary>
		/// asks for a save (any thread)
		/// </summary>
		void Request() { _requested.store(true); }
		/// <summary>
		/// returns whether a save was requested since the last call, and resets the flag
		/// </summary>
		bool Take() { return _requested.exchange(false); }

	private:
		std::atomic<bool> _requested{ false };
	};
}
