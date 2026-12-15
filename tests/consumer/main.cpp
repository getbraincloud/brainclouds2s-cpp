// Uses both the lib and libwebsockets directly, so the link needs both and
// shows they agree on a single libwebsockets. Not meant to be run.

#include <brainclouds2s.h>
#include <libwebsockets.h>

#include <cstdio>

int main()
{
    std::printf("libwebsockets %s, brainCloudS2S %s\n",
                lws_get_library_version(),
                BrainCloud::s_brainCloudS2SVersion.c_str());

    auto context = BrainCloud::S2SContext::create("appId", "serverName", "serverSecret",
                                                  BrainCloud::DEFAULT_S2S_URL, false);
    return context ? 0 : 1;
}
