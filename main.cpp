#include <SQLiteCpp/SQLiteCpp.h>
#include <iostream>

int main() {
  SQLite::Database db("database.db", SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
  db.exec("CREATE TABLE IF NOT EXISTS test (name TEXT PRIMARY KEY, value INTEGER)");
  db.exec("INSERT OR REPLACE INTO test (name, value) VALUES ('age', 20)");

  SQLite::Statement q(db, "SELECT name, value FROM test");
  while (q.executeStep())
    std::cout << q.getColumn(0).getString() << " = " << q.getColumn(1).getInt() << std::endl;
  return 0;
}
