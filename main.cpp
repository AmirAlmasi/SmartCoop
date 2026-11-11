#include <SQLiteCpp/SQLiteCpp.h>
#include <lgpio.h>

#include <chrono>
#include <iostream>
#include <thread>

constexpr int LED_PIN = 17;  // BCM17, physical pin 11

int main() {
  SQLite::Database db("database.db", SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
  db.exec("CREATE TABLE IF NOT EXISTS test (name TEXT PRIMARY KEY, value INTEGER)");
  db.exec("INSERT OR REPLACE INTO test (name, value) VALUES ('age', 20)");

  SQLite::Statement q(db, "SELECT name, value FROM test");
  int chip = lgGpiochipOpen(0);
  if (chip < 0) {
    std::cerr << "Cannot open gpiochip0: " << lguErrorText(chip) << std::endl;
    return 1;
  }
  int rc = lgGpioClaimOutput(chip, 0, LED_PIN, 0);
  if (rc < 0) {
    std::cerr << "Cannot claim GPIO" << LED_PIN << ": " << lguErrorText(rc) << std::endl;
    return 1;
  }

  bool on = false;
  while (true) {
    on = !on;
    lgGpioWrite(chip, LED_PIN, on ? 1 : 0);
    std::cout << "LED " << (on ? "ON" : "OFF") << std::endl;
    std::this_thread::sleep_for(std::chrono::seconds(1));
  }
}

