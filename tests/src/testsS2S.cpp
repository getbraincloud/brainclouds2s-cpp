#include "tests.h"
#include "catch.hpp"
#include "cannedServer.h"


///////////////////////////////////////////////////////////////////////////////
// Catalogue groups on manual (non-auto-auth) contexts. AutoAuth is in testsS2SAutoAuth.cpp.
///////////////////////////////////////////////////////////////////////////////

static const char* TIME_READ = "{ \
    \"service\": \"time\", \
    \"operation\": \"READ\", \
    \"data\": {} \
}";

// Empty secret = the real one (ids load inside, so it can't be a default arg)
static S2SContextRef createContext(const std::string& secret = "")
{
    loadIdsIfNot();
    auto pContext = S2SContext::create(
        BRAINCLOUD_APP_ID,
        BRAINCLOUD_SERVER_NAME,
        secret.empty() ? BRAINCLOUD_SERVER_SECRET : secret,
        BRAINCLOUD_SERVER_URL,
        false
    );
    pContext->setLogEnabled(true);
    return pContext;
}

// First string value anywhere in json containing needle
static std::string findString(const Json::Value& json, const std::string& needle)
{
    if (json.isString())
    {
        std::string s = json.asString();
        return s.find(needle) != std::string::npos ? s : std::string();
    }
    if (json.isObject() || json.isArray())
    {
        for (const auto& child : json)
        {
            std::string found = findString(child, needle);
            if (!found.empty()) return found;
        }
    }
    return std::string();
}

// Counts callbacks and 200s for queued-request cases
struct Tally
{
    int processed = 0;
    int success = 0;
    S2SCallback callback()
    {
        return [this](const std::string& result)
        {
            Json::Value data;
            Json::Reader reader;
            if (reader.parse(result.c_str(), data) && data["status"].asInt() == 200) success++;
            processed++;
        };
    }
    void waitFor(S2SContextRef pContext, int count, int seconds = 20)
    {
        auto start_time = std::chrono::system_clock::now();
        while (processed < count)
        {
            pContext->runCallbacks(100);
            if (std::chrono::system_clock::now() - start_time > std::chrono::seconds(seconds)) break;
        }
    }
};

TEST_CASE("CreateContext", "[S2S]")
{
    SECTION("Create")
    {
        loadIdsIfNot();
        auto pContext = S2SContext::create(
            BRAINCLOUD_APP_ID,
            BRAINCLOUD_SERVER_NAME,
            BRAINCLOUD_SERVER_SECRET,
            BRAINCLOUD_SERVER_URL,
            false
        );
        REQUIRE(pContext);
        REQUIRE(pContext->getSessionId().empty());

        auto pAutoAuthContext = S2SContext::create(
            BRAINCLOUD_APP_ID,
            BRAINCLOUD_SERVER_NAME,
            BRAINCLOUD_SERVER_SECRET,
            BRAINCLOUD_SERVER_URL,
            true
        );
        REQUIRE(pAutoAuthContext);
        REQUIRE(pAutoAuthContext->getSessionId().empty());
        REQUIRE_FALSE(pContext == pAutoAuthContext);
    }
}

TEST_CASE("ValidContext", "[S2S]")
{
    SECTION("Authenticate")
    {
        auto pContext = createContext();
        REQUIRE(runAuth(pContext));
        REQUIRE_FALSE(pContext->getSessionId().empty());
    }

    SECTION("RunScript")
    {
        auto pContext = createContext();
        auto request = "{ \
            \"service\": \"script\", \
            \"operation\": \"RUN\", \
            \"data\": { \
                \"scriptName\": \"AddTwoNumbers\" \
            } \
        }";

        REQUIRE(runAuth(pContext));
        REQUIRE(run(request, pContext));
    }

    SECTION("SuccessiveCalls")
    {
        auto pContext = createContext();
        Tally tally;

        // Queue many at once
        pContext->authenticate(tally.callback());
        for (int i = 0; i < 5; i++) pContext->request(TIME_READ, tally.callback());
        tally.waitFor(pContext, 6);

        REQUIRE(tally.processed == 6);
        REQUIRE(tally.success == 6);
    }

    SECTION("BadRequestJson")
    {
        auto pContext = createContext();
        REQUIRE(runAuth(pContext));

        REQUIRE_FALSE(run("Bad Request", pContext));
        REQUIRE_FALSE(run("", pContext));

        // Context still works
        REQUIRE(run(TIME_READ, pContext));
    }

    SECTION("BadRequest")
    {
        auto pContext = createContext();
        REQUIRE(runAuth(pContext));

        auto request = "{ \
            \"service\": \"bad_service\", \
            \"operation\": \"bad_op\", \
            \"data\": {} \
        }";
        REQUIRE_FALSE(run(request, pContext));

        // Context still works
        REQUIRE(run(TIME_READ, pContext));
    }

    SECTION("RunScriptUnicode")
    {
        auto pContext = createContext();
        REQUIRE(runAuth(pContext));

        const std::string text = "Player wys\xc5\x82" "a\xc5\x82(a) ci zaproszenie do znajomych \xe2\x9c\x93";
        const std::string request = "{ \
            \"service\": \"script\", \
            \"operation\": \"RUN\", \
            \"data\": { \
                \"scriptName\": \"testScript2\", \
                \"scriptData\": { \
                    \"profileIds\": [\"Some profile ID\"], \
                    \"alertContent\": { \"body\": \"" + text + "\" }, \
                    \"customData\": {} \
                } \
            } \
        }";

        std::string ret;
        bool processed = false;
        pContext->request(request, [&](const std::string& result) { ret = result; processed = true; });
        while (!processed) pContext->runCallbacks(100);

        Json::Value data;
        Json::Reader reader;
        REQUIRE(reader.parse(ret, data));
        INFO(ret);
        REQUIRE(data["status"].asInt() == 200);

        // Wherever the script echoes the text back, it must be unchanged
        std::string echoed = findString(data, "zaproszenie");
        if (!echoed.empty()) REQUIRE(echoed == text);
    }

    SECTION("RequestBeforeAuthFails")
    {
        auto pContext = createContext();

        Json::Value request_data;
        bool processed = false;
        pContext->request(TIME_READ, [&](const std::string& result)
        {
            Json::Reader reader;
            reader.parse(result.c_str(), request_data);
            processed = true;
        });

        auto start_time = std::chrono::system_clock::now();
        while (!processed && std::chrono::system_clock::now() - start_time < std::chrono::seconds(20))
        {
            pContext->runCallbacks(100);
        }

        REQUIRE(processed);
        REQUIRE(request_data.isObject());
        REQUIRE(request_data["status"].asInt() != 200);
        REQUIRE(pContext->getSessionId().empty());

        // Authenticating afterwards still works
        REQUIRE(runAuth(pContext));
        REQUIRE(run(TIME_READ, pContext));
    }
}

TEST_CASE("BadServerSecret", "[S2S]")
{
    SECTION("AuthFails")
    {
        auto pContext = createContext("null");
        REQUIRE_FALSE(runAuth(pContext));
        REQUIRE(pContext->getSessionId().empty());

        // Should fail because not auth
        REQUIRE_FALSE(run(TIME_READ, pContext));
    }

    SECTION("SuccessiveCallsFail")
    {
        auto pContext = createContext("null");
        Tally tally;

        // Queue many at once
        pContext->authenticate(tally.callback());
        for (int i = 0; i < 5; i++) pContext->request(TIME_READ, tally.callback());
        tally.waitFor(pContext, 6);

        REQUIRE(tally.success == 0);
        REQUIRE(tally.processed == 6); // They should all trigger the error
    }
}

TEST_CASE("BadRequests", "[S2S]")
{
    auto bad_request = "{ \
        \"service\": \"timey\", \
        \"operation\": \"READ_MUH_TIME\", \
        \"data\": {} \
    }";

    SECTION("SingleBadRequest")
    {
        auto pContext = createContext();
        REQUIRE(runAuth(pContext));
        REQUIRE_FALSE(run(bad_request, pContext));
    }

    SECTION("QueueWithOneBad")
    {
        auto pContext = createContext();
        Tally tally;

        // Queue many at once
        pContext->authenticate(tally.callback());
        pContext->request(TIME_READ, tally.callback());
        pContext->request(TIME_READ, tally.callback());
        pContext->request(bad_request, tally.callback());
        pContext->request(TIME_READ, tally.callback());
        pContext->request(TIME_READ, tally.callback());
        tally.waitFor(pContext, 6);

        REQUIRE(tally.processed == 6);
        REQUIRE(tally.success == 5);
    }
}

TEST_CASE("Callbacks", "[S2S]")
{
    // Auth with a single blocking pump
    auto authWithTimeout = [](S2SContextRef pContext)
    {
        std::string ret;
        bool processed = false;
        pContext->authenticate([&](const std::string& result) { ret = result; processed = true; });
        pContext->runCallbacks(20 * 1000);
        REQUIRE(processed);
        REQUIRE(parseJson(ret)["status"].asInt() == 200);
    };

    SECTION("RunWithTimeout")
    {
        auto pContext = createContext();
        authWithTimeout(pContext);

        std::string ret;
        bool processed = false;
        pContext->request(TIME_READ, [&](const std::string& result) { ret = result; processed = true; });

        pContext->runCallbacks(20 * 1000);
        REQUIRE(processed);
        REQUIRE(parseJson(ret)["status"].asInt() == 200);

        // Returns after the timeout with nothing pending
        auto start = std::chrono::steady_clock::now();
        pContext->runCallbacks(200);
        REQUIRE(std::chrono::steady_clock::now() - start < std::chrono::seconds(5));
    }

    SECTION("NullCallback")
    {
        auto pContext = createContext();
        authWithTimeout(pContext);

        pContext->request(TIME_READ, nullptr);
        pContext->runCallbacks(20 * 1000);

        // Queue moved on past the null callback
        REQUIRE(run(TIME_READ, pContext));
    }

    SECTION("ErrorReturnsJson")
    {
        auto requireStatusJson = [](const std::string& result, int status)
        {
            INFO(result);
            Json::Value v = parseJson(result);
            REQUIRE(v.isObject());
            REQUIRE(v["status"].isNumeric());
            REQUIRE(v["status"].asInt() == status);
        };

        // Canned: empty body, non-JSON body, HTTP error packet with no messages
        CannedServer server;
        server.onRequest = [](const CannedServer::Sent& s, int)
        {
            if (s.operation == "empty") return std::string();
            if (s.operation == "html") return std::string("<html>502 Bad Gateway</html>");
            return std::string("{\"status\":500,\"reason_code\":50000}");
        };
        auto pCanned = server.createContext();
        REQUIRE(runAuth(pCanned));
        requireStatusJson(pCanned->requestSync(CannedServer::script("empty")), 900);
        requireStatusJson(pCanned->requestSync(CannedServer::script("html")), 900);
        requireStatusJson(pCanned->requestSync(CannedServer::script("packet")), 500);

        // Network failure: nothing listens on port 1
        auto pUnreachable = S2SContext::create("00000", "canned", "canned", "http://127.0.0.1:1", false);
        requireStatusJson(pUnreachable->authenticateSync(), 900);
        requireStatusJson(pUnreachable->requestSync(TIME_READ), 900);
    }
}

TEST_CASE("Sync", "[S2S]")
{
    auto requireStatus200 = [](const std::string& result)
    {
        Json::Value data = parseJson(result);
        INFO(data["message"].asString());
        REQUIRE(data["status"].asInt() == 200);
    };

    SECTION("Request")
    {
        // Async auth, sync request
        auto pContext = createContext();
        REQUIRE(runAuth(pContext));
        requireStatus200(pContext->requestSync(TIME_READ));

        // Sync auth, sync then async request
        auto pSyncContext = createContext();
        requireStatus200(pSyncContext->authenticateSync());
        requireStatus200(pSyncContext->requestSync(TIME_READ));
        REQUIRE(run(TIME_READ, pSyncContext));
    }
}

TEST_CASE("Heartbeat", "[S2S]")
{
    SECTION("KeepsSessionAlive")
    {
        auto pContext = createContext();
        REQUIRE(runAuth(pContext));
        const std::string sessionId = pContext->getSessionId();

        auto heartbeat = "{ \
            \"service\": \"heartbeat\", \
            \"operation\": \"HEARTBEAT\", \
            \"data\": {} \
        }";
        REQUIRE(run(heartbeat, pContext));
        REQUIRE(run(heartbeat, pContext));

        REQUIRE(pContext->getSessionId() == sessionId);
        REQUIRE(run(TIME_READ, pContext));

        // Canned: runCallbacks sends one on the interval from the auth response (1s)
        CannedServer server;
        server.onAuth = [](int n) { return CannedServer::authOk(n, 1); };
        auto pCanned = server.createContext();
        REQUIRE(runAuth(pCanned));
        REQUIRE(pumpUntil(pCanned, [&] { return server.timesSent("HEARTBEAT") > 0; }, 3000));
        REQUIRE(server.sent.back().sessionId == "session-1");

        // Canned: a failed heartbeat calls back the requests queued behind it
        CannedServer failing;
        failing.onAuth = [](int n) { return CannedServer::authOk(n, n == 1 ? 1 : 1800); };
        failing.onRequest = [](const CannedServer::Sent& s, int)
        {
            return s.operation == "HEARTBEAT"
                ? std::string("{\"packetId\":1,\"messageResponses\":[{\"status\":500,\"reason_code\":50000}]}")
                : CannedServer::ok();
        };
        auto pFailing = failing.createContext(true);
        REQUIRE(parseJson(pFailing->requestSync(CannedServer::script("Auth")))["status"].asInt() == 200);
        std::this_thread::sleep_for(std::chrono::milliseconds(1100));

        // A is answered after the heartbeat is queued, so B and C queue behind the heartbeat.
        // B's callback queues D, which must authenticate and send once.
        std::vector<std::string> results;
        auto collect = [&](const std::string& name)
        {
            return [&results, name](const std::string& r) { results.push_back(name + r); };
        };
        pFailing->request(CannedServer::script("A"), [&](const std::string& r)
        {
            results.push_back("A" + r);
            pFailing->request(CannedServer::script("B"), [&](const std::string& r)
            {
                results.push_back("B" + r);
                pFailing->request(CannedServer::script("D"), collect("D"));
            });
            pFailing->request(CannedServer::script("C"), collect("C"));
        });
        REQUIRE(pumpUntil(pFailing, [&] { return results.size() >= 4; }));
        pFailing->runCallbacks(50); // catch a duplicate callback

        REQUIRE(results.size() == 4);
        REQUIRE(results[0][0] == 'A');
        REQUIRE(results[1][0] == 'B');
        REQUIRE(results[2][0] == 'C');
        REQUIRE(results[3][0] == 'D');
        for (int i = 1; i <= 2; i++)
        {
            Json::Value v = parseJson(results[i].substr(1));
            REQUIRE(v["status"].asInt() == 900);
            REQUIRE(v["message"].asString().find("Heartbeat") != std::string::npos);
        }
        REQUIRE(parseJson(results[3].substr(1))["status"].asInt() == 200);
        REQUIRE(failing.timesSent("HEARTBEAT") == 1);
        REQUIRE(failing.timesSent("B") == 0);
        REQUIRE(failing.timesSent("C") == 0);
        REQUIRE(failing.timesSent("D") == 1);
        REQUIRE(failing.authCount == 2);
        REQUIRE(pFailing->getSessionId() == "session-2");
    }
}
