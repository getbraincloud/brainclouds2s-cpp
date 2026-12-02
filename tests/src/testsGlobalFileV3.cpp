#include "tests.h"
#include "catch.hpp"
#include <brainclouds2s-globalfilev3.h>
#include <json/json.h>
#include <chrono>
#include <random>
#include <string>
#include <vector>

using namespace BrainCloud;

///////////////////////////////////////////////////////////////////////////////
// GlobalFileV3 integration tests
//
// One SECTION per op, in catalogue order. Catch2 reruns the TEST_CASE per
// section, so the ids carried between ops are static.
///////////////////////////////////////////////////////////////////////////////

namespace
{
    // Poll runCallbacks until the callback fires or 30s timeout.
    // Returns the JSON result string; empty string on timeout.
    static std::string runGFV3(S2SContextRef pContext,
                               std::function<void(S2SCallback)> call)
    {
        bool done = false;
        std::string result;

        call([&](const std::string &r)
             {
            result = r;
            done = true; });

        auto start = std::chrono::system_clock::now();
        while (!done)
        {
            pContext->runCallbacks(100);
            if (std::chrono::system_clock::now() - start > std::chrono::seconds(30))
                break;
        }
        return result;
    }

    // Parse JSON and return status code; 0 on parse failure
    static int getStatus(const std::string &json)
    {
        Json::Value data;
        Json::Reader reader;
        if (!reader.parse(json, data))
            return 0;
        return data["status"].asInt();
    }

    // Unique per run so parallel runs on the same app don't collide.
    static std::string uniqueFolder()
    {
        std::random_device rd;
        std::mt19937_64 gen(rd());
        static const char hex[] = "0123456789abcdef";
        std::string name = "ut_";
        for (int i = 0; i < 12; ++i)
            name += hex[gen() % 16];
        return name;
    }
}

TEST_CASE("GlobalFileV3", "[GFV3]")
{
    loadIdsIfNot();

    auto pContext = S2SContext::create(
        BRAINCLOUD_APP_ID,
        BRAINCLOUD_SERVER_NAME,
        BRAINCLOUD_SERVER_SECRET,
        BRAINCLOUD_SERVER_URL,
        false);
    pContext->setLogEnabled(true);

    // No REQUIREs outside sections: each section checks `ready` so failures land on a row
    bool ready = runAuth(pContext);
    BrainCloudS2SGlobalFileV3 *gfv3 = pContext->getGlobalFileV3();
    ready = ready && gfv3 != nullptr;

    // The sections below work inside s2s_test_folder; create it if this app doesn't have it yet.
    if (ready && getStatus(runGFV3(pContext, [&](S2SCallback cb)
                                   { gfv3->sysLookupFolder("s2s_test_folder", cb); })) != 200)
    {
        runGFV3(pContext, [&](S2SCallback cb)
                { gfv3->sysCreateFolder("", -1, "s2s_test_folder", "S2S integration test root", false, cb); });
    }

    static std::string gfv3FolderTreeId;
    static std::string gfv3FileId;
    static int gfv3FileVersion = 1;
    static const std::string folder = uniqueFolder();
    static const std::string renamed = folder + "_renamed";

    SECTION("GetGlobalFileList")
    {
        REQUIRE(ready);
        std::string result = runGFV3(pContext, [&](S2SCallback cb)
                                     { gfv3->sysGetGlobalFileList("s2s_test_folder", true, cb); });
        REQUIRE(getStatus(result) == 200);
    }

    SECTION("LookupFolder")
    {
        REQUIRE(ready);
        std::string result = runGFV3(pContext, [&](S2SCallback cb)
                                     { gfv3->sysLookupFolder("s2s_test_folder", cb); });
        REQUIRE(getStatus(result) == 200);
    }

    SECTION("CreateFolder")
    {
        REQUIRE(ready);
        std::string result = runGFV3(pContext, [&](S2SCallback cb)
                                     { gfv3->sysCreateFolder(
                                           "s2s_test_folder", -1, folder,
                                           "S2S integration test folder", false, cb); });
        REQUIRE(getStatus(result) == 200);

        Json::Value data;
        Json::Reader reader;
        reader.parse(result, data);
        gfv3FolderTreeId = data["data"]["createdTreeId"].asString();
        REQUIRE_FALSE(gfv3FolderTreeId.empty());
    }

    SECTION("UploadGlobalFile")
    {
        REQUIRE(ready);
        REQUIRE_FALSE(gfv3FolderTreeId.empty());
        std::string fileContent = "Hello from brainCloud S2S C++ file upload test!";
        std::vector<uint8_t> fileData(fileContent.begin(), fileContent.end());

        std::string result = runGFV3(pContext, [&](S2SCallback cb)
                                     { gfv3->uploadGlobalFile(gfv3FolderTreeId, "s2s_test_file.txt",
                                                              true, fileData, cb); });
        REQUIRE(getStatus(result) == 200);

        Json::Value data;
        Json::Reader reader;
        reader.parse(result, data);
        const Json::Value &fd = data["data"]["fileDetails"]["fileDetails"];
        gfv3FileId = fd["fileId"].asString();
        gfv3FileVersion = fd["version"].asInt();
        REQUIRE_FALSE(gfv3FileId.empty());
    }

    SECTION("GetFileInfo")
    {
        REQUIRE(ready);
        std::string result = runGFV3(pContext, [&](S2SCallback cb)
                                     { gfv3->sysGetFileInfo(gfv3FileId, cb); });
        REQUIRE(getStatus(result) == 200);
    }

    SECTION("GetFileInfoSimple")
    {
        REQUIRE(ready);
        std::string result = runGFV3(pContext, [&](S2SCallback cb)
                                     { gfv3->sysGetFileInfoSimple(
                                           "s2s_test_folder/" + folder, "s2s_test_file.txt", cb); });
        REQUIRE(getStatus(result) == 200);
    }

    SECTION("CheckFilenameExists")
    {
        REQUIRE(ready);
        std::string result = runGFV3(pContext, [&](S2SCallback cb)
                                     { gfv3->sysCheckFilenameExists(
                                           "s2s_test_folder/" + folder, "s2s_test_file.txt", cb); });
        REQUIRE(getStatus(result) == 200);
    }

    SECTION("CheckFullpathFilenameExists")
    {
        REQUIRE(ready);
        std::string result = runGFV3(pContext, [&](S2SCallback cb)
                                     { gfv3->sysCheckFullpathFilenameExists(
                                           "s2s_test_folder/" + folder + "/s2s_test_file.txt", cb); });
        REQUIRE(getStatus(result) == 200);
    }

    SECTION("GetGlobalCDNUrl")
    {
        REQUIRE(ready);
        std::string result = runGFV3(pContext, [&](S2SCallback cb)
                                     { gfv3->sysGetGlobalCDNUrl(gfv3FileId, cb); });
        REQUIRE(getStatus(result) == 200);
    }

    SECTION("CopyGlobalFile")
    {
        REQUIRE(ready);
        std::string result = runGFV3(pContext, [&](S2SCallback cb)
                                     { gfv3->sysCopyGlobalFile(
                                           gfv3FileId, gfv3FileVersion, gfv3FolderTreeId, -1,
                                           "s2s_file_copy.txt", true, cb); });
        REQUIRE(getStatus(result) == 200);
    }

    SECTION("MoveGlobalFile")
    {
        REQUIRE(ready);
        std::string result = runGFV3(pContext, [&](S2SCallback cb)
                                     { gfv3->sysMoveGlobalFile(
                                           gfv3FileId, gfv3FileVersion, gfv3FolderTreeId, -1,
                                           "s2s_file_moved.txt", true, cb); });
        REQUIRE(getStatus(result) == 200);
    }

    SECTION("RenameFolder")
    {
        REQUIRE(ready);
        std::string result = runGFV3(pContext, [&](S2SCallback cb)
                                     { gfv3->sysRenameFolder(gfv3FolderTreeId, -1, renamed, cb); });
        REQUIRE(getStatus(result) == 200);
    }

    SECTION("DeleteGlobalFiles")
    {
        REQUIRE(ready);
        std::string result = runGFV3(pContext, [&](S2SCallback cb)
                                     { gfv3->sysDeleteGlobalFiles(
                                           gfv3FolderTreeId, "s2s_test_folder/" + renamed,
                                           -1, true, cb); });
        REQUIRE(getStatus(result) == 200);
    }

    SECTION("DeleteFolder")
    {
        REQUIRE(ready);
        std::string result = runGFV3(pContext, [&](S2SCallback cb)
                                     { gfv3->sysDeleteFolder(
                                           gfv3FolderTreeId, "s2s_test_folder/" + renamed,
                                           -1, true, cb); });

        // Removes this run's folder if an earlier section failed.
        for (const std::string &name : {folder, renamed})
        {
            std::string path = "s2s_test_folder/" + name;
            Json::Value found;
            Json::Reader reader;
            reader.parse(runGFV3(pContext, [&](S2SCallback cb)
                                 { gfv3->sysLookupFolder(path, cb); }),
                         found);
            std::string treeId = found["status"].asInt() == 200 ? found["data"]["treeId"].asString() : "";
            if (!treeId.empty())
                runGFV3(pContext, [&](S2SCallback cb)
                        { gfv3->sysDeleteFolder(treeId, path, -1, true, cb); });
        }
        REQUIRE(getStatus(result) == 200);
    }
}
