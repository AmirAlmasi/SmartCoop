#include <SQLiteCpp/SQLiteCpp.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <regex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "database_handler.hpp"
#include "mock_file_sender.hpp"

namespace fs = std::filesystem;
using Rows = std::vector<std::pair<std::string, double>>;  // in insertion order
using ::testing::_;
using ::testing::NiceMock;

namespace {

// Reads straight from a file, independent of DatabaseHandler.
Rows readRows(const std::string& file) {
  SQLite::Database db(file);
  SQLite::Statement q(db, "SELECT name, value FROM test ORDER BY id");
  Rows rows;
  while (q.executeStep()) rows.emplace_back(q.getColumn(0).getString(), q.getColumn(1).getDouble());
  return rows;
}

}  // namespace

// The real DatabaseHandler and real SQLite on temp files; only the network sender is a mock.
// By default the sender "uploads" successfully and records what the file contained when it
// was sent (the handler deletes the file right after).
class DatabaseHandlerTest : public ::testing::Test {
 protected:
  void SetUp() override {
    dir_ = fs::path(::testing::TempDir()) /
           (std::string("db_") + ::testing::UnitTest::GetInstance()->current_test_info()->name());
    fs::remove_all(dir_);
    fs::create_directories(dir_);
    path_ = (dir_ / "smartcoop_database.db").string();
  }
  void TearDown() override { fs::remove_all(dir_); }

  std::unique_ptr<DatabaseHandler> makeHandler(const std::string& path) {
    auto sender = std::make_unique<NiceMock<MockFileSender>>();
    sender_ = sender.get();
    ON_CALL(*sender_, send(_)).WillByDefault([this](const std::string& file) {
      record(file);
      return true;
    });
    return std::make_unique<DatabaseHandler>(path, std::move(sender));
  }
  std::unique_ptr<DatabaseHandler> makeHandler() { return makeHandler(path_); }

  void record(const std::string& file) {
    Rows rows = readRows(file);
    std::lock_guard<std::mutex> lock(m_);
    sentFiles_.push_back(file);
    sentContents_.push_back(std::move(rows));
  }
  std::vector<std::string> sentFiles() {
    std::lock_guard<std::mutex> lock(m_);
    return sentFiles_;
  }
  std::vector<Rows> sentContents() {
    std::lock_guard<std::mutex> lock(m_);
    return sentContents_;
  }

  std::size_t filesInDir() const {
    return std::distance(fs::directory_iterator(dir_), fs::directory_iterator{});
  }

  fs::path dir_;
  std::string path_;
  NiceMock<MockFileSender>* sender_ = nullptr;
  std::mutex m_;
  std::vector<std::string> sentFiles_;
  std::vector<Rows> sentContents_;
};

TEST_F(DatabaseHandlerTest, SetValueOnlyBuffersAndDoesNotTouchTheDisk) {
  auto db = makeHandler();
  EXPECT_CALL(*sender_, send(_)).Times(0);
  db->setValue("led", 1);
  db->setValue("led", 0);

  EXPECT_EQ(db->pendingCount(), 2u);
  EXPECT_EQ(filesInDir(), 0u);
}

TEST_F(DatabaseHandlerTest, HandOffWritesTheBatchSendsTheFileAndRemovesItAfterwards) {
  auto db = makeHandler();
  db->setValue("age", 20);
  db->setValue("weight", 70);

  db->handOff().get();

  ASSERT_EQ(sentFiles().size(), 1u);
  EXPECT_EQ(sentContents()[0], (Rows{{"age", 20}, {"weight", 70}}));
  EXPECT_EQ(db->pendingCount(), 0u);
  EXPECT_EQ(filesInDir(), 0u);  // original renamed away, renamed copy removed after the send
}

TEST_F(DatabaseHandlerTest, SentFileIsRenamedWithATimestamp) {
  auto db = makeHandler();
  db->setValue("age", 20);

  db->handOff().get();

  const fs::path sent = sentFiles().at(0);
  EXPECT_EQ(sent.parent_path(), dir_);
  EXPECT_TRUE(std::regex_match(sent.filename().string(),
                               std::regex(R"(smartcoop_database_\d{8}_\d{6}_\d{3}(_\d+)?\.db)")))
      << sent;
}

TEST_F(DatabaseHandlerTest, FileIsKeptWhenTheSendFails) {
  auto db = makeHandler();
  ON_CALL(*sender_, send(_)).WillByDefault([this](const std::string& file) {
    record(file);
    return false;
  });
  db->setValue("age", 20);

  db->handOff().get();

  ASSERT_EQ(filesInDir(), 1u);  // renamed, not deleted: nothing was delivered
  EXPECT_TRUE(fs::exists(sentFiles().at(0)));
  EXPECT_FALSE(fs::exists(path_));
}

TEST_F(DatabaseHandlerTest, FileIsKeptAndTheErrorReachesTheFutureWhenTheSenderThrows) {
  auto db = makeHandler();
  ON_CALL(*sender_, send(_)).WillByDefault([](const std::string&) -> bool {
    throw std::runtime_error("network down");
  });
  db->setValue("age", 20);

  EXPECT_THROW(db->handOff().get(), std::runtime_error);
  EXPECT_EQ(filesInDir(), 1u);
}

TEST_F(DatabaseHandlerTest, EveryBufferedValueIsAppendedInOrderEvenForTheSameName) {
  auto db = makeHandler();
  db->setValue("led", 1);
  db->setValue("led", 0);
  db->setValue("led", 1);

  db->handOff().get();

  EXPECT_EQ(sentContents().at(0), (Rows{{"led", 1}, {"led", 0}, {"led", 1}}));
}

TEST_F(DatabaseHandlerTest, EachValueRecordsWhenItWasBuffered) {
  auto db = makeHandler();
  std::vector<std::int64_t> stamps;
  ON_CALL(*sender_, send(_)).WillByDefault([&](const std::string& file) {
    SQLite::Database database(file);
    SQLite::Statement q(database, "SELECT recorded_at_ms FROM test ORDER BY id");
    while (q.executeStep()) stamps.push_back(q.getColumn(0).getInt64());
    return true;
  });
  const auto nowMs = [] {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
  };

  const auto before = nowMs();
  db->setValue("led", 1);
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  db->setValue("led", 0);
  const auto after = nowMs();
  db->handOff().get();  // written later, but timestamps are from setValue

  ASSERT_EQ(stamps.size(), 2u);
  EXPECT_GE(stamps[0], before);
  EXPECT_GE(stamps[1], stamps[0] + 15);
  EXPECT_LE(stamps[1], after);
}

TEST_F(DatabaseHandlerTest, HandOffWithNothingBufferedDoesNothing) {
  auto db = makeHandler();
  EXPECT_CALL(*sender_, send(_)).Times(0);

  auto result = db->handOff();

  EXPECT_FALSE(result.valid());
  EXPECT_EQ(filesInDir(), 0u);
}

TEST_F(DatabaseHandlerTest, UpdatesAfterAHandOffStartANewDatabase) {
  auto db = makeHandler();

  db->setValue("age", 20);
  db->handOff().get();
  db->setValue("weight", 70);
  db->handOff().get();

  const auto contents = sentContents();
  ASSERT_EQ(contents.size(), 2u);
  EXPECT_EQ(contents[0], (Rows{{"age", 20}}));
  EXPECT_EQ(contents[1], (Rows{{"weight", 70}}));  // no leftovers from the first database
  EXPECT_NE(sentFiles()[0], sentFiles()[1]);
}

TEST_F(DatabaseHandlerTest, HandlerKeepsWorkingWhileAnUploadIsInProgress) {
  auto db = makeHandler();
  std::promise<void> entered, release;
  std::atomic<int> calls{0};
  ON_CALL(*sender_, send(_)).WillByDefault([&](const std::string& file) {
    if (calls++ == 0) {  // first upload is slow
      entered.set_value();
      release.get_future().wait();
    }
    record(file);
    return true;
  });

  db->setValue("a", 1);
  auto first = db->handOff();
  entered.get_future().wait();  // database already renamed, file lock released

  db->setValue("b", 2);
  auto second = db->handOff();
  ASSERT_EQ(second.wait_for(std::chrono::seconds(5)), std::future_status::ready);
  second.get();

  EXPECT_EQ(sentContents().at(0), (Rows{{"b", 2}}));
  EXPECT_EQ(first.wait_for(std::chrono::seconds(0)), std::future_status::timeout);

  release.set_value();
  first.get();
  EXPECT_EQ(sentContents().at(1), (Rows{{"a", 1}}));
}

TEST_F(DatabaseHandlerTest, ValuesBufferedDuringAHandOffGoToTheNextBatch) {
  auto db = makeHandler();
  std::promise<void> entered, release;
  std::atomic<int> calls{0};
  ON_CALL(*sender_, send(_)).WillByDefault([&](const std::string& file) {
    if (calls++ == 0) {
      entered.set_value();
      release.get_future().wait();
    }
    record(file);
    return true;
  });

  db->setValue("a", 1);
  auto first = db->handOff();
  entered.get_future().wait();
  db->setValue("b", 2);
  EXPECT_EQ(db->pendingCount(), 1u);  // not part of the batch that is being uploaded

  db->handOff().get();
  release.set_value();
  first.get();

  const auto contents = sentContents();
  ASSERT_EQ(contents.size(), 2u);
  EXPECT_EQ(contents[0], (Rows{{"b", 2}}));
  EXPECT_EQ(contents[1], (Rows{{"a", 1}}));
}

TEST_F(DatabaseHandlerTest, NoValueIsLostOrDuplicatedUnderConcurrentWritesAndHandOffs) {
  constexpr int WRITERS = 4;
  constexpr int WRITES_EACH = 500;
  auto db = makeHandler();

  std::atomic<int> running{WRITERS};
  std::vector<std::thread> writers;
  for (int w = 0; w < WRITERS; ++w) {
    writers.emplace_back([&, w] {
      for (int i = 0; i < WRITES_EACH; ++i)
        db->setValue("w" + std::to_string(w) + "_" + std::to_string(i), i);
      --running;
    });
  }

  std::vector<std::future<void>> uploads;
  while (running > 0) {
    uploads.push_back(db->handOff());
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  for (auto& t : writers) t.join();
  uploads.push_back(db->handOff());  // whatever is still buffered
  for (auto& u : uploads) {
    if (u.valid()) u.get();
  }

  Rows all;
  for (const Rows& rows : sentContents()) all.insert(all.end(), rows.begin(), rows.end());
  Rows expected;
  for (int w = 0; w < WRITERS; ++w)
    for (int i = 0; i < WRITES_EACH; ++i)
      expected.emplace_back("w" + std::to_string(w) + "_" + std::to_string(i), i);
  std::sort(all.begin(), all.end());
  std::sort(expected.begin(), expected.end());
  EXPECT_EQ(all, expected);
  EXPECT_EQ(filesInDir(), 0u);  // everything was sent and removed
}

TEST_F(DatabaseHandlerTest, WriteFailureIsReportedThroughTheFutureAndNothingIsSent) {
  auto db = makeHandler((dir_ / "missing" / "smartcoop_database.db").string());
  EXPECT_CALL(*sender_, send(_)).Times(0);
  db->setValue("age", 20);

  EXPECT_THROW(db->handOff().get(), SQLite::Exception);
}

TEST_F(DatabaseHandlerTest, WriteFailsWhenAnotherProcessKeepsTheDatabaseLocked) {
  auto db = makeHandler();
  EXPECT_CALL(*sender_, send(_)).Times(0);
  SQLite::Database locker(path_, SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
  locker.exec(
      "CREATE TABLE test (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT, value INTEGER, "
      "recorded_at_ms INTEGER)");
  locker.exec("BEGIN EXCLUSIVE");
  db->setValue("age", 20);

  EXPECT_THROW(db->handOff().get(), SQLite::Exception);
}

TEST_F(DatabaseHandlerTest, TwoHandOffsInTheSameMillisecondNeverOverwriteEachOther) {
  auto db = makeHandler();
  ON_CALL(*sender_, send(_)).WillByDefault([this](const std::string& file) {
    record(file);
    return false;  // keep every file
  });
  for (int i = 0; i < 20; ++i) {
    db->setValue("x", i);
    db->handOff().get();
  }

  auto files = sentFiles();
  std::sort(files.begin(), files.end());
  EXPECT_EQ(std::adjacent_find(files.begin(), files.end()), files.end());
  EXPECT_EQ(filesInDir(), 20u);
}
