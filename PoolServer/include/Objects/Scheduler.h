#pragma once

#include "CommonLib/Schedule.h"
#include "CommonLib/Network/OrganizationalUnit.h"

namespace ServerN
{
	class Scheduler : public ISerializable
	{
	private:
		static const uint32_t version = 0x1;

	protected:
		/// <summary>
		/// Decides which target machine a job should be run on based:
		///		the number of cores needed vs. available
		///		whether a gpu is required to run the job
		///		how much is allocated for the job / for how much longer the target is busy
		/// </summary>
		/// <param name="cores"></param>
		/// <param name="gpu"></param>
		/// <param name="ou"></param>
		/// <returns></returns>
		Ref<Network::Computer> DecideTargetMachineLazy(uint32_t cores, bool gpu, std::chrono::microseconds timeout, Ref<Network::OrganizationalUnit> ou);
		void ScheduleOnMachine();

	public:
	};
}
