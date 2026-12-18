#pragma once
// Tiny binary (de)serialisation helpers for the handshake / enrollment messages.
// Big endian, length-prefixed blobs, strict bounds checking (input is untrusted).
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace CommonLib
{
	namespace Network
	{
		class WireWriter
		{
		public:
			WireWriter& u8(uint8_t v) { buf_.push_back(static_cast<char>(v)); return *this; }
			WireWriter& u16(uint16_t v) { for (int s = 8; s >= 0; s -= 8) buf_.push_back(static_cast<char>((v >> s) & 0xFF)); return *this; }
			WireWriter& u32(uint32_t v) { for (int s = 24; s >= 0; s -= 8) buf_.push_back(static_cast<char>((v >> s) & 0xFF)); return *this; }
			WireWriter& u64(uint64_t v) { for (int s = 56; s >= 0; s -= 8) buf_.push_back(static_cast<char>((v >> s) & 0xFF)); return *this; }
			WireWriter& raw(std::string_view b) { buf_.append(b); return *this; }
			WireWriter& blob(std::string_view b)  // u32 length + bytes
			{
				if (b.size() > 0xFFFFFFFFull) throw std::length_error("blob too large");
				u32(static_cast<uint32_t>(b.size()));
				return raw(b);
			}
			const std::string& str() const { return buf_; }
			std::string take() { return std::move(buf_); }

		private:
			std::string buf_;
		};

		class WireReader
		{
		public:
			explicit WireReader(std::string_view in) : in_(in) {}

			uint8_t u8() { need(1); return static_cast<uint8_t>(in_[pos_++]); }
			uint16_t u16() { need(2); uint16_t v = 0; for (int i = 0; i < 2; ++i) v = static_cast<uint16_t>((v << 8) | static_cast<uint8_t>(in_[pos_++])); return v; }
			uint32_t u32() { need(4); uint32_t v = 0; for (int i = 0; i < 4; ++i) v = (v << 8) | static_cast<uint8_t>(in_[pos_++]); return v; }
			uint64_t u64() { need(8); uint64_t v = 0; for (int i = 0; i < 8; ++i) v = (v << 8) | static_cast<uint8_t>(in_[pos_++]); return v; }
			std::string raw(size_t n) { need(n); std::string s(in_.substr(pos_, n)); pos_ += n; return s; }
			std::string blob(size_t maxLen = 1 << 20)
			{
				const uint32_t n = u32();
				if (n > maxLen) throw std::runtime_error("malformed message (blob too large)");
				return raw(n);
			}
			std::pair<size_t, size_t> blobraw(size_t maxLen = 1 << 20)
			{
				const uint32_t n = u32();
				if (n > maxLen)
					throw std::runtime_error("malformed message (blob too large)");
				need(n);
				size_t tmp = pos_;
				pos_ += n;
				return { tmp, n };  // offset of the first payload byte (before advancing), and its length
			}
			size_t remaining() const { return in_.size() - pos_; }
			void expectEnd() const { if (pos_ != in_.size()) throw std::runtime_error("malformed message (trailing data)"); }

		private:
			void need(size_t n) const { if (in_.size() - pos_ < n) throw std::runtime_error("malformed message (truncated)"); }
			std::string_view in_;
			size_t pos_ = 0;
		};
	}
}
