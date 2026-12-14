cmake_minimum_required(VERSION 3.20)
project(Nova-PS1 CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

file(GLOB_RECURSE NOVA_SOURCES
    ${CMAKE_SOURCE_DIR}/src/Core/*.cpp
)

add_library(nova-core STATIC ${NOVA_SOURCES})
add_executable(nova-ps1 ${CMAKE_SOURCE_DIR}/src/main.cpp)
target_link_libraries(nova-ps1 PRIVATE nova-core)
if(MINGW)
    target_link_options(nova-ps1 PRIVATE -static)
endif()
if(WIN32)
    target_sources(nova-ps1 PRIVATE ${CMAKE_SOURCE_DIR}/src/VideoWindow.cpp)
    target_link_libraries(nova-ps1 PRIVATE user32 gdi32)
endif()

target_include_directories(nova-core PUBLIC
    ${CMAKE_SOURCE_DIR}/src
)

if(MSVC)
    target_compile_options(nova-core PRIVATE /W4 /WX-)
else()
    target_compile_options(nova-core PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(nova-core-test tests/CoreTest.cpp)
    target_link_libraries(nova-core-test PRIVATE nova-core)
    add_test(NAME nova-core-test COMMAND nova-core-test)
endif()