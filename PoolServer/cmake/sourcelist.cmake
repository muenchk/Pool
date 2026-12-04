if("${CMAKE_CXX_COMPILER_ID}" STREQUAL "MSVC" OR "${CMAKE_CXX_COMPILER_ID};${CMAKE_CXX_COMPILER_FRONTEND_VARIANT}" STREQUAL "Clang;MSVC")

set(SOURCE_FILES
	"${SOURCE_DIR}/../include/ServerController.h"
	"${SOURCE_DIR}/../include/Network/server.h"
	"${SOURCE_DIR}/../include/Settings.h"

	"${SOURCE_DIR}/main.cpp"
	"${SOURCE_DIR}/ServerController.cpp"
	"${SOURCE_DIR}/Settings.cpp"
	"${SOURCE_DIR}/Network/server.cpp"
)
else()

set(SOURCE_FILES
	"${SOURCE_DIR}/../include/ServerController.h"
	"${SOURCE_DIR}/../include/Network/server.h"
	"${SOURCE_DIR}/../include/Settings.h"

	"${SOURCE_DIR}/main.cpp"
	"${SOURCE_DIR}/ServerController.cpp"
	"${SOURCE_DIR}/Settings.cpp"
	"${SOURCE_DIR}/Network/server.cpp"
)

endif()
