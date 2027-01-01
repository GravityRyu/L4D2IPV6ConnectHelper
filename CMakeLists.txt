cmake_minimum_required(VERSION 3.16)

if(CMAKE_HOST_APPLE)
    set(CMAKE_OSX_ARCHITECTURES arm64 CACHE STRING "Build for Apple Silicon")
endif()

project(ipv6fowarder LANGUAGES CXX)

if(WIN32)
    option(L4D2_LEGACY_QT5 "Build the original Qt 5 Windows client instead of Win32" OFF)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Darwin" OR CMAKE_SYSTEM_NAME STREQUAL "FreeBSD"
   OR (WIN32 AND NOT L4D2_LEGACY_QT5))
    set(CMAKE_CXX_STANDARD 17)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    include(CTest)
    add_subdirectory(native)
    return()
endif()

# 更改编码为UF-8
if(MSVC)
    add_compile_options(/wd4828) #屏蔽4828错误
    add_compile_options("$<$<C_COMPILER_ID:MSVC>:/utf-8>")
    add_compile_options("$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")
    add_compile_options( /utf-8 ) # 修改msvc默认utf-8编码支持
elseif (CMAKE_COMPILER_IS_GNUCXX)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fexec-charset=UTF-8")
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -fexec-charset=UTF-8")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)


add_subdirectory(ipv6forwarder-gui)
add_subdirectory(socatCmdGenerator)

add_subdirectory(UdpForwarder_lib)








