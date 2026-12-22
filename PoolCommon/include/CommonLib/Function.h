/*
* Copyright		@Kai Münch		2026
* This is a preexisting file.
*/

#pragma once

#include <unordered_map>
#include <functional>
#include <cstdint>
#include <memory>

#include "CommonLib/BufferOperations.h"

namespace CommonLib
{
	class LoadResolver;
	class IData;

	enum class FunctionType
	{
		Light,
		Medium,
		Heavy,
	};

	class IFunction
	{
	public:
		/// <summary>
		/// Runs the function
		/// </summary>
		virtual void Run() = 0;
		/// <summary>
		/// Deletes the object and resets all internal variables and pointers
		/// </summary>
		virtual void Dispose() = 0;
		/// <summary>
		/// Reads the object information from the given buffer
		/// </summary>
		/// <param name="buffer"></param>
		/// <param name="offset"></param>
		/// <param name="length"></param>
		/// <returns></returns>
		virtual bool ReadData(Buffer::ArrayBuffer& buffer, LoadResolver* resolver) = 0;
		/// <summary>
		/// Writes the object information to the given buffer
		/// </summary>
		/// <param name="buffer"></param>
		/// <param name="offset"></param>
		/// <returns></returns>
		virtual bool WriteData(Buffer::ArrayBuffer& buffer);
		/// <summary>
		/// Writes the object information to the given buffer
		/// </summary>
		/// <param name="buffer"></param>
		/// <param name="offset"></param>
		/// <returns></returns>
		virtual unsigned char* GetData(size_t& size);
		/// <summary>
		/// Returns the byte length of this object
		/// </summary>
		/// <returns></returns>
		virtual size_t GetLength();

		static uint64_t GetTypeStatic() { return 0; };
		virtual uint64_t GetType() = 0;

		virtual FunctionType GetFunctionType() = 0;

		virtual std::shared_ptr<IFunction> DeepCopy() = 0;

		template <class T, typename = std::enable_if<std::is_base_of<IFunction, T>::value>>
		T* As()
		{
			if (T::GetTypeStatic() == GetType())
				return dynamic_cast<T*>(this);
			else
				return nullptr;
		}

		template <class T, typename = std::enable_if<std::is_base_of<IFunction, T>::value>>
		static std::shared_ptr<T> Create()
		{
			return dynamic_pointer_cast<T>(T::Create());
		}

		virtual const char* GetName() = 0;

		/// <summary>
		/// Whether Run() can carry on from the state value saved with this function (see GetState).
		/// A function that returns false starts over, with state 0, when it is loaded from a save.
		/// Within one session a function that was frozen at a checkpoint always carries on where it was, resumable or not.
		/// </summary>
		virtual bool Resumable() { return false; }

		/// <summary>
		/// Whether the TaskController writes this function into a save. Functions that only make sense in this session
		/// (handlers of a live connection, periodic checks) return false and are recreated by the program after loading.
		/// </summary>
		virtual bool Savable() { return true; }

		/// <summary>
		/// Internal state machine value of the function. It is saved by the TaskController (not by WriteData), so a resumable
		/// function only has to switch on GetState() at the start of Run(), call SetState() when it has reached the next
		/// step, and keep everything it needs to continue in its own saved members.
		/// The TaskController saves a function only while all tasks are stopped at a checkpoint, a wait or a yield, so the
		/// state value and the members are consistent.
		/// </summary>
		uint16_t GetState() const { return _state; }
		void SetState(uint16_t state) { _state = state; }

	private:
		uint16_t _state = 0;
	};

	class IFunctionFactory
	{
	public:
		virtual std::shared_ptr<IFunction> CreateFunction(IData* data) = 0;
	};
}
