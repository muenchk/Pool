#include "Communication.h"
#include "MessageHandler.h"
#include "client.h"

#include "CommonLib/Network/Communication.h"

#pragma push_macro("SendMessage")
#undef SendMessage

using ArrayBuffer = CommonLib::Buffer::ArrayBuffer;

namespace ClientN
{
	MessageHandler* MessageHandler::GetSingleton()
	{
		static MessageHandler handler;
		return std::addressof(handler);
	}
	void MessageHandler::StartAsyncHandler()
	{
		if (handler != nullptr) {
			// if the thread is there, then destroy and delete it
			// if it is joinable and not running it has already finished, but needs to be joined before
			// it can be destroyed savely
			handler->request_stop();
			handler->detach();
			handler->~jthread();
			delete handler;
			handler = nullptr;
		}
		handler = new std::jthread(std::bind(&MessageHandler::AsyncHandler, this, std::placeholders::_1));
	}
	void MessageHandler::StopAsyncHandler()
	{
		if (handler != nullptr) {
			handler->request_stop();
			handler->detach();
			handler->~jthread();
			delete handler;
			handler = nullptr;
		}
	}
	void MessageHandler::AsyncHandler(std::stop_token stop)
	{
		auto communication = Communication::GetSingleton();
		while (stop.stop_requested() == false) {
			// main loop for writing logs
			std::unique_lock<std::mutex> guard(_queueMutex);
			_queueWait.wait_for(guard, std::chrono::milliseconds(100), [&] { return _queue.empty() == false; });
			auto top = _queue.get_pop_front();
			if (top.has_value()) {
				Message message = top.value();
				ArrayBuffer buffer(message.data + message.offset, 0, message.size); // add offset otherwise adjust size

				// IS THERE SOME OTHER INFORMATION IN THIS FRAME?

				std::unique_ptr<CommonLib::Network::Functions::IMessage> imessage(CommonLib::Network::FunctionRegistry::CreateMessage(buffer));
				if (imessage) {
					communication->HandleMessage(imessage.get(), message.verified);
				}

				delete message.data;
			}
		}
	}
	void MessageHandler::ReceivedMessage(uint64_t clientID, unsigned char* data, size_t size)
	{
		Message mes;
		mes.data = data;
		mes.size = size;
		_queue.push_back(mes);
		_queueWait.notify_one();
	}
	void MessageHandler::ReceivedVerifiedMessage(uint64_t clientID, unsigned char* data, size_t size, size_t offset)
	{
		Message mes;
		mes.data = data;
		mes.size = size;
		mes.offset = offset;
		mes.verified = true;
		_queue.push_back(mes);
		_queueWait.notify_one();

		loginfo("TASK: {}", std::string_view{(char*) data + offset, size });
	}
	bool MessageHandler::SendMessage(FormID clientFormID, unsigned char* data, size_t size)
	{
		if (auto conn = connection.load(); conn) {
			conn->send(data, size);
			return true;
		}
		return false;
	}
	void MessageHandler::SetClientConnection(std::shared_ptr<ClientConnection> conn)
	{
		connection = conn;
	}
}

#pragma pop_macro("SendMessage")
