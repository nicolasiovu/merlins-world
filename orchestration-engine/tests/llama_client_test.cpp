#include <gtest/gtest.h>
#include <curl/curl.h>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>
#include "orchestration/config.h"
#include "orchestration/http.h"
#include "orchestration/llama.h"

using json = nlohmann::json;

// ---------------------------------------------------------------------------
// Fake HTTP client: records what it was asked and returns canned answers.
// ---------------------------------------------------------------------------

struct FakeHttp {
    std::string canned_body;
    long        canned_status = 200;
    HttpError   canned_error  = HTTP_OK;
    int         calls         = 0;
    std::string last_url;
    std::string last_body;
};

static HttpError fake_post(void *ctx, const std::string &url,
                           const std::string &body, HttpResponse &out) {
    FakeHttp *fake = static_cast<FakeHttp *>(ctx);
    fake->calls++;
    fake->last_url = url;
    fake->last_body = body;

    if (fake->canned_error != HTTP_OK) {
        return fake->canned_error;
    }
    out.status = fake->canned_status;
    out.body = fake->canned_body;
    return HTTP_OK;
}

static HttpClient make_fake(FakeHttp &fake) {
    return HttpClient{fake_post, &fake};
}

static std::vector<Message> one_user_message() {
    return {{"user", "hello"}};
}

// ---------------------------------------------------------------------------
// llama_chat with the fake client (no server needed)
// ---------------------------------------------------------------------------

TEST(LlamaChat, ReturnsAssistantText) {
    FakeHttp fake;
    fake.canned_body = R"({"choices":[{"message":{"role":"assistant","content":"hi"}}]})";
    HttpClient client = make_fake(fake);

    std::string reply;
    LlamaError err = llama_chat(client, one_user_message(), reply);

    EXPECT_EQ(err, LLAMA_OK);
    EXPECT_EQ(reply, "hi");
    EXPECT_EQ(fake.calls, 1);
}

TEST(LlamaChat, PostsToChatUrl) {
    FakeHttp fake;
    fake.canned_body = R"({"choices":[{"message":{"content":"x"}}]})";
    HttpClient client = make_fake(fake);

    std::string reply;
    llama_chat(client, one_user_message(), reply);

    EXPECT_EQ(fake.last_url, llama_chat_url());
}

TEST(LlamaChat, RequestBodyContainsAllMessagesInOrder) {
    FakeHttp fake;
    fake.canned_body = R"({"choices":[{"message":{"content":"x"}}]})";
    HttpClient client = make_fake(fake);

    std::vector<Message> history = {
        {"system", "be brief"},
        {"user", "hello"},
    };
    std::string reply;
    llama_chat(client, history, reply);

    json sent = json::parse(fake.last_body, nullptr, false);
    ASSERT_FALSE(sent.is_discarded());
    ASSERT_TRUE(sent.contains("messages"));
    ASSERT_EQ(sent["messages"].size(), 2u);
    EXPECT_EQ(sent["messages"][0]["role"].get<std::string>(), "system");
    EXPECT_EQ(sent["messages"][0]["content"].get<std::string>(), "be brief");
    EXPECT_EQ(sent["messages"][1]["role"].get<std::string>(), "user");
    EXPECT_EQ(sent["messages"][1]["content"].get<std::string>(), "hello");
}

TEST(LlamaChat, TransportErrorReturnsLlamaErrHttpAndLeavesReplyAlone) {
    FakeHttp fake;
    fake.canned_error = HTTP_ERR_TRANSPORT;
    HttpClient client = make_fake(fake);

    std::string reply = "untouched";
    LlamaError err = llama_chat(client, one_user_message(), reply);

    EXPECT_EQ(err, LLAMA_ERR_HTTP);
    EXPECT_EQ(reply, "untouched");
}

TEST(LlamaChat, BadStatusReturnsLlamaErrStatus) {
    FakeHttp fake;
    fake.canned_error = HTTP_ERR_STATUS;
    fake.canned_status = 500;
    HttpClient client = make_fake(fake);

    std::string reply;
    EXPECT_EQ(llama_chat(client, one_user_message(), reply), LLAMA_ERR_STATUS);
}

TEST(LlamaChat, NonJsonBodyReturnsParseError) {
    FakeHttp fake;
    fake.canned_body = "this is not json";
    HttpClient client = make_fake(fake);

    std::string reply;
    EXPECT_EQ(llama_chat(client, one_user_message(), reply), LLAMA_ERR_PARSE);
}

TEST(LlamaChat, MissingChoicesReturnsShapeError) {
    FakeHttp fake;
    fake.canned_body = R"({"id":"abc"})";
    HttpClient client = make_fake(fake);

    std::string reply;
    EXPECT_EQ(llama_chat(client, one_user_message(), reply), LLAMA_ERR_SHAPE);
}

TEST(LlamaChat, EmptyChoicesReturnsShapeError) {
    FakeHttp fake;
    fake.canned_body = R"({"choices":[]})";
    HttpClient client = make_fake(fake);

    std::string reply;
    EXPECT_EQ(llama_chat(client, one_user_message(), reply), LLAMA_ERR_SHAPE);
}

TEST(LlamaChat, ChoicesNotAnArrayReturnsShapeError) {
    FakeHttp fake;
    fake.canned_body = R"({"choices":{"message":{"content":"x"}}})";
    HttpClient client = make_fake(fake);

    std::string reply;
    EXPECT_EQ(llama_chat(client, one_user_message(), reply), LLAMA_ERR_SHAPE);
}

TEST(LlamaChat, MissingContentReturnsShapeError) {
    FakeHttp fake;
    fake.canned_body = R"({"choices":[{"message":{"role":"assistant"}}]})";
    HttpClient client = make_fake(fake);

    std::string reply;
    EXPECT_EQ(llama_chat(client, one_user_message(), reply), LLAMA_ERR_SHAPE);
}

TEST(LlamaChat, NonStringContentReturnsShapeError) {
    FakeHttp fake;
    fake.canned_body = R"({"choices":[{"message":{"content":42}}]})";
    HttpClient client = make_fake(fake);

    std::string reply;
    EXPECT_EQ(llama_chat(client, one_user_message(), reply), LLAMA_ERR_SHAPE);
}

// ---------------------------------------------------------------------------
// Real HTTP layer. The first test needs no server. The second needs the
// llama-server running on 127.0.0.1:8080 and skips itself otherwise.
// ---------------------------------------------------------------------------

TEST(HttpPostJson, ConnectionRefusedIsTransportError) {
    curl_global_init(CURL_GLOBAL_DEFAULT);

    HttpResponse out;
    // Port 1 is almost never open, so the connection is refused.
    HttpError err = http_post_json("http://127.0.0.1:1/", "{}", out);
    EXPECT_EQ(err, HTTP_ERR_TRANSPORT);
}

TEST(Integration, LiveServerReturnsText) {
    // curl_global_init is reference counted; the test process exits afterwards,
    // so no matching cleanup is needed here.
    curl_global_init(CURL_GLOBAL_DEFAULT);

    std::vector<Message> history = {{"user", "Say hi in five words."}};
    std::string reply;
    LlamaError err = llama_chat(http_client_real(), history, reply);

    if (err == LLAMA_ERR_HTTP) {
        GTEST_SKIP() << "llama-server is not running on " << llama_chat_url();
    }
    EXPECT_EQ(err, LLAMA_OK);
    EXPECT_FALSE(reply.empty());
}
