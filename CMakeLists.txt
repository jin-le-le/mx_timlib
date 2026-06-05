cmake_minimum_required(VERSION 3.10)
project(mx_timlib C)

# C标准
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

# 头文件目录
include_directories(${CMAKE_CURRENT_SOURCE_DIR})

# 源文件
set(SOURCES
    mx_timlib.c
)

# 静态库
add_library(mx_timlib STATIC ${SOURCES})
target_include_directories(mx_timlib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})