#!/bin/bash

# Create a configuration file from environment variables
cat > /app/config/realm_server.cfg << EOF
version = 1

mysqlDatabase = 
(
	port = 3306
    host = "${MYSQL_HOST_NAME}"
    user = "${MYSQL_USER_NAME}"
    password = "${MYSQL_PASSWORD}"
    database = "${MYSQL_DATABASE}"
    poolSize = ${MYSQL_POOL_SIZE:-4}
)

realmConfig = 
(
	loginServerAddress = "${LOGIN_HOST_NAME}"
	loginServerPort = 6279
	realmName = "${LOGIN_REALM_NAME}"
	realmPasswordHash = "${LOGIN_REALM_PASSWORD_HASH}"
)

webServer = 
(
	port = 8092
	ssl_port = 8093
    user = "${WEB_API_USER}"
    password = "${WEB_API_PASSWORD}"
)

playerManager = 
(
	port = 8130
	maxCount = ${REALM_MAX_PLAYERS:-4000}
)

worldManager = 
(
	port = 6280
	maxCount = 255
)

shards = 
(
	maxPerMap = ${SHARDS_MAX_PER_MAP:-1}
	softLimit = ${SHARDS_SOFT_LIMIT:-150}
	hardLimit = ${SHARDS_HARD_LIMIT:-200}
	autoMerge = ${SHARDS_AUTO_MERGE:-1}
)

folders = 
(
	data = "${DATA_DIR}"
)

log = 
(
	active = 1
	fileName = "logs/logs"
	buffering = 0
)
crashReport =
(
	enabled = ${CRASH_REPORT_ENABLED:-1}
	apiUrl = "${CRASH_REPORT_API_URL:-https://error.mmo-dev.net}"
)
EOF

# A realm of several processes: one hub and any number of workers, see docs/realm-services.md. Without REALM_ROLE this
# process is the whole realm.
if [ -n "${REALM_ROLE}" ]; then
	cat >> /app/config/realm_server.cfg << EOF
cluster =
(
	role = "${REALM_ROLE}"
	hubAddress = "${HUB_ADDRESS}"
	hubPort = ${HUB_PORT:-6280}
	name = "${WORKER_NAME}"
	passwordHash = "${WORKER_PASSWORD_HASH}"
	clientAddress = "${WORKER_CLIENT_ADDRESS}"
	clientPort = ${WORKER_CLIENT_PORT:-0}
	internalAddress = "${WORKER_INTERNAL_ADDRESS}"
)
EOF
fi

# Start the server. exec replaces this shell, so the server is PID 1 and gets docker's SIGTERM
# itself: bash as PID 1 neither forwards it nor dies of it, and docker would SIGKILL the server
# after the grace period instead of letting it save and stop.
exec ./realm_server
