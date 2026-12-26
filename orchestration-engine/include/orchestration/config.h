#pragma once
#include <string>

constexpr const char *LLAMA_HOST = "127.0.0.1";
constexpr int LLAMA_PORT = 8080;
constexpr const char *CHAT_PATH = "/v1/chat/completions";
constexpr long TIMEOUT_SECONDS = 120;

constexpr const char *DB_PATH = "data/merlins-world.db";
constexpr int DB_BUSY_TIMEOUT_MS = 5000;


inline std::string llama_chat_url() { 
    return std::string("http://") + LLAMA_HOST + std::string(":") + std::to_string(LLAMA_PORT) + CHAT_PATH;
}
