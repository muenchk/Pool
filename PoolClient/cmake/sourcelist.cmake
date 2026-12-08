if("${CMAKE_CXX_COMPILER_ID}" STREQUAL "MSVC" OR "${CMAKE_CXX_COMPILER_ID};${CMAKE_CXX_COMPILER_FRONTEND_VARIANT}" STREQUAL "Clang;MSVC")

set(SOURCE_FILES
	"${SOURCE_DIR}/../include/client.h"
	"${SOURCE_DIR}/../include/Data.h"

	"${SOURCE_DIR}/client.cpp"
	"${SOURCE_DIR}/Data.cpp"
	"${SOURCE_DIR}/main.cpp"
)
else()

set(SOURCE_FILES
	"${SOURCE_DIR}/../include/client.h"
	"${SOURCE_DIR}/../include/Data.h"

	"${SOURCE_DIR}/client.cpp"
	"${SOURCE_DIR}/Data.cpp"
	"${SOURCE_DIR}/main.cpp"
)

endif()
