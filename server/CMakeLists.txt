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
					  EpollNetEngine.cpp)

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
