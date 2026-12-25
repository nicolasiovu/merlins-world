#pragma once
#include <string>

struct HttpResponse {
    long status = 0;
    std::string body;
};

enum HttpError {
    HTTP_OK,
    HTTP_ERR_INIT,
    HTTP_ERR_TRANSPORT,
    HTTP_ERR_STATUS,
    HTTP_ERR_INTERNAL
};

typedef HttpError (*HttpPostFn)(void *ctx, 
                                const std::string &url, 
                                const std::string &body,
                                HttpResponse &out);

struct HttpClient {
    HttpPostFn post;
    void *ctx;
};

HttpError http_post_json(const std::string &url, 
                         const std::string &body, 
                         HttpResponse &out);

HttpClient http_client_real();
