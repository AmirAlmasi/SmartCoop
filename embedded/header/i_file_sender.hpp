#pragma once

#include <string>

class IFileSender {
 public:
  virtual ~IFileSender() = default;
  // Returns true when the file was delivered and may be deleted.
  virtual bool send(const std::string& file) = 0;
};
