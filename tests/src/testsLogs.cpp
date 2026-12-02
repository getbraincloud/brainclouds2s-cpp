#include "tests.h"
#include "catch.hpp"

#include <cstdio>
#include <fstream>
#include <sstream>


///////////////////////////////////////////////////////////////////////////////
// Logging
///////////////////////////////////////////////////////////////////////////////

namespace
{
    // Restores console logging and redaction even when a REQUIRE throws
    struct LogFileGuard
    {
        std::string path;
        explicit LogFileGuard(const std::string& p) : path(p)
        {
            std::remove(path.c_str());
            logToFile(path);
        }
        ~LogFileGuard()
        {
            logToFile("");
            showSecretLogs(false);
            std::remove(path.c_str());
        }
        std::string read() const
        {
            std::ifstream in(path.c_str());
            std::stringstream ss;
            ss << in.rdbuf();
            return ss.str();
        }
    };

    S2SContextRef createLoggingContext()
    {
        loadIdsIfNot();
        auto pContext = S2SContext::create(
            BRAINCLOUD_APP_ID,
            BRAINCLOUD_SERVER_NAME,
            BRAINCLOUD_SERVER_SECRET,
            BRAINCLOUD_SERVER_URL,
            false
        );
        pContext->setLogEnabled(true);
        return pContext;
    }
}

TEST_CASE("Logging", "[Logging]")
{
    SECTION("SecretRedaction")
    {
        LogFileGuard log(getExecutableDir() + "/testRedaction.log");

        // Redacted by default
        {
            showSecretLogs(false);
            auto pContext = createLoggingContext();
            REQUIRE(runAuth(pContext));
            const std::string sessionId = pContext->getSessionId();
            REQUIRE_FALSE(sessionId.empty());

            std::string text = log.read();
            REQUIRE_FALSE(text.empty());
            // Compare positions only, so a failure never prints the values
            bool secretShown = text.find(BRAINCLOUD_SERVER_SECRET) != std::string::npos;
            bool sessionShown = text.find(sessionId) != std::string::npos;
            REQUIRE_FALSE(secretShown);
            REQUIRE_FALSE(sessionShown);
            REQUIRE(text.find("[REDACTED]") != std::string::npos);
        }

        // Shown when enabled
        {
            std::remove(log.path.c_str());
            showSecretLogs(true);
            auto pContext = createLoggingContext();
            REQUIRE(runAuth(pContext));

            std::string text = log.read();
            bool sessionShown = text.find(pContext->getSessionId()) != std::string::npos;
            REQUIRE(sessionShown);
        }
    }

    SECTION("LogToFile")
    {
        LogFileGuard log(getExecutableDir() + "/testLog.log");
        auto pContext = createLoggingContext();

        REQUIRE(runAuth(pContext));

        // Logging stays on the file through an RTT connect
        class TestConnectCallback final : public BrainCloud::IRTTConnectCallback
        {
        public:
            std::string ret;
            bool processed = false;
            void rttConnectSuccess() override {
                processed = true;
            };

            void rttConnectFailure(const std::string& errorMessage) override {
                processed = true;
                ret = errorMessage;
            };
        }rttConnectCallback;

        BrainCloudRTT* rttService = pContext->getRTTService();
        rttService->enableRTT(&rttConnectCallback, true);

        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        while (!rttConnectCallback.processed && std::chrono::steady_clock::now() < deadline)
        {
            pContext->runCallbacks(100);
        }

        REQUIRE(rttConnectCallback.processed);
        REQUIRE(rttConnectCallback.ret.empty());
        REQUIRE(rttService->getRTTEnabled());
        REQUIRE(log.read().find("[S2S SEND") != std::string::npos);
        REQUIRE(log.read().find("[S2S RECV") != std::string::npos);
    }
}
