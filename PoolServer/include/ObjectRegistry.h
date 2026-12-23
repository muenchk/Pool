#pragma once

#include <chrono>
#include <deque>
#include <mutex>
#include <unordered_set>
#include "CommonLib/Network/FormMessages.h"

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

		// forbidden requests per client key, and the clients that are blocked
		std::mutex _accessLock;
		std::unordered_map<uint64_t, std::deque<std::chrono::steady_clock::time_point>> _denials;
		std::unordered_set<uint64_t> _flagged;
		// ids that do not exist at all, per client key (sync noise is allowed more often than forbidden requests)
		std::unordered_map<uint64_t, std::deque<std::chrono::steady_clock::time_point>> _unknowns;
		// forms deleted recently (id -> type, time), guarded by _accessLock
		struct DeletedEntry
		{
			uint64_t type = 0;
			std::chrono::steady_clock::time_point when;
		};
		std::unordered_map<FormID, DeletedEntry> _recentlyDeleted;

		void AddHandle(FormID clientID, Ref<ISerializable> form);
		void AddHandle(FormID clientID, FormID formid);
		void RemoveHandle(FormID clientID, Ref<ISerializable> form);
		void RemoveHandle(FormID clientID, FormID formID);

	public:
		/// <summary>
		/// Who asks for a form
		/// </summary>
		struct Subject
		{
			/// <summary>
			/// a UI client (a logged in user) or an agent
			/// </summary>
			bool isUser = false;
			/// <summary>
			/// the permissions of the user (UI clients)
			/// </summary>
			uint64_t permissions = 0;
			/// <summary>
			/// the form id of the Computer of the agent (agents)
			/// </summary>
			FormID computerID = 0;
			/// <summary>
			/// Owner of the handles this client gets (they are erased with EraseAllHandles(handleID))
			/// </summary>
			FormID handleID = 0;
			/// <summary>
			/// Identity that outlives the connection, for counting forbidden requests: the Computer for an agent, a hash of the user name for a user
			/// </summary>
			uint64_t key = 0;
		};

	private:
		bool CanRead(const Subject& who, ISerializable& form);
		bool CanRead(const Subject& who, uint64_t type, FormID formid);
		/// <summary>
		/// Counts a request the client may not make (unknown = the id does not exist, otherwise the form exists but is forbidden)
		/// and flags the client when it is too many
		/// </summary>
		void CountDenial(const Subject& who, FormID formid, bool unknown = false);
		bool FindDeleted(FormID formid, uint64_t& type);

	public:
		/// <summary>
		/// Gives the client the form if it may read it (and records a handle). Internally there are four outcomes: ok, deleted
		/// (recently, and the client could have read it: answered Deleted, not counted), unknown id and forbidden form. The last two are
		/// answered alike (NotAvailable), so a client cannot find out which ids exist, but are counted apart (kMaxUnknown is more
		/// lenient than kMaxDenials). Too many within a short time block the client (Blocked) and flag it for review: from then on it
		/// gets nothing until an administrator clears the flag. "Denied" is never sent.
		/// </summary>
		CommonLib::Network::FormResult ReadForm(const Subject& who, FormID formid, Ref<ISerializable>& out);
		/// <summary>
		/// Whether the client is blocked and waits for a review
		/// </summary>
		bool IsFlagged(uint64_t key);
		/// <summary>
		/// Lifts the block (the administrator's decision) and forgets the counted requests
		/// </summary>
		void ClearFlag(uint64_t key);
		/// <summary>
		/// Forbidden requests that make a client blocked, within kDenialWindow
		/// </summary>
		static constexpr size_t kMaxDenials = 5;
		/// <summary>
		/// Requests for ids that do not exist (and were not deleted recently) that make a client blocked, within kDenialWindow.
		/// Higher than kMaxDenials because clients out of sync with each other ask for such ids honestly.
		/// </summary>
		static constexpr size_t kMaxUnknown = 40;
		/// <summary>
		/// How long and how many deleted forms are remembered so that clients are told "Deleted"
		/// </summary>
		static constexpr std::chrono::hours kDeletedKeep{ 24 };
		static constexpr size_t kMaxDeletedKept = 8192;
		/// <summary>
		/// Remembers that a form was deleted (called from the data's delete callback)
		/// </summary>
		void NoteDeleted(FormID formid, uint64_t type);
		static constexpr std::chrono::minutes kDenialWindow{ 10 };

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
