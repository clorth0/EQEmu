cmake_minimum_required(VERSION 3.20)

add_executable(headless_client
	bot.cpp
	crypt.cpp
	main.cpp
	session.cpp
	zone_points.cpp
	water_zone.cpp
)

target_include_directories(headless_client PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(headless_client PRIVATE common OpenSSL::SSL OpenSSL::Crypto)
target_compile_definitions(headless_client PRIVATE EQEMU_USE_OPENSSL)

set_target_properties(headless_client PROPERTIES
	RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin
	FOLDER executables/tools
)
