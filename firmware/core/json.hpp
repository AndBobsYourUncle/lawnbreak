// Just enough JSON for the API: a writer, and readers for flat request bodies like {"minutes": 5}.
#pragma once
#include <cstdio>
#include <cstdlib>
#include <string>

namespace rb::json {

inline std::string str(const std::string& s) {
  std::string o = "\"";
  for (unsigned char c : s) {
    switch (c) {
      case '"': o += "\\\""; break;
      case '\\': o += "\\\\"; break;
      case '\n': o += "\\n"; break;
      case '\r': o += "\\r"; break;
      case '\t': o += "\\t"; break;
      default:
        if (c < 0x20) {
          char t[8];
          snprintf(t, sizeof t, "\\u%04x", c);
          o += t;
        } else {
          o += char(c);
        }
    }
  }
  return o + "\"";
}

// Position just after `"key"` and the following ':' (whitespace skipped), or npos.
inline size_t find_key(const std::string& body, const std::string& key) {
  size_t p = body.find("\"" + key + "\"");
  if (p == std::string::npos) return p;
  p += key.size() + 2;
  while (p < body.size() && (body[p] == ' ' || body[p] == '\t' || body[p] == '\n' || body[p] == '\r')) p++;
  if (p >= body.size() || body[p] != ':') return std::string::npos;
  p++;
  while (p < body.size() && (body[p] == ' ' || body[p] == '\t' || body[p] == '\n' || body[p] == '\r')) p++;
  return p;
}

inline bool get_int(const std::string& body, const std::string& key, long& out) {
  size_t p = find_key(body, key);
  if (p == std::string::npos) return false;
  char* end = nullptr;
  out = strtol(body.c_str() + p, &end, 10);
  return end != body.c_str() + p;
}

inline bool get_bool(const std::string& body, const std::string& key, bool& out) {
  size_t p = find_key(body, key);
  if (p == std::string::npos) return false;
  if (body.compare(p, 4, "true") == 0) { out = true; return true; }
  if (body.compare(p, 5, "false") == 0) { out = false; return true; }
  return false;
}

inline bool get_string(const std::string& body, const std::string& key, std::string& out) {
  size_t p = find_key(body, key);
  if (p == std::string::npos || body[p] != '"') return false;
  out.clear();
  for (size_t i = p + 1; i < body.size(); i++) {
    char c = body[i];
    if (c == '"') return true;
    if (c == '\\' && i + 1 < body.size()) {
      char n = body[++i];
      out += n == 'n' ? '\n' : n == 't' ? '\t' : n;   // \uXXXX isn't needed for zone names typed in the app
    } else {
      out += c;
    }
  }
  return false;
}

}  // namespace rb::json
