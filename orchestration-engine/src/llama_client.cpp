#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#include "orchestration/llama.h"
#include "orchestration/config.h"

using json = nlohmann::json;

static json build_request(const std::vector<Message> &history) {
    json messages = json::array();
    
    for (const Message &message : history) {
        messages.push_back({{"role", message.role}, {"content", message.content}});
    }

    json req = {{"messages", messages}, {"max_tokens", 256}, {"temperature", 0.7}};
    return req;
}

static LlamaError parse_reply(const std::string &raw, std::string &reply) {
    const json return_body = json::parse(raw, nullptr, false);
    if (return_body.is_discarded()) {
        return LLAMA_ERR_PARSE;
    }

    if (!return_body.contains("choices") || 
            !return_body["choices"].is_array() || 
            return_body["choices"].empty()) {
        return LLAMA_ERR_SHAPE;
    }
    
    const json &choices_entry = return_body["choices"][0]; 
    if (!choices_entry.contains("message") || 
            !choices_entry["message"].contains("content") || 
            !choices_entry["message"]["content"].is_string()) {
        return LLAMA_ERR_SHAPE;
    }

    reply = choices_entry["message"]["content"].get<std::string>();
    return LLAMA_OK;   
}

LlamaError llama_chat(const HttpClient &client, 
                      const std::vector<Message> &history, 
                      std::string &reply) {
    HttpResponse response;
    std::string body = build_request(history).dump(); // flattens to a string
    
    const HttpError return_code = client.post(client.ctx, llama_chat_url(), body, response); 
    if (return_code == HTTP_ERR_STATUS) {
        return LLAMA_ERR_STATUS;
    }
    
    if (return_code != HTTP_OK) {
        return LLAMA_ERR_HTTP;
    }
    
    std::string temp_reply;
    const LlamaError parse_result = parse_reply(response.body, temp_reply);
    if (parse_result != LLAMA_OK) {
        return parse_result;
    }

    reply = temp_reply;
    return LLAMA_OK;
}

