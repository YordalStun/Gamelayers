// --screenshots <folder>: fills a temporary recordings folder with sample
// matches, opens the Library and Settings on each page and saves a PNG of
// each. CI runs it on a real Windows machine so the screens can be checked
// without installing anything.
#include "screenshots.h"
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <cmath>
#include <algorithm>
#include <format>
#include <functional>
#include <optional>
#include <random>
#include "gl/log.h"
#include "gl/session.h"
#include "gl/highlights.h"
#include "gl/version.h"
#include "thumbs.h"
#include "gl/themes.h"
#include "ui/backdrop.h"
#include "ui/look.h"
#include "ui/gfx.h"
#include "crew_hub.h"
#include "demo_crew.h"
#include "ui/library.h"
#include "ui/setup.h"
#include "update_fetch.h"
#include "ui/settings.h"
#include "paths.h"
#include "ui/splash.h"
#include "ui/splash_film.h"

namespace gl {
using Microsoft::WRL::ComPtr;

namespace {

void pump(int ms) {
  const DWORD end = GetTickCount() + ms;
  MSG m;
  while (GetTickCount() < end) {
    while (GetTickCount() < end && PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&m);
      DispatchMessageW(&m);
    }
    Sleep(15);
  }
}

bool save_png(HBITMAP bmp, int w, int h, const fs::path& file) {
  ComPtr<IWICImagingFactory> f;
  if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) return false;
  ComPtr<IWICBitmap> wb;
  if (FAILED(f->CreateBitmapFromHBITMAP(bmp, nullptr, WICBitmapIgnoreAlpha, &wb))) return false;
  ComPtr<IWICStream> st;
  ComPtr<IWICBitmapEncoder> enc;
  ComPtr<IWICBitmapFrameEncode> fr;
  WICPixelFormatGUID pf = GUID_WICPixelFormat24bppBGR;
  return SUCCEEDED(f->CreateStream(&st)) && SUCCEEDED(st->InitializeFromFilename(file.c_str(), GENERIC_WRITE)) &&
         SUCCEEDED(f->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) &&
         SUCCEEDED(enc->Initialize(st.Get(), WICBitmapEncoderNoCache)) && SUCCEEDED(enc->CreateNewFrame(&fr, nullptr)) &&
         SUCCEEDED(fr->Initialize(nullptr)) && SUCCEEDED(fr->SetSize(w, h)) && SUCCEEDED(fr->SetPixelFormat(&pf)) &&
         SUCCEEDED(fr->WriteSource(wb.Get(), nullptr)) && SUCCEEDED(fr->Commit()) && SUCCEEDED(enc->Commit());
}

// Every picture that's tried is counted here, so adding one never needs a number changed at the end.
int g_tried = 0;
void noted(const std::string& name, bool saved) {
  ++g_tried;
  log_info("screenshot {} {}", name, saved ? "saved" : "FAILED");
}

bool shoot(HWND hwnd, const fs::path& file) {
  ui::look_moves();  // the theme's picture is there, and its colours
  RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
  pump(400);
  RECT r;
  GetWindowRect(hwnd, &r);
  const int w = r.right - r.left, h = r.bottom - r.top;
  HDC screen = GetDC(nullptr);
  HDC dc = CreateCompatibleDC(screen);
  HBITMAP bmp = CreateCompatibleBitmap(screen, w, h);
  HGDIOBJ old = SelectObject(dc, bmp);
  // Wine can't print a Direct2D window, but there it's in plain sight on the test screen.
  static const bool wine = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != nullptr;
  BOOL ok = wine ? BitBlt(dc, 0, 0, w, h, screen, r.left, r.top, SRCCOPY) : PrintWindow(hwnd, dc, 2 /*PW_RENDERFULLCONTENT*/);
  SelectObject(dc, old);
  DeleteDC(dc);
  ReleaseDC(nullptr, screen);
  bool saved = ok && save_png(bmp, w, h, file);
  DeleteObject(bmp);
  noted(narrow(file.filename().wstring()), saved);
  return saved;
}

// A made-up game frame: sky, ground, a few shapes, so pictures look like pictures.
void fake_frame(const fs::path& file, int w, int h, uint32_t seed) {
  std::mt19937 rng(seed);
  auto rnd = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); };
  HBITMAP bmp = ui::render_dib(w, h, [&](ID2D1RenderTarget* rt) {
    const UINT32 skies[] = {0x1E3A5F, 0x3B1E5F, 0x12403A, 0x4A2A12, 0x16233F};
    const UINT32 grounds[] = {0x2F5D3A, 0x4B3A28, 0x2B4F5E, 0x3D2F5A, 0x5A4632};
    ComPtr<ID2D1SolidColorBrush> b;
    rt->CreateSolidColorBrush(ui::rgb(skies[seed % 5]), &b);
    rt->FillRectangle({0, 0, (float)w, (float)h}, b.Get());
    b->SetColor(ui::rgb(grounds[(seed / 5) % 5]));
    rt->FillRectangle({0, h * 0.55f, (float)w, (float)h}, b.Get());
    for (int i = 0; i < 14; ++i) {
      const UINT32 cols[] = {ui::kCyan, ui::kViolet, ui::kPink, ui::kGold, 0xFFFFFF, 0x22C55E};
      b->SetColor(ui::rgb(cols[i % 6], rnd(0.25f, 0.8f)));
      const float x = rnd(0, (float)w), y = rnd(h * 0.3f, (float)h), r = rnd(h * 0.02f, h * 0.09f);
      rt->FillEllipse({{x, y}, r, r}, b.Get());
    }
    b->SetColor(ui::rgb(0x000000, 0.35f));
    rt->FillRectangle({0, h - h * 0.12f, (float)w, (float)h}, b.Get());
  });
  BITMAP bm;
  GetObject(bmp, sizeof bm, &bm);
  const int stride = (w * 3 + 3) & ~3;
  std::vector<uint8_t> bgr((size_t)stride * h);
  const auto* src = static_cast<const uint8_t*>(bm.bmBits);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
      for (int c = 0; c < 3; ++c) bgr[(size_t)y * stride + x * 3 + c] = src[(size_t)y * bm.bmWidthBytes + x * 4 + c];
  DeleteObject(bmp);
  save_jpeg_bgr(file, bgr.data(), w, h, stride);
}

void make_demo(const fs::path& root) {
  std::error_code ec;
  fs::remove_all(root, ec);
  struct Demo { const char* champ; int k, d, a, cs; const char* res; int mins; int day_ago; };
  const Demo lol[] = {{"Ahri", 9, 2, 11, 212, "Win", 31, 0}, {"Jinx", 4, 7, 6, 188, "Lose", 27, 0},
                      {"Thresh", 1, 4, 22, 41, "Win", 35, 1}, {"Ahri", 12, 3, 8, 230, "Win", 29, 2},
                      {"Yasuo", 6, 9, 3, 170, "Lose", 24, 4}, {"Lux", 7, 1, 14, 160, "Win", 22, 9}};
  SYSTEMTIME now;
  GetLocalTime(&now);
  int n = 0;
  auto add = [&](const std::string& game, const std::string& name, const Demo* d, int day_ago, int mins,
                 const nlohmann::json* cs = nullptr) {
    FILETIME ft;
    SystemTimeToFileTime(&now, &ft);
    ULARGE_INTEGER u{{ft.dwLowDateTime, ft.dwHighDateTime}};
    u.QuadPart -= (ULONGLONG)day_ago * 864'000'000'000ULL + (ULONGLONG)(n * 3) * 36'000'000'000ULL;
    ft = {u.LowPart, u.HighPart};
    SYSTEMTIME t;
    FileTimeToSystemTime(&ft, &t);
    Session s;
    s.id = std::format("{:04}-{:02}-{:02}_{:02}{:02}_{}", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, game);
    s.game_id = game;
    s.game_name = name;
    s.state = SessionState::Complete;
    s.app_build = version_full();
    s.encoder = "h264_nvenc";
    s.started_utc = utc_iso(unix_ms() - (int64_t)day_ago * 86'400'000);
    s.files.push_back({"recording.mp4", 0, (int64_t)mins * 60'000, 2560, 1440});
    s.tracks = default_tracks();
    s.extra["mix_has_mic"] = true;
    s.extra["mix_no_rest"] = true;
    std::mt19937 rng(n * 31 + 7);
    const char* labels[] = {"Kill", "Death", "Assist", "Dragon", "Double kill", "Turret", "Kill", "Baron", "Assist"};
    if (d) {
      for (int i = 0; i < 16; ++i) {
        Marker m;
        m.id = std::format("lol_{}", i);
        m.time_ms = 60'000 + (int64_t)(rng() % (uint32_t)(mins * 60'000 - 90'000));
        m.label = labels[rng() % 9];
        m.weight = (m.label == "Kill" || m.label == "Double kill" || m.label == "Baron") ? "high" : "normal";
        m.source = MarkerSource::Api;
        s.add_marker(m);
      }
      Marker mm;
      mm.id = "m_0001";
      mm.time_ms = mins * 30'000;
      mm.label = "Marked";
      mm.weight = "high";
      s.add_marker(mm);
      s.extra["stats"] = {{"champion", d->champ}, {"kills", d->k}, {"deaths", d->d}, {"assists", d->a}, {"cs", d->cs},
                          {"wards", 18}, {"level", 16}, {"team", "ORDER"}, {"team_kills", d->k + d->a + 6},
                          {"mode", "CLASSIC"}, {"game_time_s", mins * 60}, {"result", d->res}};
    }
    if (cs) {  // Counter-Strike 2: rounds, headshots, bomb
      const char* cl[] = {"Headshot", "Kill", "Death", "Round won", "Round lost", "Bomb planted", "Assist", "Kill", "Round won"};
      for (int i = 0; i < 22; ++i) {
        Marker m;
        m.id = std::format("cs2_{}", i);
        m.time_ms = 45'000 + (int64_t)(rng() % (uint32_t)(mins * 60'000 - 70'000));
        m.label = cl[rng() % 9];
        m.weight = (m.label == "Kill" || m.label == "Headshot") ? "high" : "normal";
        m.source = MarkerSource::Api;
        s.add_marker(m);
      }
      Marker ace;
      ace.id = "cs2_99";
      ace.time_ms = mins * 40'000;
      ace.label = "4K";
      ace.weight = "high";
      ace.source = MarkerSource::Api;
      s.add_marker(ace);
      s.extra["stats"] = *cs;
    }
    if (n < 3) s.extra["lan"] = {{"status", n == 2 ? "waiting" : "uploaded"}};  // from LAN Mode
    s.highlights = build_highlights(s.markers, s.duration_ms(), 30'000, 10'000);
    const fs::path dir = root / widen(s.id);
    fs::create_directories(dir / L"frames", ec);
    fake_frame(dir / L"thumb.jpg", 640, 360, n * 17 + 3);
    auto shots = pick_thumb_times(s.markers, s.duration_ms(), 8);
    nlohmann::json list = nlohmann::json::array();
    for (size_t i = 0; i < shots.size(); ++i) {
      auto f = std::format("frames/{:02}.jpg", i);
      fake_frame(dir / widen(f), 320, 180, n * 17 + 100 + (uint32_t)i);
      list.push_back({{"file", f}, {"time_ms", shots[i].time_ms}, {"label", shots[i].label}});
    }
    s.extra["thumbs"] = list;
    s.extra["thumb"] = "thumb.jpg";
    if (n == 0) s.extra["match_key"] = "demo-match-1";  // friends were in this one
    save_session(dir / L"session.json", s);
    ++n;
  };
  for (auto& d : lol) add("lol", "League of Legends", &d, d.day_ago, d.mins);
  const nlohmann::json cs2[] = {
      {{"map", "de_mirage"}, {"map_name", "Mirage"}, {"mode", "premier"}, {"team", "CT"}, {"kills", 24}, {"deaths", 15},
       {"assists", 6}, {"mvps", 5}, {"headshots", 13}, {"score", 58}, {"rounds_won", 13}, {"rounds_lost", 9}, {"result", "Win"}},
      {{"map", "de_inferno"}, {"map_name", "Inferno"}, {"mode", "competitive"}, {"team", "T"}, {"kills", 17}, {"deaths", 19},
       {"assists", 4}, {"mvps", 2}, {"headshots", 7}, {"score", 40}, {"rounds_won", 10}, {"rounds_lost", 13}, {"result", "Lose"}},
      {{"map", "de_ancient"}, {"map_name", "Ancient"}, {"mode", "premier"}, {"team", "CT"}, {"kills", 21}, {"deaths", 12},
       {"assists", 8}, {"mvps", 4}, {"headshots", 11}, {"score", 55}, {"rounds_won", 13}, {"rounds_lost", 6}, {"result", "Win"}}};
  add("cs2", "Counter-Strike 2", nullptr, 0, 41, &cs2[0]);
  add("cs2", "Counter-Strike 2", nullptr, 1, 46, &cs2[1]);
  add("cs2", "Counter-Strike 2", nullptr, 5, 35, &cs2[2]);
  add("deeprockgalactic", "Deep Rock Galactic", nullptr, 3, 48);
  add("deeprockgalactic", "Deep Rock Galactic", nullptr, 6, 62);
}

BenchResult sample_test() {
  BenchResult r;
  r.gpu = "Sample graphics card";
  r.hw_encoder = true;
  r.screen_w = 1920; r.screen_h = 1080;
  r.ram_gb = 16; r.disk_mb_s = 480; r.disk_free_gb = 412;
  r.steps = {{"dragon", 1920, 1080, 60, 10000, 240, true, 0, 3.1, true}};
  r.archive = {{"av1", "av1_nvenc", true, 7.5, true, true}, {"vvc", "libvvenc", false, 0.3, true, true}};
  decide(r);
  return r;
}

// Every page of the first setup at rest, then some moments on the way.
int shoot_setup(HINSTANCE inst, const fs::path& out, const Config& cfg, const fs::path& media) {
  using P = ui::SetupWindow::Page;
  ui::SetupWindow win;
  win.create(inst, L"Lobby Tapes", media);
  SetWindowPos(win.hwnd(), HWND_TOP, 40, 40, 1296, 807, SWP_NOACTIVATE);
  const BenchResult r = sample_test();
  BenchResult half = r;
  half.archive.resize(1);
  const ui::BenchView none, running{ui::BenchView::Running, 0.79, L"Shrinking it to H.266", half}, done{ui::BenchView::Done, 1, L"", r};
  JoinInfo crew = demo_invite(), owner = crew;
  crew.name = "Nova";
  owner.kind = "setup";
  owner.crew.clear();
  owner.members.clear();
  const struct { P page; const wchar_t* name; const ui::BenchView* bench; const JoinInfo* info; } all[] = {
      {P::Welcome, L"f01-welcome", &none, nullptr}, {P::Ask, L"f02-ask", &none, nullptr}, {P::Run, L"f03-testing", &running, nullptr},
      {P::Result, L"f04-suggestion", &done, nullptr}, {P::Change, L"f05-change", &done, nullptr}, {P::Quality, L"f06-quality", &none, nullptr},
      {P::Old, L"f07-old-matches", &none, nullptr}, {P::Folders, L"f08-folders", &done, nullptr}, {P::Space, L"f09-space", &done, nullptr},
      {P::Start, L"f10-start", &none, nullptr}, {P::Crew, L"f11-crew", &none, nullptr}, {P::Invite, L"f12-invite", &none, &crew},
      {P::Account, L"f13-account", &none, &crew}, {P::Account, L"f14-owner", &none, &owner}, {P::In, L"f15-in", &none, &crew}};
  int saved = 0;
  auto count = [&](const wchar_t* name, bool ok) {
    saved += ok;
    noted(narrow(name), ok);
  };
  for (auto& s : all) count(s.name, win.shoot(s.page, out / (std::wstring(s.name) + L".png"), cfg, *s.bench, s.info ? *s.info : JoinInfo{}));
  if (fs::exists(media / L"setup-leg1.mp4")) {
    SetEnvironmentVariableW(L"LOBBYTAPES_FILM", L"1");
    count(L"w1-logo-flies-past", win.shoot_walk(P::Welcome, P::Ask, 0.7, out / L"w1-logo-flies-past.png"));
    count(L"w2-screen-ahead", win.shoot_walk(P::Welcome, P::Ask, 2.75, out / L"w2-screen-ahead.png"));
    count(L"w3-into-the-hut", win.shoot_walk(P::Crew, P::Invite, 4.5, out / L"w3-into-the-hut.png"));
    count(L"w4-by-the-fire", win.shoot_walk(P::Account, P::In, 2.0, out / L"w4-by-the-fire.png"));
  }
  ShowWindow(win.hwnd(), SW_HIDE);  // hidden without finishing: nothing is saved
  return saved;
}

}  // namespace

int run_setup_shots(HINSTANCE inst, const fs::path& out, const fs::path& media) {
  std::error_code ec;
  fs::create_directories(out, ec);
  Config cfg = Config::defaults();
  const int n = shoot_setup(inst, out, cfg, media);
  return n == (fs::exists(media / L"setup-leg1.mp4") ? 19 : 15) ? 0 : 1;
}

int run_setup_clicks(HINSTANCE inst, const fs::path& media) {
  using P = ui::SetupWindow::Page;
  const struct { const char* name; std::vector<ui::SetupWindow::Press> presses; std::function<bool(const Config&)> right; } routes[] = {
      {"recommended, without the test, no crew",
       {{P::Welcome, "recommended"}, {P::Ask, "no"}, {P::Result, "use"}, {P::Folders, "next"}, {P::Space, "next"}, {P::Start, "no"}, {P::Crew, "no"}},
       [](const Config& c) { return !c.start_with_windows && !c.archive_enabled && !c.archive_dir.empty() && c.archive_cap_gb >= 5; }},
      {"custom, with a look around the hut",
       {{P::Welcome, "custom"}, {P::Quality, "scuttle"}, {P::Quality, "next"}, {P::Old, "h265"}, {P::Old, "next"}, {P::Folders, "next"}, {P::Space, "back"},
        {P::Folders, "next"}, {P::Space, "next"}, {P::Start, "yes"}, {P::Crew, "yes"}, {P::Invite, "later"}, {P::In, "next"}},
       [](const Config& c) { return c.start_with_windows && c.archive_enabled && c.archive_codec == "hevc" && matching_template(c) && std::string(matching_template(c)->id) == "scuttle"; }}};
  const bool started = ui::starts_with_windows();  // put back as it was afterwards
  int bad = 0;
  for (auto& r : routes) {
    ui::SetupWindow win;
    win.create(inst, L"Lobby Tapes", media);
    Config got;
    win.on_finish = [&](const Config& c) { got = c; };
    std::string said;
    const double t0 = unix_ms() / 1000.0;
    bool ok = win.click_through(Config::defaults(), r.presses, &said);
    if (ok && (!got.welcome_done || !r.right(got))) { ok = false; said = "the choices didn't come out right"; }
    log_info("first setup, {}: {} in {:.0f} s {}", r.name, ok ? "done" : "FAILED", unix_ms() / 1000.0 - t0, said);
    std::printf("%s  %s %s\n", ok ? "ok  " : "FAIL", r.name, said.c_str());
    bad += !ok;
  }
  ui::set_start_with_windows(started);
  return bad;
}

// LOBBYTAPES_LOOK: a theme's folder. Every picture is taken with that theme then, and the picker gets some of its own.
static std::optional<ui::Wear> look_for_tests() {
  wchar_t b[MAX_PATH]{};
  if (!GetEnvironmentVariableW(L"LOBBYTAPES_LOOK", b, MAX_PATH)) return std::nullopt;
  const fs::path dir = b;
  const auto x = themes::read_index(read_file(dir.parent_path() / L"index.json").value_or(""));
  if (x) for (auto& t : x->themes) if (widen(t.id) == dir.filename().wstring()) return ui::Wear{t.id, dir, t.colours, t.moves, t.sounds};
  log_warn("no theme in {}", narrow(dir.wstring()));
  return std::nullopt;
}

static int shoot_picker(ui::LibraryWindow& lib, const ui::Wear& w, const fs::path& out) {
  const auto root = w.folder.parent_path();
  const auto x = themes::read_index(read_file(root / L"index.json").value_or(""));
  std::vector<ui::LibraryWindow::ThemeCard> cards;
  auto wear = [&](const std::string& id) {
    for (auto& t : x->themes) if (t.id == id) return ui::wear({t.id, root / widen(t.id), t.colours, t.moves, t.sounds}, true);
    ui::wear({}, true);
  };
  for (auto& t : x->themes) cards.push_back({t.id, widen(t.name), widen(t.line), root / widen(t.id) / L"library.jpg", t.id != "deep-sea", t.id == "deep-sea", false, 62, {}});
  cards.push_back({"low", L"Low performance", L"Nothing moves, all power for your game", {}, true, false, false, 100, {}});
  std::string taken;
  lib.on_try_theme = wear;
  lib.on_take_theme = [&](const std::string& id) { taken = id; };
  lib.set_themes(cards);
  auto wait = [&](int ms) { for (const DWORD end = GetTickCount() + ms; GetTickCount() < end;) { pump(30); lib.picture_moved(); } };
  int n = 0;
  lib.pick_look(true, false, "");
  wait(3500);
  n += shoot(lib.hwnd(), out / L"t1-pick-a-theme.png");
  PostMessageW(lib.hwnd(), WM_KEYDOWN, VK_RIGHT, 0);
  wait(900);
  n += shoot(lib.hwnd(), out / L"t2-on-the-way.png");
  wait(3000);
  n += shoot(lib.hwnd(), out / L"t3-the-other-one.png");
  lib.pick_look(true, true, "");
  wait(3500);
  n += shoot(lib.hwnd(), out / L"t4-slow-pc.png");
  PostMessageW(lib.hwnd(), WM_KEYDOWN, VK_RETURN, 0);
  wait(300);
  if (taken != "low" || lib.picking()) { log_error("picking a theme with the keyboard didn't work ({})", taken); --n; }
  lib.on_try_theme = nullptr;
  lib.on_take_theme = nullptr;
  return n;
}

// The ways between the pages that this theme has, each a third and two thirds through.
static int shoot_ways(ui::LibraryWindow& lib, const ui::Wear& w, const fs::path& root, HWND settings, const fs::path& out) {
  int n = 0;
  std::string match;
  std::error_code ec;
  for (auto& e : fs::directory_iterator(root, ec))
    if (const auto id = narrow(e.path().filename().wstring()); id.ends_with("_lol") && id > match) match = id;
  lib.always_moves = true;
  auto wait = [&](int ms, const std::function<bool()>& done = nullptr) {
    for (const DWORD end = GetTickCount() + ms; GetTickCount() < end && !(done && done());) { pump(10); lib.picture_moved(); }
  };
  const std::function<void()> to[] = {[&] { lib.show_home(); }, [&] { lib.show_game("lol"); }, [&] { lib.open_match(match); }, [&] { lib.show_crew(); }, [&] { if (settings) lib.show_settings_page(); }};
  auto at = [](const std::string& p) { return (size_t)(std::find(themes::kPlaces.begin(), themes::kPlaces.end(), p) - themes::kPlaces.begin()); };
  for (auto& m : w.moves) {
    if (!settings && (m.from == "settings" || m.to == "settings")) continue;
    lib.always_moves = false;
    to[at(m.from)]();
    wait(6000, [&] { return !lib.on_the_way(); });
    wait(700);
    lib.always_moves = true;
    int i = 0;
    for (const float part : {0.36f, 0.68f}) {
      ui::backdrop().stop_at(part);
      if (!i) to[at(m.to)]();
      wait(6000, [&] { return !lib.on_the_way() || (ui::backdrop().view().masks && std::fabs(ui::backdrop().view().at - part) < 0.03f); });
      if (!lib.on_the_way()) { log_error("the way from {} to {} was over too soon", m.from, m.to); break; }
      n += shoot(lib.hwnd(), out / widen(std::format("w-{}-{}-{}.png", m.from, m.to, ++i)));
    }
    ui::backdrop().stop_at(-1);
    wait(6000, [&] { return !lib.on_the_way(); });
    if (lib.on_the_way()) log_error("the way from {} to {} doesn't end", m.from, m.to);
  }
  lib.always_moves = false;
  return n;
}

int run_screenshots(HINSTANCE inst, const fs::path& out) {
  std::error_code ec;
  fs::create_directories(out, ec);
  const fs::path root = fs::temp_directory_path() / L"LobbyTapesDemo";
  make_demo(root);
  const std::wstring build = widen(version_shown());
  int saved = 0;

  ui::LibraryWindow lib;
  lib.create(inst, root.wstring(), build);
  CrewHub hub;
  ui::CrewView crew;
  {
    std::string start;
    for (auto& e : fs::directory_iterator(root, ec))
      if (auto s = load_session(e.path() / L"session.json"); s && s->extra.value("match_key", "") == "demo-match-1") start = s->started_utc;
    hub.start(inst);
    auto pages = demo_admin();
    pages["/api/played"] = demo_played(start);
    hub.set_demo(demo_crew(start), std::move(pages));
    demo_transfers(hub.transfers());
    crew.create(inst, lib.hwnd(), &hub);
    crew.recordings = [root] { return MatchFolders{root}; };
    lib.set_crew(&hub, &crew);
  }
  lib.set_storage_cap(100);
  lib.on_settings = [] {};
  ui::LibraryStatus st;
  st.recording = L"Watching for games";
  st.server = L"Crew Clips: in sync (both " + widen(build_label()) + L")";
  lib.set_status(st);
  SetWindowPos(lib.hwnd(), HWND_TOP, 40, 40, 1400, 900, SWP_SHOWWINDOW);
  const auto look = look_for_tests();
  if (look) ui::backdrop().start(nullptr, 0);
  lib.show();
  pump(800);
  if (look) {
    saved += shoot_picker(lib, *look, out);
    ui::wear(*look, false);
    pump(1200);
    lib.picture_moved();
  }
  saved += shoot(lib.hwnd(), out / L"1-library-home.png");
  lib.show_game("cs2");
  saved += shoot(lib.hwnd(), out / L"2b-library-cs2.png");
  {
    std::string newest;
    for (auto& e : fs::directory_iterator(root, ec))
      if (e.path().filename().wstring().ends_with(L"_cs2") && narrow(e.path().filename().wstring()) > newest)
        newest = narrow(e.path().filename().wstring());
    lib.open_match(newest);
  }
  saved += shoot(lib.hwnd(), out / L"2c-library-cs2-match.png");
  lib.show_game("lol");
  saved += shoot(lib.hwnd(), out / L"2-library-game.png");
  {
    // The newest League match.
    std::string newest;
    for (auto& e : fs::directory_iterator(root, ec))
      if (e.path().filename().wstring().ends_with(L"_lol") && narrow(e.path().filename().wstring()) > newest)
        newest = narrow(e.path().filename().wstring());
    lib.open_match(newest);
  }
  saved += shoot(lib.hwnd(), out / L"3-library-match.png");
  lib.point_at_timeline(0.42f);  // its label mustn't reach into the video, which would hide it
  saved += shoot(lib.hwnd(), out / L"3a-library-timeline-label.png");
  lib.point_at_timeline(-1);
  // Everyone's view at once: one big and the others next to it, then all the same size.
  lib.show_multicam(false);
  saved += shoot(lib.hwnd(), out / L"3f-library-multicam.png");
  lib.show_multicam(true);
  saved += shoot(lib.hwnd(), out / L"3g-library-multicam-same-size.png");
  lib.hide_multicam();
  // A narrow window: no room beside the video, the crew is a tab.
  SetWindowPos(lib.hwnd(), HWND_TOP, 0, 0, 1040, 780, SWP_SHOWWINDOW);
  lib.show_crew_tab();
  pump(300);
  saved += shoot(lib.hwnd(), out / L"3h-library-crew-tab.png");
  // A short window (like a wide one): the space beside the video shows the crew panel.
  SetWindowPos(lib.hwnd(), HWND_TOP, 0, 0, 1040, 640, SWP_SHOWWINDOW);  // short: the video is height-bound
  pump(300);
  saved += shoot(lib.hwnd(), out / L"3e-library-match-wide.png");
  SetWindowPos(lib.hwnd(), HWND_TOP, 40, 40, 1400, 900, SWP_SHOWWINDOW);
  pump(300);
  // Making a clip: the page, full screen, a small window, and the save window at every step.
  lib.show_clip_editor();
  pump(1200);  // the little pictures of the strip come in the background
  saved += shoot(lib.hwnd(), out / L"3b-library-clip-editor.png");
  lib.show_clip_editor(true, true);
  saved += shoot(lib.hwnd(), out / L"3i-clip-full-screen.png");
  lib.hide_clip_editor();
  for (auto [step, discord, name] : {std::tuple{0, false, L"3j-clip-save.png"}, {0, true, L"3k-clip-save-discord.png"}, {1, true, L"3l-clip-saving.png"}, {2, true, L"3m-clip-saved.png"}}) {
    lib.show_save_window(step, discord);
    pump(200);
    saved += shoot(lib.hwnd(), out / name);
    lib.hide_clip_editor();
  }
  // A clip out of everyone's views: one big, all the same size, and full screen.
  for (auto [full, same, name] : {std::tuple{false, false, L"3q-clip-crew.png"}, {false, true, L"3r-clip-crew-same-size.png"}, {true, false, L"3s-clip-crew-full-screen.png"}}) {
    lib.show_crew_clip(full, same);
    pump(400);
    saved += shoot(lib.hwnd(), out / name);
    lib.hide_clip_editor();
    lib.hide_multicam();
  }
  for (auto [step, name] : {std::pair{0, L"3u-clip-crew-save.png"}, {3, L"3v-clip-crew-waiting.png"}}) {
    lib.show_crew_clip(false, false);
    lib.show_save_window(step, step == 0);
    pump(200);
    saved += shoot(lib.hwnd(), out / name);
    lib.hide_clip_editor();
    lib.hide_multicam();
  }
  SetWindowPos(lib.hwnd(), HWND_TOP, 0, 0, 900, 620, SWP_SHOWWINDOW);  // the smallest it gets
  lib.show_crew_clip(false, false);
  pump(300);
  saved += shoot(lib.hwnd(), out / L"3t-clip-crew-small-window.png");
  lib.hide_clip_editor();
  lib.hide_multicam();
  lib.show_clip_editor();
  pump(300);
  saved += shoot(lib.hwnd(), out / L"3n-clip-small-window.png");
  lib.show_save_window(0, true);
  saved += shoot(lib.hwnd(), out / L"3o-clip-save-small-window.png");
  lib.hide_clip_editor();
  saved += shoot(lib.hwnd(), out / L"3p-library-match-small-window.png");
  SetWindowPos(lib.hwnd(), HWND_TOP, 40, 40, 1400, 900, SWP_SHOWWINDOW);
  pump(300);
  // The crew's pages and the owner's Admin pages.
  {
    using P = ui::CrewView::Page;
    const std::pair<P, const wchar_t*> pages[] = {
        {P::Crew, L"3c-crew.png"}, {P::Clips, L"c2-clips.png"}, {P::Transfers, L"c3-transfers.png"}, {P::You, L"c4-you.png"},
        {P::Overview, L"a1-admin-overview.png"}, {P::People, L"a2-admin-people.png"}, {P::Lan, L"a7-admin-lan.png"}, {P::Storage, L"a3-admin-storage.png"},
        {P::Encoding, L"a4-admin-encoding.png"}, {P::Address, L"a5-admin-address.png"}, {P::Log, L"a6-admin-log.png"}};
    for (auto& [page, name] : pages) {
      lib.show_crew(page);
      pump(150);
      saved += shoot(lib.hwnd(), out / name);
    }
    lib.show_crew(P::Overview);
    crew.demo_scroll(9999);
    saved += shoot(lib.hwnd(), out / L"a1b-admin-server-version.png");
    lib.show_crew(P::Crew);
    crew.demo_scroll(9999);
    saved += shoot(lib.hwnd(), out / L"c1-crew-below.png");
    lib.show_crew(P::Encoding);
    crew.demo_scroll(9999);
    saved += shoot(lib.hwnd(), out / L"a4b-admin-encoding-below.png");
    lib.show_crew(P::Storage);
    crew.demo_tick({"f1", "f2"});
    crew.demo_scroll(420);
    saved += shoot(lib.hwnd(), out / L"a3b-admin-storage-ticked.png");
    lib.show_crew(P::Crew);
    crew.demo_ask("ana");
    saved += shoot(lib.hwnd(), out / L"c5-ask.png");
    // LAN Mode: at the party, and at home while the others are there.
    lib.show_crew(P::Crew);
    CrewData there = hub.data(), before = there;
    for (auto& m : there.members) m.lan = m.state != "offline";
    hub.set_demo(there, {});
    crew.set_lan({true, true, 1, 3543348019});
    saved += shoot(lib.hwnd(), out / L"c6-crew-lan-mode.png");
    hub.set_demo(before, {});
    crew.set_lan({false, true, 0, 0});
    saved += shoot(lib.hwnd(), out / L"c7-crew-lan-mode-elsewhere.png");
    crew.set_lan({});
    // Before joining: the two ways to connect, then the form behind an invite.
    CrewData none;
    hub.set_demo(none, {});
    crew.demo_connect(nullptr);
    saved += shoot(lib.hwnd(), out / L"j1-connect.png");
    const JoinInfo inv = demo_invite();
    crew.demo_connect(&inv);
    saved += shoot(lib.hwnd(), out / L"j2-join.png");
    JoinInfo own;
    own.kind = "setup";
    crew.demo_connect(&own);
    saved += shoot(lib.hwnd(), out / L"j3-owner.png");
    none.configured = true;
    none.me = "sam";
    hub.set_demo(none, {});
    saved += shoot(lib.hwnd(), out / L"j4-sign-in.png");
  }
  // The game pack store, when the packs are at hand (LOBBYTAPES_PACKS: the packs folder of the source).
  wchar_t from[MAX_PATH] = {};
  if (GetEnvironmentVariableW(L"LOBBYTAPES_PACKS", from, MAX_PATH)) {
    const fs::path here = root / L"packs-here";
    for (const wchar_t* id : {L"minecraft", L"f1-25", L"dota-2"}) {
      fs::create_directories(here / id, ec);
      fs::copy_file(fs::path(from) / id / L"pack.json", here / id / L"pack.json", fs::copy_options::overwrite_existing, ec);
    }
    PackStore store(here, from);
    store.heard_now("minecraft");
    ui::PacksView packs;
    packs.create(inst, lib.hwnd(), &store);
    lib.set_packs_view(&packs);
    lib.show_packs();
    saved += shoot(lib.hwnd(), out / L"p1-packs.png");
    packs.demo_search(L"rally");
    pump(100);
    saved += shoot(lib.hwnd(), out / L"p2-packs-search.png");
    packs.demo_search(L"");
    lib.show_packs("f1-25");
    saved += shoot(lib.hwnd(), out / L"p3-pack-guide.png");
    packs.demo_scroll(420);
    saved += shoot(lib.hwnd(), out / L"p4-pack-guide-below.png");
    lib.show_packs("minecraft");
    saved += shoot(lib.hwnd(), out / L"p5-pack.png");
    lib.show_packs("forza-horizon-6");
    saved += shoot(lib.hwnd(), out / L"p6-pack-not-here.png");
    lib.show_game("");
    lib.offer_pack("rocket-league", L"Rocket League\u00ae", L"Goals, saves, demolitions and the score");
    saved += shoot(lib.hwnd(), out / L"p7-pack-offer.png");
    lib.offer_pack("", L"", L"");
    // A recording that a pack told us about.
    {
      Session s;
      s.id = "2026-01-02_2010_rocketleague";
      s.game_id = "rocketleague";
      s.game_name = "Rocket League\u00ae";
      s.state = SessionState::Complete;
      s.started_utc = "2026-01-02T19:10:00Z";
      s.app_build = version_full();
      s.encoder = "h264_nvenc";
      s.files.push_back({"recording.mp4", 0, 14 * 60'000, 1920, 1080});
      s.tracks = default_tracks();
      const std::tuple<int, const char*, const char*, bool> moments[] = {{70, "Goal!", "goal", true}, {150, "Epic Save", "stat", true}, {200, "Goal by Ann", "goal_other", false},
        {260, "Demolished by Cy", "death", false}, {330, "Goal!", "goal", true}, {375, "Won the match", "end", true}, {520, "Goal by Cy", "goal_other", false}, {690, "Goal!", "goal", true}, {770, "Lost the match", "end", false}};
      int n = 0;
      for (auto& [at, label, kind, high] : moments) {
        Marker m;
        m.id = std::format("pk_{:04}", ++n);
        m.time_ms = at * 1000;
        m.label = label;
        m.weight = high ? "high" : "normal";
        m.source = MarkerSource::Api;
        m.detail = {{"kind", kind}};
        s.add_marker(m);
      }
      s.extra["pack"] = {{"id", "rocket-league"}, {"version", 1}};
      s.extra["stats"] = {{"goals", 3}, {"assists", 1}, {"saves", 4}, {"shots", 7}, {"demos", 1}, {"score", 640}, {"won", 0}};
      const fs::path dir = root / widen(s.id);
      fs::create_directories(dir, ec);
      save_session(dir / L"session.json", s);
      lib.open_match(s.id);
      saved += shoot(lib.hwnd(), out / L"p8-pack-recording.png");
      lib.show_game("");
      fs::remove_all(dir, ec);
      lib.refresh();
    }
    lib.set_packs_view(nullptr);
    DestroyWindow(packs.hwnd());
  }
  Config cfg = Config::defaults();
  {
    // Settings as a page of the Library (how the app shows them).
    ui::SettingsWindow inset;
    inset.create(inst, build, lib.hwnd());
    inset.set_server_text(L"Crew Clips: in sync (both " + widen(build_label()) + L")", true);
    lib.set_settings_view(inset.hwnd());
    inset.show(cfg, 0);
    lib.show_settings_page();
    pump(300);
    saved += shoot(lib.hwnd(), out / L"3d-settings-in-library.png");
    if (look) saved += shoot_ways(lib, *look, root, inset.hwnd(), out);
    lib.close_settings_page();
    lib.set_settings_view(nullptr);
  }
  ShowWindow(lib.hwnd(), SW_HIDE);

  ui::SettingsWindow set;
  set.create(inst, build);
  set.set_server_text(L"Crew Clips: in sync (both " + widen(build_label()) + L")", true);
  SetWindowPos(set.hwnd(), HWND_TOP, 40, 40, 1100, 780, SWP_SHOWWINDOW);
  set.set_update(L"Build 140 is ready. It takes a few seconds.", true, false);
  const wchar_t* names[] = {L"4-settings-recording.png", L"5-settings-audio.png", L"6-settings-hotkeys.png",
                            L"7-settings-games.png", L"8-settings-storage.png", L"9-settings-server.png",
                            L"10-settings-about.png", L"11-settings-look.png"};
  for (int p = 0; p < 8; ++p) {
    set.show(cfg, p);
    saved += shoot(set.hwnd(), out / names[p]);
  }
  // The PC test card: asking, running, and a sample result.
  {
    BenchResult r;
    r.gpu = "Sample graphics card";
    r.hw_encoder = true;
    r.screen_w = 2560; r.screen_h = 1440;
    r.ram_gb = 16; r.disk_mb_s = 500; r.disk_free_gb = 400;
    r.steps = {{"baron", 2560, 1440, 60, 16000, 96, false}, {"dragon", 1920, 1080, 60, 10000, 240, true, 0, 3.1, true}};
    r.archive = {{"av1", "av1_nvenc", true, 8.2, true, true}, {"vvc", "libvvenc", false, 0.3, true, false}};
    decide(r);
    set.show(cfg, 0);
    set.set_bench({ui::BenchView::Ask, 0, L"", {}});
    saved += shoot(set.hwnd(), out / L"4b-settings-pc-test-ask.png");
    set.set_bench({ui::BenchView::Running, 0.66, L"Shrinking it to AV1", {}});
    saved += shoot(set.hwnd(), out / L"4c-settings-pc-test-running.png");
    Config other = cfg;
    apply_template(other, quality_templates()[1]);
    set.show(other, 0);
    set.set_bench({ui::BenchView::Done, 1, L"", r});
    saved += shoot(set.hwnd(), out / L"4d-settings-pc-test-result.png");
  }
  ShowWindow(set.hwnd(), SW_HIDE);
  if (look) ui::wear({}, false), pump(700), ui::look_moves();  // the first setup has a look of its own

  saved += shoot_setup(inst, out, cfg, L"");  // without the film: that one is shot on its own
  fs::remove_all(root, ec);
  // The splash: the app's own, and the small setup's while it works or can't.
  {
    ui::SplashView opening, getting, installing, offline;
    opening.t = getting.t = installing.t = offline.t = 1.2f;
    opening.line = widen(version_name()) + L" \u00b7 " + widen(build_label());
    opening.progress = 0.8f;
    getting.working = installing.working = getting.can_close = offline.can_close = true;
    getting.line = L"Getting Lobby Tapes \u00b7 4.2 of 9.6 MB";
    getting.progress = 0.41f;
    installing.line = L"Updating to build 140";
    installing.progress = 0.94f;
    offline.line = L"No internet";
    offline.trouble = L"It's needed once, to download Lobby Tapes. After that, recording works without it.";
    // The app's own, with its film at the moment the tape lies still, and drawn, early on, for when the film isn't there.
    ui::SplashView film = opening, falling = opening;
    const auto play = ui::splash_film(paths::exe_dir() / L"splash.mp4");
    for (int i = 0; play && i <= 36; ++i) film.film = play(i / 30.f), Sleep(15);
    falling.t = 0.42f;
    falling.progress = 0.3f;
    const std::pair<const ui::SplashView*, const wchar_t*> looks[] = {
        {&film, L"s0-splash-film.png"}, {&falling, L"s1-splash-falling.png"}, {&opening, L"s1-splash.png"}, {&getting, L"s2-setup-getting.png"}, {&installing, L"s3-setup-updating.png"}, {&offline, L"s4-setup-offline.png"}};
    for (auto& [v, name] : looks) {
      const int w = ui::kSplashW * 2, h = ui::kSplashH * 2;
      HBITMAP bmp = ui::render_dib(w, h, [&](ID2D1RenderTarget* rt) {
        rt->Clear(ui::rgb(0x2A2D3A));
        ui::draw_splash(rt, *v, 2);
      });
      const bool ok = save_png(bmp, w, h, out / name);
      DeleteObject(bmp);
      noted(narrow(name), ok);
      saved += ok;
    }
  }
  // "Restart to update" in the header.
  st.update_ready = true;
  lib.set_status(st);
  SetWindowPos(lib.hwnd(), HWND_TOP, 40, 40, 1400, 900, SWP_SHOWWINDOW);
  lib.show_game("lol");
  saved += shoot(lib.hwnd(), out / L"s5-restart-to-update.png");
  return saved == g_tried ? 0 : 1;
}

}  // namespace gl
