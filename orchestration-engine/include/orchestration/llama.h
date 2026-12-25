#pragma once
#include <string>
#include <vector>
#include "orchestration/http.h"

struct Message {
    std::string role;
    std::string content;
};

enum LlamaError {
    LLAMA_OK,
    LLAMA_ERR_HTTP,
    LLAMA_ERR_STATUS,
    LLAMA_ERR_PARSE,
    LLAMA_ERR_SHAPE
};

inline const char *llama_err_to_str(LlamaError err) {
    switch (err) {
        case LLAMA_OK: return "LLAMA_OK";
        case LLAMA_ERR_HTTP: return "LLAMA_ERR_HTTP";
        case LLAMA_ERR_STATUS: return "LLAMA_ERR_STATUS";
        case LLAMA_ERR_PARSE: return "LLAMA_ERR_PARSE";
        case LLAMA_ERR_SHAPE: return "LLAMA_ERR_SHAPE";
    }

    return "UNKNOWN_LLAMA_ERR";
}

LlamaError llama_chat(const HttpClient &client, 
                      const std::vector<Message> &history,
                      std::string &reply);

