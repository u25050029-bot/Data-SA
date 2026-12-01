// Rank as on the website (parts 5, 9, 13, 24, 27, 32 and 38): the grouped menu, a search box, wards and
// suburbs next to municipalities and facilities, keyboard rows with Show more, Copy for Excel, Compare top 4,
// and COL: every municipality coloured by a measure, with its legend, from a clicked number on a card.
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>

#include <GLFW/glfw3.h>
#include <imgui.h>

#include "app.hpp"
#include "icons.hpp"
#include "ui_theme.hpp"

namespace gsa {

using json = nlohmann::json;
using namespace ui;

namespace {

// the website's viridis-like ramp for COL (ui5 RAMP), five equal-count bands
constexpr uint8_t kRamp[5][3] = {{68, 1, 84}, {59, 82, 139}, {33, 145, 140}, {94, 201, 98}, {253, 231, 37}};

struct ColDef {
  const char* key;
  const char* label;
};
// ui5 M: the measures COL can colour by
constexpr ColDef kCols[] = {{"un", "Unemployment (Census 2011)"}, {"inc", "Household income (Census 2011)"},
                            {"mat", "Adults with matric"},        {"net", "Homes with internet (2011)"},
                            {"inf", "Informal dwellings"},        {"elec", "Electric lighting"},
                            {"pv", "Solar yield, kWh/kWp"},       {"wsa", "Green Drop score 2025"},
                            {"med", "Median property value"},     {"dens", "People per km\xc2\xb2"}};

std::string short_muni(std::string n) {
  for (const char* end : {" Local Municipality", " Metropolitan Municipality", " District Municipality"}) {
    const std::string e = end;
    if (n.size() > e.size() && n.compare(n.size() - e.size(), e.size(), e) == 0) n.resize(n.size() - e.size());
  }
  return n;
}

std::string lower(std::string s) {
  for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

double num(const json& v) { return v.is_number() ? v.get<double>() : NAN; }

}  // namespace

const char* App::col_label(const std::string& key) {
  for (const auto& c : kCols)
    if (key == c.key) return c.label;
  return nullptr;
}

std::string App::col_fmt(double v) const {
  const auto f = [](double x) { return find::fmt_num(x); };
  if (col_key_ == "inc" || col_key_ == "med") return "R" + f(v / 1000) + "k";
  if (col_key_ == "pv" || col_key_ == "dens") return f(v);
  char b[16];
  std::snprintf(b, sizeof b, "%.0f%%", v);
  return b;
}

// COL key: colour every municipality by the measure in five equal-count bands (empty: off)
void App::refresh_colours() {
  col_map_.clear();
  if (!col_key_.empty() && fdata_) {
    const auto* m = find::measure(col_key_);
    std::vector<double> vs;
    for (const auto& u : fdata_->munis)
      if (m && u.*(m->field) >= 0) vs.push_back(u.*(m->field));
    std::sort(vs.begin(), vs.end());
    if (!vs.empty()) {
      for (int i = 0; i < 4; ++i) col_br_[size_t(i)] = vs[size_t(std::floor((0.2 * (i + 1)) * double(vs.size() - 1)))];
      col_min_ = vs.front();
      col_max_ = vs.back();
      for (const auto& u : fdata_->munis) {
        const double v = m ? u.*(m->field) : -1;
        if (v < 0) continue;
        int c = 0;
        while (c < 4 && v > col_br_[size_t(c)]) ++c;
        col_map_[u.code] = IM_COL32(kRamp[c][0], kRamp[c][1], kRamp[c][2], 150);
      }
    }
  }
}

void App::set_col(const std::string& key) {
  col_key_ = col_label(key) ? key : std::string();
  refresh_colours();
  if (opt_.screenshot.empty()) {
    settings_->data()["col"] = col_key_;
    settings_->save();
  }
}

// The COL legend over the map's bottom-left corner (ui5 #choroleg).
void App::ui_col_legend() {
  if (col_key_.empty() || col_map_.empty()) return;
  const float w = 250, h = 92, x = free_left() + 12, y = free_bottom() - h - 12;
  ImGui::SetNextWindowPos(ImVec2(x, y));
  ImGui::SetNextWindowSize(ImVec2(w, h));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10, 8));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1);
  ImGui::PushStyleColor(ImGuiCol_WindowBg, col(kPanel, 0.95f));
  ImGui::Begin("##colleg", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
  auto* dl = ImGui::GetWindowDrawList();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const float cw = ImGui::GetContentRegionAvail().x;
  dl->AddText(font_head_, 13.5f, p, u32(kInk), col_label(col_key_));
  ImGui::SetCursorScreenPos(ImVec2(p.x + cw - 16, p.y - 2));
  if (ImGui::InvisibleButton("##colx", ImVec2(16, 16))) set_col("");
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("Stop colouring (COL OFF)");
  icons::draw(dl, icons::Id::Close, ImVec2(p.x + cw - 8, p.y + 6), 11, u32(kMuted), 1.4f);
  const float by = p.y + 22, bw = cw / 5;
  const double edges[6] = {col_min_, col_br_[0], col_br_[1], col_br_[2], col_br_[3], col_max_};
  for (int i = 0; i < 5; ++i) {
    const ImVec2 a(p.x + bw * float(i), by), b(p.x + bw * float(i + 1) - 1, by + 10);
    dl->AddRectFilled(a, b, IM_COL32(kRamp[i][0], kRamp[i][1], kRamp[i][2], 255));
    if (ImGui::IsMouseHoveringRect(a, b)) ImGui::SetTooltip("%s to %s", col_fmt(edges[i]).c_str(), col_fmt(edges[i + 1]).c_str());
  }
  const double ticks[4] = {col_min_, col_br_[1], col_br_[3], col_max_};
  for (int i = 0; i < 4; ++i) {
    const std::string t = col_fmt(ticks[i]);
    const float tw = font_mono_->CalcTextSizeA(10.5f, FLT_MAX, 0, t.c_str()).x;
    const float tx = i == 0 ? p.x : i == 3 ? p.x + cw - tw : p.x + cw * (i == 1 ? 0.4f : 0.8f) - tw / 2;
    dl->AddText(font_mono_, 10.5f, ImVec2(tx, by + 13), u32(kMuted), t.c_str());
  }
  dl->AddText(font_small_, 11.5f, ImVec2(p.x, by + 30), u32(kFaint), "By municipality, in 5 equal-count bands. Grey: no figure.");
  ImGui::End();
  ImGui::PopStyleColor();
  ImGui::PopStyleVar(2);
}

// A clicked number on a card (ui9 and ui20): colour every municipality by it and rank them, or rank wards.
void App::drill(const std::string& label, const std::string& kc) {
  const std::string l = lower(label);
  struct Map {
    const char* word;
    const char* col;    // COL key, or ""
    const char* mrank;  // municipal ranking
    const char* wrank;  // ward ranking
  };
  static const Map M[] = {
      {"people per km", "dens", "mpop", "wpop"}, {"people", "", "mpop", "wpop"},       {"median property value", "med", "mval", "wval"},
      {"unemployment", "un", "mun", "wun"},      {"household income", "inc", "minc", "winc"}, {"adults with matric", "mat", "mmat", "wmat"},
      {"homes with internet", "net", "mnet", ""}, {"informal dwellings", "inf", "minf", ""}, {"piped water", "", "", ""},
      {"solar yield", "pv", "mpv", ""},          {"green drop", "wsa", "mwsa", ""},        {"electric lighting", "elec", "melec", ""}};
  const Map* m = nullptr;
  for (const auto& x : M)
    if (l.rfind(x.word, 0) == 0) {
      m = &x;
      break;
    }
  if (!m) return;
  if (kc == "ward" && *m->wrank) {
    rank_key_ = m->wrank;
    rank_q_.clear();
    find_tab_ = 1;
    panel_ = Panel::Find;
    side_open_ = true;
    toast("Wards ranked by " + l);
    return;
  }
  if (*m->col) set_col(m->col);
  fly_to_bbox(16.3, -34.9, 33.0, -22.1, 6);
  if (*m->mrank) {
    rank_key_ = m->mrank;
    rank_q_.clear();
    find_tab_ = 1;
    panel_ = Panel::Find;
    side_open_ = true;
  }
  toast(*m->col ? "Map coloured by " + l + " for every municipality" : "Ranked by " + l);
}

std::string App::party_short(const std::string& name) const {
  if (webcards_.is_object() && webcards_.contains("parties"))
    for (const auto& p : webcards_["parties"])
      if (p.size() >= 3 && p[0] == name) return p[2].get<std::string>();
  return name;
}

uint32_t App::party_colour(const std::string& name) const {
  if (webcards_.is_object() && webcards_.contains("parties"))
    for (const auto& p : webcards_["parties"])
      if (p.size() >= 2 && p[0] == name) return style::hex(p[1].get<std::string>().c_str()).packed();
  return style::hex("#9aa5ae").packed();
}

bool App::ward_pos(const std::string& id, double& lon, double& lat) const {
  if (!webcards_.is_object() || !webcards_.contains("wx")) return false;
  const auto& w = webcards_["wx"]["w"];
  const auto it = w.find(id);
  if (it == w.end() || !(*it)[2].is_number()) return false;
  lon = (*it)[2].get<double>();
  lat = (*it)[3].get<double>();
  return true;
}

void App::open_ward(const std::string& id) {
  if (!lstate_.shows("wards") && avail_.count("wards")) {
    lstate_.add("wards");
    apply_layers();
  }
  open_area(id, false);
  double lon, lat;
  if (ward_pos(id, lon, lat)) fly_to(lon, lat, std::max(cam_.zoom, 12.0));
}

// Rows of a ranking inside the bounds: wards and suburbs from the card data, the rest from Find.
std::vector<App::Row> App::rank_rows(const std::string& k, const double b[4], bool& loading) {
  std::vector<Row> rows;
  loading = false;
  const auto in = [&](double lon, double lat) { return lon >= b[0] && lon <= b[2] && lat >= b[1] && lat <= b[3]; };
  if (k.size() > 1 && k[0] == 'w') {
    if (!webcards_.is_object() || !webcards_.contains("wx")) {
      webcard("");
      loading = true;
      return rows;
    }
    const auto& cols = webcards_["wx"]["cols"];
    std::map<std::string, size_t> ci;
    for (size_t i = 0; i < cols.size(); ++i) ci[cols[i].get<std::string>()] = i;
    const auto at = [&](const json& r, const char* c) { return num(r[ci[c]]); };
    for (const auto& [id, r] : webcards_["wx"]["w"].items()) {
      const double lon = at(r, "lon"), lat = at(r, "lat");
      if (!(lon == lon) || !in(lon, lat)) continue;
      double x = NAN;
      std::string v, extra;
      char buf[48];
      if (k == "wun" || k == "wmat") {
        x = at(r, k == "wun" ? "un" : "mat");
        std::snprintf(buf, sizeof buf, "%.0f%%", x);
        v = buf;
      } else if (k == "winc") {
        x = at(r, "inc");
        v = "R" + find::fmt_num(x);
      } else if (k == "wval" || k == "wvallo") {
        x = at(r, "med");
        v = "R" + find::fmt_num(x);
        if (x == x) extra = find::fmt_num(at(r, "nval")) + " valued plots";
      } else if (k == "wpop") {
        x = at(r, "pop");
        v = find::fmt_num(x);
      } else if (k == "wmar" || k == "wflt") {
        x = at(r, "mg");
        std::snprintf(buf, sizeof buf, "%.1f pts", x);
        v = buf;
      } else if (k == "wto") {
        x = at(r, "to");
        std::snprintf(buf, sizeof buf, "%.1f%%", x);
        v = buf;
      }
      if (!(x == x)) continue;
      const std::string win = r[ci["win"]].is_string() ? r[ci["win"]].get<std::string>() : std::string();
      if (k == "wflt" && !ward_passes_filters(win, at(r, "mg"), at(r, "to"), r[ci["mc"]].is_string() ? r[ci["mc"]].get<std::string>() : "")) continue;
      Row w;
      w.name = "Ward " + find::fmt_num(at(r, "no")) + ", " + (r[ci["muni"]].is_string() ? r[ci["muni"]].get<std::string>() : std::string());
      w.value = v;
      w.sub = (win.empty() ? std::string("no 2026 result") : party_short(win) + " won") + (extra.empty() ? "" : " \xc2\xb7 " + extra);
      w.x = x;
      w.colour = win.empty() ? style::hex("#8a9aa6").packed() : party_colour(win);
      w.lon = lon;
      w.lat = lat;
      w.ward = id;
      rows.push_back(std::move(w));
    }
  } else if (k.size() > 1 && k[0] == 's') {
    if (!webcards_.is_object() || !webcards_.contains("sx")) {
      webcard("");
      loading = true;
      return rows;
    }
    for (const auto& s : webcards_["sx"]) {
      const double lon = num(s[2]), lat = num(s[3]);
      if (!in(lon, lat)) continue;
      const double x = k == "spop" ? num(s[4]) : k == "sden" ? num(s[5]) : num(s[6]);
      if (!(x == x) || x <= 0) continue;
      Row w;
      w.name = s[0].is_string() ? s[0].get<std::string>() : "Suburb";
      w.value = k == "spop" ? find::fmt_num(x) : k == "sden" ? find::fmt_num(x) + " /km\xc2\xb2" : "R" + find::fmt_num(x);
      std::string mn = s[1].is_string() ? s[1].get<std::string>() : "";
      if (fdata_)
        if (const auto* m = fdata_->muni(mn)) mn = m->name;
      w.sub = short_muni(mn) + " \xc2\xb7 " + find::fmt_num(num(s[4])) + " people";
      w.x = x;
      w.colour = style::hex("#c98bd0").packed();
      w.lon = lon;
      w.lat = lat;
      w.zoom = 13;
      rows.push_back(std::move(w));
    }
  } else if (fdata_) {
    for (const auto& r : find::rank(*fdata_, k, b)) {
      Row w;
      w.name = r.name;
      w.value = r.value;
      w.sub = r.sub;
      w.x = r.x;
      w.colour = r.colour;
      w.lon = r.lon;
      w.lat = r.lat;
      w.area = r.area;
      rows.push_back(std::move(w));
    }
    return rows;  // already sorted
  } else {
    loading = true;
  }
  bool asc = false;
  for (const auto& d : find::rank_defs())
    if (k == d.k) asc = d.ascending;
  std::stable_sort(rows.begin(), rows.end(), [&](const Row& a, const Row& c) { return asc ? a.x < c.x : a.x > c.x; });
  return rows;
}

bool App::ward_passes_filters(const std::string& win, double mg, double to, const std::string& mc) const {
  // the map's ward filters (Filter panel): party, turnout, province
  (void)mg;
  if (!filter_.vote_on()) return true;
  return layers::pass_ward(filter_, party_short(win), to, mc);
}

// The Rank tab: grouped menu, search, In view count, Copy, CSV, rows you can walk with the keyboard.
void App::ui_rank() {
  const auto& defs = find::rank_defs();
  const std::string want = !rank_key_.empty() ? rank_key_ : lstate_.shows("subs") ? "subs" : "mpop";
  const find::RankDef* cur = &defs[0];
  for (const auto& d : defs)
    if (want == d.k) cur = &d;
  ImGui::SetNextItemWidth(-1);
  if (ImGui::BeginCombo("##rank", cur->label, ImGuiComboFlags_HeightLarge)) {
    std::string group;
    for (const auto& d : defs) {
      if (group != d.group) {
        group = d.group;
        ImGui::PushFont(font_mono_);
        ImGui::TextColored(col(kMuted), "%s", group.c_str());
        ImGui::PopFont();
      }
      ImGui::Indent(8);
      if (ImGui::Selectable(d.label, cur == &d)) {
        rank_key_ = d.k;
        rank_q_.clear();
        rank_focus_ = -1;
        rank_more_ = 0;
        if (opt_.screenshot.empty()) {
          settings_->data()["rank"] = rank_key_;
          settings_->save();
        }
      }
      ImGui::Unindent(8);
    }
    ImGui::EndCombo();
  }
  ImGui::Spacing();
  // search this list
  {
    char buf[128];
    std::snprintf(buf, sizeof buf, "%s", rank_q_.c_str());
    ImGui::SetNextItemWidth(-1);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, col(kGround));
    if (ImGui::InputTextWithHint("##rankq", "Search this list", buf, sizeof buf)) {
      rank_q_ = buf;
      rank_focus_ = -1;
    }
    ImGui::PopStyleColor();
  }
  std::vector<Row> rows;
  bool loading = false;
  if (!cur->needs_data) {
    rows = rows_in_view(cur->k);
  } else {
    double x0, y0, x1, y1;
    cam_.to_world(free_left(), free_top(), x0, y0);
    cam_.to_world(free_right(), free_bottom(), x1, y1);
    const double b[4] = {geo::lon_of(x0), geo::lat_of(y1), geo::lon_of(x1), geo::lat_of(y0)};
    rows = rank_rows(cur->k, b, loading);
    if (cur->ascending)
      for (auto& r : rows) r.x = 0;  // no bars when the lowest comes first
  }
  if (!rank_q_.empty()) {
    const std::string q = lower(rank_q_);
    std::erase_if(rows, [&](const Row& r) { return lower(r.name + " " + r.sub).find(q) == std::string::npos; });
  }
  // the heading: In view · N, Copy (tab-separated for Excel), CSV
  ImGui::Spacing();
  {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    auto* dl = ImGui::GetWindowDrawList();
    dl->AddText(font_head_, 13.5f, ImVec2(p.x, p.y + 3), u32(kInk), "In view");
    const std::string n = "\xc2\xb7 " + std::to_string(rows.size());
    const float iw = font_head_->CalcTextSizeA(13.5f, FLT_MAX, 0, "In view").x;
    dl->AddText(font_mono_, 12, ImVec2(p.x + iw + 6, p.y + 4), u32(kMuted), n.c_str());
    const float nw = font_mono_->CalcTextSizeA(12, FLT_MAX, 0, n.c_str()).x;
    ImGui::SetCursorScreenPos(ImVec2(p.x + iw + nw + 14, p.y));
    ImGui::PushFont(font_mono_);
    const bool copy = chip("Copy", false, ImVec2(44, 20), !rows.empty());
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Copy the list, tab-separated, to paste into Excel");
    ImGui::SameLine(ImGui::GetContentRegionMax().x - 36);
    const bool csv = chip("CSV", false, ImVec2(36, 20), !rows.empty());
    ImGui::PopFont();
    const auto cell = [](const std::string& v, char sep) {
      if (sep == '\t') {
        std::string o = v;
        for (auto& ch : o)
          if (ch == '\t' || ch == '\n') ch = ' ';
        return o;
      }
      if (v.find_first_of("\",\n") == std::string::npos) return v;
      std::string o = "\"";
      for (char ch : v) o += ch == '"' ? std::string("\"\"") : std::string(1, ch);
      return o + "\"";
    };
    if (copy || csv) {
      const char sep = copy ? '\t' : ',';
      std::string t = std::string("Rank") + sep + "Name" + sep + "Value" + sep + "Detail\n";
      for (size_t i = 0; i < rows.size(); ++i)
        t += std::to_string(i + 1) + sep + cell(rows[i].name, sep) + sep + cell(rows[i].value, sep) + sep + cell(rows[i].sub, sep) + "\n";
      ImGui::SetClipboardText(t.c_str());
      toast(std::to_string(rows.size()) + (copy ? " rows copied for Excel" : " rows copied as CSV"));
    }
  }
  // Compare top 4, from a municipal or ward ranking (ui32)
  const bool munis = cur->k[0] == 'm', wards = cur->k[0] == 'w';
  if ((munis || wards) && rows.size() >= 2) {
    ImGui::PushFont(font_mono_);
    if (chip("Compare top 4", false, ImVec2(120, 22))) {
      std::vector<std::string> ids;
      for (size_t i = 0; i < rows.size() && ids.size() < 4; ++i) ids.push_back(munis ? rows[i].area : rows[i].ward);
      if (munis) {
        cmp_ = ids;
        cmp_wards_.clear();
      } else {
        cmp_wards_ = ids;
        cmp_.clear();
      }
      find_tab_ = 2;
    }
    ImGui::PopFont();
    if (munis && col_label(std::string(cur->k).substr(1))) {
      ImGui::SameLine(0, 6);
      const std::string ck = std::string(cur->k).substr(1);
      ImGui::PushFont(font_mono_);
      const bool on = col_key_ == ck;
      if (chip(on ? "Colouring map" : "Colour map", on, ImVec2(110, 22))) set_col(on ? "" : ck);
      ImGui::PopFont();
    }
  }
  if (loading) {
    ImGui::TextColored(col(kFaint), cur->k[0] == 'w' ? "Loading ward data ..." : "Loading ...");
  } else if (rows.empty()) {
    ImGui::PushTextWrapPos(0);
    const bool grid_on = lstate_.shows("subs") || lstate_.shows("plants");
    ImGui::TextColored(col(kFaint), "%s", !rank_q_.empty() ? "Nothing in this list matches your search."
                                          : cur->needs_data ? "Nothing of this kind in view. Zoom out or pan."
                                          : grid_on ? "Nothing drawn in view yet. Zoom in to a province or a city."
                                                    : "This ranks what the map draws, and the grid is not on the map.");
    ImGui::PopTextWrapPos();
    if (!cur->needs_data && !grid_on) {
      ImGui::PushFont(font_mono_);
      if (chip("Put the grid on", false, ImVec2(130, 26))) set_topic("grid");
      ImGui::SameLine(0, 6);
      if (chip("Rank municipalities instead", false, ImVec2(210, 26))) rank_key_ = "mpop";
      ImGui::PopFont();
    }
  }
  if (!rows.empty()) rank_list(rows, -24);
  else ImGui::Dummy(ImVec2(0, std::max(0.0f, ImGui::GetContentRegionAvail().y - 24)));
  ImGui::TextColored(col(kFaint), "The list follows the map as you pan and zoom.");
}

// The ranking's rows: a party or measure dot, name and detail, the value, a bar; arrows, Home, End and
// Page keys walk it (the map lights the focused row), Enter opens it, Show more past the first 50.
void App::rank_list(std::vector<Row>& rows, float height) {
  ImGui::BeginChild("##ranklist", ImVec2(0, height), false, ImGuiWindowFlags_NavFlattened);
  const bool focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput;
  const int shown = int(std::min(rows.size(), size_t(50 + rank_more_)));
  if (focused) {
    const int n = shown;
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) rank_focus_ = std::min(n - 1, rank_focus_ + 1);
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) rank_focus_ = std::max(0, rank_focus_ - 1);
    if (ImGui::IsKeyPressed(ImGuiKey_Home)) rank_focus_ = 0;
    if (ImGui::IsKeyPressed(ImGuiKey_End)) rank_focus_ = n - 1;
    if (ImGui::IsKeyPressed(ImGuiKey_PageDown)) rank_focus_ = std::min(n - 1, rank_focus_ + 10);
    if (ImGui::IsKeyPressed(ImGuiKey_PageUp)) rank_focus_ = std::max(0, rank_focus_ - 10);
  }
  double top = 0;
  for (const auto& r : rows) top = std::max(top, r.x);
  rank_hover_.clear();
  int open = -1;
  for (int i = 0; i < shown; ++i) {
    const Row& r = rows[size_t(i)];
    ImGui::PushID(i);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const float h = r.sub.empty() ? 34.0f : 50.0f;
    const bool fo = rank_focus_ == i;
    if (ImGui::InvisibleButton("##r", ImVec2(w, h))) open = i;
    const bool hov = ImGui::IsItemHovered();
    if (fo && focused) ImGui::SetScrollHereY(0.5f);
    auto* dl = ImGui::GetWindowDrawList();
    if (hov || fo) dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h - 2), u32(kHover), 3);
    if (fo) dl->AddRect(p, ImVec2(p.x + w, p.y + h - 2), u32(kAccent), 3);
    if (hov || fo) {
      rank_hover_ = r.area;
      rank_hover_ward_ = r.ward;
    }
    const ImU32 c = r.colour ? r.colour : u32(kAccent);
    dl->AddCircleFilled(ImVec2(p.x + 6, p.y + 11), 4.5f, c);
    const float vw = font_mono_->CalcTextSizeA(13, FLT_MAX, 0, r.value.c_str()).x;
    dl->PushClipRect(p, ImVec2(p.x + w - vw - 10, p.y + h), true);
    dl->AddText(font_ui_, 14, ImVec2(p.x + 18, p.y + 3), u32(kInk), r.name.c_str());
    if (!r.sub.empty()) dl->AddText(font_small_, 12.5f, ImVec2(p.x + 18, p.y + 21), u32(kMuted), r.sub.c_str());
    dl->PopClipRect();
    dl->AddText(font_mono_, 13, ImVec2(p.x + w - vw - 2, p.y + 4), u32(kInk), r.value.c_str());
    const float by = p.y + h - 8;
    if (top > 0 && r.x > 0) dl->AddRectFilled(ImVec2(p.x + 2, by), ImVec2(p.x + 2 + float((w - 4) * r.x / top), by + 3), c, 2);
    dl->AddLine(ImVec2(p.x, p.y + h - 1), ImVec2(p.x + w, p.y + h - 1), u32(kLine));
    ImGui::PopID();
  }
  if (focused && rank_focus_ >= 0 && rank_focus_ < shown && (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter)))
    open = rank_focus_;
  if (int(rows.size()) > shown) {
    ImGui::Spacing();
    ImGui::PushFont(font_mono_);
    const std::string more = "Show more (" + std::to_string(rows.size() - size_t(shown)) + " left)";
    if (chip(more.c_str(), false, ImVec2(-1, 26))) rank_more_ += 50;
    ImGui::PopFont();
  }
  ImGui::EndChild();
  if (open >= 0) {
    const Row& r = rows[size_t(open)];
    rank_focus_ = open;
    if (!r.ward.empty()) open_ward(r.ward);
    else if (!r.area.empty()) open_area(r.area);
    else if (r.pick >= 0) {
      const auto& drawn = map_->drawn_facilities();
      if (size_t(r.pick) < drawn.size()) open_facility(drawn[size_t(r.pick)]);
      fly_to(r.lon, r.lat, std::max(cam_.zoom, 11.0));
    } else if (r.lon != 0) fly_to(r.lon, r.lat, r.zoom > 0 ? r.zoom : std::max(cam_.zoom, 11.0));
  }
}

}  // namespace gsa

namespace gsa {

// Compare wards side by side (website part 21): one column per ward, highs and lows marked, CSV and Copy.
void App::ui_compare_wards() {
  if (!webcards_.is_object() || !webcards_.contains("wx")) {
    webcard("");
    ImGui::TextColored(col(kFaint), "Loading ward data ...");
    return;
  }
  const auto& cols = webcards_["wx"]["cols"];
  std::map<std::string, size_t> ci;
  for (size_t i = 0; i < cols.size(); ++i) ci[cols[i].get<std::string>()] = i;
  std::vector<std::pair<std::string, const json*>> ws;
  for (const auto& id : cmp_wards_) {
    const auto& w = webcards_["wx"]["w"];
    if (auto it = w.find(id); it != w.end()) ws.emplace_back(id, &*it);
  }
  if (ws.empty()) return;
  const auto at = [&](const json& r, const char* c) { return num(r[ci[c]]); };
  const auto pc = [](double v) {
    char b[16];
    std::snprintf(b, sizeof b, "%.0f%%", v);
    return v == v ? std::string(b) : std::string("\xe2\x80\x93");
  };
  struct RowDef {
    const char* label;
    const char* col;
    int fmt;     // 0 number, 1 rand, 2 percent, 3 points, 4 rand a year, 5 one decimal under 10
    int better;  // +1 higher is better, -1 lower is better, 0 neither
  };
  static const RowDef R[] = {{"People (2022 estimate)", "pop", 0, 0},     {"People per km\xc2\xb2", "dens", 5, 0},
                             {"Median property value", "med", 1, 0},      {"Valued plots", "nval", 0, 0},
                             {"Winning margin (2026), points", "mg", 3, 0}, {"Turnout (2026)", "to", 2, 1},
                             {"Unemployment (2011)", "un", 2, -1},         {"Household income (2011)", "inc", 4, 1},
                             {"Adults with matric", "mat", 2, 1},          {"Homes with internet", "net", 2, 1},
                             {"Informal dwellings", "inf", 2, -1},         {"Piped water", "wat", 2, 1},
                             {"Flush toilet", "flush", 2, 1},              {"Homes with a car", "car", 2, 1},
                             {"Homes owned", "own", 2, 0}};
  const auto cell = [&](const RowDef& d, double v) -> std::string {
    if (!(v == v)) return "\xe2\x80\x93";
    char b[32];
    switch (d.fmt) {
      case 1: return "R" + find::fmt_num(v);
      case 2: return pc(v);
      case 3: std::snprintf(b, sizeof b, "%.1f pts", v); return b;
      case 4: return "R" + find::fmt_num(v) + "/yr";
      case 5:
        if (v < 10) {
          std::snprintf(b, sizeof b, "%.1f", v);
          return b;
        }
        return find::fmt_num(v);
      default: return find::fmt_num(v);
    }
  };
  const auto title = [&](const json& r) {
    return "Ward " + find::fmt_num(at(r, "no")) + ", " + (r[ci["muni"]].is_string() ? r[ci["muni"]].get<std::string>() : std::string());
  };
  ImGui::PushFont(font_mono_);
  section(font_mono_, (std::to_string(ws.size()) + (ws.size() > 1 ? " WARDS" : " WARD")).c_str());
  ImGui::SameLine(ImGui::GetContentRegionAvail().x - 150);
  const bool copy = chip("Copy", false, ImVec2(44, 20));
  ImGui::SameLine(0, 4);
  const bool csv = chip("CSV", false, ImVec2(44, 20));
  ImGui::SameLine(0, 4);
  const bool clear = chip("Clear", false, ImVec2(52, 20));
  ImGui::PopFont();
  if (clear) {
    cmp_wards_.clear();
    return;
  }
  if (copy || csv) {
    const char sep = copy ? '\t' : ',';
    std::string t = "Measure";
    for (const auto& w : ws) t += sep + title(*w.second);
    t += "\n";
    for (const auto& d : R) {
      t += d.label;
      for (const auto& w : ws) t += sep + cell(d, at(*w.second, d.col));
      t += "\n";
    }
    ImGui::SetClipboardText(t.c_str());
    toast(copy ? "Ward table copied for Excel" : "Ward table copied as CSV");
  }
  std::string remove;
  if (ImGui::BeginTable("##cmpw", int(ws.size()) + 1, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchSame)) {
    ImGui::TableSetupColumn("##l", ImGuiTableColumnFlags_WidthFixed, ws.size() >= 3 ? 140.0f : 128.0f);
    for (size_t i = 0; i < ws.size(); ++i) ImGui::TableSetupColumn(("##c" + std::to_string(i)).c_str());
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    for (size_t i = 0; i < ws.size(); ++i) {
      const json& r = *ws[i].second;
      ImGui::TableNextColumn();
      ImGui::PushID(int(i));
      ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - 14);
      ImGui::TextColored(col(kAccent), "%s", title(r).c_str());
      ImGui::PopTextWrapPos();
      if (ImGui::IsItemClicked()) open_ward(ws[i].first);
      const std::string win = r[ci["win"]].is_string() ? r[ci["win"]].get<std::string>() : std::string();
      ImGui::PushFont(font_small_);
      ImGui::TextColored(col(kFaint), "%s", win.empty() ? "no 2026 result" : (party_short(win) + " won").c_str());
      ImGui::SameLine();
      if (ImGui::SmallButton("x")) remove = ws[i].first;
      ImGui::PopFont();
      ImGui::PopID();
    }
    for (const auto& d : R) {
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::PushFont(font_small_);
      ImGui::PushTextWrapPos(0);
      ImGui::TextColored(col(kMuted), "%s", d.label);
      ImGui::PopTextWrapPos();
      ImGui::PopFont();
      double hi = -1e300, lo = 1e300;
      int nv = 0;
      for (const auto& w : ws) {
        const double v = at(*w.second, d.col);
        if (v == v) {
          hi = std::max(hi, v);
          lo = std::min(lo, v);
          ++nv;
        }
      }
      for (const auto& w : ws) {
        ImGui::TableNextColumn();
        const double v = at(*w.second, d.col);
        const bool ih = nv >= 2 && hi > lo && v == hi, il = nv >= 2 && hi > lo && v == lo;
        const bool good = (ih && d.better > 0) || (il && d.better < 0), bad = (ih && d.better < 0) || (il && d.better > 0);
        ImGui::PushFont(font_mono_);
        ImGui::TextColored(col(good ? kOk : bad ? kWarn : kInk), "%s", cell(d, v).c_str());
        ImGui::PopFont();
        if (ih || il) {
          const ImVec2 q = ImGui::GetItemRectMax(), q0 = ImGui::GetItemRectMin();
          const float cx = q.x + 7, cy = (q0.y + q.y) / 2;
          const ImU32 tc = u32(good ? kOk : bad ? kWarn : kMuted);
          auto* dl = ImGui::GetWindowDrawList();
          if (ih) dl->AddTriangleFilled(ImVec2(cx - 3.5f, cy + 2.5f), ImVec2(cx + 3.5f, cy + 2.5f), ImVec2(cx, cy - 3), tc);
          else dl->AddTriangleFilled(ImVec2(cx - 3.5f, cy - 2.5f), ImVec2(cx + 3.5f, cy - 2.5f), ImVec2(cx, cy + 3), tc);
          if (ImGui::IsMouseHoveringRect(q0, q)) ImGui::SetTooltip(ih ? "Highest of these" : "Lowest of these");
        }
      }
    }
    ImGui::EndTable();
  }
  if (!remove.empty()) cmp_wards_.erase(std::remove(cmp_wards_.begin(), cmp_wards_.end(), remove), cmp_wards_.end());
  ImGui::Spacing();
  ImGui::PushTextWrapPos(0);
  ImGui::PushFont(font_small_);
  ImGui::TextColored(col(kFaint), "People: Stats SA 2022 ward estimates. Values: municipal rolls joined to SG plots. Jobs, income, education and services: "
                                  "Census 2011 matched to 2026 wards. Margin and turnout: IEC 2026.");
  ImGui::PopFont();
  ImGui::PopTextWrapPos();
  if (ws.size() < 4) {
    ImGui::Spacing();
    ImGui::TextColored(col(kMuted), "Add more: open a ward and press CMP.");
  }
}

// CMP on a ward card adds the ward; a ward list replaces a municipal one and the reverse (website part 21).
bool App::cmp_ward_current() {
  if (cards_.empty()) return false;
  const Card& c = cards_.back();
  std::string id;
  if (c.kind == Card::Area && c.id.size() == 8) id = c.id;
  else if (c.kind == Card::Facility && c.props.value("layer", "") == "wards" && c.props.contains("id") && c.props["id"].is_string())
    id = c.props["id"].get<std::string>();
  if (id.empty()) return false;
  if (!cmp_.empty()) {
    cmp_.clear();
    toast("Compare now holds wards");
  }
  if (std::find(cmp_wards_.begin(), cmp_wards_.end(), id) == cmp_wards_.end()) {
    if (cmp_wards_.size() >= 4) cmp_wards_.erase(cmp_wards_.begin());
    cmp_wards_.push_back(id);
  }
  return true;
}

}  // namespace gsa

namespace gsa {

// PEER: the 3 municipalities most like this one (website part 8): people, density, income, unemployment and
// matric as z-scores (logs for the first three), metros only against metros.
void App::open_peers(const std::string& code) {
  if (!fdata_) {
    toast("Loading the municipal figures ...");
    return;
  }
  const auto* me = fdata_->muni(code);
  if (!me) {
    toast("PEER: open a municipality first");
    return;
  }
  using F = double (*)(double);
  struct K {
    double find::Muni::*f;
    F tr;
  };
  static const K keys[] = {{&find::Muni::pop, [](double v) { return std::log10(v); }},
                           {&find::Muni::dens, [](double v) { return std::log10(v + 1); }},
                           {&find::Muni::inc, [](double v) { return std::log10(v); }},
                           {&find::Muni::un, [](double v) { return v; }},
                           {&find::Muni::mat, [](double v) { return v; }}};
  double mu[5], sd[5];
  for (int i = 0; i < 5; ++i) {
    double s = 0, s2 = 0;
    int n = 0;
    for (const auto& m : fdata_->munis) {
      const double v = m.*(keys[i].f);
      if (v > 0) {
        const double t = keys[i].tr(v);
        s += t;
        s2 += t * t;
        ++n;
      }
    }
    mu[i] = n ? s / n : 0;
    sd[i] = n ? std::sqrt(std::max(0.0, s2 / n - mu[i] * mu[i])) : 1;
    if (sd[i] == 0) sd[i] = 1;
  }
  const auto z = [&](const find::Muni& m, int i) {
    const double v = m.*(keys[i].f);
    return v > 0 ? (keys[i].tr(v) - mu[i]) / sd[i] : NAN;
  };
  const bool metro = code.size() == 3;
  std::vector<std::pair<double, const find::Muni*>> ds;
  for (const auto& m : fdata_->munis) {
    if (m.code == code || (m.code.size() == 3) != metro) continue;
    double d = 0;
    int k = 0;
    for (int i = 0; i < 5; ++i) {
      const double a = z(m, i), b = z(*me, i);
      if (a == a && b == b) {
        d += (a - b) * (a - b);
        ++k;
      }
    }
    ds.emplace_back(k ? std::sqrt(d / k) : 9, &m);
  }
  std::sort(ds.begin(), ds.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  if (ds.empty()) {
    toast("No peers found");
    return;
  }
  cmp_ = {code};
  cmp_wards_.clear();
  std::string names;
  for (size_t i = 0; i < ds.size() && i < 3; ++i) {
    cmp_.push_back(ds[i].second->code);
    names += (i ? ", " : "") + short_muni(ds[i].second->name);
  }
  find_tab_ = 2;
  panel_ = Panel::Find;
  side_open_ = true;
  toast("Compared with the 3 most similar municipalities: " + names, 4);
}

// ------------------------------------------------------------------ Find per ward (website part 17)

// A ward as a Find "municipality": its own Census, people and value figures, its centre as the
// shape, solar and Green Drop from its municipality.
bool App::ward_muni(const std::string& id, find::Muni& m) const {
  if (!webcards_.is_object() || !webcards_.contains("wx")) return false;
  const auto& cols = webcards_["wx"]["cols"];
  const auto it = webcards_["wx"]["w"].find(id);
  if (it == webcards_["wx"]["w"].end()) return false;
  const auto& r = *it;
  std::map<std::string, size_t> ci;
  for (size_t i = 0; i < cols.size(); ++i) ci[cols[i].get<std::string>()] = i;
  const auto g = [&](const char* c) {
    const auto k = ci.find(c);
    return k != ci.end() && r[k->second].is_number() ? r[k->second].get<double>() : -1.0;
  };
  const auto gs = [&](const char* c) {
    const auto k = ci.find(c);
    return k != ci.end() && r[k->second].is_string() ? r[k->second].get<std::string>() : std::string();
  };
  m = find::Muni{};
  m.code = id;
  const double lon = g("lon"), lat = g("lat");
  m.ring = {{lon, lat}};
  m.bb[0] = m.bb[2] = lon;
  m.bb[1] = m.bb[3] = lat;
  m.pop = g("pop");
  m.dens = g("dens");
  m.med = g("nval") >= 3 ? g("med") : -1;
  m.un = g("un");
  m.inc = g("inc");
  m.mat = g("mat");
  m.net = g("net");
  m.inf = g("inf");
  m.elec = g("elec");
  m.wat = g("wat");
  m.car = g("car");
  const std::string w = gs("win");
  m.win = w.empty() ? std::string() : party_short(w);
  std::string muni = gs("muni");
  for (const char* s2 : {" Local Municipality", " Metropolitan Municipality"})
    if (const auto p = muni.find(s2); p != std::string::npos) muni.resize(p);
  const double no = g("no");
  m.name = "Ward " + (no >= 0 ? std::to_string(int(no)) : id) + (muni.empty() ? "" : ", " + muni);
  m.prov = gs("prov");
  if (fdata_)
    if (const auto* pm = fdata_->muni(gs("mc"))) {
      m.pv = pm->pv;
      m.wsa = pm->wsa;
    }
  return true;
}

void App::run_wards() {
  wpass_.clear();
  wpass_ready_ = false;
  if (!find_ward_ || rules_.empty() || !fdata_ || !webcards_.is_object() || !webcards_.contains("wx")) return;
  find::Muni m;
  for (const auto& [id, r] : webcards_["wx"]["w"].items())
    if (ward_muni(id, m) && std::all_of(rules_.begin(), rules_.end(), [&](const find::Rule& ru) { return find::pass(*fdata_, m, ru); }))
      wpass_.insert(id);
  wpass_ready_ = true;
}

void App::set_find_ward(bool on) {
  find_ward_ = on;
  settings_->data()["fxlvl"] = on ? "w" : "m";
  if (opt_.screenshot.empty()) settings_->save();
  if (on) {
    webcard("");
    if (!lstate_.shows("wards") && avail_.count("wards")) {
      lstate_.add("wards");
      apply_layers();
    }
  }
  run_wards();
}

void App::ui_find_wards() {
  if (!webcards_.is_object() || !webcards_.contains("wx") || !fdata_) {
    webcard("");
    ImGui::TextColored(col(kFaint), "Loading ward figures ...");
    return;
  }
  if (!wpass_ready_) run_wards();
  std::vector<Row> rows;
  find::Muni m;
  for (const auto& id : wpass_) {
    if (!ward_muni(id, m)) continue;
    Row r;
    r.name = m.name;
    r.ward = id;
    r.x = std::max(0.0, m.pop);
    r.value = find::fmt_num(std::max(0.0, m.pop));
    r.sub = find::why(*fdata_, m, rules_);
    r.colour = u32(kAccent);
    r.lon = m.bb[0];
    r.lat = m.bb[1];
    rows.push_back(std::move(r));
  }
  std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.x > b.x; });
  const size_t total = rows.size();
  if (rows.size() > 120) rows.resize(120);
  ImGui::PushFont(font_mono_);
  section(font_mono_, "WARDS THAT MATCH \xc2\xb7 BY PEOPLE");
  if (!rows.empty() && chip("CSV", false, ImVec2(44, 20))) {
    std::string csv = "ward,people,detail\n";
    for (const auto& r : rows) csv += "\"" + r.name + "\"," + r.value + ",\"" + r.sub + "\"\n";
    ImGui::SetClipboardText(csv.c_str());
    toast(std::to_string(rows.size()) + " wards copied as CSV");
  }
  ImGui::SameLine(0, 4);
  if (chip("Clear", false, ImVec2(56, 20))) {
    set_rules({});
    ImGui::PopFont();
    return;
  }
  ImGui::PopFont();
  if (rows.empty()) ImGui::TextColored(col(kFaint), "No ward meets every condition. Loosen one.");
  else rows_list(rows, "wfound", -60);
  ImGui::PushTextWrapPos(0);
  if (total > 120) ImGui::TextColored(col(kFaint), "Showing the 120 biggest of %s. Add a condition to narrow it.", find::fmt_num(double(total)).c_str());
  ImGui::TextColored(col(kFaint), "Census figures are 2011 per ward; values are ward roll medians where at least 3 plots are valued; distances run "
                                  "from the ward centre. Conditions with no ward figure use the municipality's.");
  ImGui::PopTextWrapPos();
}

}  // namespace gsa
