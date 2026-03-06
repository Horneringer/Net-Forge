cmake_minimum_required(VERSION 3.5)

project(server LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(server main.cpp
					  chatServer.hpp
					  chatServer.cpp
					  ServerLogger.hpp
					  ServerLogger.cpp
					  INetEngine.hpp
					  EpollNetEngine.hpp
					  EpollNetEngine.cpp
					  LibeventNetEngine.hpp
					  LibeventNetEngine.cpp
					  LibuvNetEngine.hpp
					  LibuvNetEngine.cpp
					  AsioNetEngine.hpp
					  AsioNetEngine.cpp)

find_package(PkgConfig REQUIRED)


# поиск через pkg-config

#libevent
pkg_check_modules(LIBEVENT REQUIRED libevent)
# подключение заголовков
target_include_directories(server PRIVATE ${LIBEVENT_INCLUDE_DIRS})
# подключение библиотеки
target_link_libraries(server PRIVATE ${LIBEVENT_LIBRARIES}  -levent_openssl -lssl -lcrypto)

#libuv
pkg_check_modules(LIBUV REQUIRED libuv)
target_include_directories(server PRIVATE ${LIBUV_INCLUDE_DIRS})
target_link_libraries(server PRIVATE ${LIBUV_LIBRARIES})

#asio
find_package(Boost REQUIRED COMPONENTS system)
find_package(Threads REQUIRED)
find_package(OpenSSL REQUIRED)
target_link_libraries(server PRIVATE
	Boost::headers
	Boost::system
	Threads::Threads
	OpenSSL::SSL
)

find_package(nlohmann_json CONFIG REQUIRED)
target_link_libraries(server PRIVATE nlohmann_json::nlohmann_json)

find_package(Doxygen QUIET)
if(DOXYGEN_FOUND)
	set(DOXYGEN_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/doc)
	set(DOXYGEN_INPUT "${CMAKE_SOURCE_DIR}")
	set(DOXYGEN_RECURSIVE YES)
	add_custom_target(docs
		COMMAND ${DOXYGEN_EXECUTABLE} ${CMAKE_SOURCE_DIR}/Doxyfile
		WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
		COMMENT "Генерация Doxygen-документации"
	)
endif()
