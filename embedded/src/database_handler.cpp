#include "database_handler.hpp"

#include <SQLiteCpp/SQLiteCpp.h>

#include <chrono>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <sstream>
#include <utility>


namespace fs = std::filesystem;

namespace {
constexpr int BUSY_TIMEOUT_MS = 5000;  // wait if another process holds a lock
constexpr std::size_t PENDING_RESERVE = 500;  // expected updates per batch

std::string utcTimestamp() {
  using namespace std::chrono;
  const auto now = system_clock::now();
  const auto ms = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;
  const std::time_t t = system_clock::to_time_t(now);
  std::tm utc{};
  gmtime_r(&t, &utc);
  std::ostringstream out;
  out << std::put_time(&utc, "%Y%m%d_%H%M%S") << '_' << std::setfill('0') << std::setw(3)
      << ms.count();
  return out.str();
}
}  // namespace

DatabaseHandler::DatabaseHandler(std::string path, std::unique_ptr<IFileSender> sender)
    : path_(std::move(path)), sender_(std::move(sender)) {
  pending_.reserve(PENDING_RESERVE);
}

void DatabaseHandler::setValue(const std::string& name, int value) {
  const auto now = std::chrono::system_clock::now().time_since_epoch();
  const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
  std::lock_guard<std::mutex> lock(pendingMutex_);
  pending_.push_back({name, value, ms});
}

std::size_t DatabaseHandler::pendingCount() const {
  std::lock_guard<std::mutex> lock(pendingMutex_);
  return pending_.size();
}

std::future<void> DatabaseHandler::handOff() {
  std::vector<Update> batch;
  {
    std::lock_guard<std::mutex> lock(pendingMutex_);
    batch = std::move(pending_);
    pending_ = std::vector<Update>();  // moved-from state is unspecified: start clean
    pending_.reserve(PENDING_RESERVE);
  }
  if (batch.empty()) return {};

  return std::async(std::launch::async, [this, batch = std::move(batch)]() {
    write(batch);
    const auto file = takeDatabase();
    if (file && sender_->send(*file)) fs::remove(*file);
  });
}

void DatabaseHandler::write(const std::vector<Update>& batch) {
  std::lock_guard<std::mutex> lock(fileMutex_);
  SQLite::Database db(path_, SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE, BUSY_TIMEOUT_MS);
  db.exec("CREATE TABLE IF NOT EXISTS test (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT, value INTEGER, recorded_at_ms INTEGER)");

  SQLite::Transaction transaction(db);
  SQLite::Statement stmt(db, "INSERT INTO test (name, value, recorded_at_ms) VALUES (?, ?, ?)");
  for (const Update& update : batch) {
    stmt.bind(1, update.name);
    stmt.bind(2, update.value);
    stmt.bind(3, update.recordedAtMs);
    stmt.exec();
    stmt.reset();
  }
  transaction.commit();
}  // connection closed here

std::optional<std::string> DatabaseHandler::takeDatabase() {
  std::lock_guard<std::mutex> lock(fileMutex_);
  const fs::path source(path_);
  if (!fs::exists(source)) return std::nullopt;

  const std::string stamp = utcTimestamp();
  fs::path target;
  for (int n = 0;; ++n) {
    target = source.parent_path() / (source.stem().string() + "_" + stamp +
                                     (n ? "_" + std::to_string(n) : "") +
                                     source.extension().string());
    if (!fs::exists(target)) break;
  }
  fs::rename(source, target);
  return target.string();
}
