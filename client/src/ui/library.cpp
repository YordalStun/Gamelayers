#include "ui/library.h"
#include <commctrl.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <uxtheme.h>
#include <algorithm>
#include <format>
#include "gl/util.h"
#include "ui/gfx.h"
#include "../guard.h"

namespace gl::ui {
namespace {
constexpr int kHeader = 84, kPad = 14, kBtnH = 30;
enum { ID_LIST = 100, ID_MARKERS, ID_PLAY, ID_FOLDER, ID_ROOT, ID_REFRESH };
COLORREF cr(UINT32 c) { return RGB((c >> 16) & 255, (c >> 8) & 255, c & 255); }

std::wstring w(const std::string& s) { return widen(s); }

uint64_t folder_bytes(const fs::path& p) {
  uint64_t n = 0;
  std::error_code ec;
  for (auto& e : fs::directory_iterator(p, ec))
    if (e.is_regular_file(ec)) n += e.file_size(ec);
  return n;
}

std::wstring when(const Session& s) {
  // Folder ids start with the local start time: 2026-12-20_2114
  if (s.id.size() >= 15) return w(s.id.substr(0, 10) + " " + s.id.substr(11, 2) + ":" + s.id.substr(13, 2));
  return w(s.started_utc);
}

std::wstring state_text(const Session& s) {
  switch (s.state) {
    case SessionState::Recording: return L"Recording";
    case SessionState::Recovered: return L"Recovered";
    default: return s.kept ? L"Kept" : L"Saved";
  }
}
}  // namespace

void LibraryWindow::create(HINSTANCE inst, const std::wstring& root, const std::wstring& build) {
  inst_ = inst;
  root_ = root;
  build_ = build;
  bg_ = CreateSolidBrush(cr(kNight));
  WNDCLASSEXW wc{sizeof(wc)};
  wc.lpfnWndProc = proc;
  wc.hInstance = inst;
  wc.lpszClassName = L"GameLayersLibrary";
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hbrBackground = bg_;
  wc.hIcon = make_app_icon(32);
  wc.hIconSm = make_app_icon(16);
  RegisterClassExW(&wc);
  hwnd_ = CreateWindowExW(0, L"GameLayersLibrary", (L"Game Layers \u2014 " + build).c_str(), WS_OVERLAPPEDWINDOW,
                          CW_USEDEFAULT, CW_USEDEFAULT, 1080, 680, nullptr, nullptr, inst, this);
}

void LibraryWindow::show() {
  if (!hwnd_) return;
  refresh();
  ShowWindow(hwnd_, IsIconic(hwnd_) ? SW_RESTORE : SW_SHOW);
  SetForegroundWindow(hwnd_);
}

LRESULT CALLBACK LibraryWindow::proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
  if (m == WM_NCCREATE) {
    auto* self = static_cast<LibraryWindow*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
    self->hwnd_ = h;
    SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
  }
  auto* self = reinterpret_cast<LibraryWindow*>(GetWindowLongPtrW(h, GWLP_USERDATA));
  if (!self) return DefWindowProcW(h, m, wp, lp);
  return guarded("library window", [&] { return self->handle(m, wp, lp); }, LRESULT{0});
}

LRESULT LibraryWindow::handle(UINT m, WPARAM wp, LPARAM lp) {
  switch (m) {
    case WM_CREATE: {
      BOOL dark = TRUE;
      DwmSetWindowAttribute(hwnd_, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof dark);
      NONCLIENTMETRICSW ncm{sizeof(ncm)};
      SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0);
      ncm.lfMessageFont.lfHeight = -15;
      font_ = CreateFontIndirectW(&ncm.lfMessageFont);
      auto make_list = [&](int id) {
        HWND l = CreateWindowExW(0, WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                                 0, 0, 10, 10, hwnd_, (HMENU)(INT_PTR)id, inst_, nullptr);
        ListView_SetExtendedListViewStyle(l, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
        SetWindowTheme(l, L"DarkMode_Explorer", nullptr);
        SetWindowTheme(ListView_GetHeader(l), L"DarkMode_ItemsView", nullptr);
        ListView_SetBkColor(l, cr(kPanel));
        ListView_SetTextBkColor(l, cr(kPanel));
        ListView_SetTextColor(l, cr(kText));
        SendMessageW(l, WM_SETFONT, (WPARAM)font_, TRUE);
        return l;
      };
      list_ = make_list(ID_LIST);
      markers_ = make_list(ID_MARKERS);
      const wchar_t* cols[] = {L"When", L"Game", L"Length", L"Markers", L"Highlights", L"Size", L"Status"};
      const int widths[] = {150, 150, 80, 80, 90, 90, 90};
      for (int i = 0; i < 7; ++i) {
        LVCOLUMNW c{LVCF_TEXT | LVCF_WIDTH};
        c.pszText = const_cast<wchar_t*>(cols[i]);
        c.cx = widths[i];
        ListView_InsertColumn(list_, i, &c);
      }
      const wchar_t* mcols[] = {L"Time", L"Marker", L"From"};
      const int mw[] = {70, 150, 70};
      for (int i = 0; i < 3; ++i) {
        LVCOLUMNW c{LVCF_TEXT | LVCF_WIDTH};
        c.pszText = const_cast<wchar_t*>(mcols[i]);
        c.cx = mw[i];
        ListView_InsertColumn(markers_, i, &c);
      }
      auto btn = [&](const wchar_t* t, int id) {
        HWND b = CreateWindowExW(0, L"BUTTON", t, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 10, 10, hwnd_,
                                 (HMENU)(INT_PTR)id, inst_, nullptr);
        SetWindowTheme(b, L"DarkMode_Explorer", nullptr);
        SendMessageW(b, WM_SETFONT, (WPARAM)font_, TRUE);
        return b;
      };
      btn_play_ = btn(L"Play", ID_PLAY);
      btn_folder_ = btn(L"Show in folder", ID_FOLDER);
      btn_root_ = btn(L"Open recordings", ID_ROOT);
      btn_refresh_ = btn(L"Refresh", ID_REFRESH);
      return 0;
    }
    case WM_SIZE: layout(); return 0;
    case WM_PAINT: paint(); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_CTLCOLORBTN: return (LRESULT)bg_;
    case WM_CLOSE: ShowWindow(hwnd_, SW_HIDE); return 0;  // stays in the tray
    case WM_COMMAND:
      switch (LOWORD(wp)) {
        case ID_PLAY: play_selected(); break;
        case ID_FOLDER: {
          auto f = selected_folder();
          if (!f.empty()) ShellExecuteW(hwnd_, L"open", f.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
          break;
        }
        case ID_ROOT: ShellExecuteW(hwnd_, L"open", root_.c_str(), nullptr, nullptr, SW_SHOWNORMAL); break;
        case ID_REFRESH: refresh(); break;
      }
      return 0;
    case WM_NOTIFY: {
      auto* nm = reinterpret_cast<NMHDR*>(lp);
      if (nm->idFrom == ID_LIST && nm->code == LVN_ITEMCHANGED) fill_markers();
      if (nm->idFrom == ID_LIST && nm->code == NM_DBLCLK) play_selected();
      return 0;
    }
  }
  return DefWindowProcW(hwnd_, m, wp, lp);
}

void LibraryWindow::layout() {
  RECT rc;
  GetClientRect(hwnd_, &rc);
  const int W = rc.right, H = rc.bottom;
  const int right_w = 320;
  const int top = kHeader + kPad, bottom = H - kPad - kBtnH - 10;
  MoveWindow(list_, kPad, top, W - right_w - kPad * 3, bottom - top, TRUE);
  MoveWindow(markers_, W - right_w - kPad, top, right_w, bottom - top, TRUE);
  int x = kPad;
  for (HWND b : {btn_play_, btn_folder_, btn_root_, btn_refresh_}) {
    MoveWindow(b, x, H - kPad - kBtnH, 140, kBtnH, TRUE);
    x += 150;
  }
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void LibraryWindow::paint() {
  PAINTSTRUCT ps;
  HDC dc = BeginPaint(hwnd_, &ps);
  RECT rc;
  GetClientRect(hwnd_, &rc);
  FillRect(dc, &rc, bg_);
  // Header drawn with Direct2D: logo, name, build, recorder and server status.
  const int W = rc.right;
  HBITMAP bmp = render_dib(W, kHeader, [&](ID2D1RenderTarget* rt) {
    ComPtr<ID2D1SolidColorBrush> panel, line;
    rt->CreateSolidColorBrush(rgb(kNight), &panel);
    rt->CreateSolidColorBrush(rgb(0xFFFFFF, 0.07f), &line);
    rt->FillRectangle({0, 0, (float)W, (float)kHeader}, panel.Get());
    rt->DrawLine({0, kHeader - 0.5f}, {(float)W, kHeader - 0.5f}, line.Get());
    draw_mark(rt, {16, 14, 72, 70});
    draw_text(rt, L"Game Layers", {84, 14, 400, 44}, 22, kText, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    draw_text(rt, build_, {84, 44, 400, 66}, 13, kMuted);
    draw_text(rt, status_.recording, {(float)W - 520, 14, (float)W - 18, 40}, 14, kText, DWRITE_FONT_WEIGHT_NORMAL,
              DWRITE_TEXT_ALIGNMENT_TRAILING);
    draw_text(rt, status_.server, {(float)W - 520, 42, (float)W - 18, 66}, 13, status_.server_mismatch ? kGold : kMuted,
              DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
  });
  HDC mem = CreateCompatibleDC(dc);
  HGDIOBJ old = SelectObject(mem, bmp);
  BitBlt(dc, 0, 0, W, kHeader, mem, 0, 0, SRCCOPY);
  SelectObject(mem, old);
  DeleteDC(mem);
  DeleteObject(bmp);
  EndPaint(hwnd_, &ps);
}

void LibraryWindow::set_status(const LibraryStatus& s) {
  if (s.recording == status_.recording && s.server == status_.server && s.server_mismatch == status_.server_mismatch) return;
  status_ = s;
  if (hwnd_) {
    RECT r{0, 0, 4000, kHeader};
    InvalidateRect(hwnd_, &r, FALSE);
  }
}

void LibraryWindow::refresh() {
  rows_.clear();
  std::error_code ec;
  for (auto& e : fs::directory_iterator(fs::path(root_), ec)) {
    if (!e.is_directory()) continue;
    if (auto s = load_session(e.path() / L"session.json")) rows_.push_back({e.path().wstring(), *s, folder_bytes(e.path())});
  }
  std::sort(rows_.begin(), rows_.end(), [](const Row& a, const Row& b) { return a.s.id > b.s.id; });
  ListView_DeleteAllItems(list_);
  for (size_t i = 0; i < rows_.size(); ++i) {
    const auto& s = rows_[i].s;
    int hl = (int)std::count_if(s.highlights.begin(), s.highlights.end(), [](auto& h) { return h.kept; });
    std::wstring cells[7] = {when(s), w(s.game_name), w(format_duration(s.duration_ms())), std::to_wstring(s.markers.size()),
                             std::to_wstring(hl), w(format_bytes(rows_[i].bytes)), state_text(s)};
    LVITEMW it{LVIF_TEXT};
    it.iItem = (int)i;
    it.pszText = cells[0].data();
    ListView_InsertItem(list_, &it);
    for (int c = 1; c < 7; ++c) ListView_SetItemText(list_, (int)i, c, cells[c].data());
  }
  if (!rows_.empty()) ListView_SetItemState(list_, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
  fill_markers();
}

std::wstring LibraryWindow::selected_folder() const {
  int i = ListView_GetNextItem(list_, -1, LVNI_SELECTED);
  return i >= 0 && i < (int)rows_.size() ? rows_[i].folder : std::wstring();
}

void LibraryWindow::fill_markers() {
  ListView_DeleteAllItems(markers_);
  int i = ListView_GetNextItem(list_, -1, LVNI_SELECTED);
  if (i < 0 || i >= (int)rows_.size()) return;
  int n = 0;
  for (const auto& m : rows_[i].s.markers) {
    std::wstring t = w(format_duration(m.time_ms)), label = w(m.label) + (m.weight == "high" ? L" \u2605" : L""),
                 src = w(to_string(m.source));
    LVITEMW it{LVIF_TEXT};
    it.iItem = n;
    it.pszText = t.data();
    ListView_InsertItem(markers_, &it);
    ListView_SetItemText(markers_, n, 1, label.data());
    ListView_SetItemText(markers_, n, 2, src.data());
    ++n;
  }
}

void LibraryWindow::play_selected() {
  int i = ListView_GetNextItem(list_, -1, LVNI_SELECTED);
  if (i < 0 || i >= (int)rows_.size()) return;
  for (const auto& f : rows_[i].s.files) {
    auto p = fs::path(rows_[i].folder) / widen(f.name);
    if (fs::exists(p)) {
      ShellExecuteW(hwnd_, L"open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
      return;
    }
  }
}

}  // namespace gl::ui
