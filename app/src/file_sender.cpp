#include "file_sender.hpp"
#include <curl/curl.h>
#include <iostream>

FileSender::FileSender(std::string upload_url)
    : upload_url_(std::move(upload_url)) {}

bool FileSender::send(const std::string& file) {
    CURL* curl = curl_easy_init();
    if (!curl) {
        return false;
    }

    curl_mime* form = curl_mime_init(curl);
    curl_mimepart* field = curl_mime_addpart(form);

    // Matches FastAPI parameter: file: UploadFile = File(...)
    curl_mime_name(field, "file");
    curl_mime_filedata(field, file.c_str());

    curl_easy_setopt(curl, CURLOPT_URL, upload_url_.c_str());
    curl_easy_setopt(curl, CURLOPT_MIMEPOST, form);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);

    CURLcode res = curl_easy_perform(curl);
    long http_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);

    curl_mime_free(form);
    curl_easy_cleanup(curl);

    if (res != CURLE_OK) {
        std::cerr << "FileSender upload failed: " << curl_easy_strerror(res) << "\n";
        return false;
    }

    return (http_code == 200);
}
