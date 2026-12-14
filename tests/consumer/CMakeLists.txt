# A minimal project that uses this lib the way a program with its own
# libwebsockets does: it finds libwebsockets first, then adds the lib with
# add_subdirectory and links both. The lib must use the project's
# libwebsockets rather than download a second copy. Built by
# Dockerfile.lws-minimum; it only needs to configure, compile and link.

cmake_minimum_required(VERSION 3.14)

project(bcs2s_consumer C CXX)

# The project's own libwebsockets, found before the lib is added
find_package(libwebsockets CONFIG REQUIRED)

set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} "${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/")
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../.." brainclouds2s)

add_executable(bcs2s_consumer main.cpp)
# Link the same libwebsockets target the lib uses. An install may provide the
# static target, the shared one, or both; BCS2S_LIBWEBSOCKETS_TARGET picks one.
if (BCS2S_LIBWEBSOCKETS_TARGET)
    target_link_libraries(bcs2s_consumer PRIVATE brainCloudS2S ${BCS2S_LIBWEBSOCKETS_TARGET})
elseif (TARGET websockets)
    target_link_libraries(bcs2s_consumer PRIVATE brainCloudS2S websockets)
else()
    target_link_libraries(bcs2s_consumer PRIVATE brainCloudS2S websockets_shared)
endif()
