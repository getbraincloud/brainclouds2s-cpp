#pragma once

#include "tests.h"
#include "../../src/brainclouds2s-testhooks.h"

#include <functional>
#include <string>
#include <vector>

// Fake server fed through the context's real response handling via the transport hook.
struct CannedServer
{
    struct Sent
    {
        std::string operation; // scriptName for script RUN, else the operation
        std::string sessionId;
    };

    int authCount = 0;
    std::vector<Sent> sent;

    // Response bodies; defaults are a good auth and a plain 200.
    std::function<std::string(int authCount)> onAuth;
    std::function<std::string(const Sent& request, int timesSeen)> onRequest;

    static std::string authOk(int n, int heartbeatSeconds = 1800)
    {
        return "{\"packetId\":0,\"messageResponses\":[{\"status\":200,\"data\":{\"sessionId\":\"session-" +
               std::to_string(n) + "\",\"heartbeatSeconds\":" + std::to_string(heartbeatSeconds) + "}}]}";
    }
    static std::string authFailed()
    {
        return "{\"packetId\":0,\"messageResponses\":[{\"status\":403,\"reason_code\":40300,\"status_message\":\"canned auth failure\"}]}";
    }
    static std::string ok()
    {
        return "{\"packetId\":1,\"messageResponses\":[{\"status\":200,\"data\":{}}]}";
    }
    static std::string expiredMessage()
    {
        return "{\"packetId\":1,\"messageResponses\":[{\"status\":403,\"reason_code\":40365,\"status_message\":\"canned expiry\"}]}";
    }
    static std::string expiredPacket()
    {
        return "{\"status\":403,\"reason_code\":40365}";
    }

    int timesSent(const std::string& operation) const
    {
        int n = 0;
        for (const auto& s : sent) if (s.operation == operation) n++;
        return n;
    }

    S2SContextRef createContext(bool autoAuth = false)
    {
        auto pContext = S2SContext::create("00000", "canned", "canned", "http://canned.invalid", autoAuth);
        S2STestHooks::setTransport(pContext, [this](const std::string& postData)
        {
            Json::Value packet;
            Json::Reader reader;
            reader.parse(postData, packet);
            const Json::Value& message = packet["messages"][0];

            if (message["service"].asString() == "authenticationV2")
            {
                authCount++;
                return onAuth ? onAuth(authCount) : authOk(authCount);
            }

            Sent s;
            s.operation = message["operation"].asString() == "RUN"
                ? message["data"]["scriptName"].asString()
                : message["operation"].asString();
            s.sessionId = packet["sessionId"].asString();
            sent.push_back(s);
            return onRequest ? onRequest(s, timesSent(s.operation)) : ok();
        });
        return pContext;
    }

    static std::string script(const std::string& name)
    {
        return "{\"service\":\"script\",\"operation\":\"RUN\",\"data\":{\"scriptName\":\"" + name + "\"}}";
    }
};

// Pump callbacks until pred() or timeout.
inline bool pumpUntil(S2SContextRef pContext, const std::function<bool()>& pred, int timeoutMs = 5000)
{
    auto start = std::chrono::steady_clock::now();
    while (!pred())
    {
        pContext->runCallbacks(10);
        if (std::chrono::steady_clock::now() - start > std::chrono::milliseconds(timeoutMs)) return false;
    }
    return true;
}

inline Json::Value parseJson(const std::string& s)
{
    Json::Value v;
    Json::Reader reader;
    reader.parse(s, v);
    return v;
}
