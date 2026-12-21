#pragma once

// This source tree builds two applications. Exactly one of these is defined per target (see src/CMakeLists.txt):
//
//   POOL_AGENT  - PoolAgent: headless service (Windows service / Linux daemon). Reports machine status to the
//                 server and executes work the server sends as *signed* tasks. Has no user interface and no user login.
//   POOL_CLIENT - PoolClient: UI application. A user logs in and manages the server and the connected
//                 agents / machines within the privileges of their account. It never executes server tasks.
#if defined(POOL_AGENT) && defined(POOL_CLIENT)
#	error "POOL_AGENT and POOL_CLIENT are mutually exclusive"
#elif !defined(POOL_AGENT) && !defined(POOL_CLIENT)
#	error "define POOL_AGENT or POOL_CLIENT (set by the PoolAgent / PoolClient CMake targets)"
#endif
