cmake_minimum_required(VERSION 3.14)
include(FetchContent)

project(brainCloudS2S)

# Setup modules path
set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH}
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/")

#=============================================================================
# CMake options
#=============================================================================
option(BUILD_TESTS "brainCloud Unit Tests" OFF)
option(USE_CURL_WIN "Force use libCurl on Win32" OFF)

if(DEFINED SSL_ALLOW_SELFSIGNED)
    set(SSL_ALLOW_SELFSIGNED 1)
else()
    set(SSL_ALLOW_SELFSIGNED 0)
endif()

#=============================================================================
# Definitions
#=============================================================================

if (SSL_ALLOW_SELFSIGNED)
    message("brainCloudS2S Skipping certificate verification for HTTP and RTT")
    add_definitions(-DBC_SSL_ALLOW_SELFSIGNED)
else()
    message("brainCloudS2S Verifying certificates for HTTP and RTT")
endif()

set(USE_LIBWEBSOCKETS 1)

# libwebsockets: if the parent project already defines a libwebsockets target
# ("websockets" or "websockets_shared"), the lib uses it. Otherwise it
# downloads and builds libwebsockets, unless this option is on, in which case
# it uses an installed libwebsockets (found with find_package).
option(BCS2S_USE_SYSTEM_LIBWEBSOCKETS "Use an installed libwebsockets instead of downloading one" OFF)
# Which libwebsockets target to link when the parent project or an install
# provides it. Empty picks "websockets" (static), then "websockets_shared".
# Set it if your project links websockets_shared and both targets exist.
set(BCS2S_LIBWEBSOCKETS_TARGET "" CACHE STRING "libwebsockets target to link: websockets or websockets_shared (empty picks one)")

if (DEFINED BC_USE_OPENSSL)
    message(WARNING "brainCloudS2S BC_USE_OPENSSL no longer has any effect: a downloaded libwebsockets always uses OpenSSL, and a provided one keeps its own TLS library.")
endif()

#=============================================================================
# Compiler flags
#=============================================================================
# We want to use C++11 flag on the compiler
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)

#=============================================================================
# BraincloudS2S client
#=============================================================================
set (BC_DIR "${PROJECT_SOURCE_DIR}")
set (OS_SPECIFIC_SRCS "")
set (OS_SPECIFIC_INCS "")

file(GLOB_RECURSE JSONCPP_INCS_FILES "${BC_DIR}/lib/jsoncpp-1.0.0/*.h")
file(GLOB_RECURSE JSONCPP_SRCS_FILES "${BC_DIR}/lib/jsoncpp-1.0.0/*.cpp")

# Useful flags
if (UNIX AND NOT APPLE AND NOT ANDROID)
    set(LINUX 1)
endif()

# Sockets
if (USE_LIBWEBSOCKETS)
    list(APPEND OS_SPECIFIC_INCS
            "include/DefaultWebSocket.h")
    list(APPEND OS_SPECIFIC_SRCS "src/DefaultWebSocket.cpp")
endif()
if (UNIX)
	add_definitions(-DUSE_TCP)
    list(APPEND OS_SPECIFIC_INCS
            "include/DefaultTCPSocket.h")
    list(APPEND OS_SPECIFIC_SRCS "src/DefaultTCPSocket.cpp")
endif()

list(APPEND includes PUBLIC "include")
list(APPEND includes PUBLIC "lib/jsoncpp-1.0.0")

#=============================================================================
# Libraries
#=============================================================================
find_package(CURL REQUIRED)

if (USE_LIBWEBSOCKETS)
    # LibWebSockets
    option(LWS_WITHOUT_SERVER
            "Don't build the server part of the library" ON)
    option(LWS_WITHOUT_TESTAPPS
            "Don't build the libwebsocket-test-apps" ON)
    option(LWS_WITHOUT_TEST_SERVER
            "Don't build the test server" ON)
    option(LWS_WITHOUT_TEST_SERVER_EXTPOLL
            "Don't build the test server version that uses external poll" ON)
    option(LWS_WITHOUT_TEST_PING
            "Don't build the ping test application" ON)
    option(LWS_WITHOUT_TEST_CLIENT
            "Don't build the client test application" ON)
    option(LWS_WITH_SHARED
            "Build the shared version of the library" OFF)
    option(LWS_WITHOUT_EXTENSIONS "" ON)
    option(LWS_WITH_TLS "" ON)

    # Use the project's libwebsockets when it provides one, so a program that
    # also uses libwebsockets links a single copy. The minimum supported
    # version is checked at compile time in DefaultWebSocket.h.
    #
    # libwebsockets names its static library target "websockets" and its
    # shared one "websockets_shared", and an install may have either or both.
    # Sets BCS2S_LWS_TARGET to the one to link, or to "" if none exists yet:
    # BCS2S_LIBWEBSOCKETS_TARGET if set, otherwise "websockets", otherwise
    # "websockets_shared".
    function(bcs2s_pick_lws_target)
        if (BCS2S_LIBWEBSOCKETS_TARGET)
            if (TARGET ${BCS2S_LIBWEBSOCKETS_TARGET})
                set(BCS2S_LWS_TARGET ${BCS2S_LIBWEBSOCKETS_TARGET} PARENT_SCOPE)
            else()
                set(BCS2S_LWS_TARGET "" PARENT_SCOPE)
            endif()
        elseif (TARGET websockets)
            set(BCS2S_LWS_TARGET websockets PARENT_SCOPE)
            if (TARGET websockets_shared)
                message("brainCloudS2S Both 'websockets' and 'websockets_shared' exist; using 'websockets'. If your project links 'websockets_shared', set BCS2S_LIBWEBSOCKETS_TARGET=websockets_shared so the program has one libwebsockets.")
            endif()
        elseif (TARGET websockets_shared)
            set(BCS2S_LWS_TARGET websockets_shared PARENT_SCOPE)
        else()
            set(BCS2S_LWS_TARGET "" PARENT_SCOPE)
        endif()
    endfunction()

    bcs2s_pick_lws_target()
    if (BCS2S_LWS_TARGET)
        message("brainCloudS2S Using the libwebsockets target '${BCS2S_LWS_TARGET}' provided by the parent project")
    elseif (BCS2S_USE_SYSTEM_LIBWEBSOCKETS)
        find_package(libwebsockets CONFIG REQUIRED)
        bcs2s_pick_lws_target()
        if (NOT BCS2S_LWS_TARGET)
            if (BCS2S_LIBWEBSOCKETS_TARGET)
                message(FATAL_ERROR "brainCloudS2S BCS2S_LIBWEBSOCKETS_TARGET is '${BCS2S_LIBWEBSOCKETS_TARGET}', but the libwebsockets found in ${libwebsockets_DIR} doesn't define it")
            endif()
            message(FATAL_ERROR "brainCloudS2S found libwebsockets in ${libwebsockets_DIR}, but it defines neither a 'websockets' nor a 'websockets_shared' target")
        endif()
        message("brainCloudS2S Using installed libwebsockets ${libwebsockets_VERSION} (target '${BCS2S_LWS_TARGET}') from ${libwebsockets_DIR}")
    else()
        if (BCS2S_LIBWEBSOCKETS_TARGET)
            message(FATAL_ERROR "brainCloudS2S BCS2S_LIBWEBSOCKETS_TARGET is '${BCS2S_LIBWEBSOCKETS_TARGET}', but no such target exists. Set it only when your project provides that target before adding this lib, or together with BCS2S_USE_SYSTEM_LIBWEBSOCKETS=ON.")
        endif()
        # The downloaded libwebsockets uses OpenSSL. FORCE overrides an mbedTLS
        # setting cached by an older version of this lib.
        find_package(OpenSSL REQUIRED)
        set(LWS_WITH_SSL ON CACHE BOOL "" FORCE)
        set(LWS_WITH_MBEDTLS OFF CACHE BOOL "" FORCE)
        option(LWS_SSL_CLIENT_USE_OS_CA_CERTS "" ON)
        FetchContent_Declare(
            libwebsockets
            GIT_REPOSITORY https://github.com/warmcat/libwebsockets.git
            GIT_TAG        v4.3.3
            GIT_SHALLOW    TRUE
        )
        FetchContent_MakeAvailable(libwebsockets)
        set(BCS2S_LWS_TARGET websockets)

        # libwebsockets exports OpenSSL's include folder, which vcpkg installs inside the
        # build folder, and CMake rejects exported paths there unless they're build-only.
        get_target_property(BCS2S_LWS_INCLUDES websockets INTERFACE_INCLUDE_DIRECTORIES)
        if (BCS2S_LWS_INCLUDES)
            set(BCS2S_LWS_FIXED_INCLUDES "")
            foreach(BCS2S_INC IN LISTS BCS2S_LWS_INCLUDES)
                string(FIND "${BCS2S_INC}" "${CMAKE_BINARY_DIR}/" BCS2S_POS)
                if (BCS2S_POS EQUAL 0)
                    list(APPEND BCS2S_LWS_FIXED_INCLUDES "$<BUILD_INTERFACE:${BCS2S_INC}>")
                else()
                    list(APPEND BCS2S_LWS_FIXED_INCLUDES "${BCS2S_INC}")
                endif()
            endforeach()
            set_target_properties(websockets PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${BCS2S_LWS_FIXED_INCLUDES}")
        endif()
    endif()

endif()

add_library(brainCloudS2S STATIC
        # public headers
        include/brainclouds2s.h
        include/brainclouds2s-rtt.h
        include/brainclouds2s-globalfilev3.h
        include/brainclouds2s-prl.h
        include/BrainCloudTypes.h
        include/IRTTCallback.h
        include/IRTTConnectCallback.h
        include/IServerCallback.h
        include/ISocket.h
        include/ITCPSocket.h
        include/IWebSocket.h
        include/OperationParam.h
        include/RTTComms.h
        include/ServiceName.h
        include/ServiceOperation.h
        include/TimeUtil.h
		
		src/brainclouds2s.cpp
        src/brainclouds2s-rtt.cpp
        src/brainclouds2s-globalfilev3.cpp
        src/brainclouds2s-prl.cpp
        src/RTTComms.cpp
        src/ServiceName.cpp
        src/ServiceOperation.cpp
        src/TimeUtil.cpp

        ${OS_SPECIFIC_INCS}
        ${OS_SPECIFIC_SRCS}
        ${JSONCPP_INCS_FILES}
        ${JSONCPP_SRCS_FILES}
        )


# Setup includes and links libraries
target_include_directories(brainCloudS2S PUBLIC "./include" ${includes})
target_include_directories(brainCloudS2S PRIVATE "./src")
target_link_libraries(brainCloudS2S PUBLIC ${libs} CURL::libcurl)


# Allow parent project to override the CA certs path
if(NOT DEFINED CACERTS_FILE_PATH)
    set(CACERTS_FILE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/resources/cacerts.pem")
endif()
target_compile_definitions(brainCloudS2S PRIVATE CACERTS_FILE_PATH="${CACERTS_FILE_PATH}")

# Find pthreads based on the platform
if (WIN32)
    find_package(PThreads4W CONFIG REQUIRED)
    target_link_libraries(brainCloudS2S PRIVATE PThreads4W::PThreads4W)
	target_link_libraries(brainCloudS2S PRIVATE ${BCS2S_LWS_TARGET})
	
	# Compile flags
	target_compile_options(brainCloudS2S PRIVATE
            /MP     # Multi-core compilation
            )
elseif(UNIX)
	
	target_link_libraries(brainCloudS2S PRIVATE ${BCS2S_LWS_TARGET})
	
	find_package(Threads REQUIRED)
    target_link_libraries(brainCloudS2S PUBLIC ${CMAKE_THREAD_LIBS_INIT})
endif()


#=============================================================================
# Unit Tests
#=============================================================================
if (DEFINED(${BUILD_TESTS}) OR ${BUILD_TESTS})
    message("brainCloudS2S Building with BUILD_TESTS ON")
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/tests")
endif()