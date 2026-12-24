// Clips that wait for friends' originals: what's asked for, and the clip made once it's here.
#include <algorithm>
#include "../guard.h"
#include "gl/background.h"
#include "gl/log.h"
#include "gl/util.h"
#include "ui/crew_view.h"
#include "ui/library.h"
#include "ui/library_parts.h"

namespace gl::ui {
using nlohmann::json;

namespace {

constexpr int64_t kSlack = 60;            // ms a cut may be off and still count as the same stretch
constexpr int64_t kSettles = 3 * 60'000;  // a request that was only just made may not be in the list yet

std::wstring listed(const std::vector<std::wstring>& names) {
  std::wstring out;
  for (size_t i = 0; i < names.size(); ++i) out += (i == 0 ? L"" : i + 1 == names.size() ? L" and " : L", ") + names[i];
  return out;
}

}  // namespace

const json& LibraryWindow::waiting_in(const Session& s) {
  static const json none = json::array();
  const auto it = s.extra.find("clips_waiting");
  return it != s.extra.end() && it->is_array() ? *it : none;
}

// Their original of a stretch, on the server or already here: one they sent, or a whole recording from LAN Mode.
int LibraryWindow::original_of(const std::string& owner, const std::string& session, int64_t from, int64_t to) const {
  int found = -1;
  for (int i = 0; i < (int)crew().videos.size(); ++i) {
    const auto& v = crew().videos[(size_t)i];
    if ((v.kind != "full" && v.kind != "game") || v.owner != owner || v.session_id != session) continue;
    const int64_t a = v.range_start_ms, b = v.range_end_ms > a ? v.range_end_ms : a + v.duration_ms;
    if (from < a - kSlack || to > b + kSlack) continue;
    if (here(i)) return i;
    if (found < 0 || v.bytes < crew().videos[(size_t)found].bytes) found = i;  // the one that's here soonest
  }
  return found;
}

// The parts of the clip that would be made of a small copy.
std::vector<LibraryWindow::SmallPart> LibraryWindow::small_parts() const {
  std::vector<SmallPart> out;
  for (auto& p : save_.from.small) {
    SmallPart s = p;
    if (const int v = original_of(p.owner, p.session, p.from_ms, p.to_ms); v >= 0) s.bytes = crew().videos[(size_t)v].bytes, s.there = true;
    else s.bytes = (p.to_ms - p.from_ms) * 25'000 / 8;  // about 25 Mbit a second
    out.push_back(s);
  }
  return out;
}

std::wstring LibraryWindow::small_names() const {
  std::vector<std::wstring> names;
  for (auto& p : save_.from.small) if (std::find(names.begin(), names.end(), p.name) == names.end()) names.push_back(p.name);
  return listed(names);
}

// Asks for them, and remembers the clip next to the recording: closing the app doesn't lose it.
void LibraryWindow::save_later(const fs::path& dst, const std::string& label, const std::string& heard) {
  const Entry* e = match();
  if (!e) return;
  json w = {{"id", std::to_string(unix_ms())}, {"asked_ms", unix_ms()}, {"label", label}, {"file", narrow(dst.wstring())}, {"audio", heard},
            {"start_ms", clip_.edit.in()}, {"end_ms", clip_.edit.out()}, {"quality", (int)save_.how.quality},
            {"format", (int)save_.how.format}, {"discord", save_.how.discord}, {"pieces", json::array()}};
  size_t small = 0;
  for (size_t i = 0; i < save_.from.pieces.size(); ++i) {
    const RenderPiece& p = save_.from.pieces[i];
    json x = {{"file", narrow(p.file.wstring())}, {"from_ms", p.from_ms}, {"to_ms", p.to_ms}, {"pan", p.pan}, {"whole", p.whole}, {"sounds", json::array()}};
    for (auto& s : p.sounds) x["sounds"].push_back({{"track", s.track}, {"kind", (int)s.kind}, {"gain", s.gain}, {"mono", s.mono}});
    if (small < save_.from.small.size() && save_.from.small[small].piece == i) {
      const SmallPart& q = save_.from.small[small++];
      const ClipMix& m = clip_.edit.parts()[(size_t)q.part].mix;
      json gains = json::array();
      for (int k = 0; k < kClipSounds; ++k) gains.push_back(m.loud((ClipSound)k));
      x["wants"] = {{"owner", q.owner}, {"name", narrow(q.name)}, {"session", q.session}, {"from_ms", q.from_ms}, {"to_ms", q.to_ms}, {"gains", gains}};
    }
    w["pieces"].push_back(std::move(x));
  }
  const bool kept = edit_session(fs::path(e->folder) / L"session.json", [&](Session& s) {
    if (!s.extra.contains("clips_waiting") || !s.extra["clips_waiting"].is_array()) s.extra["clips_waiting"] = json::array();
    s.extra["clips_waiting"].push_back(w);
  });
  if (!kept) return toast(L"Couldn\u2019t save that. Is the recording still there?");
  // Nobody is asked for what's on the server already, or for the same seconds twice.
  if (hub_ && !hub_->demo())
    for (auto& q : save_.from.small) {
      if (original_of(q.owner, q.session, q.from_ms, q.to_ms) >= 0) continue;
      ClipAsk ask;
      ask.owner = q.owner;
      ask.session_id = q.session;
      ask.range_start_ms = q.from_ms;
      ask.range_end_ms = q.to_ms;
      for (auto& v : crew().videos)
        if (v.owner == q.owner && v.session_id == q.session) ask.game_id = v.game_id, ask.game = v.game, ask.match_key = v.match_key, ask.start_utc = v.start_utc;
      hub_->run([ask] {
        CrewHub::Answer r;
        r.ok = ask_for_clip(ask, &r.error);
        return r;
      }, [this, who = q.name](const CrewHub::Answer& r) {
        if (!r.ok) toast(L"Couldn\u2019t ask " + who + L": " + widen(r.error));
        hub_->refresh();
      });
    }
  save_.step = 3;
  save_.typing = false;
  save_.file = dst;
  save_.waiting = js(w, "id");
  refresh();
  make_waiting();
}

// Where the wait for one part stands. `video`: their original, if there is one.
LibraryWindow::Wait LibraryWindow::wait_of(const json& wants, int64_t asked_ms, int* video) const {
  const std::string owner = js(wants, "owner"), session = js(wants, "session");
  const int64_t from = ji(wants, "from_ms"), to = ji(wants, "to_ms");
  const int v = original_of(owner, session, from, to);
  if (video) *video = v;
  if (v >= 0) return here(v) ? Wait::Here : Wait::Coming;
  const CrewRequest* last = nullptr;
  for (auto& r : crew().requests)
    if (r.mine && r.owner == owner && r.session_id == session && std::llabs(r.range_start_ms - from) <= kSlack && std::llabs(r.range_end_ms - to) <= kSlack && (!last || r.id > last->id)) last = &r;
  if (last && last->open()) return last->status == "uploading" || last->owner_ok ? Wait::Coming : Wait::Asked;
  if (last && last->status != "approved") return Wait::No;
  if (!crew().ok) return Wait::Asked;  // the server can't be reached now: that says nothing
  return unix_ms() - asked_ms < kSettles ? Wait::Asked : Wait::No;
}

std::wstring LibraryWindow::wait_text(const json& w) const {
  std::vector<std::wstring> asked, coming;
  double part = -1;
  for (auto& p : w.value("pieces", json::array())) {
    if (!p.contains("wants")) continue;
    int v = -1;
    const auto s = wait_of(p["wants"], ji(w, "asked_ms"), &v);
    auto& l = s == Wait::Asked ? asked : coming;
    const auto name = widen(js(p["wants"], "name"));
    if ((s == Wait::Asked || s == Wait::Coming) && std::find(l.begin(), l.end(), name) == l.end()) l.push_back(name);
    if (v >= 0) part = std::max(part, progress_of(v));
  }
  if (!asked.empty()) return L"Waiting for " + listed(asked) + L" to say yes";
  if (!coming.empty()) return listed(coming) + (coming.size() == 1 ? L"\u2019s view is on its way" : L"\u2019s views are on their way") + (part > 0 ? std::format(L", {}%", (int)(part * 100)) : L"");
  return L"Being made now";
}

// Looks at every clip that waits: gets what has arrived on the server, and makes the ones that have everything.
void LibraryWindow::make_waiting(const std::string& now_id) {
  if (making_waiting_ || !hub_) return;
  if (hub_->in_game() && now_id.empty()) return;  // a clip can wait until after the match
  if (entries_.empty() && !looked_for_waiting_ && std::any_of(crew().requests.begin(), crew().requests.end(), [](auto& r) { return r.mine; })) {
    looked_for_waiting_ = true;  // the app just started, and its window wasn't opened yet
    refresh();
  }
  for (const Entry& e : entries_) {
    for (const json& w : waiting_in(e.s)) {
      const std::string id = js(w, "id");
      const bool now = id == now_id;
      if (!now && waited_badly_.contains(id)) continue;  // it failed: only when you ask for it
      bool ready = true;
      std::vector<std::wstring> no;
      RenderJob job;
      ClipSource from;
      std::vector<std::string> gone;
      for (auto& p : w.value("pieces", json::array())) {
        RenderPiece r;
        r.file = widen(js(p, "file"));
        r.from_ms = ji(p, "from_ms");
        r.to_ms = ji(p, "to_ms");
        r.pan = p.value("pan", 0.5f);
        r.whole = p.value("whole", false);
        for (auto& s : p.value("sounds", json::array())) r.sounds.push_back({(int)ji(s, "track"), (ClipSound)std::clamp<int>((int)ji(s, "kind"), 0, kClipSounds - 1), s.value("gain", 1.f), s.value("mono", false)});
        if (p.contains("wants")) {
          const auto& q = p["wants"];
          int v = -1;
          const Wait s = now ? Wait::No : wait_of(q, ji(w, "asked_ms"), &v);
          if (s == Wait::Coming && v >= 0)
            for (int k : parts_of(v)) if (!crew_cached(crew().videos[(size_t)k])) hub_->download(CrewVideo(crew().videos[(size_t)k]), [this] { make_waiting(); });
          if (s == Wait::Asked || s == Wait::Coming) ready = false;
          else if (s == Wait::No && !now) no.push_back(widen(js(q, "name")));
          if (s == Wait::Here) {
            const auto& video = crew().videos[(size_t)v];
            r.file = crew_cache_file(video.id);
            r.from_ms = std::max<int64_t>(0, ji(q, "from_ms") - video.range_start_ms);
            r.to_ms = r.from_ms + ji(q, "to_ms") - ji(q, "from_ms");
            r.sounds.clear();
            const auto gains = q.value("gains", json::array());
            for (auto& t : clip_tracks(video.tracks)) {
              const auto k = (size_t)t.kind;
              r.sounds.push_back({t.track, t.kind, k < gains.size() && gains[k].is_number() ? gains[k].get<float>() : 1.f, t.kind == ClipSound::Mic});
            }
          }
        } else if (std::error_code ec; !fs::exists(r.file, ec)) {
          // The recording went to the archive folder, or its file has another ending now.
          const auto stem = r.file.stem();
          for (auto& f : e.s.files) if (fs::path(widen(f.name)).stem() == stem) r.file = fs::path(e.folder) / widen(f.name);
        }
        const ViewInfo& look = info_of(r.file);
        if (look.w <= 0) gone.push_back(narrow(r.file.filename().wstring()));
        r.picture = look.spans;
        const auto in = picture_at(look.spans, r.from_ms, look.w, look.h);
        if (in.h > from.h) from.w = in.w, from.h = in.h;
        from.kbps = std::max(from.kbps, look.kbps);
        from.fps = std::max(from.fps, look.fps);
        job.pieces.push_back(std::move(r));
      }
      if (!ready) continue;
      const fs::path session = fs::path(e.folder) / L"session.json";
      if (!gone.empty() || job.pieces.empty()) {
        log_warn("a waiting clip can't be made any more: {} is gone", gone.empty() ? "everything" : gone[0]);
        edit_session(session, [&](Session& s) { std::erase_if(s.extra["clips_waiting"].get_ref<json::array_t&>(), [&](auto& x) { return js(x, "id") == id; }); });
        toast(L"The clip \u201c" + widen(js(w, "label")) + L"\u201d can\u2019t be made any more: a video it needs is gone.");
        return refresh();
      }
      if (!no.empty()) toast(listed(no) + (no.size() == 1 ? L"\u2019s view can\u2019t come in full quality. That part" : L"\u2019s views can\u2019t come in full quality. Those parts") + L" of your clip will be the small copy.");
      ClipSaving how;
      how.quality = (ClipQuality)std::clamp((int)ji(w, "quality"), 0, (int)ClipQuality::Small);
      how.format = (ClipFormat)std::clamp((int)ji(w, "format"), 0, (int)ClipFormat::Mkv);
      how.discord = w.value("discord", false);
      if (how.discord) how.format = ClipFormat::Mp4;
      const CropRect k = crop_to_fill(std::max(2, from.w), std::max(2, from.h), 16.0 / 9, 0.5f);
      job.out = plan_clip(how, ji(w, "end_ms") - ji(w, "start_ms"), k.w, k.h, from.fps > 0 ? from.fps : 60, from.kbps, false);
      job.format = how.format;
      job.limit_bytes = how.discord ? kDiscordFreeBytes : 0;
      job.dst = widen(js(w, "file"));
      std::error_code ec;
      fs::create_directories(job.dst.parent_path(), ec);
      const std::wstring base = job.dst.stem().wstring(), ext = job.dst.extension().wstring();
      for (int i = 2; fs::exists(job.dst, ec); ++i) job.dst = job.dst.parent_path() / std::format(L"{} ({}){}", base, i, ext);

      making_waiting_ = true;
      ++exporting_;
      const HWND hw = hwnd_;
      background([job, session, w, id, hw] {
        std::string err;
        RenderResult made;
        const bool ok = guarded("a clip that waited", [&] {
          if (!render_clip(job, nullptr, nullptr, &err, &made)) return false;
          return edit_session(session, [&](Session& s) {
            if (!s.extra.contains("clips") || !s.extra["clips"].is_array()) s.extra["clips"] = json::array();
            s.extra["clips"].push_back({{"file", narrow(job.dst.wstring())}, {"start_ms", ji(w, "start_ms")}, {"end_ms", ji(w, "end_ms")}, {"label", js(w, "label")}, {"audio", js(w, "audio")}});
            if (s.extra.contains("clips_waiting") && s.extra["clips_waiting"].is_array())
              std::erase_if(s.extra["clips_waiting"].get_ref<json::array_t&>(), [&](auto& x) { return js(x, "id") == id; });
          });
        }, false);
        if (ok) log_info("clip saved after waiting for friends: {} ({}, {} bytes)", narrow(job.dst.filename().wstring()), made.encoder, made.bytes);
        else log_warn("a waiting clip wasn't saved: {}", err);
        auto* done = new ClipDone{ok, false, made.bytes, widen(err), id, job.dst.wstring()};
        if (!PostMessageW(hw, WM_CLIP_SAVED, 0, reinterpret_cast<LPARAM>(done))) delete done;
      });
      return;  // one after the other
    }
  }
}

void LibraryWindow::waited_clip(const ClipDone& d) {
  --exporting_;
  making_waiting_ = false;
  const fs::path file = d.file;
  if (save_.open && save_.step == 3 && save_.waiting == d.waited) {
    if (d.ok) save_.step = 2, save_.file = file, save_.bytes = d.bytes;
    else save_.step = 0;
  } else if (d.ok) {
    toast(L"Your clip is ready: " + file.filename().wstring());
    if (hub_ && hub_->on_notify && !IsWindowVisible(hwnd_)) hub_->on_notify(L"Your clip is ready", file.stem().wstring() + L", with your friends\u2019 views in full quality.");
  }
  if (!d.ok) {
    toast(L"Couldn\u2019t make the clip" + (d.why.empty() ? std::wstring() : L": " + d.why) + L". It\u2019s still in the list, so you can try again.");
    waited_badly_.insert(d.waited);
  }
  refresh();
  if (d.ok) make_waiting();
}

void LibraryWindow::drop_waiting(int i) {
  const Entry* e = match();
  if (!e || i < 0 || i >= (int)waiting_in(e->s).size()) return;
  const json w = waiting_in(e->s)[(size_t)i];
  const std::string id = js(w, "id");
  edit_session(fs::path(e->folder) / L"session.json", [&](Session& s) {
    if (s.extra.contains("clips_waiting") && s.extra["clips_waiting"].is_array()) std::erase_if(s.extra["clips_waiting"].get_ref<json::array_t&>(), [&](auto& x) { return js(x, "id") == id; });
  });
  // Nobody has to say yes to it any more.
  if (hub_ && !hub_->demo())
    for (auto& p : w.value("pieces", json::array())) {
      if (!p.contains("wants")) continue;
      for (auto& r : crew().requests)
        if (r.mine && r.open() && r.owner == js(p["wants"], "owner") && r.session_id == js(p["wants"], "session") && std::llabs(r.range_start_ms - ji(p["wants"], "from_ms")) <= kSlack)
          hub_->call("POST", std::format("/api/requests/{}/cancel", r.id), json::object(), [this](const CrewHub::Answer&) { hub_->refresh(); });
    }
  toast(L"That clip won\u2019t be made");
  refresh();
}

}  // namespace gl::ui
