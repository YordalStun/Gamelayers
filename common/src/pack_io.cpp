#include "gl/pack_io.h"
#include <algorithm>
#include <cstring>
#include <fstream>
#include <set>
#ifdef _WIN32
#include <windows.h>
#endif

namespace gl::packs {
using nlohmann::json;

#ifndef _WIN32  // only for the tests: the app runs on Windows
static std::wstring widen(std::string_view t) { return fs::path(std::u8string(t.begin(), t.end())).wstring(); }
static std::string narrow(std::wstring_view w) {
  std::string o;
  for (wchar_t c : w) {
    if (c < 0x80) o += (char)c;
    else if (c < 0x800) { o += (char)(0xC0 | c >> 6); o += (char)(0x80 | (c & 63)); }
    else { o += (char)(0xE0 | (c >> 12 & 15)); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); }
  }
  return o;
}
#endif

// ---------------------------------------------------------------- places and files

Places places_for_game(const fs::path& exe, Places user) {
  fs::path at = exe.parent_path();
  for (const char* n : {"game", "game1", "game2", "game3"}) {
    if (at.empty() || at == at.root_path()) break;  // never a whole drive
    user[n] = at;
    at = at.parent_path();
  }
  return user;
}

static const std::set<std::string>& place_names() {
  static const std::set<std::string> n = {"game", "game1", "game2", "game3", "documents", "local", "locallow", "roaming"};
  return n;
}

std::string wrong_path(const std::string& p, bool wildcards) {
  const size_t e = p.find('}');
  if (p.empty() || p[0] != '{' || e == std::string::npos || !place_names().contains(p.substr(1, e - 1))) return "a file starts with a place, like {game} or {local}";
  if (e + 2 >= p.size() || p[e + 1] != '/') return "there's no file after the place";
  if (p.find('\\') != std::string::npos || p.find(':') != std::string::npos || p.find("//") != std::string::npos) return "folders are written with one /";
  if (("/" + p + "/").find("/../") != std::string::npos) return "no .. in a file's path";
  if (!wildcards && p.find_first_of("*?") != std::string::npos) return "no * or ? in a file that's changed";
  return {};
}

std::optional<fs::path> place_file(const std::string& p, const Places& places) {
  if (!wrong_path(p, false).empty()) return std::nullopt;
  const size_t e = p.find('}');
  const auto it = places.find(p.substr(1, e - 1));
  if (it == places.end() || it->second.empty()) return std::nullopt;
  return it->second / fs::path(widen(p.substr(e + 2)));
}

static bool fits(const std::wstring& pat, const std::wstring& name) {  // * and ?, any case
  auto low = [](wchar_t c) { return c >= L'A' && c <= L'Z' ? (wchar_t)(c + 32) : c; };
  size_t p = 0, n = 0, star = std::wstring::npos, back = 0;
  while (n < name.size()) {
    if (p < pat.size() && pat[p] == L'*') { star = p++; back = n; }
    else if (p < pat.size() && (pat[p] == L'?' || low(pat[p]) == low(name[n]))) { ++p; ++n; }
    else if (star != std::wstring::npos) { p = star + 1; n = ++back; }
    else return false;
  }
  while (p < pat.size() && pat[p] == L'*') ++p;
  return p == pat.size();
}

std::vector<std::pair<fs::path, fs::file_time_type>> matching_files(const std::vector<std::string>& patterns, const Places& places) {
  std::vector<std::pair<fs::path, fs::file_time_type>> all;
  for (auto& p : patterns) {
    if (!wrong_path(p, true).empty()) continue;
    const size_t e = p.find('}');
    const auto it = places.find(p.substr(1, e - 1));
    if (it == places.end() || it->second.empty()) continue;
    std::vector<fs::path> at = {it->second};
    std::error_code ec;
    for (size_t i = e + 2; i <= p.size();) {
      const size_t s = std::min(p.find('/', i), p.size());
      const std::wstring part = widen(p.substr(i, s - i));
      const bool last = s == p.size();
      std::vector<fs::path> next;
      for (auto& d : at) {
        if (part.find_first_of(L"*?") == std::wstring::npos) {
          if (last ? fs::is_regular_file(d / part, ec) : fs::is_directory(d / part, ec)) next.push_back(d / part);
          continue;
        }
        int seen = 0;
        for (fs::directory_iterator f(d, fs::directory_options::skip_permission_denied, ec), end; !ec && f != end && ++seen < 20'000; f.increment(ec)) {
          std::error_code e2;
          if (fits(part, f->path().filename().wstring()) && (last ? f->is_regular_file(e2) : f->is_directory(e2))) next.push_back(f->path());
        }
      }
      at = std::move(next);
      i = s + 1;
    }
    for (auto& f : at) {
      const auto t = fs::last_write_time(f, ec);
      if (!ec) all.push_back({f, t});
    }
  }
  return all;
}

std::optional<fs::path> newest_file(const std::vector<std::string>& patterns, const Places& places) {
  const auto all = matching_files(patterns, places);
  const auto it = std::max_element(all.begin(), all.end(), [](auto& a, auto& b) { return a.second != b.second ? a.second < b.second : a.first < b.first; });
  return it == all.end() ? std::nullopt : std::optional(it->first);
}

// ---------------------------------------------------------------- a log that's being written

namespace {
// Reads from `at` to the end, at most `most`. size: how big the file is now.
bool read_from(const fs::path& f, uint64_t at, size_t most, std::string* out, uint64_t* size) {
#ifdef _WIN32
  HANDLE h = CreateFileW(f.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  LARGE_INTEGER n{}, to{};
  bool ok = GetFileSizeEx(h, &n);
  *size = (uint64_t)n.QuadPart;
  if (ok && at < *size) {
    to.QuadPart = (LONGLONG)at;
    ok = SetFilePointerEx(h, to, nullptr, FILE_BEGIN);
    out->resize((size_t)std::min<uint64_t>(most, *size - at));
    DWORD got = 0;
    ok = ok && ReadFile(h, out->data(), (DWORD)out->size(), &got, nullptr);
    out->resize(ok ? got : 0);
  }
  CloseHandle(h);
  return ok;
#else
  std::ifstream in(f, std::ios::binary | std::ios::ate);
  if (!in) return false;
  *size = (uint64_t)in.tellg();
  if (at < *size) {
    out->resize((size_t)std::min<uint64_t>(most, *size - at));
    in.seekg((std::streamoff)at);
    in.read(out->data(), (std::streamsize)out->size());
    out->resize((size_t)in.gcount());
  }
  return true;
#endif
}
}  // namespace

void LogTail::take(const std::string& bytes, bool old, const std::function<void(std::string_view, bool)>& on_line) {
  rest_ += bytes;
  size_t a = 0;
  auto say = [&](std::string_view s) {
    while (!s.empty() && s.back() == '\r') s.remove_suffix(1);
    if (!s.empty()) on_line(s, old);
  };
  if (!wide_) {
    for (size_t e; (e = rest_.find('\n', a)) != std::string::npos; a = e + 1) say(std::string_view(rest_).substr(a, e - a));
  } else {
    for (size_t i = 0; i + 1 < rest_.size(); i += 2) {
      if (rest_[i] != '\n' || rest_[i + 1]) continue;
      std::wstring w;
      for (size_t k = a; k + 1 < i + 1; k += 2) w += (wchar_t)((uint8_t)rest_[k] | (uint8_t)rest_[k + 1] << 8);
      say(narrow(w));
      a = i + 2;
    }
  }
  rest_.erase(0, a);
  if (rest_.size() > 8'000'000) rest_.clear();  // not a log
}

void LogTail::poll(const std::function<void(std::string_view, bool)>& on_line) {
  constexpr uint64_t kOld = 4'000'000;
  if (file_.empty() || steady_ms() - looked_ms_ > 5'000) {
    looked_ms_ = steady_ms();
    const auto f = newest_file(patterns_, places_);
    if (f && *f != file_) {
      const bool first = !started_;
      file_ = *f;
      at_ = 0;
      rest_.clear();
      wide_ = false;
      std::string b;
      uint64_t size = 0;
      if (!read_from(file_, 0, 2, &b, &size)) { file_.clear(); return; }
      if (b.size() == 2 && (uint8_t)b[0] == 0xFF && (uint8_t)b[1] == 0xFE) { wide_ = true; at_ = 2; }
      if (first && size > at_) {
        const uint64_t cut = size - at_ > kOld ? (size - kOld) & ~1ull : at_;
        const bool middle = cut > at_;
        at_ = cut;
        std::string text;
        if (read_from(file_, at_, (size_t)(size - at_), &text, &size)) {
          at_ += text.size();
          bool skip = middle;  // the first line is only a piece
          take(text, true, [&](std::string_view s, bool o) { if (!std::exchange(skip, false)) on_line(s, o); });
        }
      }
    }
    started_ = true;
  }
  if (file_.empty()) return;
  for (int i = 0; i < 16; ++i) {
    std::string b;
    uint64_t size = 0;
    if (!read_from(file_, at_, 1 << 20, &b, &size)) { file_.clear(); return; }
    if (size < at_) { at_ = 0; rest_.clear(); wide_ = false; continue; }  // it started again
    if (b.empty()) return;
    at_ += b.size();
    take(b, false, on_line);
  }
}

// ---------------------------------------------------------------- streams and layouts

void JsonStream::feed(std::string_view bytes, const std::function<void(std::string_view)>& on_json) {
  buf_.append(bytes);
  size_t from = 0;
  for (; seen_ < buf_.size(); ++seen_) {
    const char c = buf_[seen_];
    if (depth_ == 0) {
      if (c == '{') { depth_ = 1; from = seen_; text_ = escape_ = false; }
      continue;
    }
    if (escape_) escape_ = false;
    else if (text_) { if (c == '\\') escape_ = true; else if (c == '"') text_ = false; }
    else if (c == '"') text_ = true;
    else if (c == '{') ++depth_;
    else if (c == '}' && --depth_ == 0) on_json(std::string_view(buf_).substr(from, seen_ + 1 - from));
  }
  if (depth_ == 0) buf_.clear();
  else buf_.erase(0, from);
  if (buf_.size() > 4'000'000) { buf_.clear(); depth_ = 0; }  // not JSON
  seen_ = buf_.size();
}

std::optional<json> irsdk_json(std::span<const uint8_t> m) {
  auto i32 = [&](size_t at) -> int64_t { int32_t v = 0; if (at + 4 <= m.size()) std::memcpy(&v, m.data() + at, 4); return v; };
  if (m.size() < 112 || !(i32(4) & 1)) return std::nullopt;  // bit 0: connected
  const int64_t vars = i32(24), headers = i32(28), bufs = std::clamp<int64_t>(i32(32), 0, 4), len = i32(36);
  if (vars <= 0 || vars > 4096 || headers < 112 || len <= 0 || (uint64_t)headers + (uint64_t)vars * 144 > m.size()) return std::nullopt;
  int64_t best = -1, tick = INT64_MIN;
  for (int64_t b = 0; b < bufs; ++b) if (i32((size_t)(48 + b * 16)) > tick) { tick = i32((size_t)(48 + b * 16)); best = b; }
  if (best < 0) return std::nullopt;
  const int64_t at = i32((size_t)(48 + best * 16 + 4));
  if (at < 0 || (uint64_t)at + (uint64_t)len > m.size()) return std::nullopt;
  json j = json::object();
  for (int64_t v = 0; v < vars; ++v) {
    const size_t h = (size_t)(headers + v * 144);
    const int64_t type = i32(h), off = i32(h + 4);
    const char* n = reinterpret_cast<const char*>(m.data()) + h + 16;
    const std::string name(n, strnlen(n, 32));
    const uint8_t* p = m.data() + at + off;
    const int64_t size = type <= 1 ? 1 : type == 5 ? 8 : 4;
    if (name.empty() || off < 0 || off + size > len) continue;
    switch (type) {
      case 1: j[name] = *p != 0; break;
      case 2: { int32_t x; std::memcpy(&x, p, 4); j[name] = x; break; }
      case 3: { uint32_t x; std::memcpy(&x, p, 4); j[name] = x; break; }
      case 4: { float x; std::memcpy(&x, p, 4); if (x == x) j[name] = x; break; }
      case 5: { double x; std::memcpy(&x, p, 8); if (x == x) j[name] = x; break; }
      default: break;
    }
  }
  if (i32((size_t)(48 + best * 16)) != tick) return std::nullopt;  // it was writing here just now
  return j;
}

// ---------------------------------------------------------------- switching things on

std::string ini_set(std::string text, const std::string& section, const std::map<std::string, std::string>& set) {
  const std::string nl = text.find("\r\n") != std::string::npos ? "\r\n" : "\n";
  std::map<std::string, std::string> left = set;
  std::string out;
  bool in = false, there = false;
  size_t end = std::string::npos;  // where the section stops: new keys go there
  for (size_t i = 0; i < text.size();) {
    size_t e = text.find('\n', i);
    e = e == std::string::npos ? text.size() : e + 1;
    const std::string line = text.substr(i, e - i), t = trim(line);
    if (t.size() > 2 && t.front() == '[' && t.back() == ']') {
      in = !there && to_lower(t.substr(1, t.size() - 2)) == to_lower(section);
      there = there || in;
    } else if (in && !t.empty() && t[0] != ';' && t[0] != '#') {
      const size_t eq = t.find('=');
      if (eq != std::string::npos) {
        const auto it = std::find_if(left.begin(), left.end(), [&](auto& kv) { return to_lower(kv.first) == to_lower(trim(t.substr(0, eq))); });
        if (it != left.end()) {
          out += trim(t.substr(0, eq)) + "=" + it->second + (line.back() == '\n' ? nl : "");
          left.erase(it);
          end = out.size();
          i = e;
          continue;
        }
      }
    }
    out += line;
    if (in && !t.empty()) end = out.size();
    i = e;
  }
  if (left.empty()) return out;
  std::string add;
  for (auto& [k, v] : left) add += k + "=" + v + nl;
  if (!there) {
    if (!out.empty() && out.back() != '\n') out += nl;
    return out + (out.empty() ? "" : nl) + "[" + section + "]" + nl + add;
  }
  if (end > 0 && out[end - 1] != '\n') add = nl + add;
  return out.insert(end, add);
}

std::optional<std::string> xml_set(std::string text, const std::vector<std::string>& tags, const std::map<std::string, std::string>& set) {
  for (auto& tag : tags) {
    for (size_t i = 0; (i = text.find('<', i)) != std::string::npos; ++i) {
      if (text.compare(i, 4, "<!--") == 0) {
        i = text.find("-->", i);
        if (i == std::string::npos) break;
        continue;
      }
      if (text.compare(i + 1, tag.size(), tag) != 0) continue;
      const size_t after = i + 1 + tag.size();
      if (after >= text.size() || !std::strchr(" \t\r\n/>", text[after])) continue;
      size_t e = text.find('>', after);
      if (e == std::string::npos) return std::nullopt;
      std::string body = text.substr(after, e - after);
      for (auto& [k, v] : set) {
        bool done = false;
        for (size_t a = 0; !done && (a = body.find(k, a)) != std::string::npos; a += k.size()) {
          if (a == 0 || !std::strchr(" \t\r\n", body[a - 1])) continue;
          size_t q = a + k.size();
          while (q < body.size() && std::strchr(" \t\r\n=", body[q])) ++q;
          if (q >= body.size() || (body[q] != '"' && body[q] != '\'')) continue;
          const size_t z = body.find(body[q], q + 1);
          if (z == std::string::npos) return std::nullopt;
          body.replace(q + 1, z - q - 1, v);
          done = true;
        }
        if (!done) {
          size_t at = body.size();
          if (at && body[at - 1] == '/') --at;
          while (at && std::strchr(" \t\r\n", body[at - 1])) --at;
          body.insert(at, " " + k + "=\"" + v + "\"");
        }
      }
      return text.replace(after, e - after, body);
    }
  }
  return std::nullopt;
}

static std::map<std::string, std::string> texts(const json& j) {
  std::map<std::string, std::string> m;
  for (auto& [k, v] : j.items()) m[k] = v.get<std::string>();
  return m;
}

// The add-ons there are: their file next to the app, and the folder in the game. A pack can only say which.
struct AddOn { const char *name, *file, *folder; };
static const AddOn* add_on(const json& s) {
  static constexpr AddOn all[] = {{"truck", "LobbyTapesTruck.dll", "plugins"}};
  if (!s.contains("name") || !s["name"].is_string()) return nullptr;
  for (auto& a : all) if (s["name"] == a.name) return &a;
  return nullptr;
}

std::string wrong_setup(const json& s) {
  if (!s.is_object()) return "a setup is an object";
  auto text = [&](const char* k) { return s.contains(k) && s[k].is_string() ? s[k].get<std::string>() : std::string(); };
  const auto kind = text("kind"), file = text("file");
  if (kind == "add_on") return add_on(s) ? "" : "there's no such add-on";
  if (const auto w = wrong_path(file, false); !w.empty()) return w;
  static const std::set<std::string> ends = {".ini", ".cfg", ".config", ".xml", ".json", ".txt"};
  if (!ends.contains(to_lower(file.substr(std::min(file.rfind('.'), file.size()))))) return "only settings files can be changed (.ini .cfg .config .xml .json .txt)";
  if (kind == "file") return text("text").empty() || text("text").size() > 20'000 ? "the file has no text" : "";
  if (kind != "ini" && kind != "xml") return "there's no \"" + kind + "\" to set up";
  if (!s.contains("set") || !s["set"].is_object() || s["set"].empty()) return "\"set\" is empty";
  for (auto& [k, v] : s["set"].items()) {
    if (!v.is_string() || k.empty()) return "\"set\" is a list of texts";
    if ((k + v.get<std::string>()).find_first_of("\r\n<>\"&[]") != std::string::npos) return "a wrong letter in \"set\"";
  }
  if (kind == "ini") return text("section").empty() ? "which section?" : "";
  if (!s.contains("tag") || !s["tag"].is_array() || s["tag"].empty()) return "which tag?";
  for (auto& t : s["tag"]) if (!t.is_string()) return "which tag?";
  return {};
}

// What the file should be. Nothing: it isn't that kind of file.
static std::optional<std::string> changed(const json& s, const std::string& now, const std::string& token) {
  const auto kind = s["kind"].get<std::string>();
  if (kind == "file") {
    std::string t = s["text"].get<std::string>();
    for (size_t a; (a = t.find("{token}")) != std::string::npos;) t.replace(a, 7, token);
    return t;
  }
  if (now.size() > 1 && ((uint8_t)now[0] == 0xFF || (uint8_t)now[0] == 0xFE)) return std::nullopt;  // UTF-16
  if (kind == "ini") return ini_set(now, s["section"].get<std::string>(), texts(s["set"]));
  return xml_set(now, s["tag"].get<std::vector<std::string>>(), texts(s["set"]));
}
static fs::path kept(const fs::path& f) { return fs::path(f.wstring() + L".before-lobby-tapes"); }

SetupResult apply_setup(const json& s, const Places& places, const std::string& token) {
  SetupResult r;
  if (r.error = wrong_setup(s); !r.error.empty()) return r;
  std::error_code ec;
  if (const auto* a = s["kind"] == "add_on" ? add_on(s) : nullptr) {
    const auto app = places.find("app"), game = places.find("game");
    if (game == places.end() || app == places.end()) { r.what = SetupResult::NotThere; return r; }
    const auto ours = read_file(app->second / a->file);
    const fs::path to = game->second / a->folder / a->file;
    r.file = narrow(to.wstring());
    if (!ours) { r.error = "the add-on isn't with the app"; return r; }
    if (read_file(to) == ours) { r.what = SetupResult::Already; return r; }
    fs::create_directory(game->second / a->folder, ec);
    if (atomic_write(to, *ours, &r.error)) r.what = SetupResult::Done;  // not while the game has it open: the next time
    return r;
  }
  const auto f = place_file(s["file"].get<std::string>(), places);
  if (!f) { r.what = SetupResult::NotThere; return r; }
  r.file = narrow(f->wstring());
  const auto now = read_file(*f);
  const auto kind = s["kind"].get<std::string>();
  // Our own file, or a new .ini, only where the game already has that folder (gamestate_integration is ours to make).
  if (!now && (s.value("if_there", false) || kind == "xml")) { r.what = SetupResult::NotThere; return r; }
  if (!now && !fs::is_directory(f->parent_path(), ec)) {
    if (kind != "file" || !fs::is_directory(f->parent_path().parent_path(), ec) || !fs::create_directory(f->parent_path(), ec)) { r.what = SetupResult::NotThere; return r; }
  }
  const auto want = changed(s, now.value_or(""), token);
  if (!want) { r.error = "it isn't the kind of file we know"; return r; }
  if (now && *now == *want) { r.what = SetupResult::Already; return r; }
  if (now && kind != "file" && !fs::exists(kept(*f), ec) && !atomic_write(kept(*f), *now, &r.error)) return r;
  if (!atomic_write(*f, *want, &r.error)) return r;
  r.what = SetupResult::Done;
  return r;
}

void undo_setup(const json& s, const Places& places, const std::string& token) {
  if (!wrong_setup(s).empty()) return;
  if (const auto* a = s["kind"] == "add_on" ? add_on(s) : nullptr) {
    std::error_code ec;
    if (const auto game = places.find("game"); game != places.end()) fs::remove(game->second / a->folder / a->file, ec);
    return;
  }
  const auto f = place_file(s["file"].get<std::string>(), places);
  const auto now = f ? read_file(*f) : std::nullopt;
  if (!now) return;
  std::error_code ec;
  if (s["kind"] == "file") {
    if (now->find("Lobby Tapes") != std::string::npos) fs::remove(*f, ec);
    return;
  }
  const auto before = read_file(kept(*f));
  if (!before) return;
  if (changed(s, *before, token) == now && !atomic_write(*f, *before)) return;
  fs::remove(kept(*f), ec);
}

}  // namespace gl::packs
