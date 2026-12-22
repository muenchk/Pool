#pragma once

namespace ServerN
{
	class ObjectRegistry
	{
	private:
		/// <summary>
		/// shared pointer to the database
		/// </summary>
		std::shared_ptr<IData> _data;

		/// <summary>
		/// map of currently connected and active clients
		/// </summary>
		std::unordered_map<FormID, Ref<Network::Computer>> _connectedClients;

		struct HandleEntry
		{
			std::unordered_set<FormID> _clients;
		};
		
		/// <summary>
		/// records all forms currently in use by connected clients and the corresponding clients
		/// </summary>
		std::unordered_map<FormID, HandleEntry*> _objectClientMap;
		/// <summary>
		/// holds references to form in use by connected clients
		/// </summary>
		std::unordered_map<FormID, Ref<ISerializable>> _objectMap;

		std::unordered_map<FormID, std::unordered_set<FormID>*> _clientObjectMap;

		std::atomic_flag _registryLock = ATOMIC_FLAG_INIT;

		void AddHandle(FormID clientID, Ref<ISerializable> form);
		void AddHandle(FormID clientID, FormID formid);
		void RemoveHandle(FormID clientID, Ref<ISerializable> form);
		void RemoveHandle(FormID clientID, FormID formID);

	public:

		virtual ~ObjectRegistry();

		/// <summary>
		/// The store the forms live in. Must be set before anything else is called.
		/// </summary>
		void SetData(std::shared_ptr<IData> data);

		/// <summary>
		/// Creates a new form and aqcuires a handle for it
		/// </summary>
		/// <param name="clientID"></param>
		/// <param name="type"></param>
		/// <returns></returns>
		Ref<ISerializable> CreateForm(FormID clientID, uint64_t type);
		/// <summary>
		/// finds the form with the given formid and aqcuires a handle for it
		/// </summary>
		/// <param name="clientID"></param>
		/// <param name="formid"></param>
		/// <returns></returns>
		Ref<ISerializable> ResolveForm(FormID clientID, FormID formid);

		/// <summary>
		/// requests the deletion of the given form
		/// </summary>
		/// <param name="clientID"></param>
		/// <param name="form"></param>
		bool DeleteForm(FormID clientID, Ref<ISerializable> form);
		/// <summary>
		/// requests the deletion of the given formid
		/// </summary>
		/// <param name="clientID"></param>
		/// <param name="form"></param>
		bool DeleteForm(FormID clientID, FormID formid);

		/// <summary>
		/// Ensures that the given client has a handle for the given formID
		/// {used on reconnect to ensure all handles are intact}
		/// </summary>
		/// <param name="clientID"></param>
		/// <param name="formid"></param>
		void EnsureHandle(FormID clientID, FormID formid);
		/// <summary>
		/// Erases the handle for the given formid, held by the given client
		/// </summary>
		/// <param name="clientID"></param>
		/// <param name="formid"></param>
		void EraseHandle(FormID clientID, FormID formid);
		/// <summary>
		/// Erases all handle from the registry
		/// </summary>
		void EraseAllHandles();
		/// <summary>
		/// erases all handles held by the given client
		/// </summary>
		/// <param name="clientID"></param>
		void EraseAllHandles(FormID clientID);

		/// <summary>
		/// updates the requested form with data from [data]
		/// </summary>
		/// <param name="clientID"></param>
		/// <param name="formid"></param>
		/// <param name="data"></param>
		bool UpdateForm(FormID clientID, FormID formid, Buffer::ArrayBuffer& data);
	};
}
