cmake_minimum_required(VERSION 3.22.1)
project(cronet_bypass LANGUAGES C CXX)

find_package(shadowhook REQUIRED CONFIG)

add_library(cronet_bypass SHARED
    cronet_bypass.cpp
)

target_link_libraries(cronet_bypass
    PRIVATE
    shadowhook::shadowhook
    log
    dl
)
