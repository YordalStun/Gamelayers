// Getting into a crew: Connect (self-hosted or cloud), joining with an invite,
// setting up a new server as its owner, another PC of yours, and signing in.
#include <algorithm>
#include <format>
#include "gl/log.h"
#include "gl/util.h"
#include "ui/crew_view.h"
#include "ui/mark.h"

namespace gl::ui {
using nlohmann::json;

float CrewView::form_note(float x, float y, float w) {
  if (form_error_.empty()) return 0;
  const float h = cv_.para_height(form_error_, w, 13.5f);
  cv_.para(form_error_, {x, y, x + w, y + h + 4}, 13.5f, busy_ ? kMuted : kGold);
  return h + 12;
}

// ---------------------------------------------------------------- Connect

void CrewView::paint_connect() {
  if (replacing_) {
    link(x_, y_ - 6, L"\u2039  Back", [this] { replacing_ = false; form_error_.clear(); drop_boxes(); });
    y_ += 26;
  }
  draw_mark(cv_.rt(), {x_, y_, x_ + 46, y_ + 46});
  cv_.text(L"Connect with your crew", {x_ + 60, y_ - 2, x_ + w_, y_ + 32}, 26, kText, 1, DWRITE_FONT_WEIGHT_BOLD);
  cv_.text(L"See who\u2019s online, watch each other\u2019s view of a match, and ask for clips.", {x_ + 60, y_ + 32, x_ + w_, y_ + 54}, 14, kMuted);
  y_ += 80;

  // Self-hosted
  {
    const float in = 26, x = x_ + in, w = w_ - 2 * in;
    const std::wstring what = L"The crew\u2019s videos stay on a PC or small server that one of you looks after. Paste the line your friend sent you. "
                              L"It looks like  friends.example.net/K7QF-9TMB-X4/\u2026";
    const float th = cv_.para_height(what, w, 14);
    const float eh = form_error_.empty() ? 0 : cv_.para_height(form_error_, w, 13.5f) + 12;
    const float h = 58 + th + 18 + 44 + 14 + eh + 44;
    D2D1_RECT_F r = card(x_, y_, w_, h);
    cv_.hgrad({r.left, r.top + 18, r.left + 3, r.bottom - 18}, kCyan, kViolet, 1, 1.5f);
    cv_.stroke(r, 0xFFFFFF, 0.08f, 14);
    float y = r.top + 20;
    cv_.text(L"Self-hosted", {x, y, x + w, y + 28}, 19, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    y += 36;
    cv_.para(what, {x, y, x + w, y + th + 4}, 14, kMuted);
    y += th + 16;
    const std::wstring go = busy_ ? L"Checking\u2026" : L"Continue";
    const float bw = button_width(go);
    box("invite", {x, y, x + w - bw - 14, y + 42}, L"Paste the line here", false, L"", 2000);
    Click check = busy_ ? Click{} : Click([this] { check_invite(); });
    button(x + w, y + 6, go, Look::Main, check, true);
    enter_ = check;
    y += 54;
    y += form_note(x, y, w);
    link(x, y, L"I have a setup file (.gl-cert) instead", [this] { if (on_setup_file) on_setup_file(); });
    y_ = r.bottom + 16;
  }

  // Cloud
  {
    D2D1_RECT_F r = card(x_, y_, w_, 88);
    cv_.stroke(r, 0xFFFFFF, 0.05f, 14);
    cv_.text(L"Cloud", {r.left + 26, r.top + 16, r.right - 180, r.top + 44}, 19, kMuted, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    cv_.text(L"We\u2019d run the server for you: nothing to set up.", {r.left + 26, r.top + 46, r.right - 26, r.top + 68}, 14, kMuted, 0.8f);
    D2D1_RECT_F tag{r.right - 146, r.top + 18, r.right - 22, r.top + 44};
    cv_.fill(tag, 0xFFFFFF, 0.08f, 13);
    cv_.text(L"Coming later", tag, 12.5f, kMuted, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    y_ = r.bottom + 26;
  }

  // Nobody has one yet
  cv_.text(L"Nobody in your crew has a server yet?", {x_, y_, x_ + w_, y_ + 24}, 15, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  y_ += 30;
  const wchar_t* steps[] = {
      L"Put Lobby Tapes Server on a PC that stays on, or on a small rented one, and start gl_server.",
      L"It shows one line. Copy it and paste it above: that makes you the owner of the crew.",
      L"Send your friends the invite from your Crew page. They paste it here too."};
  for (int i = 0; i < 3; ++i) {
    cv_.circle({x_ + 11, y_ + 11}, 11, kPanel2);
    cv_.text(std::to_wstring(i + 1), {x_, y_, x_ + 22, y_ + 22}, 12.5f, kCyan, 1, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    const float h = cv_.para_height(steps[i], w_ - 36, 13.5f);
    cv_.para(steps[i], {x_ + 34, y_ + 1, x_ + w_, y_ + h + 6}, 13.5f, kMuted);
    y_ += std::max(24.f, h) + 10;
  }
}

void CrewView::check_invite() {
  std::string why;
  const auto inv = parse_invite(narrow(typed("invite")), &why);
  if (!inv) return fail(widen(why), "invite");
  invite_ = *inv;
  form_error_ = L"Checking " + widen(inv->address()) + L"\u2026";
  busy_ = true;
  auto info = std::make_shared<JoinInfo>();
  hub_->run([info, inv = *inv] {
    CrewHub::Answer a;
    a.ok = JoinDoor(inv).lookup(info.get(), &a.error);
    return a;
  }, [this, info](const CrewHub::Answer& a) {
    if (!a.ok) return fail(widen(a.error));
    busy_ = false;
    form_error_.clear();
    info_ = *info;
    if (info_.kind == "crew" && info_.seats_left <= 0)
      return fail(widen(info_.crew) + L" is full right now. Ask its owner to make room, then try again.");
    join_ = Join::Form;
    scroll_ = 0;
    drop_boxes();
    redraw();
    UpdateWindow(hwnd_);
    focus(info_.kind == "device" ? "password" : info_.kind == "setup" && info_.crew.empty() ? "crew" : "name");
  });
  redraw();
}

// ---------------------------------------------------------------- the form behind the invite

void CrewView::paint_join() {
  link(x_, y_ - 6, L"\u2039  Back", [this] { join_ = Join::Choose; form_error_.clear(); form_bad_.clear(); drop_boxes(); });
  y_ += 30;
  const bool owner = info_.kind == "setup", device = info_.kind == "device";
  const std::wstring crew = widen(info_.crew);
  std::wstring head, sub;
  if (owner) {
    head = L"Set up your crew";
    sub = L"This makes you its owner: you invite people and look after the server from the Admin pages here in the app.";
  } else if (device) {
    head = L"Welcome back, " + widen(info_.name);
    sub = L"Type the password you use for " + crew + L" and this PC is connected too.";
  } else {
    head = L"Join " + crew;
    std::wstring who;
    const size_t n = info_.members.size();
    for (size_t i = 0; i < n && i < 4; ++i) who += (i == 0 ? L"" : i + 1 == std::min<size_t>(n, 4) && n <= 4 ? L" and " : L", ") + widen(info_.members[i]);
    if (n > 4) who += std::format(L" and {} more", n - 4);
    sub = n == 0 ? L"You\u2019re the first one here." : who + (n == 1 ? L" is already in." : L" are already in.");
  }
  cv_.text(head, {x_, y_, x_ + w_, y_ + 40}, 26, kText, 1, DWRITE_FONT_WEIGHT_BOLD);
  y_ += 42;
  note(sub, kMuted, 14);
  y_ += 12;

  const float in = 26, gap = 20, x = x_ + in, w = w_ - 2 * in, half = (w - gap) / 2;
  const bool ask_crew = owner && info_.crew.empty();
  float h = 24 + (device ? 84 : (ask_crew ? 88 : 0) + 88 + 22 + 88) + (form_error_.empty() ? 0 : cv_.para_height(form_error_, w, 13.5f) + 12) + 30 + 24;
  D2D1_RECT_F r = card(x_, y_, w_, h);
  cv_.stroke(r, 0xFFFFFF, 0.08f, 14);
  float y = r.top + 22;
  if (device) {
    labelled_box("password", x, y, half, L"Your password", L"", true);
    y += 84;
  } else {
    if (ask_crew) {
      labelled_box("crew", x, y, w, L"Crew name", L"Night Owls", false, L"", 40);
      y += 88;
    }
    labelled_box("name", x, y, half, L"Your name", L"What the crew sees", false, L"", 24);
    labelled_box("user", x + half + gap, y, half, L"User name", L"For signing in", false, L"", 32);
    y += 68;
    cv_.text(L"You can change it whenever you like.", {x, y, x + half, y + 20}, 12.5f, kMuted);
    cv_.text(L"Letters, numbers, dots and dashes. This one stays.", {x + half + gap, y, x + w, y + 20}, 12.5f, kMuted);
    y += 42;
    labelled_box("password", x, y, half, L"Password", L"At least 8 characters", true);
    labelled_box("again", x + half + gap, y, half, L"Password again", L"", true);
    y += 88;
  }
  y += form_note(x, y - 4, w);
  Click go = busy_ ? Click{} : Click([this] { send_join(); });
  button(x + w, y, busy_ ? L"One moment\u2026" : owner ? L"Create the crew" : device ? L"Connect this PC" : L"Join " + (crew.size() > 24 ? L"the crew" : crew), Look::Main, go, true);
  enter_ = go;
  y_ = r.bottom + 14;
  note(L"Connecting to " + widen(invite_.address()) + L". Your password is only sent there, over a secure connection, and kept encrypted on this PC.", kMuted, 12.5f);
}

void CrewView::send_join() {
  JoinForm f;
  const std::string pw = narrow(typed("password"));
  if (info_.kind != "device") {
    std::string why;
    f.crew_name = trim(narrow(typed("crew")));
    f.username = trim(narrow(typed("user")));
    f.display_name = tidy_display_name(narrow(typed("name")), &why);
    if (info_.kind == "setup" && info_.crew.empty() && f.crew_name.empty()) return fail(L"Give your crew a name.", "crew");
    if (f.display_name.empty()) return fail(widen(why), "name");
    if (!valid_username(f.username)) return fail(L"User names are 2 to 32 letters, numbers, dots or dashes, without spaces.", "user");
    if (pw.size() < 8) return fail(L"Use a password of at least 8 characters.", "password");
    if (narrow(typed("again")) != pw) return fail(L"The two passwords aren\u2019t the same.", "again");
  } else if (pw.empty()) {
    return fail(L"Type your password.", "password");
  }
  f.password = pw;
  busy_ = true;
  form_error_.clear();
  auto why = std::make_shared<std::string>();
  hub_->run([f, why, inv = invite_] {
    CrewHub::Answer a;
    a.ok = JoinDoor(inv).join(f, why.get(), &a.error);
    return a;
  }, [this, why](const CrewHub::Answer& a) {
    if (a.ok) return connected(info_.kind == "setup" ? L"Your crew is ready. Copy the invite and send it to your friends." : L"You\u2019re in!");
    static const std::map<std::string, std::string> at = {{"wrong_password", "password"}, {"short_password", "password"}, {"bad_username", "user"},
                                                          {"username_taken", "user"}, {"bad_name", "name"}, {"name_taken", "name"}, {"bad_crew_name", "crew"}};
    auto it = at.find(*why);
    fail(widen(a.error), it == at.end() ? "" : it->second);
  });
  redraw();
}

void CrewView::connected(const std::wstring& said) {
  busy_ = replacing_ = false;
  join_ = Join::Choose;
  form_error_.clear();
  form_bad_.clear();
  drop_boxes();
  page_ = Page::Crew;
  scroll_ = 0;
  hub_->refresh();
  if (on_account) on_account();
  toast(said);
}

// ---------------------------------------------------------------- signing in

void CrewView::paint_sign_in() {
  const auto& d = hub_->data();
  y_ += 30;
  title(L"Sign in to your crew", d.error.empty() ? L"This PC is connected, but it doesn\u2019t have your password." : widen(d.error));
  const float in = 26, x = x_ + in, w = std::min(420.f, w_ - 2 * in);
  const float eh = form_error_.empty() ? 0 : cv_.para_height(form_error_, w, 13.5f) + 12;
  D2D1_RECT_F r = card(x_, y_, w_, 22 + 84 + 84 + eh + 54);
  cv_.stroke(r, 0xFFFFFF, 0.08f, 14);
  float y = r.top + 20;
  labelled_box("user", x, y, w, L"User name", L"", false, widen(d.me), 32);
  y += 84;
  labelled_box("password", x, y, w, L"Password", L"", true);
  y += 80;
  y += form_note(x, y, w);
  Click go = busy_ ? Click{} : Click([this] {
    const std::string user = trim(narrow(typed("user"))), pw = narrow(typed("password"));
    if (user.empty()) return fail(L"Type your user name.", "user");
    if (pw.empty()) return fail(L"Type your password.", "password");
    busy_ = true;
    form_error_.clear();
    hub_->run([user, pw] {
      CrewHub::Answer a;
      ServerApi api;
      a.ok = api.open(&a.error) && api.login(user, pw, nullptr, &a.error);
      return a;
    }, [this](const CrewHub::Answer& a) {
      if (a.ok) connected(L"Signed in");
      else fail(L"Couldn\u2019t sign in: " + widen(a.error), "password");
    });
  });
  const float bw = button(x, y, busy_ ? L"Signing in\u2026" : L"Sign in", Look::Main, go);
  enter_ = go;
  link(x + bw + 18, y + 3, L"Use another invite", [this] { replacing_ = true; join_ = Join::Choose; form_error_.clear(); form_bad_.clear(); drop_boxes(); });
  y_ = r.bottom + 14;
  note(L"Forgotten it? The owner of the crew can give you a new one under Admin \u203a People.", kMuted, 13);
}

void CrewView::paint_new_password() {
  y_ += 30;
  title(L"Choose your own password", L"The one you signed in with was only for once.");
  const float in = 26, gap = 20, x = x_ + in, w = w_ - 2 * in, half = (w - gap) / 2;
  const float eh = form_error_.empty() ? 0 : cv_.para_height(form_error_, w, 13.5f) + 12;
  D2D1_RECT_F r = card(x_, y_, w_, 22 + 84 + 84 + eh + 54);
  cv_.stroke(r, 0xFFFFFF, 0.08f, 14);
  float y = r.top + 20;
  labelled_box("old", x, y, half, L"The one you were given", L"", true);
  y += 84;
  labelled_box("new", x, y, half, L"New password", L"At least 8 characters", true);
  labelled_box("again", x + half + gap, y, half, L"New password again", L"", true);
  y += 80;
  y += form_note(x, y, w);
  Click go = busy_ ? Click{} : Click([this] {
    const std::string old = narrow(typed("old")), pw = narrow(typed("new"));
    if (old.empty()) return fail(L"Type the password you were given.", "old");
    if (pw.size() < 8) return fail(L"Use a password of at least 8 characters.", "new");
    if (narrow(typed("again")) != pw) return fail(L"The two passwords aren\u2019t the same.", "again");
    busy_ = true;
    form_error_.clear();
    hub_->run([old, pw] {
      CrewHub::Answer a;
      ServerApi api;
      a.ok = api.open(&a.error) && api.change_password(old, pw, &a.error);
      return a;
    }, [this](const CrewHub::Answer& a) {
      if (a.ok) connected(L"Password changed");
      else fail(L"Not changed: " + widen(a.error), a.error.find("wrong") != std::string::npos ? "old" : "");
    });
  });
  button(x, y, busy_ ? L"Saving\u2026" : L"Save", Look::Main, go);
  enter_ = go;
  y_ = r.bottom + 14;
}

void CrewView::demo_connect(const JoinInfo* info) {
  replacing_ = false;
  form_error_.clear();
  drop_boxes();
  scroll_ = 0;
  if (info) {
    info_ = *info;
    invite_ = Invite{"friends.example.net", 8443, "K7QF-9TMB-X4", "ABCDEFGHJKLMNPQRSTUV"};
    join_ = Join::Form;
  } else {
    join_ = Join::Choose;
  }
  redraw();
}

}  // namespace gl::ui
