#pragma once
// ---------------------------------------------------------------------------------------------
// Signed task messages (server -> agent), HYBRID post-quantum signatures.
//
// The server tells agents what to execute, so a stolen / impersonated TLS channel must NOT be
// enough to run code on the fleet. Tasks are signed with a dedicated key PAIR, separate from every
// TLS key: Ed25519 (classical) AND ML-DSA-65 (FIPS 204, post-quantum). Agents require BOTH
// signatures, so the scheme stays secure if either algorithm is broken (e.g. Ed25519 by a future
// quantum computer, or a young ML-DSA implementation by a classical attack).
//
// Keys have names so they can be rotated: the agent keeps <dir>/task_keys/<name>.ed.pub and
// <name>.pq.pub; a task names the key it was signed with. Rotation = provision the new pair to
// agents, switch the server to the new name, later delete the old pair from the agents.
//
// Agents accept a task only if both signatures verify under the named key, it is addressed to
// THIS agent (name from our own client certificate), has not expired, and its sequence number is
// higher than any accepted before (persisted: no replay, also not after a restart).
// Ideally the private keys live OFFLINE / in an HSM: only TaskSigner::sign needs them.
// ---------------------------------------------------------------------------------------------
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>

#include "CommonLib/Network/CertificateManager.h"
#include "CommonLib/Network/PqSign.h"

namespace CommonLib
{
	namespace Network
	{
		inline const std::string kTaskPrefix = "FLEETTASK2\n";
		inline const size_t kTaskPrefixLength = kTaskPrefix.size();

		inline bool isTaskMessage(const std::string& m) { return m.rfind(kTaskPrefix, 0) == 0; }
		inline bool isTaskMessage(const unsigned char* data, size_t size)
		{
			return size < kTaskPrefix.size() ? false : memcmp(data, kTaskPrefix.data(), kTaskPrefix.size()) == 0;
		}
		inline size_t taskMessageOffset() {
			return kTaskPrefixLength;
		}

		class TaskSigner
		{
		public:
			// Loads <dir>/<name>.ed.key + <name>.pq.key, or generates them, and writes the public
			// halves (<name>.ed.pub, <name>.pq.pub) next to them for provisioning to agents.
			// Generating on the server itself is a convenience: for real protection create the
			// keys elsewhere and keep them offline.
			static TaskSigner loadOrCreate(const std::filesystem::path& dir, const std::string& keyName);

			TaskSigner(TaskSigner&&) = default;

			// Signs `length` bytes at `payload` (arbitrary binary data; `payload` may be null only if
			// length is 0). Returns the complete message to send to the agent (including kTaskPrefix).
			std::string sign(const std::string& agentName, const unsigned char* payload, size_t length,
				std::chrono::seconds ttl = std::chrono::seconds(300));

			const std::string& keyName() const { return name_; }

		private:
			TaskSigner(std::string name, PKey ed, PqKey pq) : name_(std::move(name)), ed_(std::move(ed)), pq_(std::move(pq)) {}
			std::string name_;
			PKey ed_;
			PqKey pq_;
			uint64_t lastSeq_ = 0;
		};

		class TaskVerifier
		{
		public:
			// dir: the client's data directory (task_keys/, task_seq.txt).
			explicit TaskVerifier(std::filesystem::path dir);

			bool enabled() const;  // false if no task key pair has been provisioned

			// `message` points to `length` bytes received from the server (as produced by
			// TaskSigner::sign). Returns {offset, length} of the payload inside `message`, or throws std::runtime_error with the reason.
			std::pair<size_t, size_t> verifyRed(unsigned char* message, size_t length, const std::string ownAgentName);
			std::pair<size_t, size_t> verify(unsigned char* message, size_t length, const std::string& ownAgentName);

		private:
			std::filesystem::path dir_;
			uint64_t lastSeq_ = 0;
			bool seqLoaded_ = false;
		};
	}
}
