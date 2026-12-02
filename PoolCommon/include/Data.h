#pragma once

#include "Serializable.h"

namespace CommonLib
{
	class Data
	{
	private:
		/// <summary>
		/// central hashmap for storing forms
		/// </summary>
		boost::unordered_map<FormID, Ref<ISerializable>> _hashmap;
		/// <summary>
		/// lock for the central hashmap
		/// </summary>
		std::shared_mutex _hashmapLock;

		/// <summary>
		/// List of forms that could not be immediately be deleted
		/// </summary>
		std::deque<Ref<ISerializable>> _deletequeue;

		/// <summary>
		/// number of reeserved form ids
		/// </summary>
		uint64_t _reservedFormIDs = 1000000;
		/// <summary>
		/// formid given to the next form that is created
		/// </summary>
		uint64_t _nextFormID = _reservedFormIDs;
		/// <summary>
		/// lock for giving form ids 
		/// </summary>
		std::atomic_flag _nextFormIDLock = ATOMIC_FLAG_INIT;

		/// <summary>
		/// creates a new form without registering it
		/// </summary>
		/// <typeparam name="T"></typeparam>
		/// <typeparam name=""></typeparam>
		/// <returns></returns>
		template <class T, typename = std::enable_if<std::is_base_of<ISerializable, T>::value>>
		Ref<T> MakeForm()
		{
			return new T();
		}

	public:
		void Init();

		static Data* GetSingleton();

		void DeleteForm(Ref<ISerializable> form);

		/// <summary>
		/// Creates a new form and registers it with the storage
		/// </summary>
		/// <typeparam name="T">The type of form to be created</typeparam>
		/// <typeparam name=""></typeparam>
		/// <returns></returns>
		template <class T, typename = std::enable_if<std::is_base_of<ISerializable, T>::value>>
		Ref<T> CreateForm()
		{
			auto form = MakeForm<T>();
			FormID formid = 0;
			{
				Spinlock guard(_nextFormIDLock);
				formid = _nextFormID++;
			}
			form->SetFormID(formid);
			{
				std::unique_lock<std::shared_mutex> guard(_hashmapLock);
				_hashmap.insert_or_assign(formid, dynamic_pointer_cast<ISerializable>(form));
			}
			form->SetChanged();
			return ptr;
		}

		/// <summary>
		/// Registers an exsting form with the storage (optionally gives the form a new form id)
		/// </summary>
		/// <typeparam name="T">Type of form to be registered</typeparam>
		/// <typeparam name=""></typeparam>
		/// <param name="form">The form to be registered</param>
		/// <param name="needsFormID">Whether the form needs an id before it is registered</param>
		/// <returns></returns>
		template <class T, typename = std::enable_if<std::is_base_of<ISerializable, T>::value>>
		bool RegisterForm(Ref<T> form, bool needsFormID = false)
		{
			if (form) {
				if (needsFormID || form->GetFormID() == 0) {
					FormID formid = 0;
					{
						Spinlock guard(_nextFormIDLock);
						formid = _nextFormID++;
					}
					form->SetFormID(formid);
				}

				std::unique_lock<std::shared_mutex> guard(_hashmapLock);
				_hashmap.insert_or_assign(form->GetFormID(), dynamic_pointer_cast<ISerializable>(form));

				return true;
			}
			return false;
		}

		template <class T, typename = std::enable_if<std::is_base_of<ISerializable, T>::value>>
		bool DeleteForm(Ref<T> form, bool queueDeletetion = true)
		{
			if (form) {
				if (form->CanDelete()) {
					// if the form is in an earlier save file we cannot delete it right now but instead need to save that the form was deleted. We can delete it after the next save
					if (form->WasSaved() == false) {
						std::unique_lock<std::shared_mutex> guard(_hashmapLock);

						form->SetFlag(ISerializable::SerializableFlags::Deleted);

						form->Clear();
						_hashmap.erase(form->GetFormID());
					} else {
						form->SetFlag(ISerializable::SerializableFlags::Deleted);
					}
					return true;
				} else {
					// save that the form should be deleted
					if (queueDeletetion)
						_deletequeue.push_back(form);
				}
			} else {
				return false;
			}
		}
	};
}
