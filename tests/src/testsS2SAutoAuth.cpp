#define CATCH_CONFIG_MAIN
#include "tests.h"
#include "catch.hpp"
#include "cannedServer.h"
#include <cstdio>

///////////////////////////////////////////////////////////////////////////////
// AutoAuth: the only auto-auth coverage (no "<Group> - Auto auth" reruns).
///////////////////////////////////////////////////////////////////////////////

static const char* TIME_READ = "{ \
    \"service\": \"time\", \
    \"operation\": \"READ\", \
    \"data\": {} \
}";

// Empty secret = the real one (ids load inside, so it can't be a default arg)
static S2SContextRef createAutoAuthContext(const std::string& secret = "")
{
    loadIdsIfNot();
    auto pContext = S2SContext::create(
        BRAINCLOUD_APP_ID,
        BRAINCLOUD_SERVER_NAME,
        secret.empty() ? BRAINCLOUD_SERVER_SECRET : secret,
        BRAINCLOUD_SERVER_URL,
        true
    );
    pContext->setLogEnabled(true);
    return pContext;
}

// Queue requests, count callbacks and 200s
struct AutoTally
{
    int processed = 0;
    int success = 0;
    S2SCallback callback()
    {
        return [this](const std::string& result)
        {
            Json::Value data = parseJson(result);
            int status = data.isObject() ? data["status"].asInt() : -1;
            if (status == 200) success++;
            else
            {
                fprintf(stderr, "[AutoAuth] request %d status=%d result=%s\n", processed + 1, status, result.c_str());
                fflush(stderr);
            }
            processed++;
        };
    }
    void waitFor(S2SContextRef pContext, int count, int seconds)
    {
        auto start_time = std::chrono::system_clock::now();
        while (processed < count)
        {
            pContext->runCallbacks(100);
            if (std::chrono::system_clock::now() - start_time > std::chrono::seconds(seconds)) break;
        }
    }
};

TEST_CASE("AutoAuth", "[S2SAA]")
{
    SECTION("FirstRequestAuthenticates")
    {
        auto pContext = createAutoAuthContext();
        REQUIRE(pContext->getSessionId().empty());

        // Auth then the request, each through one blocking pump
        std::string ret;
        bool processed = false;
        pContext->request(TIME_READ, [&](const std::string& result) { ret = result; processed = true; });
        pContext->runCallbacks(20 * 1000);
        pContext->runCallbacks(20 * 1000);

        REQUIRE(processed);
        REQUIRE(parseJson(ret)["status"].asInt() == 200);
        REQUIRE_FALSE(pContext->getSessionId().empty());

        // Blocking form on a fresh auto-auth context
        auto pSyncContext = createAutoAuthContext();
        REQUIRE(parseJson(pSyncContext->requestSync(TIME_READ))["status"].asInt() == 200);
    }

    SECTION("RunScript")
    {
        auto pContext = createAutoAuthContext();
        auto request = "{ \
            \"service\": \"script\", \
            \"operation\": \"RUN\", \
            \"data\": { \
                \"scriptName\": \"AddTwoNumbers\" \
            } \
        }";

        REQUIRE(run(request, pContext));
    }

    SECTION("SuccessiveCalls")
    {
        auto pContext = createAutoAuthContext();
        AutoTally tally;

        // A null callback in the queue doesn't stall the rest
        pContext->request(TIME_READ, nullptr);
        for (int i = 0; i < 5; i++) pContext->request(TIME_READ, tally.callback());

        // Each request has a 30s curl timeout
        tally.waitFor(pContext, 5, 180);

        REQUIRE(tally.processed == 5);
        REQUIRE(tally.success == 5);
    }

    SECTION("BadRequest")
    {
        auto pContext = createAutoAuthContext();
        auto bad_request = "{ \
            \"service\": \"bad_service\", \
            \"operation\": \"bad_op\", \
            \"data\": {} \
        }";
        REQUIRE_FALSE(run(bad_request, pContext));
        REQUIRE_FALSE(run("Bad Request", pContext));

        // Context still works
        REQUIRE(run(TIME_READ, pContext));

        // In a queue only the bad one fails
        AutoTally tally;
        pContext->request(TIME_READ, tally.callback());
        pContext->request(bad_request, tally.callback());
        pContext->request(TIME_READ, tally.callback());
        tally.waitFor(pContext, 3, 20);
        REQUIRE(tally.processed == 3);
        REQUIRE(tally.success == 2);
    }

    SECTION("BadSecretFails")
    {
        auto pContext = createAutoAuthContext("null");

        std::string ret;
        bool processed = false;
        pContext->request(TIME_READ, [&](const std::string& result) { ret = result; processed = true; });
        pumpUntil(pContext, [&] { return processed; }, 20000);

        REQUIRE(processed);
        Json::Value v = parseJson(ret);
        REQUIRE(v["status"].asInt() != 200);
        REQUIRE(v["reason_code"].isNumeric());
        REQUIRE(pContext->getSessionId().empty());

        // Every queued request gets the error
        AutoTally tally;
        for (int i = 0; i < 5; i++) pContext->request(TIME_READ, tally.callback());
        tally.waitFor(pContext, 5, 20);
        REQUIRE(tally.processed == 5);
        REQUIRE(tally.success == 0);
    }
}
