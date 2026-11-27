#pragma once

#include "i_file_sender.hpp"

class FileSender : public IFileSender {
 public:
  bool send(const std::string& file) override;
};
