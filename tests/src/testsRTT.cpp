#include "tests.h"
#include "catch.hpp"
#include <cstdio>

// Writes directly to stderr so step logs appear live regardless of Catch's stdout capture
#define RTT_LOG(msg) do { fprintf(stderr, "%s\n", msg); fflush(stderr); } while(0)

namespace
{
    class TestConnectCallback final : public BrainCloud::IRTTConnectCallback
    {
    public:
        std::string ret;
        bool processed = false;
        void rttConnectSuccess() override { processed = true; }
        void rttConnectFailure(const std::string& errorMessage) override
        {
            processed = true;
            ret = errorMessage;
        }
    };

    // Enable RTT and wait (30s max) for the connect result
    bool enableAndWait(S2SContextRef pContext, TestConnectCallback& cb)
    {
        cb = TestConnectCallback();
        pContext->getRTTService()->enableRTT(&cb, true);

        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        while (!cb.processed && std::chrono::steady_clock::now() < deadline)
        {
            pContext->runCallbacks(10);
        }
        if (!cb.ret.empty())
        {
            fprintf(stderr, "RTT connect FAILED: %s\n", cb.ret.c_str());
            fflush(stderr);
        }
        return cb.processed && cb.ret.empty();
    }

    S2SContextRef createRttContext()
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

TEST_CASE("RTT", "[S2S]")
{
    SECTION("EnableAndReceive")
    {
        auto pContext = createRttContext();
        RTT_LOG("Step 1: Authenticating...");
        REQUIRE(runAuth(pContext));

        BrainCloudRTT* rttService = pContext->getRTTService();

        class TestRTTCallback final : public BrainCloud::IRTTCallback {
        public:
            bool receivedCallback = false;
            void rttCallback(const std::string& jsonData) {
                receivedCallback = true;
                s2s_log("Received RTT Callback: ", jsonData);
            }
        }testRTTCallback;
        rttService->registerRTTCallback(ServiceName::Chat, &testRTTCallback);

        RTT_LOG("Step 2: Enabling RTT...");
        TestConnectCallback rttConnectCallback;
        REQUIRE(enableAndWait(pContext, rttConnectCallback));
        REQUIRE(rttService->getRTTEnabled());

        const std::string channelId = BRAINCLOUD_APP_ID + ":sy:test";

        const std::string joinChannelRequest = "{ \
            \"service\": \"chat\", \
            \"operation\": \"SYS_CHANNEL_CONNECT\", \
            \"data\": { \
                \"ccCall\": false, \
                \"channelId\": \"" + channelId + "\", \
                \"maxReturn\": 2 \
            } \
        }";

        RTT_LOG("Step 3: Joining chat channel...");
        REQUIRE(run(joinChannelRequest, pContext));

        const std::string sendMessageRequest = "{ \
            \"service\": \"chat\", \
            \"operation\": \"SYS_POST_CHAT_MESSAGE\", \
            \"data\": { \
                \"ccCall\": false, \
                \"channelId\": \"" + channelId + "\", \
                \"maxReturn\": 0, \
                \"content\": { \
                    \"text\": \"Hello world from s2s test\"\
                }, \
                \"recordInHistory\": true, \
                \"from\" : { \
                    \"name\": \"Homer\", \
                    \"pic\" : \"http://www.simpsons.test/homer.jpg\"  \
                }  \
            } \
        }";

        RTT_LOG("Step 4: Sending chat message...");
        REQUIRE(run(sendMessageRequest, pContext));

        RTT_LOG("Step 5: Waiting for RTT callback (up to 10s)...");
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (!testRTTCallback.receivedCallback &&
               std::chrono::steady_clock::now() < deadline)
        {
            pContext->runCallbacks(100);
        }

        REQUIRE(testRTTCallback.receivedCallback);
    }

    SECTION("Disable")
    {
        auto pContext = createRttContext();
        REQUIRE(runAuth(pContext));

        BrainCloudRTT* rttService = pContext->getRTTService();
        TestConnectCallback cb;
        REQUIRE(enableAndWait(pContext, cb));
        REQUIRE(rttService->getRTTEnabled());

        rttService->disableRTT();
        REQUIRE_FALSE(rttService->getRTTEnabled());

        // Enabling again works
        REQUIRE(enableAndWait(pContext, cb));
        REQUIRE(rttService->getRTTEnabled());
    }
}
