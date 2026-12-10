#pragma once

#include "CommonLib/Network/Communication.h"

#include "ObjectRegistry.h"

namespace ServerN
{
	class ObjectRegistry;

	class Communication
	{
	private:
		ObjectRegistry _registry;

	public:

		static Communication* GetSingleton();

		void HandleMessage(FormID client, CommonLib::Network::Functions::IMessage* message);
	};
}
