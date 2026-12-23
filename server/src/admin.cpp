// The owner's Admin pages in the app. Every call here is a normal signed-in
// call from the owner's own PC (its certificate, its session); anyone else in
// the crew gets 403.
#include "impl.h"
#include <algorithm>
#include "gl/log.h"
#include "gl/version.h"
#include "sysinfo.h"

namespace gl::server {

void FriendServer::admin_routes() {
  auto& http = *impl_->http;
  auto& d = *impl_->db;
  static constexpr const char* kUser = "([A-Za-z0-9_.\\-]+)";
  auto on_user = [](const char* what) { return std::string("/admin/users/") + kUser + "/" + what; };

  auto encoding = [this, &d] {
    json e = impl_->encoder->status();
    std::lock_guard lk(d.mutex());
    Stmt w(d.raw(), "SELECT COUNT(*),COALESCE(SUM(bytes_received),0) FROM uploads WHERE status='ready' AND kind='multicam' AND encode_state=''");
    w.step();
    e["waiting"] = w.i64(0);
    e["waiting_bytes"] = w.i64(1);
    Stmt s(d.raw(), "SELECT COUNT(*),COALESCE(SUM(orig_bytes-bytes_received),0) FROM uploads WHERE encode_state='done' AND status='ready'");
    s.step();
    e["done"] = s.i64(0);
    e["saved_bytes"] = s.i64(1);
    return e;
  };

  // ---- Overview
  http.Get("/admin/overview", [this, &d, encoding](const httplib::Request& req, httplib::Response& res) {
    if (!auth(req, res, true)) return;
    const auto m = machine_info(opt_.data_dir);
    const auto set = settings();
    json j = status();
    j["uptime_s"] = (now_ms() - impl_->started_ms) / 1000;
    j["server_time_utc"] = utc_iso(now_ms());
    j["machine"] = {{"os", m.os}, {"cores", m.cores}, {"cpu_pct", m.cpu_pct}, {"ram_total", m.ram_total}, {"ram_free", m.ram_free},
                    {"ram_self", m.ram_self}, {"disk_total", m.disk_total}, {"disk_free", m.disk_free}};
    const auto [in, out] = impl_->transfers.rates();
    j["transfers"] = impl_->transfers.list();
    j["encoding"] = encoding();
    count_traffic();
    std::lock_guard lk(d.mutex());
    Stmt t(d.raw(), "SELECT in_bytes,out_bytes FROM traffic WHERE month=?");
    t.bind(1, utc_iso(now_ms()).substr(0, 7));
    const bool have = t.step();
    j["traffic"] = {{"in_bps", in}, {"out_bps", out}, {"month_in", have ? t.i64(0) : 0}, {"month_out", have ? t.i64(1) : 0}};
    Stmt on(d.raw(), "SELECT COUNT(*) FROM presence WHERE updated_ms>? AND state<>'offline'");
    on.bind(1, now_ms() - opt_.presence_fresh_ms);
    on.step();
    j["online"] = on.i64(0);
    Stmt rq(d.raw(), "SELECT COUNT(*) FROM requests WHERE status IN ('pending','uploading','awaiting_owner')");
    rq.step();
    j["requests_open"] = rq.i64(0);

    // Things worth the owner's attention, in plain words.
    json alerts = json::array();
    auto alert = [&](const char* level, const std::string& text) { alerts.push_back({{"level", level}, {"text", text}}); };
    const int64_t need = std::max<int64_t>(0, set.media_cap - j["media"]["used_bytes"].get<int64_t>());
    if (m.disk_total && m.disk_free < 2 * GB) alert("red", "The server's disk is nearly full: " + size_text(m.disk_free) + " left.");
    else if (m.disk_total && m.disk_free < need) alert("gold", std::format("The disk has {} free, less than the {} you've set aside for videos.", size_text(m.disk_free), size_text(need)));
    if (auto a = parse_address(address()); a && is_private_host(a->host))
      alert("gold", "Friends outside your home can't reach " + address() + ". Set the public address under Speed & address.");
    if (set.encode_on && !impl_->encoder->tools().ready()) alert("gold", "Making videos smaller is on, but ffmpeg isn't on the server.");
    std::string other;
    Stmt b(d.raw(), "SELECT u.display_name FROM presence p JOIN users u ON u.id=p.user_id WHERE p.updated_ms>? AND p.client_build<>? AND p.client_build>0");
    b.bind(1, now_ms() - 86400000LL).bind(2, static_cast<int64_t>(this_build().build));
    while (b.step()) other += (other.empty() ? "" : ", ") + b.str(0);
    if (!other.empty()) alert("gold", "On a different version than the server: " + other + ".");
    j["alerts"] = alerts;
    reply(res, 200, j);
  });

  // ---- People
  http.Get("/admin/users", [this, &d](const httplib::Request& req, httplib::Response& res) {
    if (!auth(req, res, true)) return;
    json crews = json::array();
    {
      std::lock_guard lk(d.mutex());
      Stmt g(d.raw(), "SELECT g.id,g.name,g.invite_code,(SELECT COUNT(*) FROM users u WHERE u.group_id=g.id) FROM groups g ORDER BY g.id");
      while (g.step()) crews.push_back({{"id", g.i64(0)}, {"name", g.str(1)}, {"invite", invite_line(g.str(2))}, {"members", g.i64(3)}});
    }
    const auto set = settings();
    reply(res, 200, {{"users", list_users()}, {"crews", crews}, {"max_members", set.max_members},
                     {"share_bytes", set.multicam_share()}, {"share_given_bytes", caps_total()}});
  });
  http.Post(on_user("name"), [this](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, true);
    if (!c) return;
    auto b = body_json(req);
    std::string err;
    if (!b || !set_display_name(req.matches[1], text(*b, "name"), &err, c->username)) return error(res, 400, err.empty() ? "bad request" : err);
    reply(res, 200, {{"ok", true}});
  });
  http.Post(on_user("reset-password"), [this](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, true);
    if (!c) return;
    std::string err;
    if (std::string(req.matches[1]) == c->username) return error(res, 400, "change your own password on the You page");
    auto pw = reset_password(req.matches[1], &err, c->username);
    if (!pw) return error(res, 404, err);
    reply(res, 200, {{"temp_password", *pw}});
  });
  http.Post(on_user("cap"), [this](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, true);
    if (!c) return;
    auto b = body_json(req);
    const double gb = b && b->contains("weekly_cap_gb") && (*b)["weekly_cap_gb"].is_number() ? (*b)["weekly_cap_gb"].get<double>() : 0;
    std::string err;
    if (!set_weekly_cap(req.matches[1], static_cast<int64_t>(gb * static_cast<double>(GB)), &err, c->username)) return error(res, 400, err);
    reply(res, 200, {{"ok", true}});
  });
  http.Post(on_user("new-pc"), [this](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, true);
    if (!c) return;
    std::string err;
    auto line = device_line(req.matches[1], &err, c->username);
    if (!line) return error(res, 404, err);
    reply(res, 201, {{"line", *line}, {"hours", 24}});
  });
  http.Post(on_user("remove"), [this](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, true);
    if (!c) return;
    std::string err;
    if (!remove_user(req.matches[1], &err, c->username)) return error(res, 400, err);
    reply(res, 200, {{"ok", true}});
  });
  http.Post(R"(/admin/devices/([0-9a-f]+)/revoke)", [this](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, true);
    if (!c) return;
    std::string err;
    if (std::string(req.matches[1]) == c->fingerprint) return error(res, 400, "that's the PC you're using");
    if (!revoke_device(req.matches[1], &err, c->username)) return error(res, 404, err);
    reply(res, 200, {{"ok", true}});
  });
  http.Post(R"(/admin/crews/(\d{1,15})/name)", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, true);
    if (!c) return;
    auto b = body_json(req);
    const std::string name = b ? trim(text(*b, "name", 80)) : "";
    if (name.empty() || name.size() > 40) return error(res, 400, "crew names are 1-40 characters");
    try {
      if (d.run("UPDATE groups SET name=? WHERE id=?", {name, std::string(req.matches[1])}) == 0) return error(res, 404, "no such crew");
    } catch (const std::exception&) { return error(res, 409, "a crew with that name already exists"); }
    audit(c->username, "renamed the crew to " + name);
    changed();
    reply(res, 200, {{"ok", true}});
  });
  // A fresh invite: the old line stops working. People already in stay in.
  http.Post(R"(/admin/crews/(\d{1,15})/invite)", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, true);
    if (!c) return;
    const std::string code = tidy_code(crypto::random_code(10, kCodeAlphabet));
    if (d.run("UPDATE groups SET invite_code=? WHERE id=?", {code, std::string(req.matches[1])}) == 0) return error(res, 404, "no such crew");
    audit(c->username, "made a new crew invite");
    changed();
    reply(res, 200, {{"invite", invite_line(code)}});
  });

  // ---- Storage
  http.Get("/admin/storage", [this, &d](const httplib::Request& req, httplib::Response& res) {
    if (!auth(req, res, true)) return;
    std::lock_guard lk(d.mutex());
    Stmt s(d.raw(), "SELECT up.id,u.display_name,up.kind,up.game_name,up.game_id,up.title,up.bytes_received,up.bytes_expected,up.status,up.created_ms,up.encode_state,up.encode_note,up.orig_bytes "
                    "FROM uploads up JOIN users u ON u.id=up.user_id WHERE up.status<>'deleted' ORDER BY up.created_ms DESC LIMIT 500");
    json files = json::array();
    const int64_t keep = settings().retention_days * 86400000LL;
    while (s.step())
      files.push_back({{"id", s.str(0)}, {"who", s.str(1)}, {"kind", s.str(2)}, {"game", s.str(3)}, {"game_id", s.str(4)}, {"title", s.str(5)},
                       {"bytes", s.i64(6)}, {"bytes_expected", s.i64(7)}, {"status", s.str(8)}, {"shared_utc", utc_iso(s.i64(9))}, {"until_utc", utc_iso(s.i64(9) + keep)},
                       {"encode_state", s.str(10)}, {"encode_note", s.str(11)}, {"orig_bytes", s.i64(12)}});
    json j = status()["media"];
    j["files"] = files;
    j["retention_days"] = settings().retention_days;
    reply(res, 200, j);
  });
  http.Delete(R"(/admin/storage/([0-9a-f]+))", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, true);
    if (!c) return;
    const std::string id = req.matches[1];
    {
      std::lock_guard lk(d.mutex());
      Stmt s(d.raw(), "SELECT 1 FROM uploads WHERE id=? AND status<>'deleted'");
      s.bind(1, id);
      if (!s.step()) return error(res, 404, "that video is already gone");
    }
    delete_upload(id, "deleted by " + c->username);
    audit(c->username, "deleted a shared video");
    reply(res, 200, {{"ok", true}});
  });

  // ---- Settings (storage sizes, speed, address, quiet hours)
  http.Get("/admin/settings", [this](const httplib::Request& req, httplib::Response& res) {
    if (!auth(req, res, true)) return;
    json j = settings().to_json();
    j["address"] = address();
    reply(res, 200, j);
  });
  http.Post("/admin/settings", [this](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, true);
    if (!c) return;
    auto b = body_json(req);
    std::string err;
    if (!b || !change_settings(*b, &err, c->username)) return error(res, 400, err.empty() ? "bad request" : err);
    json j = settings().to_json();
    j["address"] = address();
    reply(res, 200, j);
  });

  // ---- Encoding
  http.Get("/admin/encoding", [this, &d, encoding](const httplib::Request& req, httplib::Response& res) {
    if (!auth(req, res, true)) return;
    json j = encoding();
    json recent = json::array();
    std::lock_guard lk(d.mutex());
    Stmt s(d.raw(), "SELECT u.display_name,up.game_name,up.game_id,up.encode_state,up.encode_note,up.orig_bytes,up.bytes_received,up.encoded_ms FROM uploads up "
                    "JOIN users u ON u.id=up.user_id WHERE up.encode_state<>'' AND up.status='ready' ORDER BY up.encoded_ms DESC LIMIT 20");
    while (s.step())
      recent.push_back({{"who", s.str(0)}, {"game", s.str(1)}, {"game_id", s.str(2)}, {"state", s.str(3)}, {"note", s.str(4)}, {"before", s.i64(5)}, {"after", s.i64(6)}, {"utc", utc_iso(s.i64(7))}});
    j["recent"] = recent;
    j["settings"] = settings().to_json();
    j["server_time_utc"] = utc_iso(now_ms());
    reply(res, 200, j);
  });
  http.Post(R"(/admin/encoding/(test|run|stop|retry))", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, true);
    if (!c) return;
    const std::string what = req.matches[1];
    std::string err;
    if (what != "stop" && !impl_->encoder->tools().ready()) return error(res, 409, "ffmpeg isn't on this server, so it can't make videos smaller", "no_ffmpeg");
    if (what == "test" && !impl_->encoder->start_test(&err)) return error(res, 409, err);
    if (what == "retry") d.run("UPDATE uploads SET encode_state='', encode_note='' WHERE encode_state IN ('failed','skipped')");
    if (what == "run" || what == "retry") impl_->encoder->run_now();
    if (what == "stop") impl_->encoder->stop_job();
    if (what != "test") audit(c->username, what == "stop" ? "stopped encoding" : "started encoding now");
    reply(res, 200, {{"ok", true}});
  });

  // ---- Log
  http.Get("/admin/log", [this, &d](const httplib::Request& req, httplib::Response& res) {
    if (!auth(req, res, true)) return;
    std::lock_guard lk(d.mutex());
    Stmt s(d.raw(), "SELECT a.ts_ms,COALESCE(u.display_name,a.who),a.what FROM audit a LEFT JOIN users u ON u.username=a.who ORDER BY a.id DESC LIMIT 200");
    json out = json::array();
    while (s.step()) out.push_back({{"utc", utc_iso(s.i64(0))}, {"who", s.str(1)}, {"what", s.str(2)}});
    reply(res, 200, {{"entries", out}});
  });
}

}  // namespace gl::server
