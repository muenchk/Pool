#include "CommonLib/Network/Communication.h"
#include "CommonLib/Data.h"

namespace CommonLib
{
	namespace Network
	{
		void RegisterCommonCommunicationFunctions(std::shared_ptr<IData> data)
		{
			//data->RegisterFunctionFactory(...);
		}


		namespace Functions
		{
			size_t IRequestParameter::GetDataSize()
			{
				return 4    // version
				       + 8  // function type
				       + 1  // message type (request vs. post)
					;
			}
			bool IRequestParameter::ReadData(Buffer::ArrayBuffer& buffer)
			{
				return false;
			}
			bool IRequestParameter::WriteData(Buffer::ArrayBuffer& buffer)
			{
				SAVE_WRITE()
			}
			size_t IResponseContent::GetDataSize()
			{
				return size_t();
			}
			bool IResponseContent::ReadData(Buffer::ArrayBuffer& buffer)
			{
				return false;
			}
			bool IResponseContent::WriteData(Buffer::ArrayBuffer& buffer)
			{
				return false;
			}
		}
	}
}
