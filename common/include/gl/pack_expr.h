#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace gl::packs {

// A value a game told us: a number, a text, or nothing (it hasn't said yet).
struct Val {
  enum Kind { None, Num, Str } kind = None;
  double n = 0;
  std::string s;
  Val() = default;
  Val(double v) : kind(Num), n(v) {}
  Val(bool v) : kind(Num), n(v ? 1 : 0) {}
  Val(int v) : kind(Num), n(v) {}
  Val(std::string v) : kind(Str), s(std::move(v)) {}
  Val(const char* v) : kind(Str), s(v) {}
  bool known() const { return kind != None; }
  bool yes() const { return kind == Num ? n != 0 : kind == Str && !s.empty(); }
  bool operator==(const Val& o) const { return kind == o.kind && n == o.n && s == o.s; }
  std::string text() const;  // "3", "2.5", "Bob", ""
};

// Where the rules get their values from.
struct Values {
  virtual ~Values() = default;
  virtual Val get(const std::string& name, bool before) const = 0;           // before: as it was the last time
  virtual Val most(const std::string& name, double ms, bool high) const = 0;  // the highest (lowest) in that many ms
  virtual double now() const = 0;                                             // the recording's time, ms
  virtual std::string called(const std::string& t) const { return t; }        // "bigmap" -> "Customs"
};

// The small rule language of game packs: "rose(kills) and not dead", "high(speed, 300) - speed > 60".
//   + - * / %   == != < <= > >=   and or not   ( )   'text'   names with dots (car.speed), $1 (a piece of a log line)
//   was(x)      x as it was the last time          became(c)   c is true now, and wasn't the last time
//   rose(x)     higher than the last time          fell(x)     lower           changed(x)
//   high(x,ms)  the highest in the last ms         low(x,ms)
//   has(t,p) starts(t,p) lower(t) number(t) known(x) abs min max round floor bit(x,n) if(c,a,b)    now
//   name(t)     what the pack's "names" call it, or t itself
//   nothing     not known (again)               lap(s)          seconds as 1:23.4
// What isn't known makes everything it's in unknown, and unknown never counts as true.
class Expr {
 public:
  Expr() = default;
  static Expr parse(std::string_view text, std::string* why);  // why is set when it's wrong
  Val eval(const Values& v) const;
  bool yes(const Values& v) const { return eval(v).yes(); }
  explicit operator bool() const { return root_ != nullptr; }
  const std::vector<std::string>& names() const { return names_; }
  // Names asked for with high() and low(), and how far back.
  const std::vector<std::pair<std::string, double>>& looks_back() const { return back_; }
  struct Node;

 private:
  std::shared_ptr<const Node> root_;
  std::vector<std::string> names_;
  std::vector<std::pair<std::string, double>> back_;
};

// Text with values in it: "Overtook {car.ahead}, now P{car.place}". {{ and }} are the brackets themselves.
class Template {
 public:
  Template() = default;
  static Template parse(std::string_view text, std::string* why);
  std::string fill(const Values& v) const;
  bool all_known(const Values& v) const;  // nothing in it is unknown
  bool empty() const { return parts_.empty(); }
  const std::vector<std::pair<std::string, Expr>>& parts() const { return parts_; }

 private:
  std::vector<std::pair<std::string, Expr>> parts_;  // text, then a value (or none)
};

}  // namespace gl::packs
