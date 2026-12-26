#include "gl/pack_expr.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <format>
#include "gl/util.h"

namespace gl::packs {

std::string Val::text() const {
  if (kind == Str) return s;
  if (kind == None) return {};
  if (!std::isfinite(n)) return "0";
  if (std::fabs(n - std::round(n)) < 1e-9 && std::fabs(n) < 1e15) return std::to_string((long long)std::llround(n));
  return std::format("{:.1f}", n);
}

struct Expr::Node {
  enum Op { Const, Name, Neg, Not, Or, And, Eq, Ne, Lt, Le, Gt, Ge, Add, Sub, Mul, Div, Mod, Call } op = Const;
  Val value;
  std::string name;  // a value's, or a function's
  std::vector<std::shared_ptr<const Node>> kids;
};

namespace {
using Node = Expr::Node;
using P = std::shared_ptr<const Node>;

struct Func { const char* name; int args; };
constexpr Func kFuncs[] = {{"was", 1}, {"became", 1}, {"rose", 1}, {"fell", 1}, {"changed", 1}, {"known", 1}, {"high", 2}, {"low", 2},
                           {"has", 2}, {"starts", 2}, {"lower", 1}, {"number", 1}, {"abs", 1}, {"min", 2}, {"max", 2},
                           {"round", 1}, {"floor", 1}, {"bit", 2}, {"if", 3}, {"lap", 1}, {"name", 1}};

struct Parser {
  std::string_view t;
  size_t i = 0;
  int depth = 0;
  std::string err;
  std::vector<std::string>* names;
  std::vector<std::pair<std::string, double>>* back;

  void fail(const std::string& m) { if (err.empty()) err = m; }
  void space() { while (i < t.size() && std::isspace((unsigned char)t[i])) ++i; }
  static bool word_start(char c) { return std::isalpha((unsigned char)c) || c == '_' || c == '$'; }
  static bool word_char(char c) { return std::isalnum((unsigned char)c) || c == '_' || c == '$' || c == '.'; }
  bool sym(std::string_view s) {
    space();
    if (t.substr(i, s.size()) != s) return false;
    i += s.size();
    return true;
  }
  bool word(std::string_view w) {
    space();
    if (t.substr(i, w.size()) != w || (i + w.size() < t.size() && word_char(t[i + w.size()]))) return false;
    i += w.size();
    return true;
  }
  static P make(Node::Op op, std::vector<P> kids) {
    auto n = std::make_shared<Node>();
    n->op = op;
    n->kids = std::move(kids);
    return n;
  }
  P any() {
    if (++depth > 60) { fail("too deep"); --depth; return make(Node::Const, {}); }
    P a = all();
    while (err.empty() && word("or")) a = make(Node::Or, {a, all()});
    --depth;
    return a;
  }
  P all() {
    P a = nay();
    while (err.empty() && word("and")) a = make(Node::And, {a, nay()});
    return a;
  }
  P nay() {
    int n = 0;
    while (word("not")) ++n;
    P a = compare();
    return n % 2 ? make(Node::Not, {a}) : n ? make(Node::Not, {make(Node::Not, {a})}) : a;
  }
  P compare() {
    P a = sum();
    static constexpr std::pair<const char*, Node::Op> ops[] = {{"==", Node::Eq}, {"!=", Node::Ne}, {"<=", Node::Le}, {">=", Node::Ge}, {"<", Node::Lt}, {">", Node::Gt}};
    for (auto& [s, op] : ops) if (sym(s)) return make(op, {a, sum()});
    return a;
  }
  P sum() {
    P a = product();
    while (err.empty()) {
      if (sym("+")) a = make(Node::Add, {a, product()});
      else if (sym("-")) a = make(Node::Sub, {a, product()});
      else break;
    }
    return a;
  }
  P product() {
    P a = minus();
    while (err.empty()) {
      if (sym("*")) a = make(Node::Mul, {a, minus()});
      else if (sym("/")) a = make(Node::Div, {a, minus()});
      else if (sym("%")) a = make(Node::Mod, {a, minus()});
      else break;
    }
    return a;
  }
  P minus() {
    int n = 0;
    while (sym("-")) ++n;
    P a = one();
    return n % 2 ? make(Node::Neg, {a}) : a;
  }
  P one() {
    space();
    auto n = std::make_shared<Node>();
    if (i >= t.size()) { fail("something is missing at the end"); return n; }
    const char c = t[i];
    if (c == '(') {
      ++i;
      P a = any();
      if (!sym(")")) fail("a ) is missing");
      return a;
    }
    if (c == '\'') {
      const size_t e = t.find('\'', i + 1);
      if (e == std::string_view::npos) { fail("a ' is missing"); return n; }
      n->value = Val(std::string(t.substr(i + 1, e - i - 1)));
      i = e + 1;
      return n;
    }
    if (std::isdigit((unsigned char)c) || c == '.') {
      size_t e = i;
      while (e < t.size() && (std::isdigit((unsigned char)t[e]) || t[e] == '.')) ++e;
      n->value = Val(std::strtod(std::string(t.substr(i, e - i)).c_str(), nullptr));
      i = e;
      return n;
    }
    if (!word_start(c)) { fail(std::format("'{}' doesn't belong here", c)); return n; }
    size_t e = i;
    while (e < t.size() && word_char(t[e])) ++e;
    n->name = std::string(t.substr(i, e - i));
    i = e;
    if (n->name == "nothing") return n;  // not known (again)
    if (n->name == "true" || n->name == "false") { n->value = Val(n->name == "true"); return n; }
    if (n->name == "and" || n->name == "or" || n->name == "not") { fail("a value is missing"); return n; }
    space();
    if (i < t.size() && t[i] == '(') {
      ++i;
      n->op = Node::Call;
      if (!sym(")")) {
        do n->kids.push_back(any()); while (err.empty() && sym(","));
        if (!sym(")")) fail("a ) is missing");
      }
      const auto f = std::find_if(std::begin(kFuncs), std::end(kFuncs), [&](auto& x) { return n->name == x.name; });
      if (f == std::end(kFuncs)) fail("there's no " + n->name + "()");
      else if ((int)n->kids.size() != f->args) fail(std::format("{}() takes {}", n->name, f->args));
      else if (n->name == "high" || n->name == "low") {
        if (n->kids[0]->op != Node::Name || n->kids[1]->op != Node::Const || n->kids[1]->value.kind != Val::Num || n->kids[1]->value.n > 60'000)
          fail(n->name + "() takes a name and a time in ms, 60000 at most");
        else back->push_back({n->kids[0]->name, n->kids[1]->value.n});
      }
      return n;
    }
    n->op = Node::Name;
    if (n->name != "now" && std::find(names->begin(), names->end(), n->name) == names->end()) names->push_back(n->name);
    return n;
  }
};

Val eval(const Node& n, const Values& v, bool before) {
  auto kid = [&](size_t k) { return eval(*n.kids[k], v, before); };
  auto num = [&](auto f) -> Val {
    const Val a = kid(0), b = kid(1);
    if (a.kind != Val::Num || b.kind != Val::Num) return {};
    return f(a.n, b.n);
  };
  auto order = [&](auto f) -> Val {
    const Val a = kid(0), b = kid(1);
    if (a.kind != b.kind || !a.known()) return {};
    return a.kind == Val::Num ? Val((bool)f(a.n <=> b.n)) : Val((bool)f(a.s <=> b.s));
  };
  switch (n.op) {
    case Node::Const: return n.value;
    case Node::Name: return n.name == "now" ? Val(v.now()) : v.get(n.name, before);
    case Node::Neg: { const Val a = kid(0); return a.kind == Val::Num ? Val(-a.n) : Val(); }
    case Node::Not: { const Val a = kid(0); return a.known() ? Val(!a.yes()) : Val(); }
    case Node::Or: { const Val a = kid(0); return a.yes() ? Val(true) : [&]() -> Val { const Val b = kid(1); return b.yes() ? Val(true) : a.known() && b.known() ? Val(false) : Val(); }(); }
    case Node::And: {
      const Val a = kid(0);
      if (a.known() && !a.yes()) return Val(false);
      const Val b = kid(1);
      if (b.known() && !b.yes()) return Val(false);
      return a.known() && b.known() ? Val(true) : Val();
    }
    case Node::Eq: case Node::Ne: {
      const Val a = kid(0), b = kid(1);
      if (!a.known() || !b.known()) return {};
      const bool same = a.kind == b.kind ? a == b : a.text() == b.text();
      return Val(same == (n.op == Node::Eq));
    }
    case Node::Lt: return order([](auto c) { return c < 0; });
    case Node::Le: return order([](auto c) { return c <= 0; });
    case Node::Gt: return order([](auto c) { return c > 0; });
    case Node::Ge: return order([](auto c) { return c >= 0; });
    case Node::Add: {
      const Val a = kid(0), b = kid(1);
      if (!a.known() || !b.known()) return {};
      if (a.kind == Val::Str || b.kind == Val::Str) return Val(a.text() + b.text());
      return Val(a.n + b.n);
    }
    case Node::Sub: return num([](double a, double b) { return Val(a - b); });
    case Node::Mul: return num([](double a, double b) { return Val(a * b); });
    case Node::Div: return num([](double a, double b) { return b == 0 ? Val() : Val(a / b); });
    case Node::Mod: return num([](double a, double b) { return b == 0 ? Val() : Val(std::fmod(a, b)); });
    case Node::Call: break;
  }
  const std::string& f = n.name;
  if (f == "was") return eval(*n.kids[0], v, true);
  if (f == "high" || f == "low") return v.most(n.kids[0]->name, n.kids[1]->value.n, f == "high");
  if (f == "if") { const Val c = kid(0); return c.known() ? kid(c.yes() ? 1 : 2) : Val(); }
  if (f == "known") return Val(kid(0).known());
  if (f == "became" || f == "rose" || f == "fell" || f == "changed") {
    const Val a = kid(0), b = eval(*n.kids[0], v, true);
    if (!a.known() || !b.known()) return {};
    if (f == "became") return Val(a.yes() && !b.yes());
    if (f == "changed") return Val(!(a == b));
    if (a.kind != Val::Num || b.kind != Val::Num) return {};
    return Val(f == "rose" ? a.n > b.n : a.n < b.n);
  }
  const Val a = kid(0);
  if (!a.known()) return {};
  if (f == "name") return Val(v.called(a.text()));
  if (f == "lower") return Val(to_lower(a.text()));
  if (f == "number") {
    if (a.kind == Val::Num) return a;
    char* e = nullptr;
    const double d = std::strtod(a.s.c_str(), &e);
    return e == a.s.c_str() ? Val() : Val(d);
  }
  if (f == "has" || f == "starts") {
    const Val b = kid(1);
    if (!b.known()) return {};
    const std::string x = to_lower(a.text()), y = to_lower(b.text());
    return Val(f == "has" ? x.find(y) != std::string::npos : x.rfind(y, 0) == 0);
  }
  if (a.kind != Val::Num) return {};
  if (f == "abs") return Val(std::fabs(a.n));
  if (f == "round") return Val(std::round(a.n));
  if (f == "floor") return Val(std::floor(a.n));
  if (f == "lap") {
    if (a.n < 0 || a.n > 360'000) return {};
    const int64_t t = std::llround(a.n * 10);
    return Val(t >= 36'000 ? std::format("{}:{:02}:{:02}.{}", t / 36'000, t / 600 % 60, t / 10 % 60, t % 10) : std::format("{}:{:02}.{}", t / 600, t / 10 % 60, t % 10));
  }
  const Val b = kid(1);
  if (b.kind != Val::Num) return {};
  if (f == "min") return Val(std::min(a.n, b.n));
  if (f == "max") return Val(std::max(a.n, b.n));
  if (f == "bit") return a.n < 0 || a.n >= 18446744073709551615.0 || b.n < 0 || b.n > 63 ? Val() : Val(((uint64_t)a.n >> (int)b.n & 1) != 0);
  return {};
}
}  // namespace

Expr Expr::parse(std::string_view text, std::string* why) {
  Expr e;
  if (text.size() > 2000) { if (why) *why = "that rule is too long"; return {}; }
  Parser p{text, 0, 0, {}, &e.names_, &e.back_};
  auto root = p.any();
  p.space();
  if (p.err.empty() && p.i < text.size()) p.fail(std::format("'{}' doesn't belong here", text.substr(p.i, 12)));
  if (!p.err.empty()) {
    if (why) *why = std::format("{} in \"{}\"", p.err, text);
    return {};
  }
  e.root_ = std::move(root);
  return e;
}

Val Expr::eval(const Values& v) const { return root_ ? packs::eval(*root_, v, false) : Val(); }

Template Template::parse(std::string_view text, std::string* why) {
  Template t;
  std::string plain;
  for (size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];
    if ((c == '{' || c == '}') && i + 1 < text.size() && text[i + 1] == c) { plain += c; ++i; continue; }
    if (c == '}') { if (why) *why = std::format("a {{ is missing in \"{}\"", text); return {}; }
    if (c != '{') { plain += c; continue; }
    const size_t e = text.find('}', i);
    if (e == std::string_view::npos) { if (why) *why = std::format("a }} is missing in \"{}\"", text); return {}; }
    std::string bad;
    Expr x = Expr::parse(text.substr(i + 1, e - i - 1), &bad);
    if (!x) { if (why) *why = bad; return {}; }
    t.parts_.push_back({std::move(plain), std::move(x)});
    plain.clear();
    i = e;
  }
  if (!plain.empty()) t.parts_.push_back({std::move(plain), Expr()});
  return t;
}

std::string Template::fill(const Values& v) const {
  std::string out;
  for (auto& [text, x] : parts_) {
    out += text;
    if (x) out += x.eval(v).text();
  }
  return out;
}

bool Template::all_known(const Values& v) const {
  for (auto& [text, x] : parts_) if (x && !x.eval(v).known()) return false;
  return true;
}

}  // namespace gl::packs
