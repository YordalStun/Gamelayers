#include "db.h"
#include <sqlite3.h>
#include <stdexcept>

namespace gl::db {

Stmt::Stmt(sqlite3* db, const std::string& sql) : db_(db) {
  if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st_, nullptr) != SQLITE_OK)
    throw std::runtime_error(std::string("sql prepare: ") + sqlite3_errmsg(db) + " in: " + sql);
}
Stmt::~Stmt() { sqlite3_finalize(st_); }
Stmt& Stmt::bind(int i, const Value& v) {
  if (std::holds_alternative<std::nullptr_t>(v)) sqlite3_bind_null(st_, i);
  else if (auto p = std::get_if<int64_t>(&v)) sqlite3_bind_int64(st_, i, *p);
  else if (auto d = std::get_if<double>(&v)) sqlite3_bind_double(st_, i, *d);
  else { auto& s = std::get<std::string>(v); sqlite3_bind_text(st_, i, s.data(), static_cast<int>(s.size()), SQLITE_TRANSIENT); }
  return *this;
}
bool Stmt::step() {
  int rc = sqlite3_step(st_);
  if (rc == SQLITE_ROW) return true;
  if (rc == SQLITE_DONE) return false;
  throw std::runtime_error(std::string("sql step: ") + sqlite3_errmsg(db_));
}
int64_t Stmt::i64(int c) const { return sqlite3_column_int64(st_, c); }
double Stmt::f64(int c) const { return sqlite3_column_double(st_, c); }
std::string Stmt::str(int c) const {
  auto p = reinterpret_cast<const char*>(sqlite3_column_text(st_, c));
  return p ? std::string(p, static_cast<size_t>(sqlite3_column_bytes(st_, c))) : std::string{};
}
bool Stmt::is_null(int c) const { return sqlite3_column_type(st_, c) == SQLITE_NULL; }

Db::Db(const std::string& path) {
  if (sqlite3_open(path.c_str(), &db_) != SQLITE_OK) throw std::runtime_error("cannot open database " + path);
  sqlite3_busy_timeout(db_, 5000);
  exec("PRAGMA journal_mode=WAL; PRAGMA foreign_keys=ON; PRAGMA synchronous=NORMAL;");
}
Db::~Db() { sqlite3_close(db_); }
void Db::exec(const std::string& sql) {
  std::lock_guard lk(mu_);
  char* err = nullptr;
  if (sqlite3_exec(db_, sql.c_str(), nullptr, nullptr, &err) != SQLITE_OK) {
    std::string e = err ? err : "unknown";
    sqlite3_free(err);
    throw std::runtime_error("sql exec: " + e);
  }
}
int64_t Db::run(const std::string& sql, const std::vector<Value>& args) {
  std::lock_guard lk(mu_);
  Stmt s(db_, sql);
  for (size_t i = 0; i < args.size(); ++i) s.bind(static_cast<int>(i + 1), args[i]);
  while (s.step()) {}
  return sqlite3_changes(db_);
}
int64_t Db::last_id() const { return sqlite3_last_insert_rowid(db_); }
std::optional<std::string> Db::get_setting(const std::string& key) {
  std::lock_guard lk(mu_);
  Stmt s(db_, "SELECT value FROM settings WHERE key=?");
  s.bind(1, key);
  if (s.step()) return s.str(0);
  return std::nullopt;
}
void Db::set_setting(const std::string& key, const std::string& value) {
  run("INSERT INTO settings(key,value) VALUES(?,?) ON CONFLICT(key) DO UPDATE SET value=excluded.value", {key, value});
}

// The tables as they were before there were Admin pages in the app.
void migrate_v1(Db& db) {
  db.exec(R"SQL(
CREATE TABLE IF NOT EXISTS settings (key TEXT PRIMARY KEY, value TEXT NOT NULL);
CREATE TABLE IF NOT EXISTS groups (
  id INTEGER PRIMARY KEY, name TEXT UNIQUE NOT NULL, invite_code TEXT UNIQUE NOT NULL,
  owner_id INTEGER, created_ms INTEGER NOT NULL);
CREATE TABLE IF NOT EXISTS users (
  id INTEGER PRIMARY KEY, username TEXT UNIQUE NOT NULL COLLATE NOCASE, pass_hash TEXT NOT NULL,
  role TEXT NOT NULL DEFAULT 'member', group_id INTEGER REFERENCES groups(id),
  weekly_cap_bytes INTEGER NOT NULL DEFAULT 9663676416, must_change_password INTEGER NOT NULL DEFAULT 1,
  created_ms INTEGER NOT NULL);
CREATE TABLE IF NOT EXISTS devices (
  id INTEGER PRIMARY KEY, user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
  fingerprint TEXT UNIQUE NOT NULL, machine_id TEXT, revoked INTEGER NOT NULL DEFAULT 0,
  expires_ms INTEGER NOT NULL, created_ms INTEGER NOT NULL);
CREATE TABLE IF NOT EXISTS tokens (
  token TEXT PRIMARY KEY, user_id INTEGER NOT NULL, kind TEXT NOT NULL, fingerprint TEXT NOT NULL,
  expires_ms INTEGER NOT NULL);
CREATE TABLE IF NOT EXISTS presence (
  user_id INTEGER PRIMARY KEY REFERENCES users(id) ON DELETE CASCADE, game_id TEXT, match_key TEXT,
  state TEXT NOT NULL DEFAULT 'idle', client_build INTEGER, updated_ms INTEGER NOT NULL);
CREATE TABLE IF NOT EXISTS uploads (
  id TEXT PRIMARY KEY, user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
  group_id INTEGER, session_id TEXT NOT NULL, game_id TEXT, match_key TEXT, kind TEXT NOT NULL,
  request_id INTEGER, start_utc TEXT, duration_ms INTEGER NOT NULL DEFAULT 0,
  range_start_ms INTEGER NOT NULL DEFAULT 0, range_end_ms INTEGER NOT NULL DEFAULT 0,
  tracks TEXT NOT NULL DEFAULT '[]', bytes_expected INTEGER NOT NULL, bytes_received INTEGER NOT NULL DEFAULT 0,
  status TEXT NOT NULL DEFAULT 'uploading', created_ms INTEGER NOT NULL);
CREATE INDEX IF NOT EXISTS uploads_match ON uploads(group_id, match_key);
CREATE TABLE IF NOT EXISTS requests (
  id INTEGER PRIMARY KEY, group_id INTEGER NOT NULL, requester_id INTEGER NOT NULL, owner_id INTEGER NOT NULL,
  session_id TEXT NOT NULL, match_key TEXT, range_start_ms INTEGER NOT NULL, range_end_ms INTEGER NOT NULL,
  est_bytes INTEGER NOT NULL DEFAULT 0, status TEXT NOT NULL DEFAULT 'pending', upload_id TEXT,
  created_ms INTEGER NOT NULL);
CREATE TABLE IF NOT EXISTS lockouts (source TEXT PRIMARY KEY, failures INTEGER NOT NULL, until_ms INTEGER NOT NULL);
CREATE TABLE IF NOT EXISTS audit (id INTEGER PRIMARY KEY, ts_ms INTEGER NOT NULL, who TEXT, what TEXT NOT NULL);
)SQL");
  if (!db.get_setting("schema")) db.set_setting("schema", "1");
}

void migrate(Db& db) {
  migrate_v1(db);
  if (db.get_setting("schema") == "1") {
    // 2: names people choose, the owner's account runs the server (no separate
    // admin certificate), one-time codes, clip requests with notes, encoding.
    db.exec(R"SQL(
BEGIN;
ALTER TABLE users ADD COLUMN display_name TEXT NOT NULL DEFAULT '';
ALTER TABLE users ADD COLUMN is_admin INTEGER NOT NULL DEFAULT 0;
UPDATE users SET display_name=username;
UPDATE users SET is_admin=1 WHERE id=(SELECT u.id FROM users u WHERE u.role='owner' ORDER BY u.group_id, u.id LIMIT 1);
ALTER TABLE presence ADD COLUMN since_ms INTEGER NOT NULL DEFAULT 0;
ALTER TABLE presence ADD COLUMN game_name TEXT NOT NULL DEFAULT '';
ALTER TABLE uploads ADD COLUMN title TEXT NOT NULL DEFAULT '';
ALTER TABLE uploads ADD COLUMN game_name TEXT NOT NULL DEFAULT '';
ALTER TABLE uploads ADD COLUMN orig_bytes INTEGER NOT NULL DEFAULT 0;
ALTER TABLE uploads ADD COLUMN encode_state TEXT NOT NULL DEFAULT '';
ALTER TABLE uploads ADD COLUMN encode_note TEXT NOT NULL DEFAULT '';
ALTER TABLE uploads ADD COLUMN encoded_ms INTEGER NOT NULL DEFAULT 0;
ALTER TABLE requests ADD COLUMN kind TEXT NOT NULL DEFAULT 'range';
ALTER TABLE requests ADD COLUMN note TEXT NOT NULL DEFAULT '';
ALTER TABLE requests ADD COLUMN owner_ok INTEGER NOT NULL DEFAULT 0;
ALTER TABLE requests ADD COLUMN game_id TEXT NOT NULL DEFAULT '';
ALTER TABLE requests ADD COLUMN game_name TEXT NOT NULL DEFAULT '';
ALTER TABLE requests ADD COLUMN start_utc TEXT NOT NULL DEFAULT '';
ALTER TABLE requests ADD COLUMN updated_ms INTEGER NOT NULL DEFAULT 0;
CREATE TABLE codes (code_hash TEXT PRIMARY KEY, kind TEXT NOT NULL, user_id INTEGER,
  expires_ms INTEGER NOT NULL, created_ms INTEGER NOT NULL);
CREATE TABLE traffic (month TEXT PRIMARY KEY, in_bytes INTEGER NOT NULL DEFAULT 0, out_bytes INTEGER NOT NULL DEFAULT 0);
DELETE FROM tokens WHERE kind='admin';
DELETE FROM settings WHERE key LIKE 'admin_%';
UPDATE settings SET value='2' WHERE key='schema';
COMMIT;
)SQL");
  }
  if (db.get_setting("schema") == "2") {
    // 3: LAN Mode (videos without limits, PCs found on the network), and who played which match,
    // with their score and moments, also for someone whose video isn't here.
    db.exec(R"SQL(
BEGIN;
ALTER TABLE uploads ADD COLUMN lan INTEGER NOT NULL DEFAULT 0;
ALTER TABLE uploads ADD COLUMN from_name TEXT NOT NULL DEFAULT '';
ALTER TABLE presence ADD COLUMN lan INTEGER NOT NULL DEFAULT 0;
ALTER TABLE presence ADD COLUMN lan_waiting INTEGER NOT NULL DEFAULT 0;
ALTER TABLE presence ADD COLUMN lan_waiting_bytes INTEGER NOT NULL DEFAULT 0;
CREATE TABLE played (
  id INTEGER PRIMARY KEY, user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE, group_id INTEGER,
  session_id TEXT NOT NULL, game_id TEXT NOT NULL DEFAULT '', game_name TEXT NOT NULL DEFAULT '', match_key TEXT NOT NULL DEFAULT '',
  start_ms INTEGER NOT NULL DEFAULT 0, duration_ms INTEGER NOT NULL DEFAULT 0, score TEXT NOT NULL DEFAULT '{}',
  moments TEXT NOT NULL DEFAULT '[]', zero_ms TEXT NOT NULL DEFAULT '', created_ms INTEGER NOT NULL, UNIQUE(user_id, session_id));
CREATE INDEX played_group ON played(group_id, start_ms);
UPDATE settings SET value='3' WHERE key='schema';
COMMIT;
)SQL");
  }
}

}  // namespace gl::db
