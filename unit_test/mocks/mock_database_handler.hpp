#pragma once

#include <gmock/gmock.h>

#include "i_database_handler.hpp"

class MockDatabaseHandler : public IDatabaseHandler {
 public:
  MOCK_METHOD(void, setValue, (const std::string& name, double value), (override));
  MOCK_METHOD(std::future<void>, handOff, (), (override));
};
