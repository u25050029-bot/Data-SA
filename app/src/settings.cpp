#include "settings.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <map>

namespace gsa::settings {

namespace fs = std::filesystem;

std::string default_path() {
#ifdef _WIN32
  if (const char* a = std::getenv("APPDATA")) return (fs::path(a) / "GridOfSA" / "settings.json").string();
#endif
  if (const char* x = std::getenv("XDG_CONFIG_HOME"); x && *x) return (fs::path(x) / "GridOfSA" / "settings.json").string();
  if (const char* h = std::getenv("HOME")) return (fs::path(h) / ".config" / "GridOfSA" / "settings.json").string();
  return "GridOfSA-settings.json";
}

namespace {
// The type each known setting must have. A value of another type (hand-edited, or from an older or newer
// version) is dropped so the app falls back to its default instead of stopping at start-up.
enum class T { Bool, Num, Str, Arr, Obj };
const std::map<std::string, T>& schema() {
  static const std::map<std::string, T> s = {
      {"cbsafe", T::Bool},    {"fn_more", T::Bool},  {"quick", T::Bool},     {"side_open", T::Bool}, {"start_seen", T::Bool},
      {"fact_off", T::Num},   {"year", T::Num},      {"monsort_d", T::Num},  {"col", T::Str},        {"fxlvl", T::Str},
      {"rank", T::Str},       {"topic", T::Str},     {"monsort_k", T::Str},  {"cmp", T::Arr},        {"kept", T::Arr},
      {"find_rules", T::Arr}, {"mon", T::Arr},       {"moncols", T::Arr},    {"views", T::Arr},      {"watch", T::Arr},
      {"filter", T::Obj},     {"layer_opts", T::Obj}, {"layout", T::Obj},    {"live", T::Obj},       {"pages", T::Obj}};
  return s;
}
bool fits(const nlohmann::json& v, T t) {
  switch (t) {
    case T::Bool: return v.is_boolean();
    case T::Num: return v.is_number();
    case T::Str: return v.is_string();
    case T::Arr: return v.is_array();
    case T::Obj: return v.is_object();
  }
  return true;
}
}  // namespace

void sanitize(nlohmann::json& d) {
  if (!d.is_object()) {
    d = nlohmann::json::object();
    return;
  }
  for (const auto& [k, t] : schema())
    if (auto it = d.find(k); it != d.end() && !fits(*it, t)) d.erase(it);
  // string lists hold only strings
  for (const char* k : {"cmp", "moncols"})
    if (auto it = d.find(k); it != d.end()) {
      nlohmann::json keep = nlohmann::json::array();
      for (const auto& x : *it)
        if (x.is_string()) keep.push_back(x);
      *it = keep;
    }
  // lists of records hold only objects
  for (const char* k : {"kept", "views", "watch", "mon", "find_rules"})
    if (auto it = d.find(k); it != d.end()) {
      nlohmann::json keep = nlohmann::json::array();
      for (const auto& x : *it)
        if (x.is_object()) {
          // the record's own text fields (kind, id, name, title) must be text
          bool ok = true;
          for (const char* f : {"t", "id", "name", "title", "kd"})
            if (x.contains(f) && !x[f].is_string()) ok = false;
          for (const char* f : {"lon", "lat"})
            if (x.contains(f) && !x[f].is_number()) ok = false;
          if (ok) keep.push_back(x);
        }
      *it = keep;
    }
}

Store::Store(std::string path) : path_(std::move(path)) {
  std::ifstream in(path_);
  if (!in) return;
  try {
    in >> data_;
  } catch (...) {
    data_ = nlohmann::json::object();  // a damaged file starts afresh rather than stopping the app
  }
  sanitize(data_);
}

bool Store::save() const {
  std::error_code ec;
  const fs::path p(path_);
  if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
  const fs::path tmp = p.string() + ".tmp";
  {
    std::ofstream out(tmp, std::ios::trunc);
    if (!out) return false;
    out << data_.dump(1);
    if (!out) return false;
  }
  fs::rename(tmp, p, ec);
  if (ec) {
    fs::remove(p, ec);
    fs::rename(tmp, p, ec);
  }
  return !ec;
}

}  // namespace gsa::settings
