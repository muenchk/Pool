#include "CommonLib/Network/Channel.h"
#include "CommonLib/Logging.h"
#include "CommonLib/IMessageHandler.h"



namespace CommonLib
{
	namespace Network
	{

		namespace
		{
			tcp::endpoint remoteOf(tcp::socket& s)
			{
				error_code ec;
				auto ep = s.remote_endpoint(ec);  // not connected yet (client side) => default endpoint
				return ec ? tcp::endpoint() : ep;
			}
		}

		Channel::Channel(tcp::socket socket, asio::ssl::context& ctx, std::chrono::seconds idleTimeout,
			std::chrono::seconds pingInterval, IMessageHandler* messageHandler) : _endpoint(remoteOf(socket)),
												 stream_(std::move(socket), ctx),
												 idle_(stream_.get_executor()),
												 ping_(stream_.get_executor()),
												 idleTimeout_(idleTimeout),
																				  pingInterval_(pingInterval),
																				  _messageHandler(messageHandler)
		{
		}

		Channel::~Channel()
		{
		}

		void Channel::start(CloseCb onClose)
		{
			onClose_ = std::move(onClose);
			armIdle();
			asio::co_spawn(executor(), readLoop(shared_from_this()), asio::detached);
			if (pingInterval_.count() > 0)
				asio::co_spawn(executor(), pingLoop(shared_from_this()), asio::detached);
		}

		void Channel::send(unsigned char* buffer, size_t size)
		{
			if (size > kMaxMessage)
				throw std::length_error("message too large");
			enqueue(FrameType::Data, buffer, size);
		}

		void Channel::send(std::string& payload)
		{
			if (payload.size() > kMaxMessage)
				throw std::length_error("message too large");
			enqueue(FrameType::Data, reinterpret_cast<unsigned char*>(payload.data()), payload.size());
		}

		void Channel::close()
		{
			asio::post(executor(), [self = shared_from_this()] { self->closeNow(); });
		}

		void Channel::closeNow()
		{
			if (closed_)
				return;
			closed_ = true;
			error_code ec;
			stream_.lowest_layer().close(ec);  // aborts every pending read/write -> loops end
			idle_.cancel();
			ping_.cancel();
		}

		void Channel::armIdle()
		{
			if (closed_)
				return;
			idle_.expires_after(idleTimeout_);  // also cancels the previous wait
			idle_.async_wait([self = shared_from_this()](const error_code& ec) {
				if (!ec) {
					logwarn("[{}::{}] idle timeout, dropping connection", self->_endpoint.address().to_string(), self->_endpoint.port());
					self->closeNow();
				}
			});
		}

		// Frames are encoded on the caller's thread, then handed to the io thread.
		void Channel::enqueue(FrameType type, unsigned char* buffer, size_t size)
		{
			asio::post(executor(), [self = shared_from_this(), frame = encodeFrame(type, buffer, size)]() mutable {
				if (self->closed_)
					return;
				self->outq_.push_back(std::move(frame));
				if (!self->writing_) {  // exactly one writer coroutine at a time
					self->writing_ = true;
					asio::co_spawn(self->executor(), writeLoop(self), asio::detached);
				}
			});
		}

		asio::awaitable<void> Channel::writeLoop(std::shared_ptr<Channel> self)
		{
			while (!self->outq_.empty() && !self->closed_) {
				FrameBuffer* frame = self->outq_.front();
				self->outq_.pop_front();
				error_code ec;
				co_await asio::async_write(self->stream_, asio::buffer(frame->buffer, frame->size),
					asio::redirect_error(asio::use_awaitable, ec));
				delete frame;
				if (ec) {
					self->closeNow();
					break;
				}
			}
			self->writing_ = false;
		}

		asio::awaitable<void> Channel::pingLoop(std::shared_ptr<Channel> self)
		{
			while (!self->closed_) {
				error_code ec;
				self->ping_.expires_after(self->pingInterval_);
				co_await self->ping_.async_wait(asio::redirect_error(asio::use_awaitable, ec));
				if (ec || self->closed_)
					break;
				self->enqueue(FrameType::Ping, nullptr, 0);
			}
		}

		asio::awaitable<void> Channel::readLoop(std::shared_ptr<Channel> self)
		{
			try {
				for (;;) {
					Frame f = co_await readFrame(self->stream_, kMaxMessage);
					self->armIdle();  // any traffic proves the peer is alive
					if (f.type == FrameType::Ping) {
						self->enqueue(FrameType::Pong, nullptr, 0);
					} else if (f.type == FrameType::Data && self->_messageHandler) {
						try {
							self->_messageHandler->ReceivedMessage(self->_clientID, f.payload, f.size);
						} catch (const std::exception& e) {
							logwarn("[{}::{}] message handler threw: {}", self->_endpoint.address().to_string(), self->_endpoint.port(), e.what());
						}
					}
				}
			} catch (const std::exception&) {
				// EOF, I/O error, oversized frame, or close() - all end the connection the same way
			}

			self->closeNow();
			CloseCb cb = std::move(self->onClose_);
			self->onClose_ = nullptr;
			if (cb) {
				try {
					cb();
				} catch (const std::exception& e) {
					logwarn("[{}::{}] close handler threw: {}", self->_endpoint.address().to_string(), self->_endpoint.port(), e.what());
				}
			}
		}

	}
}
