// Copyright 2026 bitHeads, Inc. All Rights Reserved.
#pragma once

#include <curl/curl.h>
#include <mutex>
#include <string>
#include <sys/stat.h>
#ifndef _WIN32
#include <csignal>
#endif

// One process-wide curl share handle, so the connection pool and TLS session cache are
// reused across every easy handle this library creates.

namespace BrainCloud
{
    namespace detail
    {
        inline std::mutex* s2sShareMutexes()
        {
            static std::mutex mutexes[CURL_LOCK_DATA_LAST];
            return mutexes;
        }

        inline void s2sShareLock(CURL*, curl_lock_data data, curl_lock_access, void*)
        {
            if (data >= 0 && data < CURL_LOCK_DATA_LAST)
                s2sShareMutexes()[data].lock();
        }

        inline void s2sShareUnlock(CURL*, curl_lock_data data, void*)
        {
            if (data >= 0 && data < CURL_LOCK_DATA_LAST)
                s2sShareMutexes()[data].unlock();
        }
    }

    inline CURLSH* s2sCurlShare()
    {
        static CURLSH* share = []() -> CURLSH*
        {
            curl_global_init(CURL_GLOBAL_ALL);
#ifndef _WIN32
            std::signal(SIGPIPE, SIG_IGN);
#endif
            CURLSH* handle = curl_share_init();
            if (handle == nullptr)
                return nullptr;

            curl_share_setopt(handle, CURLSHOPT_SHARE, CURL_LOCK_DATA_CONNECT);
            curl_share_setopt(handle, CURLSHOPT_SHARE, CURL_LOCK_DATA_SSL_SESSION);
            curl_share_setopt(handle, CURLSHOPT_LOCKFUNC, detail::s2sShareLock);
            curl_share_setopt(handle, CURLSHOPT_UNLOCKFUNC, detail::s2sShareUnlock);
            return handle;
        }();
        return share;
    }

    namespace detail
    {
        inline bool s2sPathExists(const char* path)
        {
            struct stat info;
            return path != nullptr && path[0] != '\0' && stat(path, &info) == 0;
        }

        // The bundled CA file, used only when curl has no CA certificates of its own,
        // such as in a Linux image without the ca-certificates package.
        inline const char* s2sFallbackCaFile()
        {
#if defined(_WIN32) || defined(__APPLE__) || !defined(CACERTS_FILE_PATH)
            return nullptr;
#else
            static const std::string file = []() -> std::string
            {
#if LIBCURL_VERSION_NUM >= 0x074600
                curl_version_info_data* info = curl_version_info(CURLVERSION_NOW);
                if (info->age >= CURLVERSION_SEVENTH &&
                    (s2sPathExists(info->cainfo) || s2sPathExists(info->capath)))
                    return std::string();
#endif
                return s2sPathExists(CACERTS_FILE_PATH) ? std::string(CACERTS_FILE_PATH) : std::string();
            }();
            return file.empty() ? nullptr : file.c_str();
#endif
        }
    }

    // Verifies the server certificate against the system's CA certificates.
    inline void s2sCurlSetTls(CURL* curl)
    {
#if defined(BC_SSL_ALLOW_SELFSIGNED)
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
#else
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
#if defined(_WIN32) && LIBCURL_VERSION_NUM >= 0x074700
        // Makes an OpenSSL build of curl use the Windows certificate store, as Schannel does.
        curl_easy_setopt(curl, CURLOPT_SSL_OPTIONS, (long)CURLSSLOPT_NATIVE_CA);
#endif
        if (const char* caFile = detail::s2sFallbackCaFile())
            curl_easy_setopt(curl, CURLOPT_CAINFO, caFile);
#endif
    }
}
