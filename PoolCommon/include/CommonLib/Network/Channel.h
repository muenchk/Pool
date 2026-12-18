#pragma once

#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>

#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>

namespace asio = boost::asio;
using tcp = asio::ip::tcp;
using error_code = boost::system::error_code;


namespace CommonLib
{
	class IMessageHandler;

	namespace Network
	{
		constexpr size_t kMaxMessage = 1 << 20;  // 1 MiB per message

		// ---------------------------------------------------------------- framing
		// [4 bytes payload length, big endian][1 byte type][payload]
		// Ping/Pong are handled inside Channel and never reach the application handlers.
		enum class FrameType : uint8_t
		{
			Data = 0,
			Ping = 1,
			Pong = 2
		};

		struct Frame
		{
			FrameType type;
			unsigned char* payload = nullptr;
			size_t size = 0;
		};

		struct FrameBuffer
		{
			unsigned char* buffer = nullptr;
			size_t size = 0;
			size_t index = 0;

			void reserve(size_t sz) {
				buffer = new unsigned char[sz];
				size = sz;
			}
			void push_back(unsigned char byte) {
				if (index < size) {
					buffer[index] = byte;
					index++;
				}
			}
			void push_back(const unsigned char* buf, size_t length)
			{
				if (index + length <= size) {
					memcpy_s(buffer + index, size - index, buf, length);
					index += length;
				}
			}

			~FrameBuffer()
			{
				if (buffer != nullptr)
					delete[] buffer;
			}
		};

		inline FrameBuffer* encodeFrame(FrameType type, const unsigned char* buffer, size_t size)
		{
			const uint32_t n = static_cast<uint32_t>(size);
			FrameBuffer* out = new FrameBuffer; 
			out->reserve(5 + size);
			out->push_back(static_cast<unsigned char>((n >> 24) & 0xFF));
			out->push_back(static_cast<unsigned char>((n >> 16) & 0xFF));
			out->push_back(static_cast<unsigned char>((n >> 8) & 0xFF));
			out->push_back(static_cast<unsigned char>(n & 0xFF));
			out->push_back(static_cast<unsigned char>(type));
			if (buffer != nullptr && size > 0)
				out->push_back(buffer, size);
			return out;
		}

		template <class Stream>
		asio::awaitable<Frame> readFrame(Stream& stream, size_t maxLen)
		{
			unsigned char hdr[5];
			co_await asio::async_read(stream, asio::buffer(hdr), asio::use_awaitable);
			const uint32_t len = (uint32_t(hdr[0]) << 24) | (uint32_t(hdr[1]) << 16) |
			                     (uint32_t(hdr[2]) << 8) | uint32_t(hdr[3]);
			if (len > maxLen)
				throw std::runtime_error("frame too large");
			if (hdr[4] > static_cast<uint8_t>(FrameType::Pong))
				throw std::runtime_error("bad frame type");
			Frame f{ static_cast<FrameType>(hdr[4]), new unsigned char[len], len };
			if (len > 0)
				co_await asio::async_read(stream, asio::buffer(f.payload, f.size), asio::use_awaitable);
			co_return f;
		}

		template <class Stream>
		asio::awaitable<void> writeFrame(Stream& stream, FrameType type, const unsigned char* buffer, size_t size)
		{
			const FrameBuffer* buf = encodeFrame(type, buffer, size);
			co_await asio::async_write(stream, asio::buffer(buf->buffer, buf->size), asio::use_awaitable);
			delete buf;
		}
		template <class Stream>
		asio::awaitable<void> writeFrame(Stream& stream, FrameType type, const std::string& payload)
		{
			const FrameBuffer* buf = encodeFrame(type, reinterpret_cast<const unsigned char*>(payload.data()), payload.size());
			co_await asio::async_write(stream, asio::buffer(buf->buffer, buf->size), asio::use_awaitable);
			delete buf;
		}

		// ---------------------------------------------------------------- Deadline
		// RAII timeout: if it is still alive after `d`, `onExpire` runs (typically ch->close(),
		// which makes the pending operation fail). Destroying it cancels the timeout.
		class Deadline
		{
		public:
			Deadline(const asio::any_io_executor& ex, std::chrono::seconds d, std::function<void()> onExpire) : timer_(ex)
			{
				timer_.expires_after(d);
				timer_.async_wait([f = std::move(onExpire)](const error_code& ec) {
					if (!ec)
						f();
				});
			}
			~Deadline() { timer_.cancel(); }
			Deadline(const Deadline&) = delete;
			Deadline& operator=(const Deadline&) = delete;

		private:
			asio::steady_timer timer_;
		};

		class Channel : public std::enable_shared_from_this<Channel>
		{
		public:
			using Stream = asio::ssl::stream<tcp::socket>;
			using MessageCb = std::function<void(unsigned char* data, size_t size)>;
			using CloseCb = std::function<void()>;

			// idleTimeout:  drop the connection if no frame at all arrives for this long
			// pingInterval: send a Ping this often (0 = don't; the peer's pings are still answered)
			Channel(tcp::socket socket, asio::ssl::context& ctx, std::chrono::seconds idleTimeout,
				std::chrono::seconds pingInterval, IMessageHandler* messageHandler);
			virtual ~Channel();

			Stream& stream() { return stream_; }
			asio::any_io_executor executor() { return stream_.get_executor(); }

			// Begin the read loop (call after the TLS handshake, on the io thread).
			// onMessage is called for every application message, onClose exactly once when the
			// connection is gone (peer closed, error, timeout or close()).
			void start(CloseCb onClose);

			void send(unsigned char* buffer, size_t size);  // thread-safe, queued; throws if message > kMaxMessage
			void send(std::string& payload);          // thread-safe, queued; throws if message > kMaxMessage
			void close();                    // thread-safe

			// Ties the lifetime of an object (e.g. the ssl::context this stream was created from)
			// to the Channel, so it is guaranteed to outlive the stream.
			void keepAlive(std::shared_ptr<void> obj) { keep_ = std::move(obj); }

			void SetClientID(uint64_t clientID) { _clientID = clientID; }

			tcp::endpoint GetRemoteEndpoint() { return _endpoint; }

		private:
			static asio::awaitable<void> readLoop(std::shared_ptr<Channel> self);
			static asio::awaitable<void> writeLoop(std::shared_ptr<Channel> self);
			static asio::awaitable<void> pingLoop(std::shared_ptr<Channel> self);

			void enqueue(FrameType type, unsigned char* buffer, size_t size);
			void armIdle();
			void closeNow();  // io thread only

			std::shared_ptr<void> keep_;  // declared first => destroyed after stream_
			Stream stream_;
			asio::steady_timer idle_;
			asio::steady_timer ping_;
			std::chrono::seconds idleTimeout_;
			std::chrono::seconds pingInterval_;
			ts_deque<FrameBuffer*> outq_;
			bool writing_ = false;
			bool closed_ = false;
			CloseCb onClose_;

			IMessageHandler* _messageHandler;
			uint64_t _clientID = 0;

			tcp::endpoint _endpoint;
		};

	}
}
