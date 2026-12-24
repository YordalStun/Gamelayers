#pragma once
#include <windows.h>
#include <functional>
#include <map>
#include <string>
#include <vector>
#include "pack_store.h"
#include "ui/canvas.h"

namespace gl::ui {

// The game pack store, inside the Library window below its header: every pack there is with a search box,
// and a page for each one with how to switch it on. Packs come from our GitHub folder (PackStore).
class PacksView {
 public:
  void create(HINSTANCE inst, HWND parent, PackStore* store);
  HWND hwnd() const { return hwnd_; }
  void picture_moved() { cv_.picture_soon(); }  // the theme's picture behind it is another one
  void visible(bool on);               // shown or hidden
  void open(const std::string& id);    // the page of one pack; "" = the list
  void changed();                      // the store says something is different
  // For test pictures.
  void demo_search(const std::wstring& typed);
  void demo_scroll(float y) { scroll_ = y; redraw(); }

 private:
  using Click = std::function<void()>;
  struct Box { HWND h = nullptr; bool seen = false; D2D1_RECT_F at{}; };
  static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
  static LRESULT CALLBACK box_proc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
  LRESULT handle(UINT, WPARAM, LPARAM);
  void paint();
  void paint_list(const PackStore::List& l);
  void paint_pack(const PackStore::Item& p);
  void tile(const PackStore::Item& p, D2D1_RECT_F r);
  void guide(const packs::Pack2& p);
  float menu_height(const nlohmann::json& d) const;
  void menu(const nlohmann::json& d, D2D1_RECT_F r);  // a small drawn picture of a game's menu
  void act(D2D1_RECT_F r, Click f);
  bool hover(D2D1_RECT_F r) const { return inside(r, mouse_x_, mouse_y_); }
  float button(float x, float y, const std::wstring& t, bool main, Click f, bool from_right = false);  // returns its width
  void box(const std::string& id, D2D1_RECT_F r, const std::wstring& hint, const std::wstring& now);
  std::wstring typed(const std::string& id) const;
  void place_boxes();
  void drop_boxes();
  void keep_answers();                 // what's typed goes to the store
  void copy(const std::wstring& t);
  void redraw() { if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE); }
  float dip(int px) const;

  HINSTANCE inst_ = nullptr;
  HWND hwnd_ = nullptr;
  PackStore* store_ = nullptr;
  Canvas cv_;
  bool visible_ = false, mine_ = false;  // mine_: only the ones on this PC
  std::string open_;                   // the pack whose page is open
  std::string wants_;                  // being downloaded from the list: its page opens when it's here, if there's something to do
  std::wstring search_;
  float x_ = 0, y_ = 0, w_ = 0, scroll_ = 0, content_h_ = 0;
  float mouse_x_ = -1, mouse_y_ = -1;
  int hover_arg_ = -1;
  bool tracking_ = false;
  std::vector<Click> clicks_;
  std::map<std::string, Box> boxes_;
  HFONT font_ = nullptr;
  UINT font_dpi_ = 0;
  HBRUSH box_brush_ = nullptr;
  std::wstring toast_;
};

}  // namespace gl::ui
