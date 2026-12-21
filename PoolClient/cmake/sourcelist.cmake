# Shared by PoolAgent and PoolClient
set(SOURCE_FILES
	"${SOURCE_DIR}/../include/client.h"
	"${SOURCE_DIR}/../include/Communication.h"
	"${SOURCE_DIR}/../include/Data.h"
	"${SOURCE_DIR}/../include/MessageHandler.h"
	"${SOURCE_DIR}/../include/Settings.h"

	"${SOURCE_DIR}/client.cpp"
	"${SOURCE_DIR}/Communication.cpp"
	"${SOURCE_DIR}/Data.cpp"
	"${SOURCE_DIR}/main.cpp"
	"${SOURCE_DIR}/MessageHandler.cpp"
	"${SOURCE_DIR}/Settings.cpp"
)

# Only built into PoolClient (UI)
set(CLIENT_ONLY_SOURCE_FILES
	"${SOURCE_DIR}/../include/UserSession.h"
	"${SOURCE_DIR}/../include/ServerData.h"
	"${SOURCE_DIR}/../include/UI/UIMain.h"
	"${SOURCE_DIR}/../include/UI/Theme.h"
	"${SOURCE_DIR}/../include/UI/Widgets.h"
	"${SOURCE_DIR}/../include/UI/ComputersTab.h"
	"${SOURCE_DIR}/../include/UnitData.h"
	"${SOURCE_DIR}/UserSession.cpp"
	"${SOURCE_DIR}/ServerData.cpp"
	"${SOURCE_DIR}/UI/UIMain.cpp"
	"${SOURCE_DIR}/UI/Theme.cpp"
	"${SOURCE_DIR}/UI/Widgets.cpp"
	"${SOURCE_DIR}/UI/ComputersTab.cpp"
	"${SOURCE_DIR}/UnitData.cpp"
)
