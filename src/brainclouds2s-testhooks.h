#pragma once

#include "brainclouds2s.h"

#include <functional>
#include <string>

// Test-only seams into the internal context. Not part of the public API.
namespace BrainCloud {
namespace S2STestHooks {
    // Takes the posted packet, returns the response body. Replaces curl when set.
    using Transport = std::function<std::string(const std::string &postData)>;

    void setTransport(const S2SContextRef &context, const Transport &transport);

    void setSessionId(const S2SContextRef &context, const std::string &sessionId);
}
}
