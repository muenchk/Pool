#pragma once

#include "CommonLib/Network/Computer.h"

namespace ServerN
{
	class ComputerManager
	{
	private:
		// store rferences to the computers



	public:
		/// <summary>
		/// registers a computer
		/// </summary>
		void RegisterComputer(Ref<Network::Computer> computer);
		void UnregisterComputer(Ref<Network::Computer> computer);

		/// <summary>
		/// returns wether a computer is connected and with which operating system
		/// </summary>
		/// <param name="computer"></param>
		/// <returns></returns>
		std::pair<bool, Network::OSType> IsAvailable(Ref<Network::Computer> computer);

		/// <summary>
		/// Makes the computer available by booting it (PxE) or by rebooting it into the requested OS.
		/// Doesn't do anything if the requested os is already available
		/// </summary>
		/// <param name="computer"></param>
		/// <param name="os"></param>
		bool RequestAvailable(Ref<Network::Computer> computer, Network::OSType os);

		/// <summary>
		/// If the computer is available it is rebooted.
		/// if [sameOS] then the computer is booted into the same os that is currently running.
		/// </summary>
		/// <param name="computer"></param>
		/// <param name="sameOS"></param>
		/// <returns>[true] if success, [false] if the pc is not available</returns>
		bool RequestReboot(Ref<Network::Computer> computer, bool sameOS);
	};

}
