// Copyright 2026 bitHeads, Inc. All Rights Reserved.
#include "brainclouds2s.h"
#include "brainclouds2s-rtt.h"
#include "brainclouds2s-globalfilev3.h"
#include "RTTComms.h"
#include <curl/curl.h>
#include "S2SCurlShare.h"
#include "brainclouds2s-testhooks.h"
#include <json/json.h>


#include <chrono>
#include <limits>
#include <memory>
#include <condition_variable>
#include <mutex>
#include <queue>
#include <vector>
#include <thread>
#include <sstream>
#include <iomanip>
#include <cctype>
#include "stdlib.h"


using AuthenticateCallback = std::function<void(const Json::Value&)>;

namespace BrainCloud {
// Error code for expired session
    static const int SERVER_SESSION_EXPIRED = 40365;

// Re-auth + resend attempts per request before the expiry goes to the callback
    static const int MAX_SESSION_EXPIRED_RETRIES = 3;

// 30 minutes heartbeat interval
    static const int HEARTBEAT_INTERVALE_MS = 60 * 30 * 1000;

    static std::string toString(const Json::Value &json) {
        Json::FastWriter writer;
        return writer.write(json);
    }

    static Json::Value makeError(const std::string &message) {
        Json::Value json(Json::ValueType::objectValue);
        json["status"] = 900;
        json["message"] = message;
        return json;
    }

    // The message if there is one, else the packet, else a generated 900.
    static Json::Value responseFromBody(const std::string &body) {
        Json::Value data;
        Json::Reader reader;
        if (!reader.parse(body.c_str(), data) || !data.isObject()) {
            return makeError("Failed to parse json");
        }

        const auto &messageResponses = data["messageResponses"];
        if (messageResponses.isArray() && messageResponses.size() > 0 &&
            messageResponses[0].isObject()) {
            return messageResponses[0];
        }

        if (data["status"].isNumeric()) return data;
        return makeError("Malformed json");
    }

    static bool isSessionExpired(const Json::Value &response) {
        return response["status"].isNumeric() && response["status"].asInt() != 200 &&
               response["reason_code"].isNumeric() &&
               response["reason_code"].asInt() == SERVER_SESSION_EXPIRED;
    }

    static bool isSessionExpired(const std::string &body) {
        return isSessionExpired(responseFromBody(body));
    }

    static bool isAuthPacket(const Json::Value &packet) {
        const auto &messages = packet["messages"];
        return messages.isArray() && messages.size() > 0 && messages[0].isObject() &&
               messages[0]["service"].asString() == "authenticationV2";
    }

    std::string g_logFilePath;
    bool g_showSecretLogs = false;

    class S2SContext_internal final
            : public S2SContext, public std::enable_shared_from_this<S2SContext_internal> {
    public:
        S2SContext_internal(const std::string &appId,
                            const std::string &serverName,
                            const std::string &serverSecret,
                            const std::string &url,
                            bool autoAuth);

        ~S2SContext_internal();

        void setLogEnabled(bool enabled) override;

        BrainCloudRTT* getRTTService() override;
        BrainCloudS2SGlobalFileV3* getGlobalFileV3() override;

        void authenticate(const S2SCallback &callback) override;

        std::string authenticateSync() override;

        void enableRTT(IRTTConnectCallback* callback) override;

        void request(
                const std::string &json,
                const S2SCallback &callback) override;

        std::string requestSync(const std::string &json) override;

        void runCallbacks(uint64_t timeoutMS = 0) override;

    public: // "private" it's internal to this file only, so keep stuff visible
        struct Callback {
            S2SCallback callback;
            std::string data;
        };

        struct Request {
            Json::Value json;
            S2SCallback callback;
        };

        void authenticateInternal(const AuthenticateCallback &callback, bool atFront = false);

        void onAuthenticateResult(const Json::Value &json, const S2SCallback &callback,
                                  bool callbackIsFirstQueued);

        void reauthenticateAndResend();

        void queueRequest(const std::string &json, const S2SCallback &callback);

        void queueRequestPacket(const Json::Value &json, const S2SCallback &callback,
                                bool atFront = false);

        void s2sRequest(const Json::Value &json, const S2SCallback &callback);

        void curlSend(const std::string &data,
                      const S2SCallback &successCallback,
                      const S2SCallback &errorCallback);

        void queueCallback(const Callback &callback);

        void startHeartbeat();

        void stopHeartbeat();

        void disconnect();

        // Disconnects and calls back every queued request with response, after first.
        void disconnectAndFailQueued(const std::string &response, const S2SCallback &first = nullptr,
                                     bool skipFirstQueued = false);

        void sendHeartbeat();

        void processCallbacks();

        void popRequest();

        void doNextRequest();

        bool m_autoAuth = false;

        void setSessionId(const std::string &sessionId) { m_sessionId = sessionId; }

        enum State {
            Disconnected = 0,
            Authenticating = 1,
            Authenticated = 2
        };

        bool m_logEnabled = false;
        std::atomic <State> m_state;
        int m_packetId = 0;
        int m_sessionExpiredRetries = 0;

        S2STestHooks::Transport m_transport;

        std::chrono::system_clock::time_point m_heartbeatStartTime;
        std::chrono::milliseconds m_heartbeatInverval;

        // Callbacks queue
        std::mutex m_callbacksMutex;
        std::condition_variable m_callbacksCond;
        std::queue <Callback> m_callbacks;

        std::mutex m_requestsMutex;
        std::vector <Request> m_requestQueue;
        bool m_requestInFlight = false; // the queue's head was sent and has no response yet



        // RTT
        RTTComms * m_rttComms;
        BrainCloudRTT * m_rttService;

        // GlobalFileV3
        BrainCloudS2SGlobalFileV3 * m_globalFileV3;
    };

    S2SContextRef S2SContext::create(const std::string &appId,
                                     const std::string &serverName,
                                     const std::string &serverSecret,
                                     const std::string &url,
                                     bool autoAuth) {
        return S2SContextRef(
                new S2SContext_internal(appId, serverName, serverSecret, url, autoAuth)
        );
    }

    

    S2SContext_internal::S2SContext_internal(const std::string &appId,
                                             const std::string &serverName,
                                             const std::string &serverSecret,
                                             const std::string &url,
                                             bool autoAuth)
            : m_state(State::Disconnected), m_heartbeatInverval(HEARTBEAT_INTERVALE_MS), m_autoAuth(autoAuth),
              m_rttComms(new RTTComms(this))
{
        m_appId = appId;
        m_serverName = serverName;
        m_serverSecret = serverSecret;
        m_url = url;
        m_rttService = new BrainCloudRTT(m_rttComms, this);
        m_globalFileV3 = new BrainCloudS2SGlobalFileV3(this);
        m_globalFileV3->init(url);
        if (m_rttComms)
        {
            m_rttComms->resetCommunication();
            m_rttComms->initialize();
        }
    }

    S2SContext_internal::~S2SContext_internal() {
        disconnect();
        delete m_rttService;
        delete m_rttComms;
        delete m_globalFileV3;
    }

    BrainCloudRTT* S2SContext_internal::getRTTService() {
        return m_rttService;
    }

    BrainCloudS2SGlobalFileV3* S2SContext_internal::getGlobalFileV3() {
        return m_globalFileV3;
    }

    void S2SContext_internal::setLogEnabled(bool enabled) {
        m_logEnabled = enabled;
        m_rttComms->enableLogging(enabled);
    }

    void S2SContext_internal::authenticateInternal(const AuthenticateCallback &callback, bool atFront) {
        // Build the authentication json
        Json::Value json(Json::ValueType::objectValue);
        json["packetId"] = 0;
        Json::Value messages(Json::ValueType::arrayValue);
        Json::Value message(Json::ValueType::objectValue);
        message["service"] = "authenticationV2";
        message["operation"] = "AUTHENTICATE";
        Json::Value data(Json::ValueType::objectValue);
        data["appId"] = m_appId;
        data["serverName"] = m_serverName;
        data["serverSecret"] = m_serverSecret;
        message["data"] = data;
        messages.append(message);
        json["messages"] = messages;

        m_state = State::Authenticating;
        auto pThis = shared_from_this();
        queueRequestPacket(json, [pThis, callback](const std::string &dataStr) {
            Json::Value message = responseFromBody(dataStr);
            if (message["status"].isNumeric() && message["status"].asInt() == 200) {
                Json::Value data;
                Json::Reader reader;
                reader.parse(dataStr.c_str(), data);

                pThis->m_state = State::Authenticated;
                pThis->m_packetId = data["packetId"].asInt() + 1;
                const auto &messageData = message["data"];
                pThis->m_sessionId = messageData["sessionId"].asString();
                const auto &heartbeatSeconds = messageData["heartbeatSeconds"];
                if (heartbeatSeconds.isInt()) {
                    pThis->m_heartbeatInverval =
                            std::chrono::milliseconds(heartbeatSeconds.asInt() * 1000);
                }

                pThis->startHeartbeat();

                if (pThis->m_logEnabled) {
                    s2s_log("Session ID: ", g_showSecretLogs ? pThis->m_sessionId : std::string("[REDACTED]"));
                }
            }

            callback(message);
        }, atFront);
    }

    void S2SContext_internal::queueRequest(
            const std::string &json, const S2SCallback &callback) {
        // Build packet json
        Json::Value packet(Json::ValueType::objectValue);
        Json::Value messages(Json::ValueType::arrayValue);

        // Parse user json
        {
            Json::Value data;
            Json::Reader reader;
            bool parsingSuccessful = reader.parse(json.c_str(), data);
            if (!parsingSuccessful) {
                s2s_log("[S2S Error] Failed to parse user json");
                if (callback) {
                    callback("{\"status\":900,\"message\":\"Failed to parse user json\"}");
                }
                return;
            }
            messages.append(data);
        }

        packet["messages"] = messages;

        auto pThis = shared_from_this();
        queueRequestPacket(packet, [callback](const std::string &dataStr) {
            if (callback) {
                callback(toString(responseFromBody(dataStr)));
            }
        });
    }

    // atFront is only for re-auth, called from the head request's response handler.
    void S2SContext_internal::queueRequestPacket(const Json::Value &json, const S2SCallback &callback,
                                                 bool atFront) {
        std::unique_lock <std::mutex> lock(m_requestsMutex);
        if (atFront) {
            m_requestQueue.insert(m_requestQueue.begin(), {json, callback});
            m_requestInFlight = true;
            s2sRequest(json, callback);
        } else {
            m_requestQueue.push_back({json, callback});

            // Sends the head, which isn't this request when a response handler queues it.
            if (!m_requestInFlight) {
                Request head = m_requestQueue.front();
                m_requestInFlight = true;
                s2sRequest(head.json, head.callback);
            }
        }
    }

    void S2SContext_internal::popRequest() {
        std::unique_lock <std::mutex> lock(m_requestsMutex);
        if (m_requestQueue.empty()) return;
        m_requestQueue.erase(m_requestQueue.begin());
    }

    void S2SContext_internal::doNextRequest() {
        Request request;

        {
            std::unique_lock <std::mutex> lock(m_requestsMutex);
            if (m_requestQueue.empty()) {
                if (m_logEnabled) {
                    fprintf(stderr, "[S2S next] doNextRequest: queue empty, done\n");
                    fflush(stderr);
                }
                return;
            }
            // A response handler already sent it
            if (m_requestInFlight) return;
            request = m_requestQueue.front();
            m_requestInFlight = true;
        }

        if (m_logEnabled) {
            fprintf(stderr, "[S2S next] doNextRequest: sending next queued request\n");
            fflush(stderr);
        }
        s2sRequest(request.json, request.callback);
    }

    void S2SContext_internal::s2sRequest(
            const Json::Value &json, const S2SCallback &callback) {
        auto packet = json;
        const bool sentWithSession = m_state == State::Authenticated;
        if (sentWithSession) {
            packet["packetId"] = m_packetId++;
            packet["sessionId"] = m_sessionId;
        }

        std::string postData = toString(packet);
        rtrim(postData);

        if (m_logEnabled) {
            s2s_log("[S2S SEND ", m_appId.c_str(), "] ", postData);
        }

        auto pThis = shared_from_this();
        const bool isAuth = isAuthPacket(json);

        auto popAndDoNextRequest = [pThis, callback, isAuth, sentWithSession](const std::string &data) {
            if (!pThis) {
                std::cerr << "pThis is null" << std::endl;
                return;
            }
            {
                std::unique_lock <std::mutex> lock(pThis->m_requestsMutex);
                pThis->m_requestInFlight = false;
            }

            // Only a request that carried a session can have it expire; it stays at the head.
            if (!isAuth && sentWithSession && isSessionExpired(data) &&
                pThis->m_sessionExpiredRetries < MAX_SESSION_EXPIRED_RETRIES) {
                pThis->m_sessionExpiredRetries++;
                pThis->reauthenticateAndResend();
                return;
            }
            if (!isAuth) pThis->m_sessionExpiredRetries = 0;

            pThis->popRequest();
            if (callback) {
                callback(data);
            }
            pThis->doNextRequest();
        };

        curlSend(postData, [pThis, popAndDoNextRequest](const std::string &data) {
            if (pThis->m_logEnabled) {
                s2s_log("[S2S RECV ", pThis->m_appId, "] ", data);
            }
            popAndDoNextRequest(data);

        }, [pThis, popAndDoNextRequest](const std::string &data) {
            if (pThis->m_logEnabled) {
                s2s_log("[S2S Error ", pThis->m_appId, "] ", data);
            }
            popAndDoNextRequest(data);
        });
    }

/**
 * This is the writer call back function used by curl
 *
 * @param toWrite - data received from the remote server
 * @param size - size of a character (?)
 * @param nmemb - number of characters
 * @param data - pointer to the curlloader
 *
 * @return int - number of characters received (should equal size * nmemb)
 */
    static size_t writeData(
            char *toWrite,
            size_t size,
            size_t nmemb,
            void *data) {
        std::string *pOutData = (std::string *) data;

        // What we will return
        size_t result = 0;

        // Check for a valid response object.
        if (pOutData != NULL) {
            // Append the data to the buffer
            pOutData->append(toWrite, size * nmemb);

            // How much did we write?
            result = size * nmemb;
        }

        return result;
    }

    void S2SContext_internal::curlSend(const std::string &postData,
                                       const S2SCallback &successCallback,
                                       const S2SCallback &errorCallback) {
        if (m_transport) {
            queueCallback({successCallback, m_transport(postData)});
            return;
        }

        auto pThis = shared_from_this();
        auto sendThread = std::thread(
                [pThis, postData, successCallback, errorCallback] {
                    if (pThis->m_logEnabled) {
                        fprintf(stderr, "[S2S curl] thread starting, posting to %s\n", pThis->m_url.c_str());
                        fflush(stderr);
                    }

                    CURL *curl = curl_easy_init();

                    if (!curl) {
                        if (errorCallback) {
                            pThis->queueCallback({
                                                         errorCallback,
                                                         "{\"status\":900,\"message\":\"cURL Out of Memory\"}"
                                                 });
                        }
                        return;
                    }

                    char curlError[CURL_ERROR_SIZE];
                    curlError[0] = '\0';

                    // Use an error buffer to store the description of any errors.
                    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, curlError);
                    // Share the connection pool and TLS sessions with every other easy
                    // handle in this process, so successive calls reuse one connection
                    // instead of doing a fresh TCP + TLS handshake each time.
                    if (CURLSH* share = s2sCurlShare())
                        curl_easy_setopt(curl, CURLOPT_SHARE, share);

                    // Set the headers.
                    struct curl_slist *headers = NULL;
                    headers = curl_slist_append(headers, "Content-Type: application/json");
                    std::string contentLength =
                            "Content-Length: " + std::to_string(postData.size());
                    headers = curl_slist_append(headers, contentLength.c_str());
                    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);

                    // Set up the object to store the content of the response.
                    std::string result;
                    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &result);
                    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeData);

                    s2sCurlSetTls(curl);

                    // Timeouts: fail fast on hung connections rather than blocking forever
                    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
                    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);

                    // Set the base URL for the request.
                    curl_easy_setopt(curl, CURLOPT_URL, pThis->m_url.c_str());

                    // Create all of the form data.
                    curl_easy_setopt(curl, CURLOPT_POST, 1);
                    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, postData.size());
                    curl_easy_setopt(curl, CURLOPT_COPYPOSTFIELDS, postData.c_str());

                    if (pThis->m_logEnabled) {
                        fprintf(stderr, "[S2S curl] calling curl_easy_perform...\n");
                        fflush(stderr);
                    }

                    CURLcode rc = curl_easy_perform(curl);

                    if (pThis->m_logEnabled) {
                        fprintf(stderr, "[S2S curl] curl_easy_perform returned rc=%d (%s)\n",
                                (int)rc, rc == CURLE_OK ? "OK" : curl_easy_strerror(rc));
                        fflush(stderr);
                    }

                    curl_slist_free_all(headers);
                    curl_easy_cleanup(curl);

                    if (rc == CURLE_OPERATION_TIMEDOUT) {
                        if (errorCallback) {
                            pThis->queueCallback({
                                                         errorCallback,
                                                         "{\"status\":900,\"message\":\"Operation timed out\"}"
                                                 });
                        }
                    } else if (rc != CURLE_OK) {
                        if (errorCallback) {
                            pThis->queueCallback({
                                                         errorCallback,
                                                         std::string("{\"status\":900,\"message\":\"") +
                                                         curlError + "\"}"
                                                 });
                        }
                    } else if (successCallback) {
                        pThis->queueCallback({
                                                     successCallback,
                                                     result
                                             });
                    }
                });
        sendThread.detach();
    }

    void S2SContext_internal::onAuthenticateResult(const Json::Value &json,
                                                   const S2SCallback &callback,
                                                   bool callbackIsFirstQueued) {
        std::string callback_message = toString(json);

        if (json["status"].asInt() != 200) {
            // On auto-auth the callback is the first queued request's own, so skip it
            disconnectAndFailQueued(callback_message, callback, callbackIsFirstQueued);
        } else if (!callbackIsFirstQueued) // If we are auto-auth, we don't callback for auth.
        {
            if (callback) {
                callback(callback_message);
            }
        }
    }

    void S2SContext_internal::reauthenticateAndResend() {
        if (m_logEnabled) {
            s2s_log("[S2S] Session expired, re-authenticating (attempt ", std::to_string(m_sessionExpiredRetries), ")");
        }

        stopHeartbeat();
        m_sessionId.clear();
        m_packetId = 0;
        m_state = State::Disconnected;

        // Auth goes in front of the expired request, which resends once auth pops
        auto pThis = shared_from_this();
        authenticateInternal([pThis](const Json::Value &data) {
            // Failure fails the whole queue, so the expired request is done
            if (data["status"].asInt() != 200) pThis->m_sessionExpiredRetries = 0;
            pThis->onAuthenticateResult(data, nullptr, false);
        }, true);
    }

    void S2SContext_internal::authenticate(const S2SCallback &callback) {
        if (m_state != State::Disconnected) {
            callback("{\"status\":400,\"message\":\"Already authenticated or authenticating\"}");
            return;
        }

        auto pThis = shared_from_this();
        authenticateInternal([pThis, callback](const Json::Value &data) {
            pThis->onAuthenticateResult(data, callback, pThis->m_autoAuth);
        });
    }

    // Shared with the callback, so a response that arrives after the timeout has somewhere to go.
    struct SyncResult {
        std::string result;
        bool processed = false;
    };

    // Runs callbacks until the call completes, for up to 60 seconds.
    static std::string waitForSync(S2SContext_internal &context,
                                   const std::shared_ptr<SyncResult> &sync,
                                   const char *timeoutJson) {
        auto startTime = std::chrono::steady_clock::now();
        while (!sync->processed &&
               std::chrono::steady_clock::now() <
               startTime + std::chrono::seconds(60)) {
            context.runCallbacks();
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }

        return sync->processed ? sync->result : std::string(timeoutJson);
    }

    std::string S2SContext_internal::authenticateSync() {
        auto sync = std::make_shared<SyncResult>();
        authenticate([sync](const std::string &result) {
            sync->result = result;
            sync->processed = true;
        });

        return waitForSync(*this, sync, "{\"status\":900,\"message\":\"Authenticate timeout\"}");
    }


    void S2SContext_internal::enableRTT(IRTTConnectCallback *callback) {
        auto pThis = shared_from_this();
        m_rttService->enableRTT(callback, true);
    }

    void S2SContext_internal::request(
            const std::string &json,
            const S2SCallback &callback) {
        // Authenticate if we are disconnected (Not auth-ed or auth-ing)
        if (m_state == State::Disconnected && m_autoAuth) {
            auto pThis = shared_from_this();
            authenticateInternal([pThis, callback](const Json::Value &data) {
                pThis->onAuthenticateResult(data, callback, pThis->m_autoAuth);
            });
        }

        // Queue request. This will also send the request if the
        // queue is empty
        queueRequest(json, callback);
    }

    std::string S2SContext_internal::requestSync(const std::string &json) {
        auto sync = std::make_shared<SyncResult>();
        request(json, [sync](const std::string &result) {
            sync->result = result;
            sync->processed = true;
        });

        return waitForSync(*this, sync, "{\"status\":900,\"message\":\"Request timeout\"}");
    }

    void S2SContext_internal::startHeartbeat() {
        stopHeartbeat();

        m_heartbeatStartTime = std::chrono::system_clock::now();
    }

    void S2SContext_internal::stopHeartbeat() {
    }

    void S2SContext_internal::disconnect() {
        stopHeartbeat();

        m_requestsMutex.lock();
        m_requestQueue.clear();
        m_requestsMutex.unlock();

        m_globalFileV3->disconnect();

        m_state = State::Disconnected;
        m_packetId = 0; // Super important!
        m_sessionId.clear();
    }

    void S2SContext_internal::disconnectAndFailQueued(const std::string &response,
                                                      const S2SCallback &first,
                                                      bool skipFirstQueued) {
        // Take the queue before disconnect() clears it; the callbacks may queue new requests.
        decltype(m_requestQueue) dropped;
        {
            std::unique_lock <std::mutex> lock(m_requestsMutex);
            dropped.swap(m_requestQueue);
        }

        disconnect();

        if (first) {
            first(response);
        }
        for (size_t i = skipFirstQueued ? 1 : 0; i < dropped.size(); i++) {
            if (dropped[i].callback) {
                dropped[i].callback(response);
            }
        }
    }

    void S2SContext_internal::queueCallback(const Callback &callback) {
        std::unique_lock <std::mutex> lock(m_callbacksMutex);
        if (m_logEnabled) {
            fprintf(stderr, "[S2S queue] queueCallback: pushing callback, queue size before push=%zu\n",
                    m_callbacks.size());
            fflush(stderr);
        }
        m_callbacks.push(callback);
        m_callbacksCond.notify_all();
    }

    void S2SContext_internal::sendHeartbeat() {
        auto pThis = shared_from_this();
        queueRequest("{ \
        \"service\":\"heartbeat\", \
        \"operation\":\"HEARTBEAT\" \
    }", [pThis](const std::string &result) {
            Json::Value data;
            Json::Reader reader;
            bool parsingSuccessful = reader.parse(result.c_str(), data);
            if (!parsingSuccessful ||
                data.isNull() ||
                data["status"].asInt() != 200) {
                pThis->disconnectAndFailQueued(
                        "{\"status\":900,\"message\":\"Heartbeat failed, S2S disconnected\"}");
                return;
            }
        });
    }

    void S2SContext_internal::processCallbacks() {
        m_callbacksMutex.lock();
        if (m_logEnabled && !m_callbacks.empty()) {
            fprintf(stderr, "[S2S process] processCallbacks: %zu callback(s) pending\n",
                    m_callbacks.size());
            fflush(stderr);
        }
        while (!m_callbacks.empty()) {
            auto callback = m_callbacks.front();
            m_callbacks.pop();

            if (callback.callback) {
                m_callbacksMutex.unlock();
                if (m_logEnabled) {
                    fprintf(stderr, "[S2S process] invoking callback...\n");
                    fflush(stderr);
                }
                callback.callback(callback.data);
                if (m_logEnabled) {
                    fprintf(stderr, "[S2S process] callback returned\n");
                    fflush(stderr);
                }
                m_callbacksMutex.lock();
            }
        }
        m_callbacksMutex.unlock();
    }

    void S2SContext_internal::runCallbacks(uint64_t timeoutMS) {
        // Send heartbeat if we have to
        if (m_state == State::Authenticated) {
            auto now = std::chrono::system_clock::now();
            auto timeDiff = now - m_heartbeatStartTime;
            if (timeDiff >= std::chrono::milliseconds(m_heartbeatInverval)) {
                sendHeartbeat();
                m_heartbeatStartTime = now;
            }

            // Just wait for the specified timeout
            if (timeoutMS > 0) {
                auto hbIntervalDuration = std::chrono::milliseconds(m_heartbeatInverval) -
                    std::chrono::duration_cast<std::chrono::milliseconds>(timeDiff);
                auto timeoutDuration = std::chrono::milliseconds(timeoutMS);
                auto waitTime = timeoutDuration < hbIntervalDuration ? timeoutDuration : hbIntervalDuration;
                std::unique_lock <std::mutex> lock(m_callbacksMutex);
                m_callbacksCond.wait_for(lock, waitTime, [this]() { return !m_callbacks.empty(); });
            }
        } else if (timeoutMS > 0) {
            // Just wait for the specified timeout
            std::unique_lock <std::mutex> lock(m_callbacksMutex);
            m_callbacksCond.wait_for(lock, std::chrono::milliseconds(timeoutMS),
                                     [this]() { return !m_callbacks.empty(); });
        }

        processCallbacks();

        m_rttComms->runCallbacks();
        m_globalFileV3->runCallbacks();
    }

    
    void logToFile(const std::string& path)
    {
        g_logFilePath = path;
    }

    namespace S2STestHooks {
        void setTransport(const S2SContextRef &context, const Transport &transport) {
            auto pInternal = std::dynamic_pointer_cast<S2SContext_internal>(context);
            if (pInternal) pInternal->m_transport = transport;
        }

        void setSessionId(const S2SContextRef &context, const std::string &sessionId) {
            auto pInternal = std::dynamic_pointer_cast<S2SContext_internal>(context);
            if (pInternal) pInternal->setSessionId(sessionId);
        }
    }
}