// A small JSON value parser for request bodies (objects, arrays, strings, numbers, booleans, null).
// Bodies are capped at 4 KB by the HTTP server, so recursion depth and size stay small.
#pragma once
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace rb::json {

struct Value {
  enum Type { Null, Bool, Number, String, Array, Object } type = Null;
  bool b = false;
  double num = 0;
  std::string str;
  std::vector<Value> arr;
  std::vector<std::pair<std::string, Value>> obj;

  const Value* get(const std::string& key) const {
    if (type != Object) return nullptr;
    for (auto& kv : obj)
      if (kv.first == key) return &kv.second;
    return nullptr;
  }
  bool is_int() const { return type == Number && num == double(long(num)); }
};

class Parser {
 public:
  explicit Parser(const std::string& s) : s_(s) {}
  bool parse(Value& out) {
    ws();
    if (!value(out, 0)) return false;
    ws();
    return i_ == s_.size();
  }

 private:
  void ws() {
    while (i_ < s_.size() && (s_[i_] == ' ' || s_[i_] == '\t' || s_[i_] == '\n' || s_[i_] == '\r')) i_++;
  }
  bool lit(const char* w) {
    size_t n = 0;
    while (w[n]) n++;
    if (s_.compare(i_, n, w) != 0) return false;
    i_ += n;
    return true;
  }
  bool string(std::string& out) {
    if (i_ >= s_.size() || s_[i_] != '"') return false;
    i_++;
    out.clear();
    while (i_ < s_.size()) {
      char c = s_[i_++];
      if (c == '"') return true;
      if (c != '\\') { out += c; continue; }
      if (i_ >= s_.size()) return false;
      char e = s_[i_++];
      switch (e) {
        case 'n': out += '\n'; break;
        case 't': out += '\t'; break;
        case 'r': out += '\r'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'u': {   // basic-plane code point to UTF-8 (surrogate pairs are not needed here)
          if (i_ + 4 > s_.size()) return false;
          unsigned cp = unsigned(strtoul(s_.substr(i_, 4).c_str(), nullptr, 16));
          i_ += 4;
          if (cp < 0x80) out += char(cp);
          else if (cp < 0x800) { out += char(0xC0 | cp >> 6); out += char(0x80 | (cp & 0x3F)); }
          else { out += char(0xE0 | cp >> 12); out += char(0x80 | (cp >> 6 & 0x3F)); out += char(0x80 | (cp & 0x3F)); }
          break;
        }
        default: out += e;
      }
    }
    return false;
  }
  bool value(Value& v, int depth) {
    if (depth > 16 || i_ >= s_.size()) return false;
    char c = s_[i_];
    if (c == '{') {
      v.type = Value::Object;
      i_++;
      ws();
      if (i_ < s_.size() && s_[i_] == '}') { i_++; return true; }
      for (;;) {
        ws();
        std::string k;
        if (!string(k)) return false;
        ws();
        if (i_ >= s_.size() || s_[i_++] != ':') return false;
        ws();
        Value child;
        if (!value(child, depth + 1)) return false;
        v.obj.emplace_back(k, std::move(child));
        ws();
        if (i_ < s_.size() && s_[i_] == ',') { i_++; continue; }
        if (i_ < s_.size() && s_[i_] == '}') { i_++; return true; }
        return false;
      }
    }
    if (c == '[') {
      v.type = Value::Array;
      i_++;
      ws();
      if (i_ < s_.size() && s_[i_] == ']') { i_++; return true; }
      for (;;) {
        ws();
        Value child;
        if (!value(child, depth + 1)) return false;
        v.arr.push_back(std::move(child));
        ws();
        if (i_ < s_.size() && s_[i_] == ',') { i_++; continue; }
        if (i_ < s_.size() && s_[i_] == ']') { i_++; return true; }
        return false;
      }
    }
    if (c == '"') { v.type = Value::String; return string(v.str); }
    if (lit("true")) { v.type = Value::Bool; v.b = true; return true; }
    if (lit("false")) { v.type = Value::Bool; v.b = false; return true; }
    if (lit("null")) { v.type = Value::Null; return true; }
    char* end = nullptr;
    v.num = strtod(s_.c_str() + i_, &end);
    if (end == s_.c_str() + i_) return false;
    v.type = Value::Number;
    i_ = size_t(end - s_.c_str());
    return true;
  }
  const std::string& s_;
  size_t i_ = 0;
};

inline bool parse(const std::string& s, Value& out) { return Parser(s).parse(out); }

}  // namespace rb::json
