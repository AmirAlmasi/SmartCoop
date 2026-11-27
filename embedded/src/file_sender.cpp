#include "file_sender.hpp"

#include <curl/curl.h>

#include <filesystem>
#include <iostream>
#include <utility>

FileSender::FileSender(std::string uploadUrl) : uploadUrl_(std::move(uploadUrl)) {}

bool FileSender::send(const std::string& file) {
  if (!std::filesystem::is_regular_file(file)) return false;

  CURL* curl = curl_easy_init();
  if (!curl) return false;

  curl_mime* form = curl_mime_init(curl);
  curl_mimepart* field = form ? curl_mime_addpart(form) : nullptr;
  if (!field || curl_mime_name(field, "file") != CURLE_OK ||
      curl_mime_filedata(field, file.c_str()) != CURLE_OK) {
    if (form) curl_mime_free(form);
    curl_easy_cleanup(curl);
    return false;
  }

  curl_easy_setopt(curl, CURLOPT_URL, uploadUrl_.c_str());
  curl_easy_setopt(curl, CURLOPT_MIMEPOST, form);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);
  curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
  curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);

  const CURLcode result = curl_easy_perform(curl);
  long httpCode = 0;
  curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);
  curl_mime_free(form);
  curl_easy_cleanup(curl);

  if (result != CURLE_OK) {
    std::cerr << "FileSender upload failed: " << curl_easy_strerror(result) << std::endl;
    return false;
  }
  return httpCode >= 200 && httpCode < 300;
}
