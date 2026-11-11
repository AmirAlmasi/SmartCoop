#pragma once

#include <gmock/gmock.h>

#include "i_file_sender.hpp"

class MockFileSender : public IFileSender {
 public:
  MOCK_METHOD(bool, send, (const std::string& file), (override));
};
