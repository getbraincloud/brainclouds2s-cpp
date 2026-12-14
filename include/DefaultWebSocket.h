// Copyright 2026 bitHeads, Inc. All Rights Reserved.
#pragma once

#if __APPLE__
    // for deployment TARGET_OS definitions
    #include "TargetConditionals.h"
#endif

#include "IWebSocket.h"

#include <libwebsockets.h>

// The project using this lib may provide its own libwebsockets (see
// CMakeLists.txt), so check it's one we support. The version number is
// major * 1000000 + minor * 1000 + patch: 4003000 is 4.3.0.
#if !defined(LWS_LIBRARY_VERSION_NUMBER) || (LWS_LIBRARY_VERSION_NUMBER < 4003000)
#error "brainCloudS2S requires libwebsockets 4.3.0 or later"
#endif

// With BC_USE_OPENSSL (BC_MBEDTLS_OFF), DefaultWebSocket.cpp hands the
// SSL_CTX that libwebsockets gives LWS_CALLBACK_OPENSSL_LOAD_EXTRA_CLIENT_VERIFY_CERTS
// to OpenSSL's X509_STORE functions. A libwebsockets built on mbedTLS passes
// its own wrapper there instead, which would fail at run time.
#if defined(BC_MBEDTLS_OFF) && defined(LWS_WITH_MBEDTLS)
#error "brainCloudS2S built with BC_USE_OPENSSL needs a libwebsockets built with OpenSSL, not mbedTLS"
#endif

#if defined(BC_MBEDTLS_OFF)
#include <openssl/x509.h>
#endif

#include <atomic>
#include <condition_variable>
#include <map>
#include <mutex>
#include <queue>
#include <string>
#include <thread>
#include <vector>

namespace BrainCloud
{
    class DefaultWebSocket;

    class DefaultWebSocket : public IWebSocket
    {
    public:
        static int libWebsocketsCallback(struct lws* wsi, enum lws_callback_reasons reason, void* user, void* in, size_t len);

        virtual ~DefaultWebSocket();

        virtual bool isValid();

        virtual void send(const std::string& message);
        virtual std::string recv();

        virtual void close();
#if defined(BC_MBEDTLS_OFF) && !defined(BC_SSL_ALLOW_SELFSIGNED)
        void addExtraRootCerts(SSL_CTX *);
        void addCertString(std::string certString, SSL_CTX *ssl_ctx);
#endif
    protected:
        friend class IWebSocket;

        DefaultWebSocket(const std::string& address, int port, const std::map<std::string, std::string>& headers);

    private:
#if !defined(BC_SSL_ALLOW_SELFSIGNED)
        void InitializeSSLCertificates() const;
#endif
        void onClose();
        void onError(const char* msg);
        void onConnect();
        void onRecv(const char* buffer, int len);
        bool onProcessHeaders(unsigned char** ppBuffer, unsigned char* pEnd);
        void processSendQueue();

        // State
        bool _isValid;
        bool _isConnecting;

        // Update and send queue
        std::mutex _mutex;
        std::queue<std::string> _sendQueue;
        std::vector<uint8_t> _sendBuffer;
        std::thread _updateThread;

        // Connection
        std::condition_variable _connectionCondition;

        // Receiving queue
        std::mutex _recvMutex;
        std::queue<std::string> _recvQueue;
        std::condition_variable _recvCondition;

        // Context
        struct lws_context* _pLwsContext;
        struct lws* _pLws;
        std::map<std::string, std::string> _authHeaders;
    };
};
