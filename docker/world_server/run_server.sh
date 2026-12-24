#!/bin/bash

# Create a configuration file from environment variables
cat > /app/config/world_server.cfg << EOF
version = 1

mysqlDatabase = 
(
	port = 3306
    host = "${MYSQL_HOST_NAME}"
    user = "${MYSQL_USER_NAME}"
    password = "${MYSQL_PASSWORD}"
    database = "${MYSQL_DATABASE}"
)

worldConfig = 
(
	realmServerAddress = "${REALM_HOST_NAME}"
	realmServerPort = ${REALM_WORLD_PORT}
	realmServerAuthName = "${REALM_WORLD_NAME}"
	realmServerPassword = "${REALM_WORLD_PASSWORD_HASH}"
	hostedMaps = {${HOSTED_MAP_IDS}}
)

webServer = 
(
	port = 8094
	ssl_port = 8095
	user = "${WEB_API_USER}"
	password = "${WEB_API_PASSWORD}"
)

playerManager = 
(
	maxCount = ${WORLD_MAX_PLAYERS:-400}
	characterSaveSeconds = ${CHARACTER_SAVE_SECONDS:-60}
)

playerServer =
(
	port = ${NODE_PLAYER_PORT:-8140}
	publicAddress = "${NODE_PUBLIC_ADDRESS}"
	publicPort = ${NODE_PUBLIC_PORT:-0}
	sendIntervalMs = ${NODE_SEND_INTERVAL_MS:-10}
)

folders =
(
	data = "${DATA_DIR}"
	maps = "${NAV_DIR}"
	worldData = "${WORLD_DATA_DIR}"
)

log = 
(
	active = 1
	fileName = "logs/logs"
	buffering = 0
)
bugReport =
(
	enabled = ${BUG_REPORT_ENABLED:-0}
	apiUrl = "${BUG_REPORT_API_URL:-https://error.mmo-dev.net}"
	apiKey = "${BUG_REPORT_API_KEY}"
)
crashReport =
(
	enabled = ${CRASH_REPORT_ENABLED:-1}
	apiUrl = "${CRASH_REPORT_API_URL:-https://error.mmo-dev.net}"
)
EOF

# Start the server. exec replaces this shell, so the server is PID 1 and gets docker's SIGTERM
# itself: bash as PID 1 neither forwards it nor dies of it, and docker would SIGKILL the server
# after the grace period instead of letting it save and stop.
exec ./world_server
