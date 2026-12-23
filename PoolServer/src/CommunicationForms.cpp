// Requests for forms. Clients and agents get forms from here (DataClient on their side); who may read what is decided by ObjectRegistry.

#include "Communication.h"
#include "MessageHandler.h"
#include "UserManager.h"
#include "CommonLib/Network/FormMessages.h"

#pragma push_macro("SendMessage")
#undef SendMessage

using ServerFunctions = CommonLib::Network::ServerFunctions;

using namespace CommonLib::Network;
using namespace CommonLib::Network::Functions;

namespace ServerN
{
	// builds the answer for [who]; [ok] false: nobody to answer
	static bool Serialize(const Ref<ISerializable>& form, std::string& out)
	{
		form->LockRead();
		bool ok = false;
		try {
			Buffer::ArrayBuffer buffer(form->GetDataSize());
			ok = form->WriteData(buffer);
			if (ok)
				out.assign(reinterpret_cast<const char*>(buffer.GetBuffer().first), buffer.SizeWritten());
		} catch (const std::exception& e) {
			logwarn("Form {} could not be serialized: {}", Utility::GetHex(form->GetFormID()), e.what());
		}
		form->UnlockRead();
		return ok;
	}

	void Communication::Handler_RequestForm(uint64_t connectionID, bool isUser, FormID computerID, IMessage* message)
	{
		auto mes = dynamic_cast<Functions::Client::RequestFormRequest*>(message);
		if (!mes)
			return;

		Functions::Server::RequestFormResponse response;
		response.correspondenceID = mes->correspondenceID;
		response.formid = mes->formid;

		ObjectRegistry::Subject who;
		who.isUser = isUser;
		if (isUser) {
			auto session = UserManager::GetSingleton()->Authorize(connectionID);
			if (session.result != UserResult::Ok) {
				response.result = FormResult::NotLoggedIn;
				SendToConnection(connectionID, response);
				return;
			}
			who.permissions = session.permissions;
			who.handleID = connectionID;
			// a user is the same user on every connection
			who.key = (uint64_t(1) << 63) | (std::hash<std::string>{}(UserManager::GetSingleton()->SessionName(connectionID)) >> 1);
		} else {
			who.computerID = computerID;
			who.handleID = computerID;
			who.key = computerID;
		}

		Ref<ISerializable> form;
		response.result = _registry.ReadForm(who, mes->formid, form);
		if (response.result == FormResult::Ok && !Serialize(form, response.data))
			response.result = FormResult::ServerError;

		if (isUser)
			SendToConnection(connectionID, response);
		else
			SendMessage(computerID, &response);
	}

	void Communication::ReleaseConnection(uint64_t connectionID)
	{
		_registry.EraseAllHandles(connectionID);
	}
}

#pragma pop_macro("SendMessage")
