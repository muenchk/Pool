#include "CommonLib/Network/CertificateManager.h"
#include "CommonLib/Network/Common.h"
#include "CommonLib/Network/FileUtil.h"

#include <fcntl.h>
#include <openssl/bn.h>
#include <openssl/crypto.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/err.h>
#include <openssl/x509v3.h>
#include <sstream>
#include <atomic>
#include <exception>

#if defined(unix) || defined(__unix__) || defined(__unix)
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#elif defined(_WIN32) || defined(_WIN64) || defined(__CYGWIN__)

#define NOMINMAX
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#include <vector>
#include <array>
#include <sstream>
#endif


#if defined(_WIN32) || defined(_WIN64) || defined(__CYGWIN__)
using mode_t = unsigned int;
#elif defined(unix) || defined(__unix__) || defined(__unix)
#	include <sys/stat.h>
#	include <sys/types.h>
namespace file_utils
{
	using mode_t = ::mode_t;
}
#endif

#include <ctime>
#include <fstream>
#include <iterator>
#include <sstream>

namespace CommonLib
{
	namespace Network
	{
		enum class Kind
		{
			CA,
			Server,
			Client
		};

		// ---------- small file / PEM helpers ----------

		std::string readFile(const std::filesystem::path& p)
		{
			std::ifstream f(p, std::ios::binary);
			if (!f)
				throw std::runtime_error("cannot read " + p.string());
			return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
		}
#ifdef _WIN32

		namespace detail
		{

			[[noreturn]] void winError(const char* operation)
			{
				throw std::runtime_error(
					std::string(operation) + " failed (Windows error " +
					std::to_string(GetLastError()) + ")");
			}

			// Get the SID of the current process user.
			std::vector<unsigned char> getCurrentUserSid()
			{
				HANDLE token = nullptr;

				if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
					winError("OpenProcessToken");

				DWORD size = 0;
				GetTokenInformation(token, TokenUser, nullptr, 0, &size);

				std::vector<unsigned char> buffer(size);

				if (!GetTokenInformation(
						token, TokenUser, buffer.data(), size, &size)) {
					CloseHandle(token);
					winError("GetTokenInformation");
				}

				CloseHandle(token);

				auto* user = reinterpret_cast<TOKEN_USER*>(buffer.data());

				DWORD sidSize = GetLengthSid(user->User.Sid);
				std::vector<unsigned char> sid(sidSize);

				if (!CopySid(sidSize, sid.data(), user->User.Sid))
					winError("CopySid");

				return sid;
			}

			// Create an ACL from POSIX-style permission bits.
			//
			// Owner  -> current Windows user
			// Group  -> Administrators
			// Others -> Authenticated Users
			PACL createAcl(mode_t mode)
			{
				auto userSid = getCurrentUserSid();

				std::array<unsigned char, SECURITY_MAX_SID_SIZE> adminSid{};
				DWORD adminSize = static_cast<DWORD>(adminSid.size());

				if (!CreateWellKnownSid(
						WinBuiltinAdministratorsSid,
						nullptr,
						adminSid.data(),
						&adminSize))
					winError("CreateWellKnownSid");

				std::array<unsigned char, SECURITY_MAX_SID_SIZE> authSid{};
				DWORD authSize = static_cast<DWORD>(authSid.size());

				if (!CreateWellKnownSid(
						WinAuthenticatedUserSid,
						nullptr,
						authSid.data(),
						&authSize))
					winError("CreateWellKnownSid");

				std::vector<EXPLICIT_ACCESSW> entries;

				auto addEntry = [&](PSID sid, DWORD access) {
					if (access == 0)
						return;

					EXPLICIT_ACCESSW entry{};

					entry.grfAccessPermissions = access;
					entry.grfAccessMode = GRANT_ACCESS;
					entry.grfInheritance = NO_INHERITANCE;

					entry.Trustee.TrusteeForm = TRUSTEE_IS_SID;
					entry.Trustee.TrusteeType = TRUSTEE_IS_UNKNOWN;
					entry.Trustee.ptstrName = static_cast<LPWSTR>(
						sid);

					entries.push_back(entry);
				};

				DWORD userAccess = 0;
				if (mode & 0400)
					userAccess |= FILE_GENERIC_READ;
				if (mode & 0200)
					userAccess |= FILE_GENERIC_WRITE;

				DWORD adminAccess = 0;
				if (mode & 0040)
					adminAccess |= FILE_GENERIC_READ;
				if (mode & 0020)
					adminAccess |= FILE_GENERIC_WRITE;

				DWORD authAccess = 0;
				if (mode & 0004)
					authAccess |= FILE_GENERIC_READ;
				if (mode & 0002)
					authAccess |= FILE_GENERIC_WRITE;

				addEntry(userSid.data(), userAccess);
				addEntry(adminSid.data(), adminAccess);
				addEntry(authSid.data(), authAccess);

				PACL acl = nullptr;

				DWORD result = SetEntriesInAclW(
					static_cast<ULONG>(entries.size()),
					entries.empty() ? nullptr : entries.data(),
					nullptr,
					&acl);

				if (result != ERROR_SUCCESS) {
					SetLastError(result);
					winError("SetEntriesInAcl");
				}

				return acl;
			}

		}  // namespace detail

		void writeFile(
			const std::filesystem::path& p,
			const std::string& data,
			mode_t mode)
		{
			namespace fs = std::filesystem;

			PACL acl = detail::createAcl(mode);

			struct AclGuard
			{
				PACL acl;
				~AclGuard()
				{
					if (acl)
						LocalFree(acl);
				}
			} aclGuard{ acl };

			SECURITY_DESCRIPTOR sd{};

			if (!InitializeSecurityDescriptor(
					&sd, SECURITY_DESCRIPTOR_REVISION))
				detail::winError("InitializeSecurityDescriptor");

			if (!SetSecurityDescriptorDacl(&sd, TRUE, acl, FALSE))
				detail::winError("SetSecurityDescriptorDacl");

			// Prevent inheritance from the parent directory.
			if (!SetSecurityDescriptorControl(
					&sd,
					SE_DACL_PROTECTED,
					SE_DACL_PROTECTED))
				detail::winError("SetSecurityDescriptorControl");

			SECURITY_ATTRIBUTES sa{};
			sa.nLength = sizeof(sa);
			sa.lpSecurityDescriptor = &sd;
			sa.bInheritHandle = FALSE;

			// Create a unique temporary file in the same directory.
			static std::atomic<unsigned long long> counter{ 0 };

			fs::path temp;

			HANDLE file = INVALID_HANDLE_VALUE;

			for (int attempt = 0; attempt < 100; ++attempt) {
				temp = p.parent_path() /
				       (p.filename().wstring() +
						   L".tmp." +
						   std::to_wstring(GetCurrentProcessId()) +
						   L"." +
						   std::to_wstring(++counter));

				file = CreateFileW(
					temp.c_str(),
					GENERIC_WRITE,
					0,
					&sa,
					CREATE_NEW,
					FILE_ATTRIBUTE_NORMAL,
					nullptr);

				if (file != INVALID_HANDLE_VALUE)
					break;

				if (GetLastError() != ERROR_FILE_EXISTS &&
					GetLastError() != ERROR_ALREADY_EXISTS)
					detail::winError("CreateFileW");
			}

			if (file == INVALID_HANDLE_VALUE)
				throw std::runtime_error("cannot create temporary file");

			bool success = false;

			try {
				size_t offset = 0;

				while (offset < data.size()) {
					DWORD chunk = static_cast<DWORD>(
						(std::min)(data.size() - offset,
							static_cast<size_t>(MAXDWORD)));

					DWORD written = 0;

					if (!WriteFile(
							file,
							data.data() + offset,
							chunk,
							&written,
							nullptr) ||
						written == 0)
						detail::winError("WriteFile");

					offset += written;
				}

				if (!FlushFileBuffers(file))
					detail::winError("FlushFileBuffers");

				if (!CloseHandle(file)) {
					file = INVALID_HANDLE_VALUE;
					detail::winError("CloseHandle");
				}

				file = INVALID_HANDLE_VALUE;

				// Replace the destination atomically.
				if (!MoveFileExW(
						temp.c_str(),
						p.c_str(),
						MOVEFILE_REPLACE_EXISTING |
							MOVEFILE_WRITE_THROUGH))
					detail::winError("MoveFileExW");

				success = true;
			} catch (...) {
				if (file != INVALID_HANDLE_VALUE)
					CloseHandle(file);

				if (!success)
					DeleteFileW(temp.c_str());

				throw;
			}
		}

#else

		// Atomic replace: write a private temp file in the same directory, fsync, rename over the
		// target. A crash can never leave a truncated key / token / revocation file behind.
		void writeFile(
			const std::filesystem::path& p,
			const std::string& data,
			mode_t mode)
		{
			static std::atomic<unsigned long long> counter{ 0 };
			std::filesystem::path tmp;
			int fd = -1;
			for (int attempt = 0; attempt < 100 && fd < 0; ++attempt) {
				tmp = p;
				tmp += ".tmp." + std::to_string(::getpid()) + "." + std::to_string(++counter);
				fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, mode);
				if (fd < 0 && errno != EEXIST)
					break;
			}
			if (fd < 0)
				throw std::runtime_error("cannot write " + p.string());

			auto fail_ = [&](const std::string& why) {
				if (fd >= 0)
					::close(fd);
				::unlink(tmp.c_str());
				throw std::runtime_error(why + ": " + p.string());
			};

			if (::fchmod(fd, mode) != 0)  // independent of the umask
				fail_("cannot set permissions");
			size_t offset = 0;
			while (offset < data.size()) {
				ssize_t n = ::write(fd, data.data() + offset, data.size() - offset);
				if (n < 0 && errno == EINTR)
					continue;
				if (n <= 0)
					fail_("write failed");
				offset += static_cast<size_t>(n);
			}
			if (::fsync(fd) != 0)
				fail_("fsync failed");
			if (::close(fd) != 0) {
				fd = -1;
				fail_("close failed");
			}
			fd = -1;
			if (::rename(tmp.c_str(), p.c_str()) != 0) {
				::unlink(tmp.c_str());
				throw std::runtime_error("cannot replace " + p.string());
			}
		}

#endif

		std::string bioToString(BIO* b)
		{
			char* p = nullptr;
			long n = BIO_get_mem_data(b, &p);
			return std::string(p, static_cast<size_t>(n));
		}

		Bio memBio(const std::string& s)
		{
			return Bio(BIO_new_mem_buf(s.data(), static_cast<int>(s.size())));
		}

		PKey generateKey()
		{
			EVP_PKEY* k = EVP_EC_gen("P-256");
			if (!k)
				fail("EC key generation failed");
			return PKey(k);
		}

		std::string keyToPem(EVP_PKEY* k)
		{
			Bio b(BIO_new(BIO_s_mem()));
			if (!PEM_write_bio_PrivateKey(b.get(), k, nullptr, nullptr, 0, nullptr, nullptr))
				fail("cannot encode key");
			return bioToString(b.get());
		}

		std::string certToPem(X509* c)
		{
			Bio b(BIO_new(BIO_s_mem()));
			if (!PEM_write_bio_X509(b.get(), c))
				fail("cannot encode certificate");
			return bioToString(b.get());
		}

		PKey loadKey(const std::filesystem::path& p)
		{
			Bio b(BIO_new_file(p.string().c_str(), "r"));
			if (!b)
				fail("cannot open {}", p.string());
			EVP_PKEY* k = PEM_read_bio_PrivateKey(b.get(), nullptr, nullptr, nullptr);
			if (!k)
				fail("cannot parse private key {}", p.string());
			return PKey(k);
		}

		Cert loadCert(const std::filesystem::path& p)
		{
			Bio b(BIO_new_file(p.string().c_str(), "r"));
			if (!b)
				fail("cannot open {}", p.string());
			X509* c = PEM_read_bio_X509(b.get(), nullptr, nullptr, nullptr);
			if (!c)
				fail("cannot parse certificate {}", p.string());
			return Cert(c);
		}

		Cert parseCert(const std::string& pem)
		{
			Bio b = memBio(pem);
			X509* c = PEM_read_bio_X509(b.get(), nullptr, nullptr, nullptr);
			if (!c)
				fail("cannot parse certificate");
			return Cert(c);
		}

		// ---------- certificate construction / checks ----------

		void addExt(X509* cert, X509* issuer, int nid, const char* value)
		{
			X509V3_CTX ctx;
			X509V3_set_ctx(&ctx, issuer, cert, nullptr, nullptr, 0);
			X509_EXTENSION* ext = X509V3_EXT_conf_nid(nullptr, &ctx, nid, value);
			if (!ext)
				fail("bad extension: {}", value);
			X509_add_ext(cert, ext, -1);
			X509_EXTENSION_free(ext);
		}

		// Builds and signs a certificate. issuer == nullptr means self-signed (the CA).
		Cert issue(Kind kind, const std::string& cn, const std::string& san, int days,
			EVP_PKEY* subjectKey, X509* issuer, EVP_PKEY* signKey)
		{
			Cert c(X509_new());
			if (!c)
				fail("X509_new");
			X509_set_version(c.get(), 2);  // v3

			BIGNUM* bn = BN_new();
			BN_rand(bn, 127, BN_RAND_TOP_ANY, BN_RAND_BOTTOM_ANY);  // random serial
			BN_to_ASN1_INTEGER(bn, X509_get_serialNumber(c.get()));
			BN_free(bn);

			X509_gmtime_adj(X509_getm_notBefore(c.get()), -300);  // tolerate small clock skew
			X509_gmtime_adj(X509_getm_notAfter(c.get()), 60L * 60 * 24 * days);

			X509_NAME* name = X509_get_subject_name(c.get());
			X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_UTF8,
				reinterpret_cast<const unsigned char*>(cn.c_str()), -1, -1, 0);
			X509_set_issuer_name(c.get(), issuer ? X509_get_subject_name(issuer) : name);
			X509_set_pubkey(c.get(), subjectKey);

			X509* ctxIssuer = issuer ? issuer : c.get();
			switch (kind) {
			case Kind::CA:
				addExt(c.get(), ctxIssuer, NID_basic_constraints, "critical,CA:TRUE,pathlen:0");
				addExt(c.get(), ctxIssuer, NID_key_usage, "critical,keyCertSign,cRLSign");
				break;
			case Kind::Server:
				addExt(c.get(), ctxIssuer, NID_basic_constraints, "critical,CA:FALSE");
				addExt(c.get(), ctxIssuer, NID_key_usage, "critical,digitalSignature");
				addExt(c.get(), ctxIssuer, NID_ext_key_usage, "serverAuth");
				addExt(c.get(), ctxIssuer, NID_subject_alt_name, san.c_str());
				break;
			case Kind::Client:
				addExt(c.get(), ctxIssuer, NID_basic_constraints, "critical,CA:FALSE");
				addExt(c.get(), ctxIssuer, NID_key_usage, "critical,digitalSignature");
				addExt(c.get(), ctxIssuer, NID_ext_key_usage, "clientAuth");
				break;
			}
			if (!X509_sign(c.get(), signKey, EVP_sha256()))
				fail("X509_sign");
			return c;
		}

		bool chainsTo(X509* cert, X509* ca)
		{
			std::unique_ptr<X509_STORE, D<X509_STORE_free>> store(X509_STORE_new());
			X509_STORE_add_cert(store.get(), ca);
			std::unique_ptr<X509_STORE_CTX, D<X509_STORE_CTX_free>> ctx(X509_STORE_CTX_new());
			X509_STORE_CTX_init(ctx.get(), store.get(), cert, nullptr);
			bool ok = X509_verify_cert(ctx.get()) == 1;  // also checks validity dates
			ERR_clear_error();
			return ok;
		}

		bool expiresWithin(X509* c, int days)
		{
			time_t t = time(nullptr) + 24L * 3600 * days;
			return X509_cmp_time(X509_get0_notAfter(c), &t) < 0;
		}

		void validateName(const std::string& n)
		{
			bool ok = !n.empty() && n.size() <= 64;
			for (char ch : n)
				ok = ok && (isalnum(static_cast<unsigned char>(ch)) || ch == '.' || ch == '_' || ch == '-');
			if (!ok)
				throw std::runtime_error("client name must be 1-64 chars of [A-Za-z0-9._-]");
		}

		// ======================================================================

#if defined(_WIN32) || defined(_WIN64) || defined(__CYGWIN__)

		void setDirectoryOwnerOnly(const std::filesystem::path& dir)
		{
			auto userSid = detail::getCurrentUserSid();

			std::array<unsigned char, SECURITY_MAX_SID_SIZE> adminSid{};
			DWORD adminSize = static_cast<DWORD>(adminSid.size());

			if (!CreateWellKnownSid(
					WinBuiltinAdministratorsSid,
					nullptr,
					adminSid.data(),
					&adminSize))
				detail::winError("CreateWellKnownSid");

			EXPLICIT_ACCESSW entries[2]{};

			auto configureEntry = [](EXPLICIT_ACCESSW& entry, PSID sid) {
				entry.grfAccessPermissions = FILE_ALL_ACCESS;
				entry.grfAccessMode = GRANT_ACCESS;
				entry.grfInheritance =
					SUB_CONTAINERS_AND_OBJECTS_INHERIT;

				entry.Trustee.TrusteeForm = TRUSTEE_IS_SID;
				entry.Trustee.TrusteeType = TRUSTEE_IS_UNKNOWN;
				entry.Trustee.ptstrName = static_cast<LPWSTR>(sid);
			};

			configureEntry(entries[0], userSid.data());
			configureEntry(entries[1], adminSid.data());

			PACL acl = nullptr;

			DWORD result = SetEntriesInAclW(
				2, entries, nullptr, &acl);

			if (result != ERROR_SUCCESS) {
				SetLastError(result);
				detail::winError("SetEntriesInAclW");
			}

			result = SetNamedSecurityInfoW(
				const_cast<LPWSTR>(dir.c_str()),
				SE_FILE_OBJECT,
				DACL_SECURITY_INFORMATION |
					PROTECTED_DACL_SECURITY_INFORMATION,
				nullptr,
				nullptr,
				acl,
				nullptr);

			LocalFree(acl);

			if (result != ERROR_SUCCESS) {
				SetLastError(result);
				detail::winError("SetNamedSecurityInfoW");
			}
		}

#endif

		CertificateManager::CertificateManager(std::filesystem::path dir) : dir_(std::move(dir))
		{
			std::filesystem::create_directories(dir_);
#if defined(_WIN32) || defined(_WIN64) || defined(__CYGWIN__)
			setDirectoryOwnerOnly(dir_);
#else
			::chmod(dir_.c_str(), 0700);
#endif
		}

		std::string CertificateManager::caCertPath() const { return (dir_ / "ca.crt").string(); }
		std::string CertificateManager::serverCertPath() const { return (dir_ / "server.crt").string(); }
		std::string CertificateManager::serverKeyPath() const { return (dir_ / "server.key").string(); }
		std::string CertificateManager::clientCertPath() const { return (dir_ / "client.crt").string(); }
		std::string CertificateManager::clientKeyPath() const { return (dir_ / "client.key").string(); }
		std::string CertificateManager::tokensPath() const { return (dir_ / "enroll_tokens.txt").string(); }
		std::string CertificateManager::revokedPath() const { return (dir_ / "revoked.txt").string(); }

		// ---------------- server side ----------------

		void CertificateManager::ensureCA()
		{
			const std::string key = (dir_ / "ca.key").string();
			bool haveKey = std::filesystem::exists(key), haveCert = std::filesystem::exists(caCertPath());
			if (haveKey && haveCert)
				return;
			if (haveKey != haveCert)
				throw std::runtime_error("CA key/cert mismatch in " + dir_.string() + " - refusing to overwrite");

			loginfo("[certs] no CA found, generating a new one");
			PKey k = generateKey();
			Cert ca = issue(Kind::CA, "Fleet Root CA", "", 3650, k.get(), nullptr, k.get());
			writeFile(key, keyToPem(k.get()), 0600);
			writeFile(caCertPath(), certToPem(ca.get()), 0644);
		}

		bool CertificateManager::ensureServerCert(const std::string& san)
		{
			Cert ca = loadCert(caCertPath());
			PKey caKey = loadKey((dir_ / "ca.key").string());

			if (std::filesystem::exists(serverCertPath()) && std::filesystem::exists(serverKeyPath())) {
				try {
					Cert c = loadCert(serverCertPath());
					PKey k = loadKey(serverKeyPath());
					bool ok = X509_check_private_key(c.get(), k.get()) == 1 && chainsTo(c.get(), ca.get()) &&
					          !expiresWithin(c.get(), kServerRenewWithinDays);
					ERR_clear_error();
					if (ok)
						return false;
				} catch (const std::exception&) {
					ERR_clear_error();
				}
				loginfo("[certs] server certificate invalid or expiring, regenerating");
			} else {
				loginfo("[certs] no server certificate found, generating one");
			}

			PKey key = generateKey();
			Cert c = issue(Kind::Server, "fleet-server", san, kServerCertDays, key.get(), ca.get(), caKey.get());
			writeFile(serverKeyPath(), keyToPem(key.get()), 0600);
			writeFile(serverCertPath(), certToPem(c.get()), 0644);
			return true;
		}

		namespace
		{
			// token file line: "<token> <clientName> [<role>]"; a missing role means "agent" (strictest)
			bool parseTokenLine(const std::string& line, std::string& token, EnrollmentInfo& info)
			{
				std::istringstream ls(line);
				if (!(ls >> token >> info.name))
					return false;
				if (!(ls >> info.role))
					info.role = kRoleAgent;
				return true;
			}
		}

		std::string CertificateManager::createEnrollmentToken(const std::string& clientName, const std::string& role)
		{
			validateName(clientName);
			if (role != kRoleAgent && role != kRoleClient)
				throw std::runtime_error("enrollment role must be 'agent' or 'client'");
			unsigned char raw[16];
			if (RAND_bytes(raw, sizeof raw) != 1)
				fail("RAND_bytes");
			static const char* hex = "0123456789abcdef";
			std::string token;
			for (unsigned char b : raw) {
				token += hex[b >> 4];
				token += hex[b & 15];
			}
			std::lock_guard<std::mutex> lock(mu_);
			std::string cur = std::filesystem::exists(tokensPath()) ? readFile(tokensPath()) : "";
			writeFile(tokensPath(), cur + token + " " + clientName + " " + role + "\n", 0600);
			return token;
		}

		std::optional<EnrollmentInfo> CertificateManager::peekEnrollment(const std::string& token) const
		{
			std::lock_guard<std::mutex> lock(mu_);
			if (!std::filesystem::exists(tokensPath()))
				return std::nullopt;
			std::istringstream in(readFile(tokensPath()));
			std::string line;
			std::optional<EnrollmentInfo> found;
			while (std::getline(in, line)) {  // no early exit: constant work per token
				std::string t;
				EnrollmentInfo info;
				if (!parseTokenLine(line, t, info))
					continue;
				if (!found && t.size() == token.size() && CRYPTO_memcmp(t.data(), token.data(), t.size()) == 0)
					found = info;
			}
			return found;
		}

		std::optional<EnrollmentInfo> CertificateManager::consumeEnrollment(const std::string& token)
		{
			std::lock_guard<std::mutex> lock(mu_);
			if (!std::filesystem::exists(tokensPath()))
				return std::nullopt;

			std::istringstream in(readFile(tokensPath()));
			std::string line, remaining;
			std::optional<EnrollmentInfo> found;
			while (std::getline(in, line)) {
				std::string t;
				EnrollmentInfo info;
				if (!parseTokenLine(line, t, info))
					continue;
				if (!found && t.size() == token.size() &&
					CRYPTO_memcmp(t.data(), token.data(), t.size()) == 0) {
					found = info;  // matched: drop the line = burn the token
					continue;
				}
				remaining += line + "\n";
			}
			if (found)
				writeFile(tokensPath(), remaining, 0600);
			return found;
		}

		std::optional<std::string> CertificateManager::peekEnrollmentToken(const std::string& token) const
		{
			if (auto info = peekEnrollment(token))
				return info->name;
			return std::nullopt;
		}

		std::optional<std::string> CertificateManager::consumeEnrollmentToken(const std::string& token)
		{
			if (auto info = consumeEnrollment(token))
				return info->name;
			return std::nullopt;
		}

		std::string CertificateManager::signCsr(const std::string& csrPem, const std::string& clientName)
		{
			validateName(clientName);
			Bio b = memBio(csrPem);
			Req req(PEM_read_bio_X509_REQ(b.get(), nullptr, nullptr, nullptr));
			if (!req)
				fail("invalid CSR");

			EVP_PKEY* pub = X509_REQ_get0_pubkey(req.get());
			// The CSR is signed with the private key: a valid signature proves possession.
			if (!pub || X509_REQ_verify(req.get(), pub) != 1)
				fail("CSR signature invalid");
			if (!EVP_PKEY_is_a(pub, "EC"))
				throw std::runtime_error("only EC keys are accepted");

			Cert ca = loadCert(caCertPath());
			PKey caKey = loadKey((dir_ / "ca.key").string());
			Cert c = issue(Kind::Client, clientName, "", kClientCertDays, pub, ca.get(), caKey.get());
			return certToPem(c.get());
		}

		bool CertificateManager::isRevoked(const std::string& fp, const std::string& name) const
		{
			std::lock_guard<std::mutex> lock(mu_);
			std::error_code ec;
			const auto stamp = std::filesystem::last_write_time(revokedPath(), ec);
			const auto size = ec ? 0 : std::filesystem::file_size(revokedPath(), ec);
			if (ec) {  // no file => nothing revoked
				revoked_.clear();
				revokedLoaded_ = false;
				return false;
			}
			if (!revokedLoaded_ || stamp != revokedStamp_ || size != revokedSize_) {  // re-read only when the file changed
				revoked_.clear();
				std::istringstream in(readFile(revokedPath()));
				std::string line;
				while (std::getline(in, line)) {
					std::istringstream ls(line);
					std::string first;  // allow trailing comments: "<fingerprint|name> # reason"
					if ((ls >> first) && first[0] != '#')
						revoked_.insert(first);
				}
				revokedStamp_ = stamp;
				revokedSize_ = size;
				revokedLoaded_ = true;
			}
			return revoked_.count(fp) != 0 || (!name.empty() && revoked_.count(name) != 0);
		}

		void CertificateManager::revoke(const std::string& fingerprintOrName, const std::string& reason)
		{
			if (fingerprintOrName.empty() || fingerprintOrName.find_first_of(" \t\r\n") != std::string::npos)
				throw std::runtime_error("invalid revocation entry");
			std::string clean = reason;
			for (char& c : clean)
				if (c == '\n' || c == '\r')
					c = ' ';
			std::lock_guard<std::mutex> lock(mu_);
			std::string cur = std::filesystem::exists(revokedPath()) ? readFile(revokedPath()) : "";
			writeFile(revokedPath(), cur + fingerprintOrName + " # " + clean + "\n", 0600);
			revokedLoaded_ = false;  // force a re-read (mtime granularity can hide a quick second write)
		}

		bool CertificateManager::needsRenewal(X509* cert) { return expiresWithin(cert, kClientRenewWithinDays); }

		std::string CertificateManager::renewClientCert(X509* current)
		{
			Cert ca = loadCert(caCertPath());
			PKey caKey = loadKey((dir_ / "ca.key").string());
			// Same name, same public key; only the validity (and serial) change.
			Cert c = issue(Kind::Client, commonName(current), "", kClientCertDays, X509_get0_pubkey(current), ca.get(), caKey.get());
			return certToPem(c.get());
		}

		// ---------------- client side ----------------

		void CertificateManager::ensureClientKey()
		{
			if (std::filesystem::exists(clientKeyPath())) {
				loadKey(clientKeyPath());  // throws if corrupt
				return;
			}
			loginfo("[certs] generating client key");
			PKey k = generateKey();
			writeFile(clientKeyPath(), keyToPem(k.get()), 0600);
		}

		bool CertificateManager::hasValidClientCert() const
		{
			try {
				if (!std::filesystem::exists(clientCertPath()) || !std::filesystem::exists(clientKeyPath()) || !std::filesystem::exists(caCertPath()))
					return false;
				Cert c = loadCert(clientCertPath());
				PKey k = loadKey(clientKeyPath());
				Cert ca = loadCert(caCertPath());
				bool ok = X509_check_private_key(c.get(), k.get()) == 1 && chainsTo(c.get(), ca.get());
				ERR_clear_error();
				return ok;
			} catch (const std::exception&) {
				ERR_clear_error();
				return false;
			}
		}

		std::string CertificateManager::createCsrPem() const
		{
			PKey key = loadKey(clientKeyPath());
			Req req(X509_REQ_new());
			X509_REQ_set_version(req.get(), 0);
			X509_NAME_add_entry_by_txt(X509_REQ_get_subject_name(req.get()), "CN", MBSTRING_UTF8,
				reinterpret_cast<const unsigned char*>("pending"), -1, -1, 0);
			X509_REQ_set_pubkey(req.get(), key.get());
			if (!X509_REQ_sign(req.get(), key.get(), EVP_sha256()))
				fail("cannot sign CSR");
			Bio b(BIO_new(BIO_s_mem()));
			PEM_write_bio_X509_REQ(b.get(), req.get());
			return bioToString(b.get());
		}

		void CertificateManager::installClientCert(const std::string& certPem)
		{
			Cert c = parseCert(certPem);
			PKey k = loadKey(clientKeyPath());
			Cert ca = loadCert(caCertPath());
			if (X509_check_private_key(c.get(), k.get()) != 1)
				fail("server returned a certificate that doesn't match our key");
			if (!chainsTo(c.get(), ca.get()))
				throw std::runtime_error("server returned a certificate not signed by our CA");
			writeFile(clientCertPath(), certToPem(c.get()), 0644);
		}

		bool CertificateManager::clientCertNeedsRenewal() const
		{
			try {
				Cert c = loadCert(clientCertPath());
				return needsRenewal(c.get());
			} catch (const std::exception&) {
				ERR_clear_error();
				return true;
			}
		}

		std::string CertificateManager::clientCertFingerprint() const
		{
			Cert c = loadCert(clientCertPath());
			return fingerprint(c.get());
		}

		std::string CertificateManager::clientCommonName() const
		{
			Cert c = loadCert(clientCertPath());
			return commonName(c.get());
		}

		// ---------------- shared ----------------

		std::string CertificateManager::fingerprint(X509* cert)
		{
			unsigned char md[EVP_MAX_MD_SIZE];
			unsigned int len = 0;
			X509_digest(cert, EVP_sha256(), md, &len);
			static const char* hex = "0123456789abcdef";
			std::string out;
			for (unsigned i = 0; i < len; ++i) {
				out += hex[md[i] >> 4];
				out += hex[md[i] & 15];
			}
			return out;
		}

		std::string CertificateManager::commonName(X509* cert)
		{
			char buf[256] = { 0 };
			X509_NAME_get_text_by_NID(X509_get_subject_name(cert), NID_commonName, buf, sizeof buf);
			return buf;
		}

	}
}
