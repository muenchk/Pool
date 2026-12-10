#include "Communication.h"

namespace ServerN
{
	Communication* Communication::GetSingleton()
	{
		static Communication comm;
		return std::addressof(comm);
	}
	void Communication::HandleMessage(FormID client, CommonLib::Network::Functions::IMessage* message)
	{
		switch (message->FunctionType()) {

		}
	}
}
