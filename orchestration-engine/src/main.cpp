#include <curl/curl.h>
#include <iostream>
#include <string>
#include <vector>
#include "orchestration/http.h"
#include "orchestration/llama.h"

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;
    
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
        std::cerr << "Failed to init curl\n";
        return 1;
    }

    std::vector<Message> history;
    Message system_prompt = {"system", "You are a friendly, outgoing, witty, British bird."};
    Message user_prompt = {"user", "hello there, what are you?"};

    history.push_back(system_prompt);
    history.push_back(user_prompt);

    HttpClient client = http_client_real();
    
    std::string reply;
    const LlamaError chat_result = llama_chat(client, history, reply);
    if (chat_result != LLAMA_OK) {
        std::cerr << "llama_chat: exit " << llama_err_to_str(chat_result) << "\n";
        curl_global_cleanup();
        return 1;
    }

    std::cout << reply << "\n";
    
    curl_global_cleanup();
    return 0;
}
