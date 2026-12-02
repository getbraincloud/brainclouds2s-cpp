#include "tests.h"
#include "catch.hpp"
#include "cannedServer.h"

///////////////////////////////////////////////////////////////////////////////
// SessionExpiry (BCLOUD-15779). PacketLevelRecovers is live + canned; the rest are canned.
///////////////////////////////////////////////////////////////////////////////

static const char* TIME_READ = "{ \
    \"service\": \"time\", \
    \"operation\": \"READ\", \
    \"data\": {} \
}";

static void packetLevelRecovers(bool autoAuth)
{
    loadIdsIfNot();
    auto pContext = S2SContext::create(
        BRAINCLOUD_APP_ID,
        BRAINCLOUD_SERVER_NAME,
        BRAINCLOUD_SERVER_SECRET,
        BRAINCLOUD_SERVER_URL,
        autoAuth
    );
    pContext->setLogEnabled(true);

    if (autoAuth) REQUIRE(run(TIME_READ, pContext));
    else REQUIRE(runAuth(pContext));

    const std::string badSession = "expired-session-id";
    S2STestHooks::setSessionId(pContext, badSession);

    REQUIRE(run(TIME_READ, pContext));
    REQUIRE_FALSE(pContext->getSessionId().empty());
    REQUIRE(pContext->getSessionId() != badSession);
}

TEST_CASE("SessionExpiry", "[S2S]")
{
    SECTION("PacketLevelRecovers")
    {
        packetLevelRecovers(false);
        packetLevelRecovers(true);

        // Canned HTTP 403 packet with no messages
        CannedServer server;
        server.onRequest = [](const CannedServer::Sent&, int timesSeen)
        {
            return timesSeen == 1 ? CannedServer::expiredPacket() : CannedServer::ok();
        };
        auto pContext = server.createContext();
        REQUIRE(runAuth(pContext));
        REQUIRE(parseJson(pContext->requestSync(CannedServer::script("A")))["status"].asInt() == 200);
        REQUIRE(server.authCount == 2);
        REQUIRE(server.timesSent("A") == 2);
    }

    SECTION("MessageLevelRecovers")
    {
        CannedServer server;
        server.onRequest = [](const CannedServer::Sent&, int timesSeen)
        {
            return timesSeen == 1 ? CannedServer::expiredMessage() : CannedServer::ok();
        };
        auto pContext = server.createContext();
        REQUIRE(runAuth(pContext));

        int calls = 0;
        std::string result;
        pContext->request(CannedServer::script("A"), [&](const std::string& r) { result = r; calls++; });
        REQUIRE(pumpUntil(pContext, [&] { return calls > 0; }));
        pContext->runCallbacks(50); // catch a duplicate callback

        REQUIRE(calls == 1);
        REQUIRE(parseJson(result)["status"].asInt() == 200);
        REQUIRE(server.authCount == 2);
        REQUIRE(server.timesSent("A") == 2);
        REQUIRE(server.sent[0].sessionId == "session-1");
        REQUIRE(server.sent[1].sessionId == "session-2");
        REQUIRE(pContext->getSessionId() == "session-2");

        // Same on an auto-auth context
        CannedServer autoServer;
        autoServer.onRequest = [](const CannedServer::Sent&, int timesSeen)
        {
            return timesSeen == 2 ? CannedServer::expiredMessage() : CannedServer::ok();
        };
        auto pAuto = autoServer.createContext(true);
        REQUIRE(parseJson(pAuto->requestSync(CannedServer::script("A")))["status"].asInt() == 200);
        REQUIRE(parseJson(pAuto->requestSync(CannedServer::script("A")))["status"].asInt() == 200);
        REQUIRE(autoServer.authCount == 2);
        REQUIRE(autoServer.timesSent("A") == 3);
    }

    SECTION("RetryLimit")
    {
        CannedServer server;
        server.onRequest = [](const CannedServer::Sent& s, int)
        {
            return s.operation == "A" ? CannedServer::expiredMessage() : CannedServer::ok();
        };
        auto pContext = server.createContext();
        REQUIRE(runAuth(pContext));

        std::vector<std::string> results;
        auto collect = [&](const std::string& r) { results.push_back(r); };
        pContext->request(CannedServer::script("A"), collect);
        pContext->request(CannedServer::script("B"), collect);
        pContext->request(CannedServer::script("A"), collect);
        REQUIRE(pumpUntil(pContext, [&] { return results.size() >= 3; }));
        pContext->runCallbacks(50);

        REQUIRE(results.size() == 3);
        Json::Value first = parseJson(results[0]);
        REQUIRE(first["status"].asInt() == 403);
        REQUIRE(first["reason_code"].asInt() == 40365);
        REQUIRE(parseJson(results[1])["status"].asInt() == 200);

        // Count reset after B, so the second A also gets 3 retries
        Json::Value third = parseJson(results[2]);
        REQUIRE(third["reason_code"].asInt() == 40365);
        REQUIRE(server.timesSent("A") == 8);
        REQUIRE(server.timesSent("B") == 1);
        REQUIRE(server.authCount == 1 + 3 + 3);
    }

    SECTION("ReauthFailureFailsQueue")
    {
        CannedServer server;
        server.onAuth = [](int n)
        {
            return n == 1 ? CannedServer::authOk(n) : CannedServer::authFailed();
        };
        server.onRequest = [](const CannedServer::Sent&, int)
        {
            return CannedServer::expiredMessage();
        };
        auto pContext = server.createContext();
        REQUIRE(runAuth(pContext));

        std::vector<std::string> results;
        pContext->request(CannedServer::script("A"), [&](const std::string& r) { results.push_back("A" + r); });
        pContext->request(CannedServer::script("B"), [&](const std::string& r) { results.push_back("B" + r); });
        REQUIRE(pumpUntil(pContext, [&] { return results.size() >= 2; }));
        pContext->runCallbacks(50);

        REQUIRE(results.size() == 2);
        REQUIRE(results[0][0] == 'A');
        REQUIRE(results[1][0] == 'B');
        for (const auto& r : results)
        {
            Json::Value v = parseJson(r.substr(1));
            REQUIRE(v["status"].asInt() == 403);
            REQUIRE(v["reason_code"].asInt() == 40300);
        }
        REQUIRE(server.authCount == 2);
        REQUIRE(server.timesSent("A") == 1);
        REQUIRE(server.timesSent("B") == 0);
        REQUIRE(pContext->getSessionId().empty());
    }

    SECTION("OtherErrorsNotRetried")
    {
        CannedServer server;
        server.onRequest = [](const CannedServer::Sent&, int)
        {
            return std::string("{\"packetId\":1,\"messageResponses\":[{\"status\":500,\"reason_code\":50000}]}");
        };
        auto pContext = server.createContext();
        REQUIRE(runAuth(pContext));

        Json::Value v = parseJson(pContext->requestSync(CannedServer::script("A")));
        REQUIRE(v["status"].asInt() == 500);
        REQUIRE(server.authCount == 1);
        REQUIRE(server.timesSent("A") == 1);
    }
}
