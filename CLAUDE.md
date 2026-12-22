# CLAUDE.md

Orientation for working in this repo. Keep it current when architecture changes. `TODO.txt` holds the author's design notes (informal) and is the best statement of intent.

## Purpose

A fleet / pool management system for lab machines (C++23, Windows + Linux). Three independent CMake projects in one repo that build together:

| Dir | Role | Status |
|---|---|---|
| `PoolCommon/` | Static library `PoolCommon::PoolCommon`: serialization, forms/data store, execution engine, messaging, all crypto/TLS/TPM code | Substantial |
| `PoolServer/` | Server executable. Decides *when and how* agents run programs; owns CA, device registry, task-signing keys, persistent data | Working skeleton |
| `PoolClient/` | One source tree, two executables: **PoolAgent** (headless service, `POOL_AGENT`) and **PoolClient** (UI, `POOL_CLIENT`). See below | Early |

## Target architecture (user's stated intent)

- **Server** monitors agents and tells them what to execute; the server controls timing and method.
- **Client must be split in two:**
  1. **Agent** – headless service (Windows service / Linux daemon). Monitors the machine, reports status/logs, executes programs and built-in actions (shutdown, reboot, update) when the server instructs. Only acts on *signed* tasks.
  2. **UI Client** – user-facing app. Logs in with a user account and manages the server and connected agents/machines according to that account's privileges (see `PoolServer/include/Definitions.h`: `UserPermissions`, `DevicePermissions`, `ACL`).
- Design notes in `TODO.txt`: Execution templates (trees of executions with "oracles" deciding success/next step), execution schedules (once/weekly/monthly, target machines, required OS), administrative schedules ("work hours" when nothing may run), an Execution Scheduler (minimize reboots) and a ComputerManager (power on/off). Computer = physical device with ≥1 OS, one agent per OS, one active connection. The UI Client is independent of computers and logs in with user credentials.

## Build

- CMake ≥ 3.22, C++23, vcpkg manifest mode (`vcpkg.json` per project; `VCPKG_ROOT` env var must be set). Windows triplet `x64-windows-static-md` (overlay triplets in `<project>/cmake`), Linux `x64-linux`.
- Presets exist in `PoolClient/CMakePresets.json` and `PoolServer/CMakePresets.json` (also `PoolCommon`): `win-debug`, `win-release`, `win-debug-tests`, `win-release-tests`, `kali-debug`, `kali-release`, `kali-release-noui`, etc. (Ninja; MSVC on Windows, clang-18 on Linux). Build dir: `<project>/build/<preset>`. In-source builds are rejected.
  ```
  cd PoolServer && cmake --preset win-debug && cmake --build build/win-debug
  ```
  `buildKali.sh` in each project does the Linux release build.
- Each exe project pulls Common via `add_subdirectory(../PoolCommon ... EXCLUDE_FROM_ALL)`; there is no top-level CMakeLists. Source lists live in `cmake/sourcelist.cmake` (MSVC/other branches duplicated) — **new files must be added there**, and in Common to both branches.
- `FLEET_WITH_TPM2_TSS` is defined unconditionally in the src CMakeLists; on Linux this needs tpm2-tss (esys, mu, tctildr, rc) libs; Windows uses CNG/NCrypt.
- `EnableUI=ON` (preset `ui`) adds imgui/glfw/glad/glm via vcpkg feature `ui`.
- Windows only: `CrashHandler` (Common) needs the DIA SDK; Linux uses `DeathHandler`.
- No tests exist yet (`BUILD_TESTS=ON` expects a `tests/` dir that is absent). I haven't built anything in this session — verify the build before assuming it passes.

## Dependencies
spdlog, fmt, boost (asio, thread, container, unordered, bimap, circular-buffer, stacktrace, multiprecision), OpenSSL ≥ 3.0 (ML-DSA needs 3.5+), liblzma, magic_enum, frozen, zydis, glaze/nlohmann-json, infoware (Windows), imgui/glfw (UI).

## PoolCommon layout (`include/CommonLib`, `src`)

- **Serialization / forms**: `Serializable.h` (`ISerializable`, `Ref<T>` handle, `FormID`, `FormType` fourcc enum: Execution, ExecutionHandler, TaskController, Input*, Executable, Computer; extra types like `User` are declared in the app, e.g. server `FormTypeAdditional`), `BufferOperations.h` (`Buffer::ArrayBuffer`), `LoadResolver` (two-phase load: `InitializeEarly`/`InitializeLate`), `Data.h` (`IData` form store with save/load, factories registered via `IData::RegisterFormFactory`, `CommonLib::InitCommonLib(settings)` creates the instance). Each serializable has a `version` constant, `GetDataSize/WriteData/ReadData`, `Hash`, `CopyTo`.
- **Execution engine** (derived from the author's TimeFuzz project): `Execution`, `Executable`, `Input`, `CommandLineArgs`, `ExecutionHandler` (runs processes, pipes, timeouts, memory limits), `TaskController` (light/medium/heavy thread pools), `Function.h` (`IFunction` remotely executable work units, `IFunctionFactory`), `ExecutionTask.h` (task templates: node graph with conditions; `ExecutionTask` is incomplete). `Processes`, `Utility` (system limits/usage), `Schedule.h` (incomplete, header-only declarations), `Privileges`, `Logging.h` (`loginfo/logwarn/logcritical` macros).
- **Network** (`Network/`):
  - `Channel` – framed TLS stream over asio; `Communication.h` – application protocol: `ServerFunctions` (client→server posts/requests: `PostClientInfo`, `PostClientStats`, form CRUD) and `ClientFunctions` (server→agent: `RequestClientInfo/Stats`, `ExecuteFunction`, `RunProgram`; ids start at `1<<32`). Messages derive `Functions::IMessage` (type Request/Post/Response + `correspondenceID`), registered in `FunctionRegistry`. Server and client share the message classes, so both sides serialize identically; only handlers differ.
  - `Computer` (form `COMP`, `ComputerType` Agent/Server/StatClient/DataClient), `Pool`, `OrganizationalUnit` (pool/computer hierarchy).
  - **Security stack**: `CertificateManager` (private CA, EC P-256, 30-day client certs auto-renewed, single-use enrollment tokens, revocation file), `DeviceKey` (TPM-resident non-exportable key per machine: Linux tpm2-tss with full attestation, Windows CNG unattested, software fallback; every connection carries a proof signed by the classical key AND an ML-DSA-65 key bound to the TLS session via exporter), `DeviceRegistry` (server-side records + `TrustLevel` Unattested/TpmUnverifiedEk/TpmAttested), `PqSign` (ML-DSA wrappers), `TaskSigning` (server→agent task messages prefixed `FLEETTASK2\n`, signed hybrid Ed25519 + ML-DSA-65, named rotatable keys, per-agent addressing, TTL, persisted replay counter), `TpmStructs`, `Wire.h` (bounds-checked big-endian reader/writer for untrusted input), `FileUtil` (atomic file write).
  - Server identity: TLS cert + pinned ML-DSA `server_pq.pub` (provisioned with `ca.crt`); client verifies a server proof before sending anything.
- Security rule of the design: a compromised TLS channel must never be enough to execute code. Anything that triggers execution on an agent must arrive as a verified signed task (`TaskVerifier`); unsigned messages are informational only.

## PoolServer (`ServerN` namespace)

- `main.cpp`: loads settings, `InitCommonLib`, loads saved forms (Computers), starts `MessageHandler` thread + `ServerController`. CLI: `--new-token <client-name>` bootstraps CA/server cert and prints a one-time enrollment token; `--help`.
- `server.h/.cpp`: `Server` (asio coroutine accept loop, TLS, enrollment, device-key challenge/response, duplicate-name detection, revocation sweep, cert renewal, `sendTask`). `Client` = authenticated connection (id, name from cert CN, trust level).
- `ServerController`: wires CA/DeviceRegistry/TaskSigner/server PQ key and callbacks. **`OnConnect` currently sends a hard-coded demo signed task ("hello from a signed task")** — placeholder to replace with real scheduling.
- `MessageHandler`: queue + worker thread; maps client ids ↔ Computer forms. `Communication` + `ObjectRegistry`: request/response correspondence tracking, per-client form handles (handles persist 60 s after disconnect). `Objects/User.*`: `User` form (password hash, still to be wired to login/permissions).
- Config paths: `data/` (certs, registry, keys; `Settings::GetCertificatePath`), env `FLEET_SERVER_PORT` (default 30000), `SERVER_SAN`, `FLEET_TASK_KEY_NAME`. `Settings::LoadSettings` is a stub (nothing read from JSON yet); `config.json` search paths are in `main.cpp`.

## PoolClient dir (`ClientN` namespace): PoolAgent + PoolClient targets

One CMake project (`PoolClient/CMakeLists.txt`), two targets created by `pool_add_application()` in `src/CMakeLists.txt`; each gets exactly one role define (`include/Role.h` enforces it, included from `PCH.h`). Shared sources are in `SOURCE_FILES`, UI-only in `CLIENT_ONLY_SOURCE_FILES` (`cmake/sourcelist.cmake`). Build one with `cmake --build build/<preset> --target PoolAgent` (or `PoolClient`).

- **PoolAgent (`POOL_AGENT`)**: headless. `main()` runs the connection in the foreground; on Windows `--service` runs it under the SCM (service name `PoolAgent`). Posts stats every 10 s, answers info/stats requests, accepts signed tasks (`TaskVerifier`), refuses unsigned execute requests. `ExecuteFunction`/`RunProgram` handlers are TODO stubs. Data dir: `data/agent` (or `C:\ProgramData\Pool\PoolAgent\data` / `/var/lib/pool/poolagent` when elevated).
- **PoolClient (`POOL_CLIENT`)**: connection on a worker thread, UI (`UI::Main`, GLFW/ImGui, only with `EnableUI`) on the main thread. Never executes tasks (signed tasks are ignored in `ClientConnection::ReceivedMessage`). Sign-in window, then a server overview (uptime, agents online, UI clients, users, server CPU/memory, connected agents), with **Tools** and **Users** menus. Data dir `data/client`; `FLEET_SERVER_PORT` overrides the port.
- Common: `ClientConnection` (`client.*`) enroll/mTLS/device proof/renewal/reconnect; `MessageHandler` queue thread; `Communication` encodes/decodes messages; `Settings` is hard-coded (`127.0.0.1:30000`). Both need `ca.crt` + server PQ pub in their data dir; first run needs the enrollment token as first non-`--` argument (agent and client each need their own token).

## Conventions

- Tabs for indentation, Allman-ish braces (see `.clang-format`/`.editorconfig` in each project); namespaces `CommonLib`, `CommonLib::Network`, `ServerN`, `ClientN`.
- Singletons via `static GetSingleton()`; `Ref<T>` for forms; manual `std::atomic_flag` spinlocks in places.
- `SendMessage` is a Win32 macro: files wrap it in `#pragma push_macro/undef/pop_macro("SendMessage")` — keep that pattern.
- Network failures use `fail(...)` (throws with OpenSSL error queue appended); wire parsing must go through `WireReader` (input is untrusted).
- Incremental protocol versioning: bump the `version` of a serializable/message when changing its layout and handle old versions in `ReadData`.
- Commits are short lowercase messages (e.g. "fix schedule").

## Known rough edges (worth knowing before editing)
- README files are placeholders.
- `Schedule`, `ExecutionTask`, `ACL::AddUserPermission`, `Settings::LoadSettings`, and client message handling are unfinished stubs.
- `MessageHandler` frees received buffers with `delete` on a `new[]`-style buffer in client (`delete message.data`) — verify allocation form before touching.

## Roles, users and permissions (added with the user account work)

- **Enrollment role**: tokens are issued with a role: `PoolServer --new-token <name> [agent|client]` (default `agent`). Stored in `tokens.txt` / `devices.txt`. **agent** devices must meet the server's `minTrust` (TPM); **client** (UI) devices are exempt and the UI build always uses a software device key (`DeviceKeyPolicy::SoftwareOnly`). Servers only send signed tasks to agents; UI clients may only send user-management messages.
- **Server sessions**: `Server::handleConnection` sets `Channel::SetClientID`, `ServerController::OnConnect` calls `MessageHandler::RegisterClient`. Agents → `Computer` forms and `Communication::HandleMessage`; UI clients → `Communication::HandleUserMessage` (only Login / CreateUser / GrantPermissions, see `Network/UserMessages.h`). `Client::isLocal()` = loopback or peer address == the address it reached us on.
- **`UserManager`** (`PoolServer/src/UserManager.cpp`) owns all account rules:
  - Default `Administrator` (`User::IsDefaultAdministrator`, all permissions incl. `Root`) is created on first start with a random password printed once to stdout (never logged); `--reset-admin-password` makes a new one. It can only log in from a local connection (checked before the password).
  - `CreateNewUser` permission needed to create users; granting needs `GrantUserPermissions` and only permissions the granter holds, never to oneself; `GrantUserPermissions` can only be granted by the default Administrator; `Root` can never be granted; everyone gets `Login`.
  - Passwords: PBKDF2-HMAC-SHA512 (600k iterations, per-user salt, constant-time compare) in `User`. 5 failed logins lock a user / a connection for 5 min. Users are `User` forms persisted through `IData::Save` after each change.
  - Permission bits live in `CommonLib/Permissions.h` (shared with the UI client).
- **UI client**: `UserSession` (login state, thread-safe), `ServerData` (overview + user list as last reported) and `Communication::Login/CreateUser/GrantPermissions/DeleteUser/RequestOverview/RequestUsers`. The server remembers a login per connection, so the client resets on (dis)connect. Every request registers a correspondence (`Expect`) and a response is only accepted if it matches one (`Answered`, one-time); pending requests are dropped on (dis)connect. `UserSession` ends a request after 20 s with "no answer from the server".
- **UI look** (`UI/Theme.*`): presets *Midnight* (blue) and *Graphite* (grey/amber) in the Tools > Appearance menu, stored in `<data dir>/ui_theme.txt`; system fonts (Segoe UI / Consolas, Noto/DejaVu on Linux) with ImGui's default as fallback. Menus: **Tools** (refresh, appearance), **Users** (create, grant, delete with confirmation, list); the account menu (top right) has Sign out (`Communication::Logout`: clears local state at once, tells the server to forget the login). `UI/UIMain.cpp` holds the windows. Escape closes every modal; Create/Grant ask "Discard changes?" first when something was entered (`CloseGuard`).
- **More user messages** (`Network/UserMessages.h`): `DeleteUser` (needs `UserPermissions::DeleteUser`; never the Administrator or oneself; deleting an admin is Administrator-only; nobody can delete someone with permissions they lack; the deleted user's logins end), `ListUsers` (needs a user-management permission), `ServerOverview` (any logged-in user; device details only with `ViewDevices`; its messages live in `Network/ServerMessages.h`, not in `UserMessages.h`, which is for accounts/sessions only). A connection enrolled as `agent` that sends any user request gets `NotAllowed` with a hint to enroll with role `client` (`Communication::RejectUserRequest`). Deleted `User` forms stay in memory (flagged) until restart, so lookups must skip `IsDeleted()`.
- **Pools and computers** (organizational units): `Pool` (form `POOL`, `FormType::Pool`, factory registered in `InitCommonLib`) holds `Ref<OrganizationalUnit>` members, which are `Computer`s or other `Pool`s. A unit is in at most one pool (the parent is stored as `OrganizationalUnit::_parentOU`, set by `Pool::AddMember`/`RemoveMember`; `UnitManager` still finds parents by searching the pools). Messages in `Network/UnitMessages.h` (`ListUnits`, `CreatePool`, `RenamePool`, `DeletePool`, `MoveUnit`; the `ServerFunctions` ids follow `Logout`). Server rules live in `UnitManager` (`PoolServer/src/UnitManager.cpp`), glue in `CommunicationUnits.cpp`: viewing needs `ViewDevices`, changing needs the new permission `ManageUnits`; pool names 1-64 printable chars, unique among siblings; only empty pools can be deleted; a pool can't go into itself or its own pools. `MoveUnit` with parent 0 = out of its pool. Online state comes from `MessageHandler::OnlineComputers()`. Deleted forms stay in memory flagged, so `GetFormsOfType` results must be filtered by `IsDeleted()`.
- **Work hours** (`PoolServer/include/Objects/AdministrativeSchedule.h`, form `ASCH`, one instance: a loaded schedule attaches itself to the data in `InitializeEarly` and registers as `AdministrativeSchedule::Get()` in `InitializeLate`, so it works right after the load; `Open(data)` only creates it on the first start; the data is held weak to avoid a cycle with the store): per-unit weekly intervals plus exceptions (a span from date+time to date+time, e.g. day 1 15:00 until day 13 07:00; `Work` adds, `Free` removes), all UTC, intervals never cross midnight. Keyed by unit `FormID`. A unit inherits its parents (walked via `OrganizationalUnit::GetParentOU`) unless its entry has `inherit=false`; effective hours are built root first, own last, so own hours and exceptions come on top. API: `IsWorkHours`, `WorkIntervals(ou, date)`, `NextWorkChange`, `SetWorkHours`, `AddException`, `RemoveException`, `SetInherit`, `RemoveSchedule`. No authorization or saving inside (callers check permissions and call `Data::Save`); `UnitManager::DeletePool` drops the pool's entry. Not yet exposed through messages or the UI.
- **UI client tabs**: after sign-in the main window has tabs *Server overview* and *Computers* (`UI/ComputersTab.*`: pool tree on the left, contents of the selected pool with breadcrumb top right, "computers not in a pool" bottom right; drag and drop onto a pool or "All pools", right-click menu, dialogs for new/rename/move/delete). Client state in `UnitData` (list + result of the last change, refreshed every 3 s while the tab is shown). Shared widgets (buttons, `CloseGuard`, ...) are in `UI/Widgets.*`.
- Not done: revoking permissions, changing passwords, managing agents beyond organizing them (no remote actions yet). Newly connected agents get the name "Unknonwn" until something sets it (`MessageHandler::RegisterClient`), so several look alike in the Computers tab.

## Building from a plain shell
Visual Studio's CMake/Ninja are not on PATH. Use a .bat that calls `D:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat`, adds `...\Common7\IDE\CommonExtensions\Microsoft\CMake\{CMake\bin,Ninja}` to PATH, then `cmake --build build\win-debug [--target PoolAgent|PoolClient]` inside the project dir. Linking fails with LNK1104 while the user's `PoolServer.exe` / `PoolAgent.exe` are running; do not kill them, objects still compile.
