// Watched places (website parts 10 and 31): municipalities, wards and spots on the watchlist, with
// columns you choose, sorting, CSV, and a note when a watched place's figures change.
#include <algorithm>
#include <cmath>
#include <ctime>

#include "app.hpp"
#include "find.hpp"
#include "icons.hpp"
#include "ui_theme.hpp"

namespace gsa {

using json = nlohmann::json;
using namespace ui;

namespace {

double jnum(const json& v) { return v.is_number() ? v.get<double>() : NAN; }

std::string short_muni(std::string n) {
  for (const char* s : {" Local Municipality", " Metropolitan Municipality", " District Municipality"})
    if (n.size() > std::string(s).size() && n.compare(n.size() - std::string(s).size(), std::string::npos, s) == 0)
      n.resize(n.size() - std::string(s).size());
  return n;
}

std::string money(double v) {
  if (!(v == v)) return "\xe2\x80\x93";
  char b[32];
  if (v >= 1e6) std::snprintf(b, sizeof b, "R%.2fm", v / 1e6);
  else return "R" + find::fmt_num(v);
  return b;
}

struct Col {
  const char* k;
  const char* label;
};
const Col kMonCols[] = {{"win", "Winner"}, {"pop", "People"},   {"med", "Median value"}, {"un", "Unemployment"},
                        {"inc", "Income"}, {"mat", "Matric"},   {"net", "Internet"},     {"inf", "Informal"},
                        {"pv", "Solar"},   {"wsa", "Green Drop"}, {"dens", "Per km\xc2\xb2"}};

}  // namespace

// one figure of a watched place: its municipality's (wards and spots show their municipality's figures)
double App::mon_value(const json& e, const std::string& k, std::string* text) const {
  const std::string t = e.value("t", ""), id = e.value("id", "");
  const find::Muni* m = nullptr;
  const json* wrow = nullptr;
  std::map<std::string, size_t> ci;
  if (webcards_.is_object() && webcards_.contains("wx")) {
    const auto& cols = webcards_["wx"]["cols"];
    for (size_t i = 0; i < cols.size(); ++i) ci[cols[i].get<std::string>()] = i;
    if (t == "w")
      if (auto it = webcards_["wx"]["w"].find(id); it != webcards_["wx"]["w"].end()) wrow = &*it;
  }
  if (fdata_) {
    if (t == "m") m = fdata_->muni(id);
    else if (t == "w" && wrow && ci.count("mc")) m = fdata_->muni((*wrow)[ci["mc"]].is_string() ? (*wrow)[ci["mc"]].get<std::string>() : "");
    else m = fdata_->muni_at(e.value("lon", 0.0), e.value("lat", 0.0));
    if (!m && t == "w") m = fdata_->muni_at(e.value("lon", 0.0), e.value("lat", 0.0));
  }
  if (k == "win") {
    if (wrow && ci.count("win") && (*wrow)[ci["win"]].is_string()) {
      const std::string p = (*wrow)[ci["win"]].get<std::string>();
      if (text) *text = party_short(p);
      return NAN;
    }
    if (m && !m->win.empty() && text) *text = party_short(m->win) + "  " + std::to_string(m->win_wards) + "/" + std::to_string(m->wards) + " wards";
    return NAN;
  }
  if (!m) return NAN;
  const double v = k == "pop" ? m->pop : k == "med" ? m->med : k == "un" ? m->un : k == "inc" ? m->inc : k == "mat" ? m->mat
                 : k == "net" ? m->net : k == "inf" ? m->inf : k == "pv" ? m->pv : k == "wsa" ? m->wsa : k == "dens" ? m->dens : -1;
  if (v < 0) return NAN;
  if (text) {
    char b[48];
    if (k == "pop" || k == "dens" || k == "pv") *text = find::fmt_num(v);
    else if (k == "med" || k == "inc") {
      std::snprintf(b, sizeof b, "R%sk", find::fmt_num(v / 1000).c_str());
      *text = b;
    } else {
      std::snprintf(b, sizeof b, "%.0f%%", v);
      *text = b;
    }
  }
  return v;
}

// the baseline for Since watched: a municipality's median value, or a ward's own median and people
json App::mon_now(const json& e) const {
  const std::string t = e.value("t", ""), id = e.value("id", "");
  if (t == "m" && fdata_) {
    const auto* m = fdata_->muni(id);
    if (!m) return nullptr;
    return json{{"med", m->med > 0 ? json(m->med) : json(nullptr)}, {"pop", m->pop > 0 ? json(m->pop) : json(nullptr)}};
  }
  if (t == "w" && webcards_.is_object() && webcards_.contains("wx")) {
    const auto& cols = webcards_["wx"]["cols"];
    std::map<std::string, size_t> ci;
    for (size_t i = 0; i < cols.size(); ++i) ci[cols[i].get<std::string>()] = i;
    const auto it = webcards_["wx"]["w"].find(id);
    if (it == webcards_["wx"]["w"].end()) return nullptr;
    const double med = jnum((*it)[ci["med"]]), pop = jnum((*it)[ci["pop"]]);
    return json{{"med", med == med ? json(med) : json(nullptr)}, {"pop", pop == pop ? json(pop) : json(nullptr)}};
  }
  return nullptr;
}

// what changed since the place was watched; empty when nothing did
std::string App::mon_diff(const json& e, int* dir) const {
  if (!e.contains("v") || !e["v"].is_object()) return {};
  const json n = mon_now(e);
  if (!n.is_object()) return {};
  const json& o = e["v"];
  const double nm = jnum(n["med"]), om = o.contains("med") ? jnum(o["med"]) : NAN;
  if (nm == nm && om == om && om > 0 && std::fabs(nm - om) / om >= 0.01) {
    if (dir) *dir = nm > om ? 1 : -1;
    return "median value " + money(om) + " \xe2\x86\x92 " + money(nm);
  }
  if (nm == nm && !(om == om)) return "now has a median value of " + money(nm);
  return {};
}

// on load: take baselines for newly watched places and say which watched places changed
void App::mon_check() {
  auto& L = settings_->data()["mon"];
  if (!L.is_array() || L.empty() || !fdata_) return;
  const bool wards = std::any_of(L.begin(), L.end(), [](const json& e) { return e.value("t", "") == "w"; });
  if (wards && !(webcards_.is_object() && webcards_.contains("wx"))) {
    webcard("");
    return;  // try again once the ward table is in
  }
  bool ch = false;
  std::vector<std::string> msgs;
  for (auto& e : L) {
    const std::string t = e.value("t", "");
    if (t != "m" && t != "w") continue;
    if (!e.contains("v")) {
      if (json n = mon_now(e); n.is_object()) {
        n["at"] = long(std::time(nullptr));
        e["v"] = n;
        ch = true;
      }
      continue;
    }
    const std::string d = mon_diff(e);
    if (d.empty()) continue;
    const std::string key = mon_now(e).dump();
    if (e["v"].value("seen", "") == key) continue;
    e["v"]["seen"] = key;
    ch = true;
    msgs.push_back(e.value("n", "") + ": " + d + " since you started watching");
  }
  mon_checked_ = true;
  if (ch && opt_.screenshot.empty()) settings_->save();
  if (!msgs.empty()) {
    std::string m = msgs[0];
    if (msgs.size() > 1) m += " \xc2\xb7 " + msgs[1];
    if (msgs.size() > 2) m += " \xc2\xb7 and " + std::to_string(msgs.size() - 2) + " more";
    toast(m);
  }
}

// the place the open card shows, as a watchlist entry; null when it is not a municipality, ward or spot
json App::mon_entry() const {
  if (cards_.empty()) return nullptr;
  const Card& c = cards_.back();
  if (c.kind == Card::Area) {
    const bool ward = c.id.size() == 8 && std::all_of(c.id.begin(), c.id.end(), ::isdigit);
    if (ward) {
      double lon = 0, lat = 0;
      ward_pos(c.id, lon, lat);
      std::string n = "Ward " + c.id;
      if (const json* w = const_cast<App*>(this)->webcard(c.id); w && w->is_object())
        if (w->contains("title")) n = (*w)["title"].get<std::string>();
      if (webcards_.is_object() && webcards_.contains("wx")) {
        const auto& cols = webcards_["wx"]["cols"];
        std::map<std::string, size_t> ci;
        for (size_t i = 0; i < cols.size(); ++i) ci[cols[i].get<std::string>()] = i;
        if (auto it = webcards_["wx"]["w"].find(c.id); it != webcards_["wx"]["w"].end() && ci.count("no") && ci.count("muni")) {
          const auto& r = *it;
          const std::string no = r[ci["no"]].is_number() ? std::to_string(r[ci["no"]].get<int>()) : r[ci["no"]].is_string() ? r[ci["no"]].get<std::string>() : "";
          const std::string mu = r[ci["muni"]].is_string() ? short_muni(r[ci["muni"]].get<std::string>()) : "";
          if (!no.empty()) n = "Ward " + no + (mu.empty() ? "" : ", " + mu);
        }
      }
      return json{{"t", "w"}, {"id", c.id}, {"n", n}, {"lon", lon}, {"lat", lat}};
    }
    if (fdata_)
      if (const auto* m = fdata_->muni(c.id))
        return json{{"t", "m"}, {"id", c.id}, {"n", short_muni(m->name)}, {"lon", (m->bb[0] + m->bb[2]) / 2}, {"lat", (m->bb[1] + m->bb[3]) / 2}};
    return nullptr;
  }
  if (c.kind == Card::Spot) {
    char b[64];
    std::snprintf(b, sizeof b, "Spot %.4f, %.4f", c.lat, c.lon);
    char id[64];
    std::snprintf(id, sizeof id, "%.5f,%.5f", c.lon, c.lat);
    return json{{"t", "x"}, {"id", id}, {"n", b}, {"lon", c.lon}, {"lat", c.lat}};
  }
  return nullptr;
}

bool App::mon_has(const json& e) const {
  if (!e.is_object()) return false;
  const auto& L = settings_->data().value("mon", json::array());
  for (const auto& x : L)
    if (x.value("t", "") == e.value("t", "") && x.value("id", "") == e.value("id", "")) return true;
  return false;
}

// WATCH on a municipality, ward or spot card: on, or off again
bool App::mon_toggle() {
  json e = mon_entry();
  if (!e.is_object()) return false;
  auto& L = settings_->data()["mon"];
  if (!L.is_array()) L = json::array();
  for (size_t i = 0; i < L.size(); ++i)
    if (L[i].value("t", "") == e.value("t", "") && L[i].value("id", "") == e.value("id", "")) {
      L.erase(i);
      save_settings();
      toast("Stopped watching " + e.value("n", ""));
      return true;
    }
  if (json n = mon_now(e); n.is_object()) {
    n["at"] = long(std::time(nullptr));
    e["v"] = n;
  }
  L.insert(L.begin(), e);
  while (L.size() > 40) L.erase(L.size() - 1);
  save_settings();
  toast("Watching " + e.value("n", "") + " \xc2\xb7 Shift W shows the watchlist");
  return true;
}

// the Watched places table in the Watchlist panel
void App::ui_watch_places() {
  auto& L = settings_->data()["mon"];
  if (!L.is_array() || L.empty()) return;
  if (!fdata_) {
    ImGui::TextColored(col(kFaint), "Loading figures ...");
    return;
  }
  auto& cs = settings_->data()["moncols"];
  if (!cs.is_array()) cs = json::array({"win", "pop", "med", "un", "inc"});
  std::vector<std::string> C;
  for (const auto& k : cs) C.push_back(k.get<std::string>());
  auto* dl = ImGui::GetWindowDrawList();
  const float w = ImGui::GetContentRegionAvail().x;
  ImGui::Spacing();
  {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    dl->AddText(font_mono_, 11, ImVec2(p.x, p.y + 4), u32(kMuted), ("WATCHED PLACES \xc2\xb7 " + std::to_string(L.size())).c_str());
    ImGui::SetCursorScreenPos(ImVec2(p.x + w - 44, p.y));
    ImGui::PushFont(font_mono_);
    const bool csv = chip("CSV", false, ImVec2(44, 20));
    ImGui::PopFont();
    if (csv) {
      std::string t = "place,kind";
      for (const auto& k : C)
        for (const auto& c : kMonCols)
          if (k == c.k) t += std::string(",") + c.label;
      t += "\n";
      for (const auto& e : L) {
        std::string n = e.value("n", "");
        if (n.find(',') != std::string::npos) n = "\"" + n + "\"";
        const std::string t0 = e.value("t", "");
        t += n + "," + (t0 == "m" ? "municipality" : t0 == "w" ? "ward" : "place");
        for (const auto& k : C) {
          std::string tx;
          const double v = mon_value(e, k, &tx);
          char b[32];
          std::snprintf(b, sizeof b, "%.1f", v);
          t += "," + (k == "win" ? tx : v == v ? std::string(b) : std::string());
        }
        t += "\n";
      }
      ImGui::SetClipboardText(t.c_str());
      toast(std::to_string(L.size()) + " watched places copied as CSV");
    }
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + 26));
  }
  // the column chips
  ImGui::PushFont(font_mono_);
  float x = 0;
  for (const auto& c : kMonCols) {
    const bool on = std::find(C.begin(), C.end(), c.k) != C.end();
    const float bw = ImGui::CalcTextSize(c.label).x + 14;
    if (x > 0 && x + bw > w) x = 0;
    else if (x > 0) ImGui::SameLine(0, 4);
    x += bw + 4;
    if (chip((std::string(c.label) + "##mc").c_str(), on, ImVec2(bw, 22))) {
      if (on) C.erase(std::remove(C.begin(), C.end(), std::string(c.k)), C.end());
      else C.push_back(c.k);
      cs = C;
      save_settings();
    }
  }
  ImGui::PopFont();
  ImGui::Spacing();
  // sorting: click a heading; again flips; a third time clears
  const std::string sk = settings_->data().value("monsort_k", "");
  const int sd = settings_->data().value("monsort_d", 0);
  std::vector<size_t> order(L.size());
  for (size_t i = 0; i < order.size(); ++i) order[i] = i;
  if (!sk.empty() && sd)
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
      std::string ta, tb;
      const double va = mon_value(L[a], sk, &ta), vb = mon_value(L[b], sk, &tb);
      if (sk == "win") return sd > 0 ? ta < tb : ta > tb;
      if (!(va == va)) return false;
      if (!(vb == vb)) return true;
      return sd > 0 ? va < vb : va > vb;
    });
  const bool since = std::any_of(L.begin(), L.end(), [](const json& e) { return e.value("t", "") != "x"; });
  const int ncol = int(C.size()) + 2 + (since ? 1 : 0);
  int remove = -1;
  if (std::any_of(L.begin(), L.end(), [](const json& e) { return e.value("t", "") == "w"; })) webcard("");
  if (ImGui::BeginTable("##mon", ncol, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp)) {
    ImGui::TableSetupColumn("Place", ImGuiTableColumnFlags_WidthStretch, 2.4f);
    for (const auto& k : C)
      for (const auto& c : kMonCols)
        if (k == c.k) ImGui::TableSetupColumn(c.label, ImGuiTableColumnFlags_WidthStretch, k == "win" ? 2.0f : 1.0f);
    if (since) ImGui::TableSetupColumn("Since watched", ImGuiTableColumnFlags_WidthStretch, 2.2f);
    ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 20);
    ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
    ImGui::PushFont(font_small_);
    for (int i = 0; i < ncol; ++i) {
      ImGui::TableSetColumnIndex(i);
      const char* name = ImGui::TableGetColumnName(i);
      if (i >= 1 && i <= int(C.size())) {
        const std::string& k = C[size_t(i - 1)];
        const std::string lbl = std::string(name) + (sk == k ? (sd > 0 ? " \xe2\x86\x91" : " \xe2\x86\x93") : "");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", name);
        if (ImGui::Selectable((lbl + "##h" + k).c_str(), false)) {
          int nd = sk == k ? (sd < 0 ? 1 : 0) : -1;
          settings_->data()["monsort_k"] = nd ? k : "";
          settings_->data()["monsort_d"] = nd;
          save_settings();
        }
      } else if (i == 0) {
        if (ImGui::Selectable("Place##hn", false)) {
          settings_->data()["monsort_k"] = "";
          settings_->data()["monsort_d"] = 0;
          save_settings();
        }
      } else {
        ImGui::TextColored(col(kMuted), "%s", name);
      }
    }
    ImGui::PopFont();
    for (size_t oi : order) {
      const auto& e = L[oi];
      ImGui::TableNextRow();
      ImGui::PushID(int(oi));
      ImGui::TableSetColumnIndex(0);
      const std::string t = e.value("t", "");
      if (ImGui::Selectable(e.value("n", "").c_str(), false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap)) {
        const double lon = e.value("lon", 0.0), lat = e.value("lat", 0.0);
        if (t == "w") open_ward(e.value("id", ""));
        else if (t == "m") {
          open_area(e.value("id", ""));
        } else {
          Card c;
          c.kind = Card::Spot;
          c.lon = lon;
          c.lat = lat;
          cards_.push_back(c);
          fly_to(lon, lat, std::max(cam_.zoom, 13.0));
        }
        panel_ = Panel::None;
      }
      ImGui::PushFont(font_small_);
      std::string sub = t == "m" ? "municipality" : t == "w" ? "ward" : "place";
      if (t != "m" && fdata_)
        if (const auto* m = fdata_->muni_at(e.value("lon", 0.0), e.value("lat", 0.0))) sub += " \xc2\xb7 figures for " + short_muni(m->name);
      ImGui::TextColored(col(kFaint), "%s", sub.c_str());
      ImGui::PopFont();
      for (size_t ci = 0; ci < C.size(); ++ci) {
        ImGui::TableSetColumnIndex(int(ci + 1));
        std::string tx;
        mon_value(e, C[ci], &tx);
        ImGui::PushFont(font_mono_);
        ImGui::TextUnformatted(tx.empty() ? "\xe2\x80\x93" : tx.c_str());
        ImGui::PopFont();
      }
      if (since) {
        ImGui::TableSetColumnIndex(int(C.size() + 1));
        int dir = 0;
        const std::string d = t == "x" ? std::string() : mon_diff(e, &dir);
        ImGui::PushFont(font_small_);
        ImGui::PushTextWrapPos(0);
        if (!d.empty()) ImGui::TextColored(col(dir > 0 ? kOk : dir < 0 ? kWarn : kInk), "%s", d.c_str());
        else ImGui::TextColored(col(kFaint), "%s", e.contains("v") ? "no change" : "\xe2\x80\x93");
        ImGui::PopTextWrapPos();
        ImGui::PopFont();
      }
      ImGui::TableSetColumnIndex(ncol - 1);
      if (ImGui::SmallButton("\xc3\x97")) remove = int(oi);
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("Stop watching %s", e.value("n", "").c_str());
      ImGui::PopID();
    }
    ImGui::EndTable();
  }
  if (remove >= 0) {
    L.erase(size_t(remove));
    save_settings();
  }
  ImGui::PushFont(font_small_);
  ImGui::PushTextWrapPos(0);
  ImGui::TextColored(col(kFaint), "Census figures are 2011; values are municipal roll medians. Wards and places show their municipality's figures.");
  ImGui::PopTextWrapPos();
  ImGui::PopFont();
}

}  // namespace gsa
