// Admin: looking after your crew's server from inside the app. Only its owner
// sees these pages, and the server only answers its owner.
#include <algorithm>
#include <cwctype>
#include <format>
#include "gl/invite.h"
#include "gl/packs.h"
#include "gl/util.h"
#include "ui/crew_view.h"
#include "gl/lan.h"

namespace gl::ui {
using nlohmann::json;

namespace {
double num(const json& j, const char* k) {
  auto it = j.is_object() ? j.find(k) : j.end();
  return it != j.end() && it->is_number() ? it->get<double>() : 0;
}
std::wstring wstr(const json& j, const char* k) { return widen(jstr(j, k)); }
std::wstring game_of(const json& j) {
  if (auto g = jstr(j, "game"); !g.empty()) return widen(g);
  const auto id = jstr(j, "game_id");
  if (auto* p = packs::find(id)) return widen(p->name);
  return id.empty() ? L"a game" : widen(id);
}
std::wstring up_for(int64_t s) {
  if (s < 3600) return std::format(L"{} min", s / 60);
  if (s < 86400) return std::format(L"{} h {} min", s / 3600, s % 3600 / 60);
  return std::format(L"{} days {} h", s / 86400, s % 86400 / 3600);
}
std::wstring in_sentence(std::wstring day) {  // "Today, 18:02" in the middle of a sentence
  if (day.starts_with(L"Today") || day.starts_with(L"Yesterday")) day[0] = (wchar_t)std::towlower(day[0]);
  return day;
}
std::wstring gb_text(double gb) { return std::format(L"{:g} GB", gb); }
double step(double now, int dir, double by, double lo, double hi) { return std::clamp(std::round(now / by + dir) * by, lo, hi); }
std::string enc(const std::string& s) { return s; }  // user names are letters, numbers, dots and dashes only
}  // namespace

// ---------------------------------------------------------------- asking the server

const json* CrewView::admin(const std::string& path) {
  auto it = admin_.find(path);
  return it == admin_.end() || !it->second.is_object() ? nullptr : &it->second;
}

void CrewView::load(const std::string& path) {
  if (!hub_->data().is_admin || loading_[path]) return;
  loading_[path] = true;
  hub_->call("GET", path, nullptr, [this, path](const CrewHub::Answer& a) {
    loading_[path] = false;
    admin_error_ = a.ok ? "" : a.error;
    if (a.ok && !(path == "/admin/settings" && !unsent_.empty())) admin_[path] = a.body;  // not over a change on its way
    redraw();
  });
}

void CrewView::load_page() {
  last_load_ = steady_ms();
  switch (page_) {
    case Page::Overview: load("/admin/overview"); break;
    case Page::People: load("/admin/users"); break;
    case Page::Lan: load("/admin/lan"); break;
    case Page::Storage: load("/admin/storage"); load("/admin/settings"); break;
    case Page::Encoding: load("/admin/encoding"); load("/admin/settings"); break;
    case Page::Address: load("/admin/settings"); break;
    case Page::Log: load("/admin/log"); break;
    default: break;
  }
}

void CrewView::tell(const std::string& path, json body, const std::wstring& said, std::function<void(const json&)> then) {
  hub_->call("POST", path, std::move(body), [this, said, then = std::move(then)](const CrewHub::Answer& a) {
    if (!a.ok) toast(L"That didn\u2019t work: " + widen(a.error));
    else {
      if (!said.empty()) toast(said);
      if (then) then(a.body);
    }
    load_page();
    hub_->refresh();
  });
}

// ---------------------------------------------------------------- Overview

void CrewView::paint_overview() {
  const json* p = admin("/admin/overview");
  title(L"Overview", p ? L"Your server is running \u00b7 " + wstr(*p, "address") + L" \u00b7 up " + up_for(jint(*p, "uptime_s")) : L"Asking the server\u2026");
  if (!p) { if (!admin_error_.empty()) empty_note(widen(admin_error_)); return; }
  const json& j = *p;
  for (auto& a : jlist(j, "alerts")) {
    const std::wstring t = wstr(a, "text");
    const float h = cv_.para_height(t, w_ - 44, 13.5f) + 24;
    const bool red = jstr(a, "level") == "red";
    D2D1_RECT_F r = card(x_, y_, w_, h, red ? kRed : kGold);
    cv_.para(t, {r.left + 20, r.top + 12, r.right - 20, r.bottom}, 13.5f, kText);
    y_ += h + 10;
  }

  // Four numbers that matter.
  const json media = jobj(j, "media"), m = jobj(j, "machine"), tr = jobj(j, "traffic"), en = jobj(j, "encoding");
  const float gap = 14, cw = (w_ - 3 * gap) / 4;
  auto tile = [&](int i, const std::wstring& label, const std::wstring& big, const std::wstring& small) {
    const float x = x_ + (float)i * (cw + gap);
    D2D1_RECT_F r = card(x, y_, cw, 92);
    cv_.text(label, {r.left + 16, r.top + 10, r.right - 8, r.top + 30}, 12.5f, kMuted);
    cv_.text(big, {r.left + 16, r.top + 28, r.right - 8, r.top + 60}, 22, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    cv_.text(small, {r.left + 16, r.top + 62, r.right - 8, r.top + 82}, 12.5f, kMuted);
  };
  const int64_t users = jint(j, "users");
  tile(0, L"Online now", std::format(L"{} of {}", jint(j, "online"), users), std::format(L"{} clip request{} open", jint(j, "requests_open"), jint(j, "requests_open") == 1 ? L"" : L"s"));
  tile(1, L"Coming in", speed_words(num(tr, "in_bps")), size_words(jint(tr, "month_in")) + L" this month");
  tile(2, L"Going out", speed_words(num(tr, "out_bps")), size_words(jint(tr, "month_out")) + L" this month");
  tile(3, L"Made smaller", std::format(L"{} video{}", jint(en, "done"), jint(en, "done") == 1 ? L"" : L"s"), size_words(jint(en, "saved_bytes")) + L" saved");
  y_ += 92;

  section(L"Space");
  auto bar = [&](const std::wstring& l, int64_t used, int64_t total, const std::wstring& extra) {
    const double f = total > 0 ? (double)used / (double)total : 0;
    cv_.text(l, {x_, y_, x_ + w_ - 260, y_ + 22}, 14, kText);
    cv_.text(size_words(used) + L" of " + size_words(total) + extra, {x_ + w_ - 400, y_, x_ + w_, y_ + 22}, 13, kMuted, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
    meter({x_, y_ + 26, x_ + w_, y_ + 34}, f, f > 0.9);
    y_ += 50;
  };
  bar(L"Copies of games", jint(media, "multicam_bytes"), jint(media, "cap_bytes") - jint(media, "full_reserve_bytes"), L"");
  bar(L"Full-quality clips", jint(media, "full_bytes"), jint(media, "full_reserve_bytes"), L"");
  if (jint(m, "disk_total")) bar(L"The server\u2019s whole disk", jint(m, "disk_total") - jint(m, "disk_free"), jint(m, "disk_total"), L"");

  section(L"Happening now", 12);
  bool any = false;
  for (auto& t : jlist(j, "transfers")) {
    any = true;
    const int64_t done = jint(t, "done_bytes"), total = jint(t, "bytes");
    D2D1_RECT_F r = card(x_, y_, w_, 58);
    cv_.text(wstr(t, "who") + (jbool(t, "sending") ? L" is sending " : L" is downloading ") + wstr(t, "what"), {r.left + 18, r.top + 7, r.right - 260, r.top + 30}, 14, kText);
    cv_.text(size_words(done) + L" of " + size_words(total) + L" \u00b7 " + speed_words(num(t, "bytes_per_s")), {r.right - 320, r.top + 7, r.right - 18, r.top + 30}, 12.5f, kMuted, 1,
             DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
    meter({r.left + 18, r.top + 38, r.right - 18, r.top + 43}, total > 0 ? (double)done / (double)total : 0);
    y_ += 68;
  }
  if (auto cur = wstr(en, "current"); !cur.empty()) {
    any = true;
    D2D1_RECT_F r = card(x_, y_, w_, 58);
    cv_.text(L"Making smaller: " + cur, {r.left + 18, r.top + 7, r.right - 90, r.top + 30}, 14, kText);
    cv_.text(std::format(L"{}%", (int)(num(en, "progress") * 100)), {r.right - 90, r.top + 7, r.right - 18, r.top + 30}, 12.5f, kMuted, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
    meter({r.left + 18, r.top + 38, r.right - 18, r.top + 43}, num(en, "progress"));
    y_ += 68;
  }
  if (!any) empty_note(L"Nobody is sending or downloading right now.");

  section(L"The machine", 16);
  std::wstring line = wstr(m, "os") + std::format(L" \u00b7 {} cores", jint(m, "cores"));
  if (num(m, "cpu_pct") >= 0) line += std::format(L" \u00b7 processor {}% busy", (int)std::lround(num(m, "cpu_pct")));
  if (jint(m, "ram_total")) line += L" \u00b7 " + size_words(jint(m, "ram_free")) + L" of " + size_words(jint(m, "ram_total")) + L" memory free";
  note(line, kMuted, 13.5f);
  paint_server_update(j);
}

// The server's own version. The button goes to the server, which gets the newest release from GitHub itself.
void CrewView::paint_server_update(const json& j) {
  section(L"Server version", 16);
  const json u = jobj(j, "update");
  if (u.empty()) {  // from before it could, or built by hand
    note(std::format(L"Build {}. This version can\u2019t update itself yet. Put a newer one in by hand once, and after that it\u2019s done from here.", jint(jobj(j, "build"), "build")), kMuted, 13.5f);
    return;
  }
  const std::string state = jstr(u, "state");
  const int64_t newest = jint(u, "newest"), total = jint(u, "bytes"), done = jint(u, "done_bytes");
  const bool getting = state == "getting", restarting = state == "restarting", looking = state == "looking", itself = jbool(u, "by_itself");
  std::wstring big = std::format(L"Build {}", jint(u, "build")), small;
  if (restarting) small = std::format(L"Changing to build {}. It\u2019s back in a moment", newest);
  else if (getting) small = std::format(L"Getting build {}: ", newest) + size_words(done) + L" of " + size_words(total);
  else if (looking) small = L"Looking for a newer version\u2026";
  else if (!jstr(u, "trouble").empty()) small = wstr(u, "trouble");
  else if (newest && state == "ready" && !jstr(u, "holding").empty()) small = std::format(L"Build {} is ready. It waits, because ", newest) + wstr(u, "holding");
  else if (newest && newest == jint(u, "failed")) small = std::format(L"Build {} didn\u2019t run here. You can try it again", newest);
  else if (newest) small = std::format(L"Build {} is out", newest);
  else if (!jstr(u, "looked_utc").empty()) small = L"This is the newest. Looked " + in_sentence(local_day(jstr(u, "looked_utc")));
  else small = L"It looks for a newer version soon";
  D2D1_RECT_F r = card(x_, y_, w_, getting ? 88.f : 74.f, newest && !getting && !restarting ? kCyan : 0);
  cv_.text(big, {r.left + 20, r.top + 12, r.right - 190, r.top + 36}, 16, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  cv_.text(small, {r.left + 20, r.top + 38, r.right - 190, r.top + 60}, 13, kMuted);
  if (getting) meter({r.left + 20, r.top + 70, r.right - 20, r.top + 75}, total > 0 ? (double)done / (double)total : 0);
  else if (!restarting && !looking) {
    if (newest) button(r.right - 20, r.top + 22, L"Update now", Look::Main, [this, newest] {
      if (sure(std::format(L"Update the server to build {} now?\n\nIt\u2019s away for a moment while it changes over. Videos on their way carry on afterwards, and if the new version doesn\u2019t run, the server goes back to this one by itself.", newest), false))
        tell("/admin/update/install", json::object(), L"The server is getting the new version");
    }, true);
    else button(r.right - 20, r.top + 22, L"Look now", Look::Plain, [this] { tell("/admin/update/look", json::object(), L""); }, true);
  }
  y_ = r.bottom + 6;
  row_toggle(L"Update by itself", L"When nobody in the crew is in a game and no video is on its way. Never in LAN Mode", itself, [this](bool on) {
    tell("/admin/settings", {{"auto_update", on}}, on ? L"The server keeps itself up to date" : L"The server waits for you to press Update now");
  });
}

// ---------------------------------------------------------------- People

void CrewView::paint_people() {
  const json* p = admin("/admin/users");
  const float top = y_;
  title(L"People", p ? std::format(L"{} of {} places taken", jlist(*p, "users").size(), jint(*p, "max_members")) : L"Asking the server\u2026");
  if (!p) return;
  const json& j = *p;
  (void)top;
  for (auto& c : jlist(j, "crews")) {
    const int64_t id = jint(c, "id");
    D2D1_RECT_F r = card(x_, y_, w_, 118);
    const float bx = r.left + 20, bw = std::min(300.f, w_ - 240);
    box("crew" + std::to_string(id), {bx, r.top + 16, bx + bw, r.top + 52}, L"Crew name", false, wstr(c, "name"), 40);
    button(bx + bw + 10, r.top + 19, L"Rename", Look::Plain, [this, id] {
      const std::string name = trim(narrow(typed("crew" + std::to_string(id))));
      if (name.empty()) return toast(L"Give your crew a name.");
      tell(std::format("/admin/crews/{}/name", id), {{"name", name}}, L"Renamed");
    });
    cv_.text(wstr(c, "invite"), {bx, r.top + 60, r.right - 20, r.top + 80}, 12.5f, kText, 0.9f);
    cv_.text(L"Anyone with this line can join, until you make a new one.", {bx, r.top + 82, r.right - 290, r.top + 104}, 12.5f, kMuted);
    const float cb = button(r.right - 18, r.top + 78, L"Copy invite", Look::Main, [this, t = wstr(c, "invite")] { copy(t, L"Invite copied"); }, true);
    button(r.right - 18 - cb - 8, r.top + 78, L"New invite\u2026", Look::Plain, [this, id] {
      if (sure(L"Make a new invite?\n\nThe old line stops working for anyone who hasn\u2019t joined yet. People already in the crew stay in.", false))
        tell(std::format("/admin/crews/{}/invite", id), json::object(), L"New invite made. The old one no longer works.");
    }, true);
    y_ = r.bottom + 14;
  }
  y_ += 6;
  for (auto& u : jlist(j, "users")) {
    const std::string user = jstr(u, "username"), at = "/admin/users/" + enc(user);
    const std::wstring name = wstr(u, "name");
    const bool me = user == hub_->data().me;
    D2D1_RECT_F r = card(x_, y_, w_, 100);
    avatar(r.left + 40, r.top + 36, 20, name, jstr(u, "state"));
    const float tx = r.left + 74, tr = r.right - 250;
    cv_.text(name + (me ? L"  (you)" : L"") + (jbool(u, "is_admin") ? L"  \u2605 owner" : L""), {tx, r.top + 11, tr, r.top + 33}, 15, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    CrewMember m;
    m.state = jstr(u, "state");
    m.game = jstr(u, "game");
    m.last_seen_utc = jstr(u, "last_seen_utc");
    std::wstring line = L"signs in as " + widen(user) + L" \u00b7 " + friend_state(m);
    if (jbool(u, "temp_password")) line += L" \u00b7 has a one-time password";
    cv_.text(line, {tx, r.top + 32, tr + 60, r.top + 52}, 12.5f, kMuted);
    const int64_t used = jint(u, "used_bytes"), cap = jint(u, "weekly_cap_bytes");
    const double f = cap > 0 ? (double)used / (double)cap : 0;
    cv_.text(size_words(used) + L" of " + size_words(cap) + L" this week", {tx, r.top + 58, tx + 200, r.top + 78}, 12.5f, kMuted);
    meter({tx, r.top + 80, tx + 260, r.top + 86}, f, f > 0.85);
    const size_t pcs = (size_t)std::count_if(jlist(u, "devices").begin(), jlist(u, "devices").end(), [](const json& d) { return !jbool(d, "revoked"); });
    cv_.text(std::format(L"{} PC{} \u00b7 joined {}", pcs, pcs == 1 ? L"" : L"s", local_day(jstr(u, "joined_utc"), false)), {tx + 280, r.top + 72, r.right - 20, r.top + 92}, 12.5f, kMuted);

    // Everything you can do about this person, in one menu.
    std::vector<Opt> todo = {{"name", L"Change their name\u2026"}, {"cap", L"Weekly space\u2026"}, {"pc", L"Connect a new PC of theirs"}};
    if (!me) {
      todo.push_back({"password", L"Give them a one-time password"});
      todo.push_back({"devices", L"Block a PC of theirs\u2026"});
      todo.push_back({"remove", L"Remove from the crew\u2026"});
    }
    const json devices = u.contains("devices") ? u["devices"] : json::array();
    choice_box({r.right - 138, r.top + 14, r.right - 18, r.top + 46}, todo, nullptr, [this, user, at, name, devices, cap, share = jint(j, "share_bytes")](const json& v) {
      const std::string what = v.get<std::string>();
      const RECT none{};
      (void)none;
      POINT pt;
      GetCursorPos(&pt);
      auto menu = [&](const std::vector<std::wstring>& items) {
        HMENU h = CreatePopupMenu();
        for (size_t i = 0; i < items.size(); ++i) AppendMenuW(h, MF_STRING, i + 1, items[i].c_str());
        const int got = TrackPopupMenu(h, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_TOPALIGN, pt.x, pt.y, 0, hwnd_, nullptr);
        DestroyMenu(h);
        return got - 1;
      };
      if (what == "name") {
        editing_ = user;
        drop_boxes();
        redraw();
        UpdateWindow(hwnd_);
        focus("rename");
      } else if (what == "cap") {
        static const double sizes[] = {2, 5, 9, 15, 25, 50};
        std::vector<std::wstring> items;
        for (double s : sizes) items.push_back(gb_text(s) + L" a week" + ((int64_t)(s * 1024 * 1024 * 1024) == cap ? L"  \u2713" : L""));
        if (const int i = menu(items); i >= 0) tell(at + "/cap", {{"weekly_cap_gb", sizes[i]}}, name + L" can share " + gb_text(sizes[i]) + L" a week");
      } else if (what == "pc") {
        tell(at + "/new-pc", json::object(), L"", [this, name](const json& b) {
          show_secret(L"A new PC for " + name, L"They paste this line in Lobby Tapes \u203a Crew on that PC and type their password. It works once, for 24 hours. Send it only to them.", wstr(b, "line"));
        });
      } else if (what == "password") {
        if (!sure(L"Give " + name + L" a one-time password?\n\nTheir old password stops working and they\u2019re signed out everywhere. They choose a new one when they sign in.")) return;
        tell(at + "/reset-password", json::object(), L"", [this, name](const json& b) {
          show_secret(L"One-time password for " + name, L"Tell it to them yourself. They sign in with it once and then choose their own. It isn\u2019t shown again.", wstr(b, "temp_password"));
        });
      } else if (what == "devices") {
        std::vector<std::string> ids;
        std::vector<std::wstring> items;
        for (auto& d : devices) {
          if (jbool(d, "revoked")) continue;
          ids.push_back(jstr(d, "fingerprint"));
          items.push_back(L"The PC added " + local_day(jstr(d, "added_utc"), false) + L"  (" + widen(ids.back().substr(0, 6)) + L")");
        }
        if (ids.empty()) return toast(name + L" has no PC connected.");
        const int i = menu(items);
        if (i >= 0 && sure(L"Block this PC of " + name + L"?\n\nIt can\u2019t connect to your server any more. To let them back in on it, make them a new-PC line."))
          tell("/admin/devices/" + ids[(size_t)i] + "/revoke", json::object(), L"That PC is blocked");
      } else if (what == "remove") {
        if (sure(L"Remove " + name + L" from the crew?\n\nThey\u2019re signed out at once and the videos they shared are deleted from the server. Their own recordings stay on their PC.\n\n"
                                  L"If they shouldn\u2019t come back, make a new invite too."))
          tell(at + "/remove", json::object(), name + L" was removed");
      }
    }, L"Change\u2026");
    y_ = r.bottom;
    if (editing_ == user) {
      D2D1_RECT_F e = card(x_, y_ + 6, w_, 56);
      box("rename", {e.left + 20, e.top + 9, e.left + 320, e.top + 47}, L"The name the crew sees", false, name, 24);
      Click go = [this, at] {
        std::string why;
        const std::string n = tidy_display_name(narrow(typed("rename")), &why);
        if (n.empty()) return toast(widen(why));
        editing_.clear();
        tell(at + "/name", {{"name", n}}, L"Renamed");
      };
      const float w1 = button(e.left + 332, e.top + 13, L"Save", Look::Main, go);
      button(e.left + 332 + w1 + 8, e.top + 13, L"Cancel", Look::Plain, [this] { editing_.clear(); });
      enter_ = go;
      y_ = e.bottom;
    }
    y_ += 12;
  }
  const int64_t given = jint(j, "share_given_bytes"), share = jint(j, "share_bytes");
  if (share > 0) note(L"Together that\u2019s " + size_words(given) + L" a week, and " + size_words(share) + L" is set aside for games. " +
                          (given > share ? L"If everyone uses all of theirs, the oldest copies go sooner." : L"There\u2019s room for everyone."), kMuted, 13);
}

// ---------------------------------------------------------------- LAN Mode

namespace {
constexpr int64_t kLanBuild = 166;  // the first version that looks for the server on the network
}

void CrewView::paint_lan() {
  const json* p = admin("/admin/lan");
  title(L"LAN Mode", L"For a LAN party: this server keeps everyone\u2019s games in full quality.");
  if (!p) return empty_note(admin_error_.empty() ? L"Asking the server\u2026" : widen(admin_error_));
  const json j = *p;
  const bool on = jbool(j, "on");
  auto people = jlist(j, "people");
  int here = 0, slow = 0;
  int64_t waiting = 0;
  auto is_slow = [](const json& u) { const auto v = jint(u, "mbps"); return jbool(u, "found") && v > 0 && v < kLanSlowMbps; };
  for (auto& u : people) { here += jbool(u, "found"); slow += is_slow(u); waiting += jint(u, "waiting"); }

  {
    D2D1_RECT_F r = card(x_, y_, w_, 78, on ? kCyan : 0);
    cv_.text(on ? L"LAN Mode is on" : L"LAN Mode is off", {r.left + 22, r.top + 14, r.right - 100, r.top + 40}, 18, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    cv_.text(on ? L"On since " + in_sentence(local_day(jstr(j, "since_utc"))) + L". Everything recorded from then on is kept until you delete it"
                : L"Turn it on when the party starts, and off when it\u2019s over",
             {r.left + 22, r.top + 42, r.right - 100, r.top + 62}, 13, kMuted);
    D2D1_RECT_F s{r.right - 76, r.top + 24, r.right - 22, r.top + 52};
    if (on) cv_.hgrad(s, kCyan, kViolet, 1, 14);
    else cv_.fill(s, 0xFFFFFF, 0.14f, 14);
    cv_.circle({on ? s.right - 14 : s.left + 14, (s.top + s.bottom) / 2}, 11, kText);
    act(r, [this, on, waiting] {
      if (on && waiting && !sure(std::format(L"Turn LAN Mode off?\n\n{} still on the way. {} once you turn it on again.", waiting == 1 ? L"1 game is" : std::format(L"{} games are", waiting),
                                             waiting == 1 ? L"It only arrives" : L"They only arrive"), false)) return;
      tell("/admin/settings", {{"lan_mode", !on}}, on ? L"LAN Mode is off" : L"LAN Mode is on. Looking for your crew\u2026");
    });
    y_ = r.bottom + 14;
  }
  if (const auto why = wstr(j, "problem"); on && !why.empty()) {
    const float h = cv_.para_height(why, w_ - 44, 13.5f) + 26;
    D2D1_RECT_F r = card(x_, y_, w_, h, kGold);
    cv_.para(why, {r.left + 20, r.top + 13, r.right - 20, r.bottom}, 13.5f, kText);
    y_ += h + 14;
  }

  // What's been stored and how much still fits.
  const int64_t disk_free = jint(j, "disk_free"), total = jint(j, "disk_total"), games = jint(j, "games"), bytes = jint(j, "bytes");
  {
    const float gap = 14, cw = (w_ - 2 * gap) / 3;
    auto tile = [&](int i, const std::wstring& label, const std::wstring& big, const std::wstring& small, UINT32 color = kText) {
      const float x = x_ + (float)i * (cw + gap);
      D2D1_RECT_F r = card(x, y_, cw, 92);
      cv_.text(label, {r.left + 16, r.top + 10, r.right - 8, r.top + 30}, 12.5f, kMuted);
      cv_.text(big, {r.left + 16, r.top + 28, r.right - 8, r.top + 60}, 22, color, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
      cv_.text(small, {r.left + 16, r.top + 62, r.right - 8, r.top + 82}, 12.5f, kMuted);
    };
    // Highest quality is about 11 GB an hour for each person.
    const int hands = std::max(1, here);
    const int64_t hours = std::max<int64_t>(0, disk_free - jint(j, "keep_free")) / (11LL * 1024 * 1024 * 1024) / hands;
    const int missing = (int)people.size() - here;
    tile(0, L"Connected over LAN", std::format(L"{} of {}", here, people.size()),
         !on ? L"It looks for them once it\u2019s on" : slow ? std::format(L"{} of them slowly, see below", slow) : missing ? std::format(L"{} not yet, see below", missing) : L"Everyone\u2019s in",
         on && !missing && !slow ? kGreen : kText);
    tile(1, L"Stored", size_words(bytes), std::format(L"{} game{} in full quality", games, games == 1 ? L"" : L"s"));
    tile(2, L"Free on that drive", size_words(disk_free), std::format(L"about {} h more with {} playing", hours, hands), hours < 3 ? kGold : kText);
    y_ += 92;
  }
  if (total > 0) {
    y_ += 14;
    meter({x_, y_, x_ + w_, y_ + 8}, 1.0 - (double)disk_free / (double)total, disk_free < total / 10);
    cv_.text(L"Saved in " + wstr(j, "folder"), {x_, y_ + 12, x_ + w_, y_ + 32}, 12.5f, kMuted);
    y_ += 30;
  }

  section(L"Your crew");
  for (auto& u : people) {
    const std::wstring name = wstr(u, "name");
    const bool found = jbool(u, "found"), offline = jstr(u, "state") == "offline";
    // What this person's PC is sending right now.
    json now;
    for (auto& t : jlist(j, "transfers")) if (jbool(t, "sending") && wstr(t, "who") == name) { now = t; break; }
    D2D1_RECT_F r = card(x_, y_, w_, 74);
    avatar(r.left + 40, r.top + 37, 20, name, jstr(u, "state"));
    const float tx = r.left + 74, mid = x_ + w_ * 0.46f;
    cv_.text(name, {tx, r.top + 13, mid - 60, r.top + 36}, 15, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    const float nw = std::min(cv_.text_width(name, 15, DWRITE_FONT_WEIGHT_SEMI_BOLD), mid - 60 - tx);
    if (found) cv_.tag(tx + nw + 9, r.top + 25, L"LAN", kCyan);
    CrewMember m;
    m.state = jstr(u, "state");
    m.game = jstr(u, "game");
    m.last_seen_utc = jstr(u, "last_seen_utc");
    cv_.text(friend_state(m), {tx, r.top + 37, mid, r.top + 57}, 12.5f, kMuted);

    // First how it's connected, then what's going on.
    const int64_t w = jint(u, "waiting"), n = jint(u, "games"), mbps = jint(u, "mbps");
    const std::string over = jstr(u, "over");
    const std::wstring by = over == "same" ? L"this server\u2019s own PC" : over == "wifi" ? L"Wi-Fi" : over == "cable" ? L"cable" : L"";
    const std::wstring left = w ? std::format(L"{} game{} to go, {}", w, w == 1 ? L"" : L"s", size_words(jint(u, "waiting_bytes"))) : L"";
    std::wstring line, more;
    UINT32 color = kText;
    if (!on) { line = left.empty() ? L"\u2013" : left; color = kMuted; }
    else if (found) {
      const bool bad = is_slow(u);
      line = bad ? L"Connected, but slow" : L"\u2713  Connected over LAN";
      color = bad ? kGold : kGreen;
      if (over == "same") line += L" \u00b7 " + by;
      else if (mbps > 0) line += std::format(L" \u00b7 {} Mbit/s", mbps < 100 ? mbps : mbps / 10 * 10) + (by.empty() ? L"" : L", " + by);
      else if (!by.empty()) line += L" \u00b7 " + by;
      more = now.is_object() ? L"Sending \u00b7 " + speed_words(num(now, "bytes_per_s")) + (left.empty() ? L"" : L" \u00b7 " + left)
             : w            ? L"About to send \u00b7 " + left
             : bad          ? (over == "wifi" ? L"A cable would be much faster" : L"Try another cable or socket")
                            : L"Everything\u2019s here";
    } else if (offline) {
      line = L"Lobby Tapes isn\u2019t running there";
      color = w ? kGold : kMuted;
      more = left;
    } else {
      const bool old = jint(u, "client_build") > 0 && jint(u, "client_build") < kLanBuild;
      line = old ? L"Needs the newest Lobby Tapes" : L"Online, but not over LAN";
      color = kGold;
      more = old ? L"" : left.empty() ? L"Not on this network, or a firewall is in the way" : left;
    }
    cv_.text(line, {mid, r.top + 13, r.right - 130, r.top + 36}, 13.5f, color);
    cv_.text(more, {mid, r.top + 34, r.right - 130, r.top + 54}, 12.5f, kMuted);
    if (now.is_object()) meter({mid, r.top + 59, r.right - 160, r.top + 64}, jint(now, "bytes") > 0 ? (double)jint(now, "done_bytes") / (double)jint(now, "bytes") : 0);
    cv_.text(std::format(L"{} game{}", n, n == 1 ? L"" : L"s"), {r.right - 150, r.top + 13, r.right - 20, r.top + 36}, 13.5f, kText, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
    cv_.text(size_words(jint(u, "bytes")), {r.right - 150, r.top + 34, r.right - 20, r.top + 54}, 12.5f, kMuted, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
    y_ += 84;
  }

  section(L"How it works", 14);
  note(L"Lobby Tapes looks for this server on the network you\u2019re all plugged into. Every PC it finds sends its original recording as soon as a game ends, also while the next one is running.", kMuted, 13);
  y_ += 6;
  note(L"Space limits, weekly shares, making smaller and cleaning up don\u2019t apply to these videos. Only you can delete them, on the Storage page. A cable is much faster than Wi-Fi.", kMuted, 13);
  if (on && here < (int)people.size()) {
    std::wstring at;
    for (auto& a : jlist(j, "addresses")) if (a.is_string()) at += (at.empty() ? L"" : L", ") + widen(a.get<std::string>());
    y_ += 6;
    note(std::format(L"Someone missing? They need the newest Lobby Tapes, running and signed in, on the same network ({}). Windows on this PC has to let the server in: port {}, TCP and UDP.",
                     at.empty() ? std::wstring(L"the server\u2019s") : at, jint(j, "port")), kMuted, 13);
  }
}

// ---------------------------------------------------------------- Storage

void CrewView::paint_storage() {
  const json* p = admin("/admin/storage");
  const json* sp = admin("/admin/settings");
  title(L"Storage", L"How much room shared videos may take, and what\u2019s there now.");
  if (!p || !sp) return empty_note(admin_error_.empty() ? L"Asking the server\u2026" : widen(admin_error_));
  const json j = *p, s = *sp;
  {
    const int64_t used = jint(j, "used_bytes"), cap = jint(j, "cap_bytes");
    const double f = cap > 0 ? (double)used / (double)cap : 0;
    D2D1_RECT_F r = card(x_, y_, w_, 72);
    cv_.text(size_words(used) + L" of " + size_words(cap) + L" used", {r.left + 20, r.top + 12, r.right - 20, r.top + 36}, 16, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    meter({r.left + 20, r.top + 46, r.right - 20, r.top + 54}, f, f > 0.9);
    y_ = r.bottom + 6;
  }
  const double cap = num(s, "media_cap_gb"), res = num(s, "full_reserve_gb"), mem = num(s, "member_cap_gb");
  row_stepper(L"Room for shared videos", L"When it\u2019s full, the oldest copies of games go first", gb_text(cap), [this, cap, res](int d) { set("media_cap_gb", step(cap, d, cap > 200 || (cap == 200 && d > 0) ? 50 : 5, std::max(5.0, res + 5), 20000)); });
  row_stepper(L"Of that, for full-quality clips", L"Clips and requests in full quality have their own space, so games can\u2019t push them out", gb_text(res), [this, cap, res](int d) { set("full_reserve_gb", step(res, d, 1, 1, cap - 5)); });
  row_stepper(L"Each friend\u2019s share", L"What one person can share in a week. New people start with this", gb_text(mem), [this, mem](int d) { set("member_cap_gb", step(mem, d, 1, 1, 1000)); });
  std::vector<Opt> days;
  for (int d : {3, 7, 14, 30, 60, 90}) days.push_back({d, std::format(L"{} days", d)});
  row_choice(L"Keep shared videos for", L"After this they\u2019re deleted from the server. Nobody\u2019s own recordings are touched", days, jint(s, "retention_days"), [this](const json& v) { set("retention_days", v); }, 150);
  const auto people = jint(s, "max_members");
  row_stepper(L"Places in the crew", L"How many people can join", std::to_wstring(people), [this, people](int d) { set("max_members", std::clamp<int64_t>(people + d, 1, 50)); });

  const auto& files = jlist(j, "files");
  section(files.empty() ? L"On the server" : std::format(L"On the server ({})", files.size()));
  if (files.empty()) empty_note(L"Nothing has been shared yet.");
  // Several at once: tick them, then one Delete.
  std::set<std::string> still;
  int64_t picked = 0;
  int lan_files = 0;
  for (auto& v : files) {
    if (const auto id = jstr(v, "id"); ticked_.contains(id)) { still.insert(id); picked += jint(v, "bytes"); }
    lan_files += jbool(v, "lan");
  }
  ticked_ = still;
  if (files.size() > 1) {
    D2D1_RECT_F r{x_, y_, x_ + w_, y_ + 40};
    auto all = [this, &files](bool lan_only) {
      std::vector<std::string> ids;
      for (auto& v : files) if (!lan_only || jbool(v, "lan")) ids.push_back(jstr(v, "id"));
      return [this, ids] { ticked_ = {ids.begin(), ids.end()}; };
    };
    float x = r.left;
    if (ticked_.empty()) {
      cv_.text(L"Tick the ones you want to delete, or", {x, r.top, r.right, r.top + 30}, 13, kMuted);
      x += cv_.text_width(L"Tick the ones you want to delete, or", 13) + 8;
    } else {
      const std::wstring t = std::format(L"{} ticked \u00b7 {}", ticked_.size(), size_words(picked));
      cv_.text(t, {x, r.top, r.right, r.top + 30}, 13.5f, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
      x += cv_.text_width(t, 13.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 16;
    }
    x += link(x, r.top + 5, L"tick all", all(false)) + 16;
    if (lan_files && lan_files < (int)files.size()) x += link(x, r.top + 5, L"all from LAN Mode", all(true)) + 16;
    if (!ticked_.empty()) {
      link(x, r.top + 5, L"none", [this] { ticked_.clear(); });
      button(r.right - 18, r.top, std::format(L"Delete {}", ticked_.size()), Look::Danger, [this, picked, lan = lan_files > 0] {
        const auto n = ticked_.size();
        if (!sure(std::format(L"Delete {} video{} ({}) from the server?\n\nThe crew can\u2019t watch {} any more. What\u2019s on their own PCs stays there.", n, n == 1 ? L"" : L"s", size_words(picked),
                              n == 1 ? L"it" : L"them"))) return;
        json ids = json::array();
        for (auto& id : ticked_) ids.push_back(id);
        tell("/admin/storage/delete", {{"ids", ids}}, L"", [this](const json& b) {
          ticked_.clear();
          toast(std::format(L"Deleted {} \u00b7 {} free again", jint(b, "deleted"), size_words(jint(b, "freed_bytes"))));
        });
      }, true);
    }
    y_ += 42;
  }
  for (auto& v : files) {
    D2D1_RECT_F r = card(x_, y_, w_, 58);
    const std::string kind = jstr(v, "kind"), st = jstr(v, "status"), id = jstr(v, "id");
    const bool lan = jbool(v, "lan"), tick = ticked_.contains(id);
    const std::wstring what = kind == "multicam" || kind == "game" ? game_of(v) : kind == "clip" && !jstr(v, "title").empty() ? wstr(v, "title") : L"Clip from " + game_of(v);
    if (tick) cv_.fill(r, kCyan, 0.07f, 12);
    const D2D1_RECT_F b{r.left + 18, r.top + 19, r.left + 38, r.top + 39};
    if (tick) {
      cv_.hgrad(b, kCyan, kViolet, 1, 5);
      cv_.line({b.left + 5, b.top + 10.5f}, {b.left + 8.5f, b.top + 14}, 0xFFFFFF, 1, 2);
      cv_.line({b.left + 8.5f, b.top + 14}, {b.left + 15, b.top + 6.5f}, 0xFFFFFF, 1, 2);
    } else cv_.stroke(b, 0xFFFFFF, hover(r) ? 0.5f : 0.28f, 5, 1.5f);
    act({r.left, r.top, r.right - 110, r.bottom}, [this, id] { if (!ticked_.erase(id)) ticked_.insert(id); });
    r.left += 34;
    const std::wstring head = wstr(v, "who") + L" \u00b7 " + what;
    cv_.text(head, {r.left + 20, r.top + 8, r.right - 170, r.top + 30}, 14, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    if (lan) cv_.tag(r.left + 20 + std::min(cv_.text_width(head, 14, DWRITE_FONT_WEIGHT_SEMI_BOLD), r.right - 190 - r.left) + 9, r.top + 20, L"LAN", kCyan);
    std::wstring line = st == "uploading" ? size_words(jint(v, "bytes")) + L" of " + size_words(jint(v, "bytes_expected")) + L" so far" : size_words(jint(v, "bytes"));
    if (jstr(v, "encode_state") == "done" && jint(v, "orig_bytes") > jint(v, "bytes")) line += L" (was " + size_words(jint(v, "orig_bytes")) + L")";
    if (kind == "game" || kind == "multicam") line += (kind == "game" ? L" \u00b7 full quality, " : L" \u00b7 small copy, ") + widen(format_duration(jint(v, "duration_ms")));
    line += lan ? L" \u00b7 " + local_day(jstr(v, "start_utc").empty() ? jstr(v, "shared_utc") : jstr(v, "start_utc")) + L" \u00b7 stays until you delete it"
                : L" \u00b7 shared " + local_day(jstr(v, "shared_utc")) + L" \u00b7 goes " + local_day(jstr(v, "until_utc"), false);
    cv_.text(line, {r.left + 20, r.top + 30, r.right - 130, r.top + 49}, 12.5f, kMuted);
    button(r.right - 18, r.top + 14, L"Delete", Look::Danger, [this, id, what, who = wstr(v, "who")] {
      if (!sure(L"Delete \u201c" + what + L"\u201d by " + who + L" from the server?\n\nThe crew can\u2019t watch it any more. " + who + L"\u2019s own recording stays on their PC.")) return;
      hub_->call("DELETE", "/admin/storage/" + id, nullptr, [this](const CrewHub::Answer& a) {
        toast(a.ok ? L"Deleted" : L"That didn\u2019t work: " + widen(a.error));
        load_page();
        hub_->refresh();
      });
    }, true);
    y_ += 66;
  }
}

// ---------------------------------------------------------------- Encoding

void CrewView::paint_encoding() {
  const json* p = admin("/admin/encoding");
  const json* sp = admin("/admin/settings");
  title(L"Encoding", L"In the quiet hours the server makes shared games smaller, so more of them fit.");
  if (!p || !sp) return empty_note(admin_error_.empty() ? L"Asking the server\u2026" : widen(admin_error_));
  const json j = *p, s = *sp;
  const bool can = jbool(j, "available"), on = jbool(s, "encode_on"), testing = jbool(j, "testing"), running = !jstr(j, "current").empty();

  if (!can) {
    y_ -= 2;
    const std::wstring t = L"The server can\u2019t find ffmpeg, the program that does this. On Linux: apt install ffmpeg. On Windows it comes with the server, keep it in the same folder.";
    const float h = cv_.para_height(t, w_ - 40, 13.5f) + 26;
    D2D1_RECT_F r = card(x_, y_, w_, h, kGold);
    cv_.para(t, {r.left + 20, r.top + 13, r.right - 20, r.bottom}, 13.5f, kText);
    y_ += h + 14;
  }
  {
    D2D1_RECT_F r = card(x_, y_, w_, running ? 104.f : 84.f);
    const int64_t wait = jint(j, "waiting"), done = jint(j, "done");
    cv_.text(running ? L"Making smaller: " + wstr(j, "current") : wstr(j, "state"), {r.left + 20, r.top + 13, r.right - 200, r.top + 37}, 15.5f, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    std::wstring line = wait ? std::format(L"{} waiting ({})", wait, size_words(jint(j, "waiting_bytes"))) : std::wstring(L"Nothing waiting");
    line += done ? std::format(L" \u00b7 {} done, {} saved", done, size_words(jint(j, "saved_bytes"))) : L"";
    cv_.text(line, {r.left + 20, r.top + 40, r.right - 200, r.top + 62}, 13, kMuted);
    if (running) {
      meter({r.left + 20, r.top + 78, r.right - 76, r.top + 86}, num(j, "progress"));
      cv_.text(std::format(L"{}%", (int)(num(j, "progress") * 100)), {r.right - 70, r.top + 72, r.right - 20, r.top + 92}, 13, kText, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
    }
    if (running || jbool(j, "running_now")) button(r.right - 18, r.top + 20, L"Stop", Look::Plain, [this] { tell("/admin/encoding/stop", json::object(), L"Stopped. It goes on in the next quiet hours."); }, true);
    else if (can && wait) button(r.right - 18, r.top + 20, L"Do it now", Look::Main, [this] { tell("/admin/encoding/run", json::object(), L"Started"); }, true);
    y_ = r.bottom + 6;
  }

  row_toggle(L"Make shared games smaller", L"Once a game is done, everyone gets the smaller version. Sound is never changed", on, [this](bool v) { set("encode_on", v); });
  std::vector<Opt> hours;
  for (int h = 0; h < 24; ++h) hours.push_back({std::format("{:02}:00", h), std::format(L"{:02}:00", h)});
  row_choice(L"Quiet hours start", L"By your clock", hours, jstr(s, "encode_start"), [this](const json& v) { set("encode_start", v); }, 120);
  row_choice(L"Quiet hours end", jstr(s, "encode_start") == jstr(s, "encode_end") ? L"The same time means all day" : L"What isn\u2019t finished goes on the next night", hours, jstr(s, "encode_end"), [this](const json& v) { set("encode_end", v); }, 120);
  row_toggle(L"Wait while someone\u2019s playing", L"Also in the quiet hours. Good if the server runs on a gaming PC", jbool(s, "encode_wait_games"), [this](bool v) { set("encode_wait_games", v); });

  section(L"How small");
  const json codecs = jobj(jobj(j, "test"), "codecs");
  auto codec_label = [&](const char* id, const wchar_t* name) {
    std::wstring t = name;
    if (!codecs.contains(id)) return t;
    const json c = codecs[id];
    return t + (jbool(c, "ok") ? std::format(L"  \u00b7  {:.1f}\u00d7 speed here", num(c, "speed")) : L"  \u00b7  doesn\u2019t work here");
  };
  row_choice(L"Format", L"H.264 plays on every PC. H.265 and AV1 are smaller but much more work for the server",
             {{"h264", codec_label("h264", L"H.264")}, {"hevc", codec_label("hevc", L"H.265")}, {"av1", codec_label("av1", L"AV1")}}, jstr(s, "encode_codec"),
             [this](const json& v) { set("encode_codec", v); }, 260);
  row_choice(L"Picture size", L"Never made bigger than it was", {{480, L"480p"}, {540, L"540p"}, {720, L"720p"}, {1080, L"1080p"}, {0, L"As it was sent"}}, jint(s, "encode_height"),
             [this](const json& v) { set("encode_height", v); }, 160);
  row_choice(L"Frames per second", L"", {{30, L"30 fps"}, {60, L"60 fps"}, {0, L"As it was sent"}}, jint(s, "encode_fps"), [this](const json& v) { set("encode_fps", v); }, 160);
  row_choice(L"Quality", L"A fixed bitrate, below, goes before this", {{"small", L"Small files"}, {"balanced", L"Balanced"}, {"high", L"High"}}, jstr(s, "encode_quality"), [this](const json& v) { set("encode_quality", v); }, 160);
  row_choice(L"Bitrate", L"", {{0, L"Automatic"}, {1500, L"1.5 Mb/s"}, {2500, L"2.5 Mb/s"}, {4000, L"4 Mb/s"}, {6000, L"6 Mb/s"}, {8000, L"8 Mb/s"}}, jint(s, "encode_kbps"), [this](const json& v) { set("encode_kbps", v); }, 160);

  y_ += 16;
  if (can) {
    const float bw = button(x_, y_, testing ? L"Trying\u2026" : L"Try this server\u2019s speed", Look::Plain, testing ? Click{} : Click([this] { tell("/admin/encoding/test", json::object(), L"Trying each format, it takes about a minute"); }));
    const std::string when = jstr(jobj(j, "test"), "tested_utc");
    cv_.text(when.empty() ? L"Shows how fast each format is on your server. 1\u00d7 means an hour of video takes an hour." : L"Last tried " + local_day(when) + L". 1\u00d7 means an hour of video takes an hour.",
             {x_ + bw + 14, y_, x_ + w_, y_ + 30}, 13, kMuted);
    y_ += 34;
  }

  const auto& recent = jlist(j, "recent");
  if (!recent.empty()) {
    section(L"Lately");
    bool failed = false;
    for (auto& e : recent) {
      const std::string st = jstr(e, "state");
      const bool ok = st == "done";
      failed |= st == "failed";
      const int64_t a = jint(e, "before"), b = jint(e, "after");
      cv_.text(wstr(e, "who") + L" \u00b7 " + game_of(e), {x_, y_, x_ + w_ * 0.45f, y_ + 28}, 13.5f, kText);
      cv_.text(ok ? std::format(L"{} \u2192 {}, {}% smaller", size_words(a), size_words(b), a > 0 ? (a - b) * 100 / a : 0) : wstr(e, "note"), {x_ + w_ * 0.45f, y_, x_ + w_ - 130, y_ + 28}, 13, ok ? kGreen : kGold);
      cv_.text(local_day(jstr(e, "utc")), {x_ + w_ - 130, y_, x_ + w_, y_ + 28}, 12.5f, kMuted, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
      row_end(30);
    }
    if (failed) {
      y_ += 12;
      button(x_, y_, L"Try the failed ones again", Look::Plain, [this] { tell("/admin/encoding/retry", json::object(), L"Trying them again"); });
      y_ += 32;
    }
  }
}

// ---------------------------------------------------------------- Speed & address

void CrewView::paint_address() {
  const json* sp = admin("/admin/settings");
  title(L"Speed & address", L"How your friends reach the server, and how much of its internet it may use.");
  if (!sp) return empty_note(admin_error_.empty() ? L"Asking the server\u2026" : widen(admin_error_));
  const json s = *sp;
  const std::string addr = jstr(s, "address");
  const auto parsed = parse_address(addr);
  const bool priv = parsed && is_private_host(parsed->host);
  {
    const std::wstring how = L"Invites carry this address. If your server is at home, use your home\u2019s internet address (search for \u201cwhat is my IP\u201d) or a free name for it, "
                             L"and forward port " + std::to_wstring(parsed ? parsed->port : 8443) + L" (TCP) in your router to the PC it runs on.";
    const float th = cv_.para_height(how, w_ - 44, 13);
    D2D1_RECT_F r = card(x_, y_, w_, 116 + th + 14, priv ? kGold : kGreen);
    float y = r.top + 14;
    labelled_box("address", r.left + 22, y, std::min(420.f, w_ - 180), L"Public address", L"friends.example.net", false, widen(jstr(s, "public_address").empty() ? addr : jstr(s, "public_address")), 200);
    Click go = [this] {
      const std::string t = trim(narrow(typed("address")));
      if (!t.empty() && !parse_address(t)) return toast(L"That doesn\u2019t look like an address. Try friends.example.net or 203.0.113.7");
      hub_->call("POST", "/admin/settings", json{{"public_address", t}}, [this](const CrewHub::Answer& a) {
        toast(a.ok ? L"Saved. New invites use it." : L"Not saved: " + widen(a.error));
        if (a.ok) admin_["/admin/settings"] = a.body;
        hub_->refresh();
        redraw();
      });
    };
    button(r.left + 22 + std::min(420.f, w_ - 180) + 12, y + 30, L"Save", Look::Main, go);
    enter_ = go;
    y += 72;
    cv_.text(priv ? L"This only works inside your home network." : L"Invites use " + widen(addr) + L".", {r.left + 22, y, r.right - 22, y + 20}, 13, priv ? kGold : kGreen);
    y += 24;
    cv_.para(how, {r.left + 22, y, r.right - 22, y + th + 4}, 13, kMuted);
    y_ = r.bottom + 8;
  }
  section(L"Speed limits");
  const std::vector<Opt> speeds = {{0, L"No limit"}, {5, L"5 Mb/s"}, {10, L"10 Mb/s"}, {20, L"20 Mb/s"}, {50, L"50 Mb/s"}, {100, L"100 Mb/s"}, {200, L"200 Mb/s"}, {500, L"500 Mb/s"}};
  auto speed = [&](const char* key) { const double v = num(s, key); return v == (double)(int64_t)v ? json((int64_t)v) : json(v); };
  row_choice(L"Friends sending to the server", L"Your server\u2019s download. Shared by everyone who\u2019s sending", speeds, speed("in_mbps"), [this](const json& v) { set("in_mbps", v); }, 160);
  row_choice(L"Friends downloading from it", L"Your server\u2019s upload. At home, stay under your line\u2019s upload speed so your games don\u2019t lag", speeds, speed("out_mbps"), [this](const json& v) { set("out_mbps", v); }, 160);
}

// ---------------------------------------------------------------- Log

void CrewView::paint_log() {
  const json* p = admin("/admin/log");
  title(L"Log", L"Who changed what on the server. Newest first.");
  if (!p) return empty_note(admin_error_.empty() ? L"Asking the server\u2026" : widen(admin_error_));
  for (auto& e : jlist(*p, "entries")) {
    cv_.text(local_day(jstr(e, "utc")), {x_, y_, x_ + 130, y_ + 32}, 12.5f, kMuted);
    const std::wstring who = wstr(e, "who");
    cv_.text((who.empty() ? L"The server" : who) + L"  " + wstr(e, "what"), {x_ + 136, y_, x_ + w_, y_ + 32}, 13.5f, kText);
    row_end(34);
  }
}

}  // namespace gl::ui
