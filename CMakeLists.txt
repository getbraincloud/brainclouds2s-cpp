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
    message("brainCloudS2S Skipping certificate verification in RTT")
    add_definitions(-DBC_SSL_ALLOW_SELFSIGNED)
    else()
    message("brainCloudS2S Building with certificates for RTT")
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

if(BC_USE_OPENSSL)
    message("brainCloudS2S Building with OpenSSL TLS")
    add_definitions(-DBC_MBEDTLS_OFF)
else()
    message("brainCloudS2S Building with MbedTLS TLS")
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

# android uses openssl instead of tls (pre-built libwebsockets.a is linked above)
if (USE_LIBWEBSOCKETS)
    # TLS
    option(ENABLE_TESTING "" OFF)
    option(ENABLE_PROGRAMS "" OFF)
	if (BC_USE_OPENSSL)

		# Windows takes OpenSSL from vcpkg, whose default triplet is DLLs.
		if (NOT WIN32)
			set(OPENSSL_USE_STATIC_LIBS TRUE)
		endif()
		find_package(OpenSSL REQUIRED)
		set(OPENSSL_FOUND 1)
		set(BC_OPENSSL_INCLUDE_DIRS "${OPENSSL_INCLUDE_DIR}")
		set(OPENSSL_INCLUDE_DIRS "${OPENSSL_INCLUDE_DIR}")
		include_directories("${BC_OPENSSL_INCLUDE_DIRS}")
		option(LWS_SSL_CLIENT_USE_OS_CA_CERTS "SSL support should make use of the OS-installed CA root certs" ON)

        option(LWS_WITH_SSL "Include SSL support (defaults to OpenSSL)" ON)

	else()
		# TLS
		option(ENABLE_TESTING "" OFF)
		option(ENABLE_PROGRAMS "" OFF)

        # mbedtls-2.28 (SHA1 is 1963d67e)
        set(BC_MBEDTLS_DIR lib/mbedtls)

		add_subdirectory("${BC_MBEDTLS_DIR}")

		list(APPEND libs PUBLIC mbedtls mbedx509 mbedcrypto)
		list(APPEND includes
				PUBLIC ${BC_MBEDTLS_DIR}/include/)
		option(LWS_WITH_MBEDTLS "" ON)
		set(LWS_MBEDTLS_INCLUDE_DIRS "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/${BC_MBEDTLS_DIR}/include>")
        if(WIN32)
            set(LWS_MBEDTLS_LIBRARIES "${CMAKE_CURRENT_BINARY_DIR}/${BC_MBEDTLS_DIR}/library/${CMAKE_BUILD_TYPE}/mbedtls.lib;${CMAKE_CURRENT_BINARY_DIR}/${BC_MBEDTLS_DIR}/library/${CMAKE_BUILD_TYPE}/mbedcrypto.lib;${CMAKE_CURRENT_BINARY_DIR}/${BC_MBEDTLS_DIR}/library/${CMAKE_BUILD_TYPE}/mbedx509.lib")
        elseif(XCODE)
            set(LWS_MBEDTLS_LIBRARIES "$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>/${BC_MBEDTLS_DIR}/library/$CONFIGURATION$EFFECTIVE_PLATFORM_NAME/libmbedtls.a;$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>/${BC_MBEDTLS_DIR}/library/$CONFIGURATION$EFFECTIVE_PLATFORM_NAME/libmbedcrypto.a;$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>/${BC_MBEDTLS_DIR}/library/$CONFIGURATION$EFFECTIVE_PLATFORM_NAME/libmbedx509.a")
        else()
            set(LWS_MBEDTLS_LIBRARIES "$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>/${BC_MBEDTLS_DIR}/library/libmbedtls.a;$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>/${BC_MBEDTLS_DIR}/library/libmbedcrypto.a;$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>/${BC_MBEDTLS_DIR}/library/libmbedx509.a")
        endif()
	endif()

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
        FetchContent_Declare(
            libwebsockets
            GIT_REPOSITORY https://github.com/warmcat/libwebsockets.git
            GIT_TAG        v4.3.3
            GIT_SHALLOW    TRUE
        )
        FetchContent_MakeAvailable(libwebsockets)
        set(BCS2S_LWS_TARGET websockets)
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