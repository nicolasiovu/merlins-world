#include "orchestration/http.h"
#include "orchestration/config.h"
#include <curl/curl.h>
#include <memory>
#include <string>

// callback needed for libcurl
static size_t write_cb(char *ptr, size_t size, size_t nmemb, void *userdata) {
    size_t chunk_len = size * nmemb;
    std::string *response_body = static_cast<std::string *>(userdata);
    
    try {
        response_body->append(ptr, chunk_len);
    } catch (...) {
        return 0;
    }
    return chunk_len; 
}

// adapts http_post_json to HttpPostFn shape so HttpClient can hold it
static HttpError real_post(void *ctx, 
                           const std::string &url, 
                           const std::string &body, 
                           HttpResponse &out) {
    (void)ctx;
    return http_post_json(url, body, out);
}

HttpError http_post_json(const std::string &url, const std::string &body, HttpResponse &out) {
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> curl(curl_easy_init(), &curl_easy_cleanup);
    if (curl == nullptr) {
        return HTTP_ERR_INIT;
    }

    // clear potentially old output
    out.body.clear();

    std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> header_list(
        curl_slist_append(nullptr, "Content-Type: application/json"), &curl_slist_free_all);

    curl_easy_setopt(curl.get(), CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl.get(), CURLOPT_HTTPHEADER, header_list.get());
    curl_easy_setopt(curl.get(), CURLOPT_POSTFIELDS, body.c_str());
    curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION, write_cb);
    curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &out.body);
    curl_easy_setopt(curl.get(), CURLOPT_TIMEOUT, TIMEOUT_SECONDS);

    if (curl_easy_perform(curl.get()) != CURLE_OK) {
        return HTTP_ERR_TRANSPORT;
    }

    if (curl_easy_getinfo(curl.get(), CURLINFO_RESPONSE_CODE, &out.status) != CURLE_OK) {
        return HTTP_ERR_INTERNAL;
    }

    if (out.status != 200) {
        return HTTP_ERR_STATUS;
    }

    return HTTP_OK;
}

HttpClient http_client_real() {
    struct HttpClient client = { real_post, nullptr };
    return client;
}

