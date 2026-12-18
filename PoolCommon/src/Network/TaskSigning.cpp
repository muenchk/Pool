#include "CommonLib/Network/TaskSigning.h"

#include "CommonLib/Network/Channel.h"
#include "CommonLib/Network/Common.h"
#include "CommonLib/Network/FileUtil.h"
#include "CommonLib/Network/Wire.h"

#include <openssl/evp.h>
#include <openssl/pem.h>

#include <algorithm>

namespace CommonLib
{
	namespace Network
	{
		namespace
		{
			constexpr char kDomain[] = "fleet-task-v2";
			constexpr auto kMaxLifetime = std::chrono::hours(24 * 7);
			constexpr uint64_t kSkewSeconds = 120;

			uint64_t nowSeconds()
			{
				return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count());
			}
			uint64_t nowMicros()
			{
				return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
			}
			std::string bioStr(BIO* b)
			{
				char* p = nullptr;
				long n = BIO_get_mem_data(b, &p);
				return std::string(p, static_cast<size_t>(n));
			}
			void checkName(const std::string& n)
			{
				if (n.empty() || n.size() > 64 || n.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-") != std::string::npos)
					throw std::runtime_error("invalid task key name");
			}
			std::string edSign(EVP_PKEY* key, const std::string& msg)
			{
				std::unique_ptr<EVP_MD_CTX, D<EVP_MD_CTX_free>> md(EVP_MD_CTX_new());
				size_t len = 0;
				if (!md || EVP_DigestSignInit(md.get(), nullptr, nullptr, nullptr, key) != 1 ||
					EVP_DigestSign(md.get(), nullptr, &len, reinterpret_cast<const unsigned char*>(msg.data()), msg.size()) != 1)
					throw std::runtime_error("Ed25519 signing failed: " + sslErrors());
				std::string sig(len, '\0');
				if (EVP_DigestSign(md.get(), reinterpret_cast<unsigned char*>(sig.data()), &len,
					    reinterpret_cast<const unsigned char*>(msg.data()), msg.size()) != 1)
					throw std::runtime_error("Ed25519 signing failed: " + sslErrors());
				sig.resize(len);
				return sig;
			}
			bool edVerify(EVP_PKEY* key, const std::string& msg, const std::string& sig)
			{
				std::unique_ptr<EVP_MD_CTX, D<EVP_MD_CTX_free>> md(EVP_MD_CTX_new());
				const bool ok = md && EVP_DigestVerifyInit(md.get(), nullptr, nullptr, nullptr, key) == 1 &&
				                EVP_DigestVerify(md.get(), reinterpret_cast<const unsigned char*>(sig.data()), sig.size(),
					                reinterpret_cast<const unsigned char*>(msg.data()), msg.size()) == 1;
				ERR_clear_error();
				return ok;
			}
		}

		TaskSigner TaskSigner::loadOrCreate(const std::filesystem::path& dir, const std::string& keyName)
		{
			checkName(keyName);
			std::filesystem::create_directories(dir);
			const auto edFile = dir / (keyName + ".ed.key");
			PKey ed;
			if (std::filesystem::exists(edFile)) {
				Bio b(BIO_new_file(edFile.string().c_str(), "r"));
				ed.reset(b ? PEM_read_bio_PrivateKey(b.get(), nullptr, nullptr, nullptr) : nullptr);
				if (!ed)
					throw std::runtime_error("cannot read " + edFile.string() + ": " + sslErrors());
			} else {
				ed.reset(EVP_PKEY_Q_keygen(nullptr, nullptr, "ED25519"));
				if (!ed)
					throw std::runtime_error("cannot generate Ed25519 key: " + sslErrors());
				Bio b(BIO_new(BIO_s_mem()));
				if (!PEM_write_bio_PrivateKey(b.get(), ed.get(), nullptr, nullptr, 0, nullptr, nullptr))
					throw std::runtime_error("cannot encode Ed25519 key");
				writeFile(edFile, bioStr(b.get()), 0600);
				loginfo("[tasks] generated task signing keys '{}' in {} - consider keeping them offline", keyName, dir.string());
			}
			PqKey pq = PqKey::loadOrCreate(dir / (keyName + ".pq.key"));

			Bio pb(BIO_new(BIO_s_mem()));
			if (!PEM_write_bio_PUBKEY(pb.get(), ed.get()))
				throw std::runtime_error("cannot encode Ed25519 public key");
			writeFile(dir / (keyName + ".ed.pub"), bioStr(pb.get()), 0644);
			writeFile(dir / (keyName + ".pq.pub"), pq.publicKeyPem(), 0644);
			return TaskSigner(keyName, std::move(ed), std::move(pq));
		}

		std::string TaskSigner::sign(const std::string& agentName, const unsigned char* payload, size_t length, std::chrono::seconds ttl)
		{
			if (ttl.count() <= 0 || ttl > kMaxLifetime)
				throw std::invalid_argument("task ttl out of range");
			if (!payload && length != 0)
				throw std::invalid_argument("null task payload with non-zero length");
			if (length > kMaxMessage)
				throw std::length_error("task payload too large");
			lastSeq_ = std::max(lastSeq_ + 1, nowMicros());  // strictly increasing, also across restarts
			const uint64_t issued = nowSeconds();
			const std::string body = WireWriter()
				.blob(name_)
				.blob(agentName)
				.u64(issued)
				.u64(issued + static_cast<uint64_t>(ttl.count()))
				.u64(lastSeq_)
				.blob(std::string_view(reinterpret_cast<const char*>(payload), length))
				.take();
			const std::string toSign = std::string(kDomain) + '\0' + body;
			return std::string(kTaskPrefix) + WireWriter().blob(body).blob(edSign(ed_.get(), toSign)).blob(pq_.sign(toSign)).take();
		}

		TaskVerifier::TaskVerifier(std::filesystem::path dir) : dir_(std::move(dir)) {}

		bool TaskVerifier::enabled() const
		{
			std::error_code ec;
			if (!std::filesystem::is_directory(dir_ / "task_keys", ec))
				return false;
			for (const auto& e : std::filesystem::directory_iterator(dir_ / "task_keys", ec))
				if (e.path().extension() == ".pub")
					return true;
			return false;
		}

		std::pair<size_t, size_t> TaskVerifier::verifyRed(unsigned char* messageData, size_t length, const std::string ownAgentName)
		{
			return verify(messageData, length, ownAgentName);
		}

		std::pair<size_t, size_t> TaskVerifier::verify(unsigned char* messageData, size_t length, const std::string& ownAgentName)
		{
			if (!messageData || length == 0)
				throw std::runtime_error("not a task message");
			const std::string_view message(reinterpret_cast<const char*>(messageData), length);
			if (message.substr(0, kTaskPrefixLength) != std::string_view(kTaskPrefix))
				throw std::runtime_error("not a task message");

			WireReader outer(message.substr(kTaskPrefixLength));
			const std::string body = outer.blob(kMaxMessage), edSig = outer.blob(256), pqSig = outer.blob(8192);
			outer.expectEnd();

			WireReader r(body);
			const std::string keyName = r.blob(64);
			checkName(keyName);

			// Both halves of the pinned pair for this key name must exist and BOTH must verify.
			const auto edPub = dir_ / "task_keys" / (keyName + ".ed.pub");
			const auto pqPub = dir_ / "task_keys" / (keyName + ".pq.pub");
			if (!std::filesystem::exists(edPub) || !std::filesystem::exists(pqPub))
				throw std::runtime_error("unknown task signing key '" + keyName + "' - tasks are refused");
			Bio eb(BIO_new_file(edPub.string().c_str(), "r"));
			PKey ed(eb ? PEM_read_bio_PUBKEY(eb.get(), nullptr, nullptr, nullptr) : nullptr);
			if (!ed)
				throw std::runtime_error("cannot read " + edPub.string());
			PqKey pq = PqKey::fromPublicPem(readFile(pqPub));

			const std::string signed_ = std::string(kDomain) + '\0' + body;
			if (!edVerify(ed.get(), signed_, edSig))
				throw std::runtime_error("bad task signature (Ed25519)");
			if (!pq.verify(signed_, pqSig))
				throw std::runtime_error("bad task signature (ML-DSA)");

			const std::string agent = r.blob(256);
			const uint64_t issued = r.u64(), expiry = r.u64(), seq = r.u64();
			std::pair<size_t, size_t> payload = r.blobraw(kMaxMessage);
			r.expectEnd();

			if (agent != ownAgentName)
				throw std::runtime_error("task is addressed to '" + agent + "', not to this agent");
			const uint64_t now = nowSeconds();
			if (expiry < issued || expiry - issued > static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::seconds>(kMaxLifetime).count()))
				throw std::runtime_error("task has an invalid lifetime");
			if (now > expiry + kSkewSeconds)
				throw std::runtime_error("task expired");
			if (issued > now + kSkewSeconds)
				throw std::runtime_error("task issued in the future (clock skew?)");

			if (!seqLoaded_) {
				const auto f = dir_ / "task_seq.txt";
				if (std::filesystem::exists(f)) {
					try {
						lastSeq_ = std::stoull(readFile(f));
					} catch (const std::exception&) {
						throw std::runtime_error("task_seq.txt is corrupt - refusing tasks");
					}
				}
				seqLoaded_ = true;
			}
			if (seq <= lastSeq_)
				throw std::runtime_error("replayed or out-of-order task");
			writeFile(dir_ / "task_seq.txt", std::to_string(seq), 0600);  // persist BEFORE acting on it
			lastSeq_ = seq;
			// payload.first is relative to `body`, which starts after the prefix and the u32 length of the outer blob:
			// return the offset relative to the start of the whole message so callers can index their buffer.
			return { kTaskPrefixLength + 4 + payload.first, payload.second };
		}
	}
}
