#pragma once
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <variant>
#include <vector>

struct sqlite3;
struct sqlite3_stmt;

namespace gl::db {

using Value = std::variant<std::nullptr_t, int64_t, double, std::string>;

class Stmt {
 public:
  Stmt(sqlite3* db, const std::string& sql);
  ~Stmt();
  Stmt(const Stmt&) = delete;
  Stmt& operator=(const Stmt&) = delete;
  Stmt& bind(int i, const Value& v);
  bool step();  // true while a row is available
  int64_t i64(int col) const;
  double f64(int col) const;
  std::string str(int col) const;
  bool is_null(int col) const;
 private:
  sqlite3* db_;
  sqlite3_stmt* st_ = nullptr;
};

// One SQLite connection guarded by a mutex. The server is small; one writer is plenty.
class Db {
 public:
  explicit Db(const std::string& path);
  ~Db();
  void exec(const std::string& sql);
  // Run a statement with parameters; returns rows changed.
  int64_t run(const std::string& sql, const std::vector<Value>& args = {});
  int64_t last_id() const;
  std::optional<std::string> get_setting(const std::string& key);
  void set_setting(const std::string& key, const std::string& value);
  sqlite3* raw() { return db_; }
  std::recursive_mutex& mutex() { return mu_; }
 private:
  sqlite3* db_ = nullptr;
  std::recursive_mutex mu_;
};

void migrate(Db& db);     // brings any database up to date
void migrate_v1(Db& db);  // the first version of the tables

}  // namespace gl::db
