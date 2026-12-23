#include "UserManager.h"
#include "PersistFlag.h"

#include <algorithm>
#include <openssl/crypto.h>
#include <openssl/rand.h>

using namespace CommonLib;
using namespace CommonLib::Network;

namespace ServerN
{
	using Perm = UserPermissions;

	UserManager* UserManager::GetSingleton()
	{
		static UserManager manager;
		return std::addressof(manager);
	}

	void UserManager::SetData(std::shared_ptr<IData> data)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_data = data;
	}

	std::string UserManager::Lower(std::string s)
	{
		std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return s;
	}

	bool UserManager::ValidUserName(const std::string& name)
	{
		if (name.empty() || name.size() > UserLimits::kMaxNameLength)
			return false;
		for (unsigned char c : name)
			if (!(std::isalnum(c) || c == '.' || c == '_' || c == '-'))
				return false;
		return true;
	}

	bool UserManager::ValidFullName(const std::string& name)
	{
		if (name.size() > UserLimits::kMaxFullNameLength)
			return false;
		for (unsigned char c : name)
			if (c < 0x20 || c == 0x7f)
				return false;
		return true;
	}

	Ref<User> UserManager::Find(const std::string& username)
	{
		if (!_data)
			return nullptr;
		const std::string key = Lower(username);
		for (auto& user : _data->GetFormsOfType<User>()) {
			// a deleted user stays in memory until the next restart
			if (!user->IsDeleted() && Lower(user->GetName()) == key)
				return user;
		}
		return nullptr;
	}

	Ref<User> UserManager::SessionUser(uint64_t connectionID)
	{
		if (auto it = _sessions.find(connectionID); it != _sessions.end())
			return Find(it->second);
		return nullptr;
	}

	bool UserManager::Locked(const Failures& f)
	{
		return f.count >= kMaxFailures && std::chrono::steady_clock::now() < f.lockedUntil;
	}

	void UserManager::Fail(Failures& f)
	{
		// a lock that ran out starts over
		if (f.count >= kMaxFailures && std::chrono::steady_clock::now() >= f.lockedUntil)
			f.count = 0;
		if (++f.count >= kMaxFailures)
			f.lockedUntil = std::chrono::steady_clock::now() + kLockDuration;
	}

	void UserManager::Persist()
	{
		// the supervision loop in main saves within a second; saving here could block on a lock held by this thread's callers
		PersistFlag::GetSingleton()->Request();
	}

	std::string UserManager::SetupAdministrator(Ref<User> user)
	{
		// 20 characters from 56 unambiguous ones: ~116 bits. Rejection sampling keeps the choice unbiased.
		static const char alphabet[] = "abcdefghijkmnopqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ23456789";
		constexpr size_t n = sizeof(alphabet) - 1;
		std::string password;
		while (password.size() < 20) {
			unsigned char b;
			if (RAND_bytes(&b, 1) != 1)
				throw std::runtime_error("RAND_bytes failed");
			if (b < 256 - (256 % n))
				password += alphabet[b % n];
		}
		if (!user->ChangePassword(password))
			throw std::runtime_error("cannot hash the Administrator password");
		user->SetName(kAdministratorName);
		user->SetFullName("Default administrator");
		user->SetDefaultAdministrator(true);
		user->SetPermissions(Perm::kAll);  // includes Root
		return password;
	}

	std::string UserManager::EnsureAdministrator()
	{
		std::lock_guard<std::mutex> lock(_mutex);
		if (!_data)
			return {};
		for (auto& user : _data->GetFormsOfType<User>())
			if (!user->IsDeleted() && user->IsDefaultAdministrator())
				return {};

		// A normal user already called "Administrator" (cannot happen through CreateUser) must not be taken over silently.
		if (auto existing = Find(kAdministratorName)) {
			logcritical("[users] a non-default account named '{}' exists; refusing to create the default Administrator", kAdministratorName);
			return {};
		}
		auto user = _data->CreateForm<User>();
		if (!user) {
			logcritical("[users] cannot create the Administrator account (User factory not registered?)");
			return {};
		}
		std::string password = SetupAdministrator(user);
		Persist();
		loginfo("[users] default account '{}' created", kAdministratorName);
		return password;
	}

	std::string UserManager::ResetAdministratorPassword()
	{
		{
			std::lock_guard<std::mutex> lock(_mutex);
			if (_data) {
				for (auto& user : _data->GetFormsOfType<User>()) {
					if (!user->IsDeleted() && user->IsDefaultAdministrator()) {
						std::string password = SetupAdministrator(user);
						_userFailures.erase(Lower(user->GetName()));
						Persist();
						loginfo("[users] password of '{}' reset", kAdministratorName);
						return password;
					}
				}
			}
		}
		return EnsureAdministrator();
	}

	UserManager::Result UserManager::Login(uint64_t connectionID, bool isLocal, const std::string& username, const std::string& password)
	{
		Result r;
		std::lock_guard<std::mutex> lock(_mutex);

		if (!ValidUserName(username) || password.size() > UserLimits::kMaxPasswordLength) {
			r.result = UserResult::InvalidCredentials;  // don't tell what exactly was wrong
			return r;
		}
		auto& connFailures = _connectionFailures[connectionID];
		if (Locked(connFailures)) {
			r.result = UserResult::TemporarilyLocked;
			return r;
		}

		auto user = Find(username);
		if (!user) {
			User::BurnPasswordCheckTime(password);
			Fail(connFailures);
			r.result = UserResult::InvalidCredentials;
			return r;
		}
		if (user->IsDefaultAdministrator() && !isLocal) {
			// Decided before the password is even looked at: from a remote machine this account cannot be tried at all.
			logwarn("[users] refused remote login attempt for '{}' (connection {})", kAdministratorName, Utility::GetHex(connectionID));
			r.result = UserResult::AdministratorLocalOnly;
			return r;
		}
		auto& userFailures = _userFailures[Lower(user->GetName())];
		if (Locked(userFailures)) {
			r.result = UserResult::TemporarilyLocked;
			return r;
		}
		if (!user->Authenticate(password)) {
			Fail(userFailures);
			Fail(connFailures);
			logwarn("[users] failed login for '{}' (connection {})", user->GetName(), Utility::GetHex(connectionID));
			r.result = UserResult::InvalidCredentials;
			return r;
		}
		if (!user->HasPermission(Perm::Login)) {
			r.result = UserResult::NotAllowed;
			return r;
		}

		userFailures = {};
		connFailures = {};
		_sessions[connectionID] = Lower(user->GetName());
		r.result = UserResult::Ok;
		r.permissions = user->GetPermissions();
		loginfo("[users] '{}' logged in (connection {})", user->GetName(), Utility::GetHex(connectionID));
		return r;
	}

	UserManager::Result UserManager::CheckGrant(User& requester, uint64_t requested, uint64_t& extra)
	{
		Result r;
		if (requested & ~Perm::kAll) {
			r.result = UserResult::InvalidArgument;
			r.message = "unknown permission bits";
			return r;
		}
		extra = requested & ~Perm::kDefault;
		if (extra == 0) {
			r.result = UserResult::Ok;
			return r;
		}
		if (extra & Perm::kNeverGrantable) {
			r.result = UserResult::NotAllowed;
			r.message = "this permission cannot be granted";
			return r;
		}
		if (!requester.HasPermission(Perm::GrantUserPermissions)) {
			r.result = UserResult::NotAllowed;
			r.message = "you may not grant permissions";
			return r;
		}
		// Making somebody an admin is reserved for the default Administrator.
		if ((extra & Perm::GrantUserPermissions) && !requester.IsDefaultAdministrator()) {
			r.result = UserResult::NotAllowed;
			r.message = "only the Administrator can grant GrantUserPermissions";
			return r;
		}
		// Only what the requester has themselves.
		if (!requester.HasPermission(extra)) {
			r.result = UserResult::NotAllowed;
			r.message = "you cannot grant permissions you do not have";
			return r;
		}
		r.result = UserResult::Ok;
		return r;
	}

	UserManager::Result UserManager::CreateUser(uint64_t connectionID, const std::string& username, const std::string& fullname, const std::string& password, uint64_t permissions)
	{
		Result r;
		std::lock_guard<std::mutex> lock(_mutex);

		auto requester = SessionUser(connectionID);
		if (!requester) {
			r.result = UserResult::NotLoggedIn;
			return r;
		}
		if (!requester->HasPermission(Perm::CreateNewUser)) {
			r.result = UserResult::NotAllowed;
			r.message = "you may not create users";
			return r;
		}
		if (!ValidUserName(username) || !ValidFullName(fullname) ||
			password.size() < UserLimits::kMinPasswordLength || password.size() > UserLimits::kMaxPasswordLength) {
			r.result = UserResult::InvalidArgument;
			r.message = "user name: 1-32 of A-Z a-z 0-9 . _ - ; password: 8-128 characters";
			return r;
		}
		uint64_t extra = 0;
		if (auto check = CheckGrant(*requester, permissions, extra); check.result != UserResult::Ok)
			return check;

		if (Lower(username) == Lower(kAdministratorName) || Find(username)) {
			r.result = UserResult::AlreadyExists;
			return r;
		}

		auto user = _data->CreateForm<User>();
		if (!user) {
			r.result = UserResult::ServerError;
			return r;
		}
		user->SetName(username);
		user->SetFullName(fullname);
		user->SetDefaultAdministrator(false);
		user->SetPermissions(Perm::kDefault | extra);
		if (!user->ChangePassword(password)) {
			_data->DeleteFormRaw(user, false);
			r.result = UserResult::ServerError;
			return r;
		}
		Persist();

		loginfo("[users] '{}' created user '{}' (permissions {})", requester->GetName(), username, Utility::GetHex(user->GetPermissions()));
		r.result = UserResult::Ok;
		r.permissions = user->GetPermissions();
		return r;
	}

	UserManager::Result UserManager::GrantPermissions(uint64_t connectionID, const std::string& username, uint64_t permissions)
	{
		Result r;
		std::lock_guard<std::mutex> lock(_mutex);

		auto requester = SessionUser(connectionID);
		if (!requester) {
			r.result = UserResult::NotLoggedIn;
			return r;
		}
		uint64_t extra = 0;
		if (auto check = CheckGrant(*requester, permissions, extra); check.result != UserResult::Ok)
			return check;

		auto target = ValidUserName(username) ? Find(username) : nullptr;
		if (!target) {
			r.result = UserResult::NotFound;
			return r;
		}
		if (target->IsDefaultAdministrator()) {
			r.result = UserResult::NotAllowed;
			r.message = "the Administrator account cannot be changed";
			return r;
		}
		// Nobody raises their own privileges: an admin who could do this would not need the Administrator to make admins.
		if (target.get() == requester.get()) {
			logwarn("[users] '{}' tried to grant permissions to their own account", requester->GetName());
			r.result = UserResult::NotAllowed;
			r.message = "you cannot change your own permissions";
			return r;
		}
		target->AddPermissions(extra);
		Persist();

		loginfo("[users] '{}' granted {} to '{}'", requester->GetName(), Utility::GetHex(extra), target->GetName());
		r.result = UserResult::Ok;
		r.permissions = target->GetPermissions();
		return r;
	}

	UserManager::Result UserManager::DeleteUser(uint64_t connectionID, const std::string& username)
	{
		Result r;
		std::lock_guard<std::mutex> lock(_mutex);

		auto requester = SessionUser(connectionID);
		if (!requester) {
			r.result = UserResult::NotLoggedIn;
			return r;
		}
		if (!requester->HasPermission(Perm::DeleteUser)) {
			r.result = UserResult::NotAllowed;
			r.message = "you may not delete users";
			return r;
		}
		auto target = ValidUserName(username) ? Find(username) : nullptr;
		if (!target) {
			r.result = UserResult::NotFound;
			return r;
		}
		if (target->IsDefaultAdministrator()) {
			r.result = UserResult::NotAllowed;
			r.message = "the Administrator account cannot be deleted";
			return r;
		}
		if (target.get() == requester.get()) {
			r.result = UserResult::NotAllowed;
			r.message = "you cannot delete your own account";
			return r;
		}
		if (!requester->IsDefaultAdministrator()) {
			// Admins (GrantUserPermissions) are the Administrator's business, and nobody removes somebody more privileged.
			if (target->HasPermission(Perm::GrantUserPermissions) || !requester->HasPermission(target->GetPermissions())) {
				r.result = UserResult::NotAllowed;
				r.message = "you cannot delete a user with more permissions than you have";
				return r;
			}
		}

		const std::string key = Lower(target->GetName());
		const std::string name = target->GetName();
		if (!_data->DeleteFormRaw(target, false)) {
			r.result = UserResult::ServerError;
			return r;
		}
		// their logins end now
		for (auto it = _sessions.begin(); it != _sessions.end();) {
			if (it->second == key)
				it = _sessions.erase(it);
			else
				++it;
		}
		_userFailures.erase(key);
		Persist();

		loginfo("[users] '{}' deleted user '{}'", requester->GetName(), name);
		r.result = UserResult::Ok;
		return r;
	}

	UserManager::Result UserManager::ListUsers(uint64_t connectionID, std::vector<CommonLib::Network::Functions::Server::UserInfo>& out)
	{
		Result r;
		std::lock_guard<std::mutex> lock(_mutex);

		auto requester = SessionUser(connectionID);
		if (!requester) {
			r.result = UserResult::NotLoggedIn;
			return r;
		}
		constexpr uint64_t kAnyUserManagement = Perm::CreateNewUser | Perm::GrantUserPermissions | Perm::DeleteUser | Perm::ChangeUserCredentials;
		if (!requester->HasPermission(Perm::Root) && (requester->GetPermissions() & kAnyUserManagement) == 0) {
			r.result = UserResult::NotAllowed;
			r.message = "you may not list users";
			return r;
		}
		out.clear();
		for (auto& user : _data->GetFormsOfType<User>()) {
			if (user->IsDeleted())
				continue;
			CommonLib::Network::Functions::Server::UserInfo info;
			info.name = user->GetName();
			info.fullname = user->GetFullName();
			info.permissions = user->GetPermissions();
			info.isAdministrator = user->IsDefaultAdministrator();
			out.push_back(std::move(info));
		}
		std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return Lower(a.name) < Lower(b.name); });
		r.result = UserResult::Ok;
		return r;
	}

	UserManager::Result UserManager::Authorize(uint64_t connectionID)
	{
		Result r;
		std::lock_guard<std::mutex> lock(_mutex);
		auto requester = SessionUser(connectionID);
		if (!requester) {
			r.result = UserResult::NotLoggedIn;
			return r;
		}
		r.result = UserResult::Ok;
		r.permissions = requester->GetPermissions();
		return r;
	}

	std::string UserManager::SessionName(uint64_t connectionID)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		if (auto it = _sessions.find(connectionID); it != _sessions.end())
			return it->second;
		return {};
	}

	UserManager::Result UserManager::Logout(uint64_t connectionID)
	{
		Result r;
		std::lock_guard<std::mutex> lock(_mutex);
		if (auto it = _sessions.find(connectionID); it != _sessions.end()) {
			loginfo("[users] '{}' logged out (connection {})", it->second, Utility::GetHex(connectionID));
			_sessions.erase(it);
			r.result = UserResult::Ok;
		} else {
			r.result = UserResult::NotLoggedIn;
		}
		return r;
	}

	uint32_t UserManager::UserCount()
	{
		std::lock_guard<std::mutex> lock(_mutex);
		if (!_data)
			return 0;
		uint32_t n = 0;
		for (auto& user : _data->GetFormsOfType<User>())
			if (!user->IsDeleted())
				n++;
		return n;
	}

	void UserManager::EndSession(uint64_t connectionID)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_sessions.erase(connectionID);
		_connectionFailures.erase(connectionID);
	}
}
