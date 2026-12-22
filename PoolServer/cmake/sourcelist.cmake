if("${CMAKE_CXX_COMPILER_ID}" STREQUAL "MSVC" OR "${CMAKE_CXX_COMPILER_ID};${CMAKE_CXX_COMPILER_FRONTEND_VARIANT}" STREQUAL "Clang;MSVC")

set(SOURCE_FILES
	"${SOURCE_DIR}/../include/Communication.h"
	"${SOURCE_DIR}/../include/ComputerManager.h"
	"${SOURCE_DIR}/../include/Definitions.h"
	"${SOURCE_DIR}/../include/Messagehandler.h"
	"${SOURCE_DIR}/../include/ServerController.h"
	"${SOURCE_DIR}/../include/UserManager.h"
	"${SOURCE_DIR}/../include/UnitManager.h"
	"${SOURCE_DIR}/../include/Settings.h"
	"${SOURCE_DIR}/../include/Objects/AdministrativeSchedule.h"
	"${SOURCE_DIR}/../include/Objects/Scheduler.h"
	"${SOURCE_DIR}/../include/Objects/User.h"
	"${SOURCE_DIR}/../include/ObjectRegistry.h"
	
	"${SOURCE_DIR}/Communication.cpp"
	"${SOURCE_DIR}/CommunicationUnits.cpp"
	"${SOURCE_DIR}/ComputerManager.cpp"
	"${SOURCE_DIR}/main.cpp"
	"${SOURCE_DIR}/MessageHandler.cpp"
	"${SOURCE_DIR}/ObjectRegistry.cpp"
	"${SOURCE_DIR}/server.cpp"
	"${SOURCE_DIR}/ServerController.cpp"
	"${SOURCE_DIR}/Settings.cpp"
	"${SOURCE_DIR}/UserManager.cpp"
	"${SOURCE_DIR}/UnitManager.cpp"
	"${SOURCE_DIR}/Objects/AdministrativeSchedule.cpp"
	"${SOURCE_DIR}/Objects/Scheduler.cpp"
	"${SOURCE_DIR}/Objects/User.cpp"
)
else()

set(SOURCE_FILES
	"${SOURCE_DIR}/../include/Communication.h"
	"${SOURCE_DIR}/../include/ComputerManager.h"
	"${SOURCE_DIR}/../include/Definitions.h"
	"${SOURCE_DIR}/../include/Messagehandler.h"
	"${SOURCE_DIR}/../include/ServerController.h"
	"${SOURCE_DIR}/../include/UserManager.h"
	"${SOURCE_DIR}/../include/UnitManager.h"
	"${SOURCE_DIR}/../include/Settings.h"
	"${SOURCE_DIR}/../include/Objects/AdministrativeSchedule.h"
	"${SOURCE_DIR}/../include/Objects/Scheduler.h"
	"${SOURCE_DIR}/../include/Objects/User.h"
	"${SOURCE_DIR}/../include/ObjectRegistry.h"
	
	"${SOURCE_DIR}/Communication.cpp"
	"${SOURCE_DIR}/CommunicationUnits.cpp"
	"${SOURCE_DIR}/ComputerManager.cpp"
	"${SOURCE_DIR}/main.cpp"
	"${SOURCE_DIR}/MessageHandler.cpp"
	"${SOURCE_DIR}/ObjectRegistry.cpp"
	"${SOURCE_DIR}/server.cpp"
	"${SOURCE_DIR}/ServerController.cpp"
	"${SOURCE_DIR}/Settings.cpp"
	"${SOURCE_DIR}/UserManager.cpp"
	"${SOURCE_DIR}/UnitManager.cpp"
	"${SOURCE_DIR}/Objects/AdministrativeSchedule.cpp"
	"${SOURCE_DIR}/Objects/Scheduler.cpp"
	"${SOURCE_DIR}/Objects/User.cpp"
)

endif()
