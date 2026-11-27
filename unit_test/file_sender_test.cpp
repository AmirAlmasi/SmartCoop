#include "file_sender.hpp"

#include <curl/curl.h>
#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <future>
#include <netinet/in.h>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <stdexcept>
#include <unistd.h>

namespace {
class HttpUploadServer {
 public:
  explicit HttpUploadServer(int status) : status_(status), ready_(promise_.get_future()) {
    listen_fd_ = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd_ == -1) throw std::runtime_error("socket failed");
    int reuse = 1;
    if (setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) != 0) throw std::runtime_error("setsockopt failed");
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    if (bind(listen_fd_, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) throw std::runtime_error("bind failed");
    if (listen(listen_fd_, 1) != 0) throw std::runtime_error("listen failed");
    socklen_t length = sizeof(address);
    if (getsockname(listen_fd_, reinterpret_cast<sockaddr*>(&address), &length) != 0) throw std::runtime_error("getsockname failed");
    port_ = ntohs(address.sin_port);
    thread_ = std::thread([this] { serve(); });
    ready_.get();
  }

  ~HttpUploadServer() {
    if (listen_fd_ != -1) close(listen_fd_);
    if (thread_.joinable()) thread_.join();
  }

  std::string url() const { return "http://127.0.0.1:" + std::to_string(port_) + "/upload"; }
  const std::string& request() const { return request_; }

 private:
  void serve() {
    promise_.set_value(true);
    const int client = accept(listen_fd_, nullptr, nullptr);
    if (client == -1) return;
    char buffer[4096];
    for (;;) {
      const ssize_t count = recv(client, buffer, sizeof(buffer), 0);
      if (count <= 0) break;
      request_.append(buffer, static_cast<size_t>(count));
      const auto separator = request_.find("\r\n\r\n");
      if (separator == std::string::npos) continue;
      const auto length_start = request_.find("Content-Length:");
      if (length_start == std::string::npos) break;
      const auto value_start = length_start + 15;
      const auto value_end = request_.find("\r\n", value_start);
      const auto length = std::stoull(request_.substr(value_start, value_end - value_start));
      if (request_.size() >= separator + 4 + length) break;
    }
    const std::string response = "HTTP/1.1 " + std::to_string(status_) +
                                 (status_ == 200 ? " OK" : " Error") +
                                 "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    send(client, response.data(), response.size(), 0);
    close(client);
  }

  int status_;
  int listen_fd_{-1};
  int port_{0};
  std::promise<bool> promise_;
  std::future<bool> ready_;
  std::thread thread_;
  std::string request_;
};

class FileSenderTest : public ::testing::Test {
 protected:
  static void SetUpTestSuite() { ASSERT_EQ(curl_global_init(CURL_GLOBAL_DEFAULT), CURLE_OK); }
  static void TearDownTestSuite() { curl_global_cleanup(); }
};
}  // namespace

TEST_F(FileSenderTest, UploadsFileAsMultipartAndAcceptsSuccess) {
  const auto path = std::filesystem::temp_directory_path() / "smartcoop_file_sender_test.db";
  {
    std::ofstream file(path, std::ios::binary);
    file << "database-bytes";
  }
  HttpUploadServer server(200);
  FileSender sender(server.url());

  EXPECT_TRUE(sender.send(path.string()));
  EXPECT_NE(server.request().find("Content-Disposition: form-data; name=\"file\""), std::string::npos);
  EXPECT_NE(server.request().find("database-bytes"), std::string::npos);
  std::filesystem::remove(path);
}

TEST_F(FileSenderTest, RejectsHttpFailureAndMissingFile) {
  HttpUploadServer server(500);
  FileSender sender(server.url());
  const auto missing = (std::filesystem::temp_directory_path() / "smartcoop_missing.db").string();

  EXPECT_FALSE(sender.send(missing));

  const auto path = std::filesystem::temp_directory_path() / "smartcoop_file_sender_failure.db";
  std::ofstream(path) << "database-bytes";
  EXPECT_FALSE(sender.send(path.string()));
  std::filesystem::remove(path);
}

