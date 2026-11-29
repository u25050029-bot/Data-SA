// Website Version 102.
//  part 60: your own groups. Put any mix of places in a named group ("+ Group" on any card, GROUP ADD, or "Make group" from a
//           ctrl-click selection). Groups are saved and compared side by side: totals for counts (people, MW, km, properties),
//           medians for values (rand, %, density), highs and lows marked, and a CSV. The fourth tab of Find / Rank / Compare.
//  fb102:   ctrl-click selects several things on the map (again deselects) with a bar (List, Make group, Clear; Esc clears);
//           a plot lists and outlines every building on it; plot cards take the roll street address as their title.
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <regex>

#include "app.hpp"
#include "icons.hpp"
#include <GLFW/glfw3.h>
#include "ui_theme.hpp"

namespace gsa {

using namespace ui;
using json = nlohmann::json;
namespace fs = std::filesystem;

namespace {
const char* const kCols[] = {"#35d0f0", "#e2a400", "#e0602a", "#2aa36b", "#a35ee0", "#e05a9a", "#7d8cff", "#9bbf3a"};

std::string lower(std::string s) {
  for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

// the first number in a card value, its unit and a rand prefix: "R1.2 bn" -> 1.2, "bn", "R"; "48.3%" -> 48.3, "%"
bool parse_num(const std::string& t, double& v, std::string& u, std::string& r) {
  size_t i = 0;
  while (i < t.size() && !std::isdigit(static_cast<unsigned char>(t[i]))) ++i;
  if (i == t.size()) return false;
  const size_t start = i;
  const bool neg = i > 0 && (t[i - 1] == '-' || (i >= 3 && t.compare(i - 3, 3, "\xe2\x88\x92") == 0));
  std::string num;
  while (i < t.size()) {
    const unsigned char c = static_cast<unsigned char>(t[i]);
    if (std::isdigit(c)) num += char(c), ++i;
    else if ((c == ' ' || c == ',') && i + 3 < t.size() && std::isdigit(static_cast<unsigned char>(t[i + 1])) &&
             std::isdigit(static_cast<unsigned char>(t[i + 2])) &&
             std::isdigit(static_cast<unsigned char>(t[i + 3])) && (i + 4 >= t.size() || !std::isdigit(static_cast<unsigned char>(t[i + 4]))))
      ++i;
    else if (c == 0xc2 && i + 1 < t.size() && static_cast<unsigned char>(t[i + 1]) == 0xa0 && i + 4 < t.size() &&
             std::isdigit(static_cast<unsigned char>(t[i + 2])))
      i += 2;  // a no-break space between thousands
    else if (c == '.' && i + 1 < t.size() && std::isdigit(static_cast<unsigned char>(t[i + 1]))) num += '.', ++i;
    else break;
  }
  try {
    v = std::stod(num);
  } catch (...) {
    return false;
  }
  if (neg) v = -v;
  while (i < t.size() && t[i] == ' ') ++i;
  u.clear();
  while (i < t.size()) {
    const unsigned char c = static_cast<unsigned char>(t[i]);
    if (std::isalpha(c) || c == '%' || c == '/') u += char(c), ++i;
    else if (c == 0xc2 && i + 1 < t.size() && static_cast<unsigned char>(t[i + 1]) == 0xb2) u += "\xc2\xb2", i += 2;
    else break;
    if (u == "%") break;
  }
  if (u.size() > 8) u.clear();
  size_t b = start;
  while (b > 0 && (t[b - 1] == ' ' || t[b - 1] == '-')) --b;
  r = b > 0 && t[b - 1] == 'R' && (b == 1 || !std::isalpha(static_cast<unsigned char>(t[b - 2]))) ? "R" : "";
  return std::isfinite(v);
}

bool is_sum(const std::string& label, const std::string& u) {
  static const std::regex sum(
      "^(grid connections|lines at|people|population|households|homes|dwellings|properties|plots|buildings|votes|registered|seats|wards|"
      "schools|clinics|jobs|count|number|length|area|size|capacity|available|installed|load|output|generation)|\\b(MW|MVA|GWh|MWh|km|ha)\\b",
      std::regex::icase);
  static const std::regex avg("per|rate|share|density|median|average|mean|value|price|income|yield", std::regex::icase);
  static const std::regex per("per", std::regex::icase);
  const bool unit = u == "MW" || u == "MVA" || u == "GWh" || u == "MWh" || u == "km" || u == "km\xc2\xb2" || u == "ha";
  return (std::regex_search(label, sum) && u != "%" && !std::regex_search(label, avg)) || (unit && !std::regex_search(label, per));
}

std::string fmt0(double v) {
  char b[48];
  if (std::abs(v) >= 100) {
    std::string s = std::to_string(std::llround(v)), o;
    const bool neg = !s.empty() && s[0] == '-';
    if (neg) s = s.substr(1);
    for (size_t i = 0; i < s.size(); ++i) {
      if (i && (s.size() - i) % 3 == 0) o += ' ';
      o += s[i];
    }
    return (neg ? "-" : "") + o;
  }
  std::snprintf(b, sizeof b, std::abs(v) >= 10 ? "%.1f" : "%.2f", v);
  std::string s = b;
  while (s.find('.') != std::string::npos && (s.back() == '0' || s.back() == '.')) {
    const bool dot = s.back() == '.';
    s.pop_back();
    if (dot) break;
  }
  return s;
}

double median(std::vector<double> a) {
  std::sort(a.begin(), a.end());
  const size_t n = a.size();
  return n % 2 ? a[(n - 1) / 2] : (a[n / 2 - 1] + a[n / 2]) / 2;
}

std::string csvq(const std::string& v) {
  if (v.find_first_of("\",\n") == std::string::npos) return v;
  std::string o = "\"";
  for (char ch : v) o += ch == '"' ? std::string("\"\"") : std::string(1, ch);
  return o + "\"";
}

uint32_t crc32s(const std::string& s) {
  static uint32_t t[256];
  static bool init = false;
  if (!init) {
    for (uint32_t n = 0; n < 256; ++n) {
      uint32_t c = n;
      for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      t[n] = c;
    }
    init = true;
  }
  uint32_t c = 0xFFFFFFFFu;
  for (const unsigned char ch : s) c = t[(c ^ ch) & 255] ^ (c >> 8);
  return c ^ 0xFFFFFFFFu;
}
}  // namespace

// ------------------------------------------------------------------ what the open card shows

void App::cap_title(const std::string& title, const std::string& kind) {
  if (!cap_on_ || cap_cur_.contains("title")) return;
  cap_cur_["title"] = title;
  cap_cur_["kind"] = kind;
}

void App::cap_row(const std::string& k, const std::string& v) {
  if (!cap_on_ || k.empty() || v.empty()) return;
  cap_cur_["rows"].push_back({k, v});
}

json App::card_json(const Card& c) const {
  json props = c.props;
  if (props.is_object()) props.erase("_blds");
  return {{"kind", int(c.kind)}, {"id", c.id}, {"lon", c.lon}, {"lat", c.lat}, {"props", props}};
}

void App::card_restore(const json& j) {
  const int k = j.value("kind", 0);
  const double lon = j.value("lon", 0.0), lat = j.value("lat", 0.0);
  if (k == Card::Area) {
    open_area(j.value("id", std::string()));
    return;
  }
  if (k == Card::Spot) {
    open_spot(lon, lat);
    fly_to(lon, lat, std::max(cam_.zoom, 12.0));
    return;
  }
  Card c;
  c.kind = Card::Kind(std::clamp(k, 0, 4));
  c.id = j.value("id", std::string());
  c.lon = lon;
  c.lat = lat;
  c.props = j.value("props", json::object());
  cards_.push_back(c);
  panel_ = Panel::None;
  side_open_ = true;
  if (lon != 0 || lat != 0) fly_to(lon, lat, std::max(cam_.zoom, c.props.value("layer", "") == "parcel" ? 16.0 : 12.0));
}

std::string App::card_label(const Card& c) const {
  if (c.kind == Card::Area) {
    const auto it = areas_.find(c.id);
    if (it != areas_.end() && it->second.is_object() && it->second.contains("name") && it->second["name"].is_string())
      return it->second["name"].get<std::string>();
    return c.id;
  }
  if (c.kind == Card::Spot) {
    char b[64];
    std::snprintf(b, sizeof b, "Spot %.4f, %.4f", c.lat, c.lon);
    return b;
  }
  for (const char* k : {"_addr", "name", "label", "detail", "id"})
    if (c.props.contains(k) && c.props[k].is_string() && !c.props[k].get<std::string>().empty()) return c.props[k].get<std::string>();
  return c.props.value("layer", std::string("Item"));
}

// ------------------------------------------------------------------ groups

void App::grp_load() {
  if (grp_loaded_ || !settings_) return;
  grp_loaded_ = true;
  const auto& d = settings_->data();
  // keep only well-formed groups and items (a hand-edited settings file must not crash the panel)
  if (d.contains("u60groups") && d["u60groups"].is_array())
    for (const auto& g : d["u60groups"]) {
      if (!g.is_object() || !g.contains("id") || !g["id"].is_string() || !g.contains("name") || !g["name"].is_string()) continue;
      json G = {{"id", g["id"]}, {"name", g["name"]}, {"c", g.contains("c") && g["c"].is_string() ? g["c"] : json(kCols[groups_.size() % 8])}, {"items", json::array()}};
      if (g.contains("items") && g["items"].is_array())
        for (const auto& it : g["items"]) {
          if (!it.is_object() || !it.contains("k") || !it["k"].is_string()) continue;
          json I = {{"k", it["k"]}, {"label", it.value("label", "")}, {"kind", it.value("kind", "")},
                    {"card", it.contains("card") && it["card"].is_object() ? it["card"] : json::object()}, {"m", json::array()}};
          if (it.contains("m") && it["m"].is_array())
            for (const auto& m : it["m"])
              if (m.is_array() && m.size() == 4 && m[0].is_string() && m[1].is_number() && m[2].is_string() && m[3].is_string()) I["m"].push_back(m);
          G["items"].push_back(I);
        }
      groups_.push_back(G);
    }
  const auto a = d.find("u60act");
  grp_act_ = a != d.end() && a->is_string() ? a->get<std::string>() : std::string();
}

void App::grp_save() {
  if (!settings_) return;
  settings_->data()["u60groups"] = groups_;
  settings_->data()["u60act"] = grp_act_;
  if (opt_.screenshot.empty()) settings_->save();
}

size_t App::grp_new(const std::string& name) {
  grp_load();
  std::string n = name.substr(0, 40);
  if (n.empty()) n = "Group " + std::to_string(groups_.size() + 1);
  char id[32];
  std::snprintf(id, sizeof id, "g%llx%zu", static_cast<unsigned long long>(std::time(nullptr)), groups_.size());
  groups_.push_back({{"id", id}, {"name", n}, {"c", kCols[groups_.size() % 8]}, {"items", json::array()}});
  grp_act_ = id;
  grp_save();
  return groups_.size() - 1;
}

int App::grp_active() {
  grp_load();
  for (size_t i = 0; i < groups_.size(); ++i)
    if (groups_[i].value("id", "") == grp_act_) return int(i);
  return -1;
}

size_t App::grp_add_items(const std::vector<json>& items, int g) {
  if (g < 0) g = grp_active();
  if (g < 0) g = int(grp_new(""));
  auto& G = groups_[size_t(g)];
  size_t n = 0;
  for (const auto& it : items) {
    bool have = false;
    for (const auto& y : G["items"])
      if (y.value("k", "") == it.value("k", "")) have = true;
    if (!have) {
      G["items"].push_back(it);
      ++n;
    }
  }
  grp_act_ = G.value("id", "");
  grp_save();
  return n;
}

// The open card as a group item: its title, kind, how to reopen it, and every number it showed last frame.
void App::grp_add_card(const std::string& name) {
  grp_load();
  const Card& c = cards_.back();
  if (c.kind == Card::Home || !cap_last_.is_object() || !cap_last_.contains("title")) {
    toast("Open a place first, then add it to a group");
    return;
  }
  json m = json::array();
  std::set<std::string> seen;
  static const std::regex skip("roll|year|since|date|source|commission|records|built|updated|code|position", std::regex::icase);
  for (const auto& r : cap_last_.value("rows", json::array())) {
    std::string l = r[0].get<std::string>();
    if (const auto p = l.find(" ("); p != std::string::npos && l.back() == ')') l = l.substr(0, p);
    if (l.empty() || seen.count(l) || std::regex_search(l, skip)) continue;
    double v;
    std::string u, rp;
    if (!parse_num(r[1].get<std::string>(), v, u, rp)) continue;
    seen.insert(l);
    m.push_back({l, v, u, rp});
  }
  const std::string label = cap_last_.value("title", std::string("Item"));
  std::string kind = cap_last_.value("kind", std::string());
  kind = kind.substr(0, 12);
  const std::string key = std::to_string(int(c.kind)) + ":" + (c.kind == Card::Spot ? std::to_string(c.lon) + "," + std::to_string(c.lat) : c.id.empty() ? label : c.id);
  int g = -1;
  if (!name.empty()) {
    for (size_t i = 0; i < groups_.size(); ++i)
      if (lower(groups_[i].value("name", "")) == lower(name)) g = int(i);
    if (g < 0) g = int(grp_new(name));
  }
  const size_t n = grp_add_items({{{"k", key}, {"label", label}, {"kind", kind}, {"card", card_json(c)}, {"m", m}}}, g);
  const auto& G = groups_[size_t(grp_active())];
  toast(n ? "Added " + label + " to \xe2\x80\x9c" + G.value("name", "") + "\xe2\x80\x9d (" + std::to_string(G["items"].size()) + ")"
          : label + " is already in \xe2\x80\x9c" + G.value("name", "") + "\xe2\x80\x9d");
}

void App::group_command(const std::string& arg) {
  grp_load();
  std::string a = arg;
  while (!a.empty() && a.back() == ' ') a.pop_back();
  while (!a.empty() && a[0] == ' ') a.erase(0, 1);
  const auto open = [this] {
    find_tab_ = 3;
    panel_ = Panel::Find;
    side_open_ = true;
  };
  const std::string la = lower(a);
  std::string verb = la.substr(0, la.find(' ')), rest = a.find(' ') == std::string::npos ? "" : a.substr(a.find(' ') + 1);
  if (verb == "add") {
    grp_add_card(rest);
  } else if (verb == "new") {
    grp_new(rest);
    open();
  } else if (verb == "del" || verb == "delete") {
    for (size_t i = 0; i < groups_.size(); ++i)
      if (lower(groups_[i].value("name", "")) == lower(rest)) {
        toast("Deleted " + groups_[i].value("name", ""));
        if (groups_[i].value("id", "") == grp_act_) grp_act_.clear();
        groups_.erase(groups_.begin() + long(i));
        grp_save();
        return;
      }
    toast("No group called " + rest);
  } else {
    for (const auto& g : groups_)
      if (!a.empty() && lower(g.value("name", "")) == la) grp_act_ = g.value("id", "");
    open();
  }
}

namespace {
struct GRow {
  std::string l, u, r;
  bool sum = false;
  std::vector<std::optional<double>> vals;
  std::vector<std::pair<size_t, size_t>> cov;
};
std::vector<GRow> grp_rows(const std::vector<const json*>& gs) {
  std::vector<std::string> labs;
  for (const auto* g : gs)
    for (const auto& it : (*g)["items"])
      for (const auto& m : it.value("m", json::array())) {
        const std::string l = m[0].get<std::string>();
        if (std::find(labs.begin(), labs.end(), l) == labs.end()) labs.push_back(l);
      }
  std::vector<GRow> out;
  for (const auto& l : labs) {
    GRow x;
    x.l = l;
    std::vector<std::vector<double>> per;
    for (const auto* g : gs) {
      std::vector<double> vs;
      for (const auto& it : (*g)["items"])
        for (const auto& m : it.value("m", json::array()))
          if (m[0] == l) {
            vs.push_back(m[1].get<double>());
            if (x.u.empty()) x.u = m[2].get<std::string>();
            if (x.r.empty()) x.r = m[3].get<std::string>();
          }
      x.cov.push_back({vs.size(), (*g)["items"].size()});
      per.push_back(vs);
    }
    x.sum = is_sum(l, x.u);
    bool any = false;
    for (const auto& vs : per) {
      if (vs.empty()) x.vals.push_back(std::nullopt);
      else {
        double s = 0;
        for (const double v : vs) s += v;
        x.vals.push_back(x.sum ? s : median(vs));
        any = true;
      }
    }
    if (any) out.push_back(std::move(x));
  }
  return out;
}
std::string show(const GRow& x, const std::optional<double>& v) {
  if (!v) return "\xe2\x80\x93";
  std::string u = x.u == "R" ? "" : x.u;
  return x.r + fmt0(*v) + (u.empty() ? "" : u == "%" || u[0] == '/' ? u : " " + u);
}
}  // namespace

void App::ui_groups() {
  grp_load();
  const bool open = cards_.back().kind != Card::Home && cap_last_.is_object() && cap_last_.contains("title");
  if (groups_.empty()) {
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(col(kMuted), "Make your own groups of places, any mix: plots, houses, suburbs, towns, wards, municipalities, substations, "
                                    "lines or power stations. Open one and press + Group on its card (or type GROUP ADD), or ctrl-click several "
                                    "on the map and press Make group. Groups are saved and compared side by side below.");
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
  }
  std::vector<const json*> gs;
  for (const auto& g : groups_)
    if (!g["items"].empty()) gs.push_back(&g);
  ImGui::PushFont(font_mono_);
  ImGui::AlignTextToFramePadding();
  ImGui::TextColored(col(kMuted), "%zu GROUP%s", groups_.size(), groups_.size() == 1 ? "" : "S");
  ImGui::SameLine();
  if (chip("+ New group", false, ImVec2(100, 22))) grp_new("");
  if (!gs.empty()) {
    ImGui::SameLine(0, 4);
    if (chip("CSV", false, ImVec2(44, 22))) {
      const auto R = grp_rows(gs);
      std::string s = "Measure,How";
      for (const auto* g : gs) s += "," + csvq((*g).value("name", ""));
      s += "\nItems,count";
      for (const auto* g : gs) s += "," + std::to_string((*g)["items"].size());
      s += "\n";
      for (const auto& x : R) {
        s += csvq(x.l + (x.u.empty() ? "" : " (" + x.u + ")")) + "," + (x.sum ? "total" : "median");
        for (const auto& v : x.vals) {
          char b[40] = "";
          if (v) std::snprintf(b, sizeof b, "%.4f", *v);
          std::string t = b;
          while (t.find('.') != std::string::npos && (t.back() == '0' || t.back() == '.')) {
            const bool dot = t.back() == '.';
            t.pop_back();
            if (dot) break;
          }
          s += "," + t;
        }
        s += "\n";
      }
      std::vector<std::string> L;
      for (const auto* g : gs)
        for (const auto& it : (*g)["items"])
          for (const auto& m : it.value("m", json::array()))
            if (std::find(L.begin(), L.end(), m[0].get<std::string>()) == L.end()) L.push_back(m[0].get<std::string>());
      s += "\nGroup,Item,Kind";
      for (const auto& l : L) s += "," + csvq(l);
      s += "\n";
      for (const auto* g : gs)
        for (const auto& it : (*g)["items"]) {
          s += csvq((*g).value("name", "")) + "," + csvq(it.value("label", "")) + "," + csvq(it.value("kind", ""));
          for (const auto& l : L) {
            std::string v;
            for (const auto& m : it.value("m", json::array()))
              if (m[0] == l) v = fmt0(m[1].get<double>());
            for (auto& ch : v)
              if (ch == ' ') ch = '\0';
            v.erase(std::remove(v.begin(), v.end(), '\0'), v.end());
            s += "," + v;
          }
          s += "\n";
        }
      ImGui::SetClipboardText(s.c_str());
      std::string where;
      if (settings_ && opt_.screenshot.empty()) {
        const fs::path p = fs::path(settings_->path()).parent_path() / "groups.csv";
        std::ofstream f(p, std::ios::binary);
        if (f << s) where = " and saved to " + p.string();
      }
      toast("Groups copied as CSV" + where, 5);
    }
  }
  ImGui::PopFont();
  ImGui::Spacing();
  const size_t msel = msel_.size();
  int del = -1;
  for (size_t gi = 0; gi < groups_.size(); ++gi) {
    auto& g = groups_[gi];
    ImGui::PushID(int(gi));
    const bool act = g.value("id", "") == grp_act_;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float W = ImGui::GetContentRegionAvail().x;
    auto* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(ImVec2(p0.x, p0.y + 6), ImVec2(p0.x + 10, p0.y + 16), u32(g.value("c", "#35d0f0").c_str()), 2);
    ImGui::SetCursorScreenPos(ImVec2(p0.x + 16, p0.y));
    char nb[64];
    std::snprintf(nb, sizeof nb, "%s", g.value("name", "").c_str());
    ImGui::SetNextItemWidth(W * 0.55f);
    if (ImGui::InputText("##name", nb, sizeof nb, ImGuiInputTextFlags_EnterReturnsTrue) || ImGui::IsItemDeactivatedAfterEdit()) {
      if (nb[0]) g["name"] = std::string(nb);
      grp_save();
    }
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(col(kMuted), "%zu item%s%s", g["items"].size(), g["items"].size() == 1 ? "" : "s", act ? " \xc2\xb7 adding here" : "");
    auto& items = g["items"];
    if (items.empty()) ImGui::TextColored(col(kFaint), "Empty. Open a place and add it.");
    int rm = -1;
    float lx = 0;
    for (size_t i = 0; i < items.size(); ++i) {
      const std::string lab = items[i].value("label", ""), kd = items[i].value("kind", "");
      const std::string t = (kd.empty() ? "" : kd.substr(0, 5) + " ") + lab;
      const float tw = ImGui::CalcTextSize(t.c_str()).x + 30;
      if (lx > 0 && lx + tw < W) ImGui::SameLine(0, 4);
      else lx = 0;
      lx += tw + 4;
      ImGui::PushID(int(i));
      const ImVec2 q = ImGui::GetCursorScreenPos();
      if (ImGui::InvisibleButton("##go", ImVec2(tw - 18, 22))) card_restore(items[i].value("card", json::object()));
      const bool hv = ImGui::IsItemHovered();
      if (hv) ImGui::SetTooltip("Open %s", lab.c_str());
      dl->AddRect(q, ImVec2(q.x + tw, q.y + 22), hv ? u32(kAccent) : u32(kLine), 3);
      float x = q.x + 6;
      if (!kd.empty()) {
        const std::string k5 = kd.substr(0, 5);
        dl->AddText(font_mono_, 9.5f, ImVec2(x, q.y + 6), u32(kFaint), k5.c_str());
        x += font_mono_->CalcTextSizeA(9.5f, FLT_MAX, 0, k5.c_str()).x + 4;
      }
      dl->AddText(ImVec2(x, q.y + 3), u32(kInk), lab.c_str());
      ImGui::SameLine(0, 0);
      if (ImGui::InvisibleButton("##rm", ImVec2(18, 22))) rm = int(i);
      icons::draw(dl, icons::Id::Close, ImVec2(q.x + tw - 9, q.y + 11), 9, ImGui::IsItemHovered() ? u32(kInk) : u32(kMuted), 1.3f);
      ImGui::PopID();
    }
    if (rm >= 0) {
      items.erase(items.begin() + rm);
      grp_save();
    }
    ImGui::PushFont(font_mono_);
    if (chip("+ Open card", false, ImVec2(96, 22), open)) {
      grp_act_ = g.value("id", "");
      grp_add_card("");
    }
    if (!open && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Open a place first");
    ImGui::SameLine(0, 4);
    const std::string sl = "+ Selection" + (msel ? " (" + std::to_string(msel) + ")" : std::string());
    if (chip(sl.c_str(), false, ImVec2(ImGui::CalcTextSize(sl.c_str()).x + 14, 22), msel > 0)) msel_to_group(int(gi));
    if (!msel && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Ctrl-click places on the map first");
    if (!act) {
      ImGui::SameLine(0, 4);
      if (chip("Add here", false, ImVec2(72, 22))) {
        grp_act_ = g.value("id", "");
        grp_save();
      }
    }
    ImGui::SameLine(0, 4);
    const bool sure = grp_del_sure_ == g.value("id", "");
    const std::string dlab = sure ? "Delete " + std::to_string(items.size()) + " items?" : "Delete";
    if (chip(dlab.c_str(), sure, ImVec2(ImGui::CalcTextSize(dlab.c_str()).x + 14, 22))) {
      if (!items.empty() && !sure) grp_del_sure_ = g.value("id", "");
      else del = int(gi);
    }
    ImGui::PopFont();
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    ImGui::PopID();
  }
  if (del >= 0) {
    if (groups_[size_t(del)].value("id", "") == grp_act_) grp_act_ = groups_.size() > 1 ? groups_[size_t(del == 0 ? 1 : 0)].value("id", "") : "";
    groups_.erase(groups_.begin() + del);
    grp_del_sure_.clear();
    grp_save();
    return;
  }
  if (gs.empty()) return;
  ImGui::PushFont(font_mono_);
  ImGui::TextColored(col(kMuted), "SIDE BY SIDE");
  ImGui::PopFont();
  const auto R = grp_rows(gs);
  if (ImGui::BeginTable("##grpt", int(gs.size()) + 1, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp)) {
    ImGui::TableSetupColumn("##l", ImGuiTableColumnFlags_WidthStretch, 1.4f);
    for (size_t i = 0; i < gs.size(); ++i) ImGui::TableSetupColumn(("##g" + std::to_string(i)).c_str(), ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    for (const auto* g : gs) {
      ImGui::TableNextColumn();
      {
        const ImVec2 q = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(q.x, q.y + 4), ImVec2(q.x + 9, q.y + 13), u32((*g).value("c", "#35d0f0").c_str()), 2);
        ImGui::Dummy(ImVec2(9, 16));
      }
      ImGui::SameLine(0, 5);
      ImGui::TextUnformatted((*g).value("name", "").c_str());
      ImGui::PushFont(font_small_);
      ImGui::TextColored(col(kFaint), "%zu item%s", (*g)["items"].size(), (*g)["items"].size() == 1 ? "" : "s");
      ImGui::PopFont();
    }
    for (const auto& x : R) {
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::PushTextWrapPos(0);
      ImGui::TextColored(col(kMuted), "%s", x.l.c_str());
      ImGui::PopTextWrapPos();
      ImGui::PushFont(font_small_);
      ImGui::TextColored(col(kFaint), "%s", x.sum ? "total" : "median");
      ImGui::PopFont();
      std::optional<double> mx, mn;
      size_t nv = 0;
      for (const auto& v : x.vals)
        if (v) {
          ++nv;
          mx = mx ? std::max(*mx, *v) : *v;
          mn = mn ? std::min(*mn, *v) : *v;
        }
      for (size_t i = 0; i < x.vals.size(); ++i) {
        ImGui::TableNextColumn();
        const auto& v = x.vals[i];
        const bool hi = nv > 1 && v && *v == *mx, lo = nv > 1 && v && *v == *mn && !hi;
        ImGui::PushFont(font_mono_);
        ImGui::TextColored(hi ? col(kAccent) : col(kInk), "%s%s", hi ? "\xe2\x86\x91 " : lo ? "\xe2\x86\x93 " : "", show(x, v).c_str());
        ImGui::PopFont();
        if (x.cov[i].first && x.cov[i].first < x.cov[i].second) {
          ImGui::PushFont(font_small_);
          ImGui::TextColored(col(kFaint), "%zu of %zu", x.cov[i].first, x.cov[i].second);
          ImGui::PopFont();
        }
      }
    }
    ImGui::EndTable();
  }
  ImGui::PushTextWrapPos(0);
  ImGui::PushFont(font_small_);
  ImGui::TextColored(col(kFaint), "Counts (people, MW, km, properties\xe2\x80\xa6) are totals; values (rand, %%, density) are medians. \xe2\x80\x9c" "2 of 3\xe2\x80\x9d means only some items have that number.");
  ImGui::PopFont();
  ImGui::PopTextWrapPos();
}

// ------------------------------------------------------------------ ctrl-click selection (fb102 part 4)

json App::msel_item(const Card& c) const {
  const std::string key = std::to_string(int(c.kind)) + ":" + (c.kind == Card::Spot ? std::to_string(c.lon) + "," + std::to_string(c.lat) : c.id);
  json it = {{"k", key}, {"label", card_label(c)}, {"card", card_json(c)}, {"lon", c.lon}, {"lat", c.lat}};
  const std::string layer = c.props.value("layer", "");
  it["kind"] = c.kind == Card::Area ? "Muni" : layer == "parcel" ? "Plot" : layer.substr(0, 12);
  if (c.kind == Card::Area) {
    const auto a = areas_.find(c.id);
    if (a != areas_.end() && a->second.contains("bbox")) {
      const auto& b = a->second["bbox"];
      it["lon"] = (b[0].get<double>() + b[2].get<double>()) / 2;
      it["lat"] = (b[1].get<double>() + b[3].get<double>()) / 2;
    }
  }
  return it;
}

// A ctrl-click: what the click would open goes into the selection instead (again: out of it).
void App::msel_click(const Card& before_back, size_t before_n) {
  const bool opened = cards_.size() > before_n || cards_.back().kind != before_back.kind || cards_.back().id != before_back.id;
  if (!opened) return;
  const Card got = cards_.back();
  // the card the click opened goes away again: a ctrl-click selects, it does not open
  if (cards_.size() > before_n) cards_.pop_back();
  else cards_.back() = before_back;
  const json it = msel_item(got);
  for (size_t i = 0; i < msel_.size(); ++i)
    if (msel_[i]["k"] == it["k"]) {
      const std::string l = msel_[i].value("label", "");
      msel_.erase(msel_.begin() + long(i));
      toast("Deselected " + l + (msel_.empty() ? "" : " \xc2\xb7 " + std::to_string(msel_.size()) + " still selected"));
      return;
    }
  // the first ctrl-click also takes the card that is open
  if (msel_.empty() && before_back.kind != Card::Home && before_back.kind != Card::Near) {
    const json o = msel_item(before_back);
    if (o["k"] != it["k"]) msel_.push_back(o);
  }
  msel_.push_back(it);
  toast(std::to_string(msel_.size()) + " selected \xc2\xb7 ctrl-click again to deselect \xc2\xb7 Esc clears");
}

void App::msel_to_group(int g) {
  if (msel_.empty()) {
    toast("Ctrl-click places on the map to select them first");
    return;
  }
  std::vector<json> items;
  static const std::regex skip("^(id|fid|lat|lon|lng|code|year|rgb|a|w|r|la|lrgb|minz|maxz|dash|value_flag)$", std::regex::icase);
  for (const auto& s : msel_) {
    json it = {{"k", "s:" + s.value("k", "")}, {"label", s.value("label", "")}, {"kind", s.value("kind", "")}, {"card", s["card"]}};
    json m = json::array();
    const auto& props = s["card"].value("props", json::object());
    for (const auto& [k, v] : props.items())
      if (v.is_number() && k.size() > 2 && k[0] != '_' && !std::regex_search(k, skip)) {
        std::string l = k;
        for (auto& ch : l) ch = ch == '_' ? ' ' : ch;
        l[0] = char(std::toupper(static_cast<unsigned char>(l[0])));
        m.push_back({l, v.get<double>(), "", k == "value" || k == "sale" ? "R" : ""});
      }
    if (s["card"].value("kind", 0) == Card::Area) {
      const auto a = areas_.find(s["card"].value("id", ""));
      if (a != areas_.end() && a->second.contains("metrics") && a->second["metrics"].is_object())
        for (const auto& [k, v] : a->second["metrics"].items())
          if (v.is_number()) m.push_back({k, v.get<double>(), "", ""});
    }
    it["m"] = m;
    items.push_back(it);
  }
  const size_t n = grp_add_items(items, g);
  toast("Added " + std::to_string(n) + " to \xe2\x80\x9c" + groups_[size_t(grp_active())].value("name", "") + "\xe2\x80\x9d");
}

void App::ui_msel_bar() {
  if (msel_.empty()) return;
  const float W = std::min(560.0f, float(cam_.w) - 32);
  const float cx = (free_left() + free_right()) / 2;
  ImGui::SetNextWindowPos(ImVec2(cx, free_top() + 70), ImGuiCond_Always, ImVec2(0.5f, 0));
  ImGui::SetNextWindowSizeConstraints(ImVec2(200, 0), ImVec2(W, 300));
  ImGui::PushStyleColor(ImGuiCol_WindowBg, col(kPanel));
  ImGui::PushStyleColor(ImGuiCol_Border, col(kAccent));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10, 6));
  ImGui::Begin("##msel", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
  std::string names;
  for (size_t i = 0; i < msel_.size() && i < 3; ++i) names += (i ? ", " : "") + msel_[i].value("label", "");
  if (msel_.size() > 3) names += " \xe2\x80\xa6";
  ImGui::AlignTextToFramePadding();
  ImGui::Text("%zu selected", msel_.size());
  ImGui::SameLine(0, 6);
  ImGui::TextColored(col(kMuted), "\xc2\xb7 %s", names.c_str());
  ImGui::SameLine(0, 14);
  if (chip("List", msel_list_, ImVec2(44, 22))) msel_list_ = !msel_list_;
  ImGui::SameLine(0, 4);
  if (chip("Make group", false, ImVec2(90, 22))) {
    const size_t g = grp_new("");
    msel_to_group(int(g));
    find_tab_ = 3;
    panel_ = Panel::Find;
    side_open_ = true;
  }
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("Put the selected places in a new group and compare it");
  ImGui::SameLine(0, 4);
  bool clear = chip("Clear", false, ImVec2(52, 22));
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("Esc");
  if (msel_list_) {
    ImGui::Separator();
    int rm = -1;
    for (size_t i = 0; i < msel_.size(); ++i) {
      ImGui::PushID(int(i));
      if (ImGui::Selectable(msel_[i].value("label", "").c_str(), false, 0, ImVec2(W - 60, 0))) card_restore(msel_[i]["card"]);
      ImGui::SameLine(W - 40);
      if (ImGui::SmallButton("\xc3\x97")) rm = int(i);
      ImGui::PopID();
    }
    if (rm >= 0) msel_.erase(msel_.begin() + rm);
  }
  block_window();
  ImGui::End();
  ImGui::PopStyleVar(3);
  ImGui::PopStyleColor(2);
  if (clear) msel_.clear();
}

// ------------------------------------------------------------------ map highlights: the selection and the open plot's buildings

void App::ui_sel_draw() {
  auto* dl = ImGui::GetBackgroundDrawList();
  // h: metres above the ground. In 3D a building's highlight sits on its roof, so the walls in front do not cover it and it
  // does not paint over neighbouring buildings at ground level (website patch_render102 item 1)
  const bool stand = cam_.pitch > 5 && lstate_.buildings;
  const auto poly = [&](const json& ring, ImU32 fill, ImU32 line, float lw, double h = 0) {
    std::vector<ImVec2> pts;
    for (const auto& q : ring) {
      double sx, sy, fx, fy;
      cam_.to_flat(q[0].get<double>(), q[1].get<double>(), fx, fy);
      cam_.tilt(fx, fy, stand ? h * cam_.px_per_m() : 0.0, sx, sy);
      pts.push_back(ImVec2(float(sx), float(sy)));
    }
    if (pts.size() < 3) return;
    if (fill) dl->AddConcavePolyFilled(pts.data(), int(pts.size()), fill);
    dl->AddPolyline(pts.data(), int(pts.size()), line, ImDrawFlags_Closed, lw);
  };
  // areas on the ground go to the map, which drapes them on the terrain under the buildings (website patch_render102)
  std::vector<MapRenderer::Highlight> ground;
  const auto ground_ring = [&](const json& ring, ImU32 fill, ImU32 line, float lw) {
    MapRenderer::Highlight h;
    for (const auto& q : ring) h.ring.push_back({q[0].get<double>(), q[1].get<double>()});
    h.fill = fill, h.line = line, h.width = lw;
    ground.push_back(std::move(h));
  };
  // the open plot (or building): its outline and every building on it
  const Card& c = cards_.back();
  if (c.kind == Card::Facility && c.props.value("layer", "") == "parcel" && panel_ == Panel::None) {
    if (c.props.contains("_ring")) ground_ring(c.props["_ring"], 0, u32(kAccent, 0.9f), 2);
    if (c.props.contains("_blds"))
      for (const auto& b : c.props["_blds"]) poly(b["r"], u32(kAccent, 0.42f), u32(kAccent), 1.6f, b.value("h", 0.0));
  }
  if (c.kind == Card::Facility && c.props.value("layer", "") == "building" && c.props.contains("_ring"))
    poly(c.props["_ring"], u32(kAccent, 0.42f), u32(kAccent), 2, c.props.value("h", 0.0));
  for (size_t i = 0; i < msel_.size(); ++i) {
    const auto& s = msel_[i];
    const auto& p = s["card"].value("props", json::object());
    if (p.contains("_ring")) ground_ring(p["_ring"], u32(kAccent, 0.18f), u32(kAccent), 2.4f);
    if (p.contains("_blds"))
      for (const auto& b : p["_blds"]) poly(b["r"], u32(kAccent, 0.45f), u32(kAccent), 1.2f, b.value("h", 0.0));
    double sx, sy;
    cam_.to_screen(geo::mx(s.value("lon", 0.0)), geo::my(s.value("lat", 0.0)), sx, sy);
    const ImVec2 q{float(sx), float(sy)};
    dl->AddCircle(q, 9, u32(kAccent), 0, 2.4f);
    dl->AddCircleFilled(q, 7, u32(kAccent, 0.25f));
    const std::string n = std::to_string(i + 1);
    dl->AddText(font_mono_, 10, ImVec2(q.x + 11, q.y - 16), u32(kAccent), n.c_str());
  }
  if (map_) map_->set_highlights(ground);
}

// The buildings on a plot, once the buildings tiles there are loaded: [{r: ring, h, m2, k}]
void App::plot_buildings(Card& c) {
  if (!c.props.contains("_ring") || (c.props.contains("_blds") && !c.props["_blds"].empty())) return;
  const double t = glfwGetTime();
  if (c.props.value("_bt", 0.0) > t - 0.5) return;  // look again at most twice a second while tiles load
  c.props["_bt"] = t;
  std::vector<std::pair<double, double>> ring;
  for (const auto& q : c.props["_ring"]) ring.push_back({q[0].get<double>(), q[1].get<double>()});
  json out = json::array();
  for (const auto& b : map_->buildings_in(ring)) {
    json r = json::array();
    for (const auto& [x, y] : b.ring) r.push_back({x, y});
    out.push_back({{"r", r}, {"h", b.h}, {"m2", b.m2}, {"k", b.k}});
  }
  c.props["_blds"] = out;
}

// The roll street address of a plot by its SG code (24 shards keyed by crc32(sg21) % 24, as on the website). "" while loading or none.
std::string App::roll_addr(const std::string& sg) {
  if (sg.size() != 21) return {};
  const int i = int(crc32s(sg) % 24);
  auto it = raddr_.find(i);
  if (it == raddr_.end()) {
    auto r = raddr_req_.find(i);
    if (r == raddr_req_.end()) {
      char n[32];
      std::snprintf(n, sizeof n, "/v1/data/raddr%02d", i);
      raddr_req_[i] = fetch(n);
      return {};
    }
    if (r->second.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return {};
    auto j = r->second.get();
    raddr_[i] = j && j->is_object() ? *j : json::object();
    raddr_req_.erase(r);
    it = raddr_.find(i);
  }
  const auto a = it->second.find(sg);
  return a != it->second.end() && a->is_string() ? a->get<std::string>() : std::string();
}

}  // namespace gsa
