#pragma once

#include "CommonLib/Serializable.h"

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace CommonLib
{
	class ISettings;
	class TaskController;
	class Data;
	class IData;
	class IFunction;

	/// Not thread safe: one resolver per thread / load operation
	class LoadResolver
	{
	public:
		LoadResolver(IData* data) :
			_data(data) {}
		LoadResolver(const LoadResolver&) = delete;
		LoadResolver& operator=(const LoadResolver&) = delete;

		using TaskFn = std::function<void()>;

		class TaskDelegate
		{
		public:
			virtual void Run() = 0;
			virtual void Dispose() = 0;
		};

		/// <summary>
		/// returns the currently active task
		/// </summary>
		const std::string& GetCurrent() const { return _current; }
		/// <summary>
		/// sets the currently active task
		/// </summary>
		void SetCurrent(std::string_view str) { _current.assign(str); }  // reuses the capacity

		std::shared_ptr<ISettings> GetSettings();
		Ref<TaskController> GetTaskController();
		Ref<ISerializable> ResolveFormIDRaw(FormID formid);
		/// <summary>
		/// Resolvesa given form id to the specified class. If the form does not exist or is not of the specified type, the function returns nullptr
		/// </summary>
		template <class T, typename = std::enable_if<std::is_base_of<ISerializable, T>::value>>
		Ref<T> ResolveFormID(FormID formid)
		{
			auto form = ResolveFormIDRaw(formid);
			if (form)
				return form->As<T>();
			else
				return nullptr;
		}

		bool ResetTasks();

		/// <summary>
		/// adds task to queue. Lambdas are stored inline, without std::function
		/// </summary>
		template <class F>
			requires std::invocable<std::decay_t<F>&>
		void AddTask(F&& a_task)
		{
			_tasks.Push(std::forward<F>(a_task));
		}
		void AddTask(TaskDelegate* a_task) { _tasks.Push(a_task); }

		/// <summary>
		/// adds a task to the late queue
		/// </summary>
		template <class F>
			requires std::invocable<std::decay_t<F>&>
		void AddLateTask(F&& a_task)
		{
			_latetasks.Push(std::forward<F>(a_task));
		}
		void AddLateTask(TaskDelegate* a_task) { _latetasks.Push(a_task); }

		std::shared_ptr<IData> GetData();

		bool IsFinalSave() const { return _finalSave; }
		void SetFinalSave(bool final = true) { _finalSave = final; }

		size_t TaskCount() const { return _tasks.Size() + _latetasks.Size(); }
		size_t TaskCountEarly() const { return _tasks.Size(); }
		size_t TaskCountLate() const { return _latetasks.Size(); }

		/// <summary>
		/// Executes all tasks waiting in the queue
		/// </summary>
		/// <param name="progress">variable incremented and overwritten for each resolved task</param>
		void ResolveEarly(uint64_t& progress);
		/// <summary>
		/// Executes all tasks waiting in the late queue
		/// </summary>
		/// <param name="progress">variable incremented and overwritten for each resolved task</param>
		void ResolveLate(uint64_t& progress);

		std::shared_ptr<IFunction> CreateFunction(uint64_t functionType);
		std::shared_ptr<IFunction> CreateFunction(Buffer::ArrayBuffer& buffer);

	private:
		/// FIFO of callables, packed back to back into chunks.
		/// No allocation while empty, nothing ever moves, chunks are freed as soon as their tasks are done.
		class TaskQueue
		{
		public:
			TaskQueue() = default;
			TaskQueue(const TaskQueue&) = delete;
			TaskQueue& operator=(const TaskQueue&) = delete;
			~TaskQueue()
			{
				while (_count > 0)
					Next(false);  // dispose without running
				FreeAll();
			}

			size_t Size() const { return _count; }

			void Push(TaskDelegate* task)
			{
				Emplace<TaskDelegate*>(
					[](void* payload, bool run) {
						TaskDelegate* del = *static_cast<TaskDelegate**>(payload);
						struct Guard
						{
							TaskDelegate* d;
							~Guard() { d->Dispose(); }
						} guard{ del };
						if (run)
							del->Run();
					},
					task);
			}

			template <class F>
			void Push(F&& task)
			{
				using Fn = std::decay_t<F>;
				Emplace<Fn>(
					[](void* payload, bool run) {
						Fn* fn = std::launder(static_cast<Fn*>(payload));
						struct Guard
						{
							Fn* f;
							~Guard() { std::destroy_at(f); }
						} guard{ fn };
						if (run)
							std::invoke(*fn);
					},
					std::forward<F>(task));
			}

			/// runs (or only disposes) the oldest task. Tasks may add tasks and even resolve recursively
			void Next(bool run)
			{
				while (_offset == _head->used) {
					Chunk* old = std::exchange(_head, _head->next);
					_offset = 0;
					if (old->live == 0)
						Free(old);  // otherwise a task in it is still running
				}
				Chunk* chunk = _head;
				Node* node = std::launder(reinterpret_cast<Node*>(chunk->Bytes() + _offset));
				_offset += node->size;
				_count--;
				// also runs if the task throws
				struct Finish
				{
					TaskQueue* q;
					Chunk* c;
					~Finish() { q->Finished(c); }
				} finish{ this, chunk };
				node->op(node + 1, run);
			}

		private:
			struct alignas(std::max_align_t) Node
			{
				void (*op)(void* payload, bool run);
				uint32_t size;
			};
			struct alignas(std::max_align_t) Chunk
			{
				Chunk* next = nullptr;
				uint32_t capacity = 0;
				uint32_t used = 0;
				uint32_t live = 0;  // tasks pushed and not finished
				std::byte* Bytes() { return reinterpret_cast<std::byte*>(this + 1); }
			};

			static constexpr uint32_t kFirstChunk = 256;
			static constexpr uint32_t kMaxChunk = 64 * 1024;

			template <class T, class U>
			void Emplace(void (*op)(void*, bool), U&& value)
			{
				static_assert(alignof(T) <= alignof(std::max_align_t), "over-aligned captures are not supported");
				constexpr size_t align = alignof(std::max_align_t);
				constexpr uint32_t size = static_cast<uint32_t>((sizeof(Node) + sizeof(T) + align - 1) & ~(align - 1));

				if (!_tail || _tail->capacity - _tail->used < size)
					Grow(size);
				std::byte* at = _tail->Bytes() + _tail->used;
				::new (at + sizeof(Node)) T(std::forward<U>(value));  // if this throws, nothing is committed
				::new (at) Node{ op, size };
				_tail->used += size;
				_tail->live++;
				_count++;
			}

			void Grow(uint32_t size)
			{
				uint32_t capacity = _tail ? std::min(_tail->capacity * 2, kMaxChunk) : kFirstChunk;
				capacity = std::max(capacity, size);
				Chunk* chunk = ::new (::operator new(sizeof(Chunk) + capacity)) Chunk{};
				chunk->capacity = capacity;
				if (_tail)
					_tail->next = chunk;
				else
					_head = chunk;
				_tail = chunk;
			}

			void Finished(Chunk* chunk)
			{
				if (--chunk->live != 0)
					return;
				if (chunk != _head)
					Free(chunk);
				else if (_count == 0)
					FreeAll();
			}

			static void Free(Chunk* chunk) { ::operator delete(chunk); }

			void FreeAll()
			{
				while (_head)
					Free(std::exchange(_head, _head->next));
				_tail = nullptr;
				_offset = 0;
			}

			Chunk* _head = nullptr;
			Chunk* _tail = nullptr;
			uint32_t _offset = 0;  // next task in _head
			size_t _count = 0;
		};

		void Resolve(TaskQueue& queue, uint64_t& progress);

		IData* _data = nullptr;
		std::string _current;
		TaskQueue _tasks;
		TaskQueue _latetasks;
		bool _finalSave = false;
	};
}
