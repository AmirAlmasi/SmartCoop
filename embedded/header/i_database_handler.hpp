#pragma once

#include <future>
#include <string>

class IDatabaseHandler {
 public:
  virtual ~IDatabaseHandler() = default;

  // Appends a value to the in-memory buffer (no disk I/O).
  virtual void setValue(const std::string& name, double value) = 0;

  // Moves the buffered values to a one-off background task that writes them to the
  // database, renames the file with a timestamp, sends it and removes it once the send
  // succeeded (a file whose send failed is kept). Returns an invalid future when nothing
  // is buffered. The handler must outlive the returned future.
  virtual std::future<void> handOff() = 0;
};
