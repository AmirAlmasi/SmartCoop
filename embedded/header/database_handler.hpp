#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "i_database_handler.hpp"
#include "i_file_sender.hpp"

// Updates are appended to a vector in memory by setValue() (no disk I/O, nothing is
// overwritten or merged: the vector is a buffer of every value until the next hand-off).
// handOff() moves the whole vector to a one-off background task that writes it to the
// database file, renames the file and gives it to the IFileSender. The file is only open
// while a batch is being written, and file access is serialised by a mutex.
class DatabaseHandler : public IDatabaseHandler {
 public:
  DatabaseHandler(std::string path, std::unique_ptr<IFileSender> sender);

  void setValue(const std::string& name, double value) override;
  std::future<void> handOff() override;

  std::size_t pendingCount() const;

 private:
  struct Update {
    std::string name;
    double value;
    std::int64_t recordedAtMs;  // when setValue() was called
  };

  void write(const std::vector<Update>& batch);
  // Renames the database to <name>_<timestamp><ext> under the file mutex, so the next
  // write creates a new database. Returns nothing if there is no database.
  std::optional<std::string> takeDatabase();

  std::string path_;
  std::unique_ptr<IFileSender> sender_;
  mutable std::mutex pendingMutex_;
  std::vector<Update> pending_;
  std::mutex fileMutex_;
};
