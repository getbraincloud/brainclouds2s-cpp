#include "tests.h"
#include "catch.hpp"
#include <brainclouds2s-prl.h>

#include <cstdlib>

///////////////////////////////////////////////////////////////////////////////
// PRL env helpers (offline)
///////////////////////////////////////////////////////////////////////////////

namespace
{
    void setEnv(const char* name, const char* value)
    {
#if defined(_WIN32)
        _putenv_s(name, value ? value : "");
#else
        if (value) setenv(name, value, 1);
        else unsetenv(name);
#endif
    }

    // Clears the PRL vars on entry and exit
    struct PrlEnvGuard
    {
        PrlEnvGuard() { clear(); }
        ~PrlEnvGuard() { clear(); }
        static void clear()
        {
            setEnv("PRE_READY_LAUNCH", nullptr);
            setEnv("PRL_TIMEOUT_SECS", nullptr);
            setEnv("PRE_READY_LAUNCH_TIMEOUT_SECS", nullptr);
            setEnv("SERVER_CONTEXT", nullptr);
        }
    };
}

TEST_CASE("PRL", "[PRL]")
{
    PrlEnvGuard guard;
    BrainCloudS2SPRL prl;

    SECTION("IsPreReadyLaunch")
    {
        REQUIRE_FALSE(prl.isPreReadyLaunch());
        setEnv("PRE_READY_LAUNCH", "TRUE");
        REQUIRE(prl.isPreReadyLaunch());
        setEnv("PRE_READY_LAUNCH", "false");
        REQUIRE_FALSE(prl.isPreReadyLaunch());
    }

    SECTION("GetTimeoutSecs")
    {
        REQUIRE(prl.getTimeoutSecs() == 60);
        setEnv("PRE_READY_LAUNCH_TIMEOUT_SECS", "45");
        REQUIRE(prl.getTimeoutSecs() == 45);
        setEnv("PRL_TIMEOUT_SECS", "30");
        REQUIRE(prl.getTimeoutSecs() == 30);
        setEnv("PRL_TIMEOUT_SECS", "abc");
        REQUIRE(prl.getTimeoutSecs() == 45);
    }

    SECTION("ParseServerContext")
    {
        REQUIRE(prl.parseServerContext() == "{}");
        setEnv("SERVER_CONTEXT", "'{\\\"lobbyId\\\":\\\"abc\\\"}'");
        REQUIRE(prl.parseServerContext() == "{\"lobbyId\":\"abc\"}");
        setEnv("SERVER_CONTEXT", "not json");
        REQUIRE(prl.parseServerContext() == "{}");
    }
}
