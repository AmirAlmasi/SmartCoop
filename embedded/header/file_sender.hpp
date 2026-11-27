#pragma once

#include "i_file_sender.hpp"

#include <string>

class FileSender : public IFileSender {
 public:
  explicit FileSender(std::string uploadUrl = "http://127.0.0.1:8000/upload");
  bool send(const std::string& file) override;

 private:
  std::string uploadUrl_;
};
