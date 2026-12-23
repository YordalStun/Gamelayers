#include "ui/prompt.h"
#include <dwmapi.h>
#include <uxtheme.h>
#include "ui/gfx.h"

namespace gl::ui {
namespace {
struct State {
  std::wstring message;
  std::vector<Field> fields;
  std::vector<HWND> edits;
  bool done = false, ok = false;
  HFONT font = nullptr;
  HBRUSH bg = nullptr, edit_bg = nullptr;
};
constexpr int kW = 420, kPad = 20, kRow = 58;
COLORREF cr(UINT32 c) { return RGB((c >> 16) & 255, (c >> 8) & 255, c & 255); }

LRESULT CALLBACK proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
  auto* s = reinterpret_cast<State*>(GetWindowLongPtrW(h, GWLP_USERDATA));
  switch (m) {
    case WM_CTLCOLOREDIT:
      SetTextColor((HDC)wp, cr(kText));
      SetBkColor((HDC)wp, cr(kPanel2));
      return (LRESULT)s->edit_bg;
    case WM_CTLCOLORSTATIC:
      SetTextColor((HDC)wp, cr(kMuted));
      SetBkColor((HDC)wp, cr(kNight));
      return (LRESULT)s->bg;
    case WM_CTLCOLORBTN: return (LRESULT)s->bg;
    case WM_COMMAND:
      if (LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL) {
        s->ok = LOWORD(wp) == IDOK;
        s->done = true;
      }
      return 0;
    case WM_CLOSE: s->done = true; return 0;
  }
  return DefWindowProcW(h, m, wp, lp);
}
}  // namespace

std::optional<std::vector<std::wstring>> prompt(HWND owner, const std::wstring& title, const std::wstring& message,
                                                std::vector<Field> fields, const std::wstring& ok_text) {
  HINSTANCE inst = GetModuleHandleW(nullptr);
  static bool reg = false;
  State st;
  st.message = message;
  st.fields = std::move(fields);
  st.bg = CreateSolidBrush(cr(kNight));
  st.edit_bg = CreateSolidBrush(cr(kPanel2));
  if (!reg) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = proc;
    wc.hInstance = inst;
    wc.lpszClassName = L"LobbyTapesPrompt";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = make_app_icon(32);
    RegisterClassW(&wc);
    reg = true;
  }
  const UINT dpi = GetDpiForSystem();
  auto px = [&](int v) { return MulDiv(v, dpi, 96); };
  const int msg_h = 64;
  const int client_h = kPad + msg_h + (int)st.fields.size() * kRow + 56 + kPad;
  RECT r{0, 0, px(kW), px(client_h)};
  const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
  AdjustWindowRectEx(&r, style, FALSE, WS_EX_DLGMODALFRAME);
  RECT wa;
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
  const int w = r.right - r.left, hgt = r.bottom - r.top;
  HWND h = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_TOPMOST, L"LobbyTapesPrompt", title.c_str(), style,
                           (wa.left + wa.right - w) / 2, (wa.top + wa.bottom - hgt) / 2, w, hgt, owner, nullptr, inst, nullptr);
  SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&st));
  SetClassLongPtrW(h, GCLP_HBRBACKGROUND, (LONG_PTR)st.bg);
  BOOL dark = TRUE;
  DwmSetWindowAttribute(h, 20, &dark, sizeof dark);
  NONCLIENTMETRICSW ncm{sizeof(ncm)};
  SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0);
  ncm.lfMessageFont.lfHeight = -px(15);
  st.font = CreateFontIndirectW(&ncm.lfMessageFont);
  auto child = [&](const wchar_t* cls, const std::wstring& text, DWORD s, int x, int y, int cw, int ch, int id) {
    HWND c = CreateWindowExW(0, cls, text.c_str(), WS_CHILD | WS_VISIBLE | s, px(x), px(y), px(cw), px(ch), h,
                             (HMENU)(INT_PTR)id, inst, nullptr);
    SendMessageW(c, WM_SETFONT, (WPARAM)st.font, TRUE);
    SetWindowTheme(c, L"DarkMode_Explorer", nullptr);
    return c;
  };
  child(L"STATIC", st.message, 0, kPad, kPad, kW - 2 * kPad, msg_h - 8, 0);
  int y = kPad + msg_h;
  for (auto& f : st.fields) {
    child(L"STATIC", f.label, 0, kPad, y, kW - 2 * kPad, 20, 0);
    HWND e = child(L"EDIT", f.value, WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL | (f.password ? ES_PASSWORD : 0), kPad, y + 22,
                   kW - 2 * kPad, 28, 0);
    st.edits.push_back(e);
    y += kRow;
  }
  child(L"BUTTON", L"Cancel", WS_TABSTOP, kW - kPad - 220, y + 14, 100, 32, IDCANCEL);
  child(L"BUTTON", ok_text, WS_TABSTOP | BS_DEFPUSHBUTTON, kW - kPad - 110, y + 14, 110, 32, IDOK);
  ShowWindow(h, SW_SHOW);
  SetForegroundWindow(h);
  for (HWND e : st.edits)
    if (GetWindowTextLengthW(e) == 0) { SetFocus(e); break; }
  if (GetFocus() == nullptr && !st.edits.empty()) SetFocus(st.edits.back());
  if (owner) EnableWindow(owner, FALSE);

  MSG msg;
  while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
    if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN && GetParent(msg.hwnd) == h) { st.ok = st.done = true; continue; }
    if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) { st.done = true; continue; }
    if (IsDialogMessageW(h, &msg)) continue;
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  std::vector<std::wstring> out;
  for (HWND e : st.edits) {
    std::wstring v(GetWindowTextLengthW(e) + 1, L'\0');
    GetWindowTextW(e, v.data(), (int)v.size());
    v.resize(wcslen(v.c_str()));
    out.push_back(v);
  }
  if (owner) EnableWindow(owner, TRUE);
  DestroyWindow(h);
  DeleteObject(st.font);
  DeleteObject(st.bg);
  DeleteObject(st.edit_bg);
  if (!st.ok) return std::nullopt;
  return out;
}

}  // namespace gl::ui
