mmo_add_test(mysql_wrapper_tests
	base
	log
	virtual_dir)

# The wrapper is compiled straight into the suite instead of linking its library, which brings the MySQL client along.
# fake_mysql.cpp takes the client's place, so the suite needs no server.
target_sources(mysql_wrapper_tests PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR}/../../shared/mysql_wrapper/mysql_connection.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../shared/mysql_wrapper/mysql_exception.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../shared/mysql_wrapper/mysql_migrations.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../shared/mysql_wrapper/mysql_row.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../shared/mysql_wrapper/mysql_select.cpp
)
