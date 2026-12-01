// Sidebar content: the home card, area, facility and spot cards (type tag, title, function
// strip, tabs), and the rail panels (Find and Rank, List, Areas, Views, Watch, Keys).
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <map>

#include <GLFW/glfw3.h>
#include <imgui.h>

#include "app.hpp"
#include "commands.hpp"
#include "icons.hpp"
#include "ui_theme.hpp"

namespace gsa {

using nlohmann::json;
using namespace ui;

namespace {

std::string fmt_num(double v) {
  char b[32];
  const double a = std::abs(v);
  if (a >= 1e9) std::snprintf(b, sizeof b, "%.1fbn", v / 1e9);
  else if (a >= 1e6) std::snprintf(b, sizeof b, "%.2fm", v / 1e6);
  else if (a >= 1e4) std::snprintf(b, sizeof b, "%.0fk", v / 1e3);
  else if (a >= 100) std::snprintf(b, sizeof b, "%.0f", v);
  else std::snprintf(b, sizeof b, "%.1f", v);
  return b;
}

std::string fmt_rand(double v) { return "R " + fmt_num(v); }

std::string fmt_km(double km) {
  char b[32];
  std::snprintf(b, sizeof b, km < 10 ? "%.1f km" : "%.0f km", km);
  return b;
}

double km_between(double lon0, double lat0, double lon1, double lat1) {
  const double r = geo::kPi / 180, x = (lon1 - lon0) * r * std::cos((lat0 + lat1) / 2 * r), y = (lat1 - lat0) * r;
  return 6371.0 * std::hypot(x, y);
}

const json* latest_metric(const json& area, const std::string& name) {
  if (!area.contains("metrics") || !area["metrics"].is_array()) return nullptr;
  for (const auto& m : area["metrics"])
    if (m.value("metric", "") == name && m.contains("v") && m["v"].is_number()) return &m;
  return nullptr;  // the API orders each metric newest first
}

std::optional<double> metric(const json& area, const std::string& name) {
  if (const auto* m = latest_metric(area, name)) return (*m)["v"].get<double>();
  return std::nullopt;
}

std::string percentage(double value) {
  char buffer[32];
  std::snprintf(buffer, sizeof buffer, "%.1f%%", value);
  return buffer;
}

const char* area_tag_colour(const std::string& kind) {
  if (kind == "COUNTRY") return "#7df9ff";
  if (kind == "PROV") return "#a3b9c8";
  if (kind == "MUNI" || kind == "METRO" || kind == "DIST") return "#3ddc84";
  return "#8aa0ae";
}

std::string upper(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), ::toupper);
  return s;
}

std::string prop_text(const json& v) {
  if (v.is_string()) return v.get<std::string>();
  if (v.is_boolean()) return v.get<bool>() ? "yes" : "no";
  if (v.is_number_integer()) return std::to_string(v.get<int64_t>());
  if (v.is_number()) {
    char b[32];
    std::snprintf(b, sizeof b, "%g", v.get<double>());
    return b;
  }
  return v.dump();
}

}  // namespace

// ------------------------------------------------------------------ data

const json* App::area_data(const std::string& id) {
  auto it = areas_.find(id);
  if (it != areas_.end()) return it->second.contains("error") ? nullptr : &it->second;
  if (!area_req_.count(id)) area_req_[id] = fetch("/v1/areas/" + api::url_encode(id));
  return nullptr;
}

std::vector<const json*> App::all_munis() {
  std::vector<const json*> out;
  const json* za = area_data("ZA");
  if (!za || !za->contains("children")) return out;
  for (const auto& p : (*za)["children"]) {
    const json* pa = area_data(p["id"].get<std::string>());
    if (!pa || !pa->contains("children")) continue;
    for (const auto& m : (*pa)["children"]) out.push_back(&m);
  }
  return out;
}

// ------------------------------------------------------------------ card parts

bool App::float_button(const char* tip) {
  const ImVec2 keep = ImGui::GetCursorPos();
  const float w = ImGui::GetWindowContentRegionMax().x;
  ImGui::SetCursorPos(ImVec2(w - 50, keep.y - 2));
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const bool click = ImGui::InvisibleButton("##float", ImVec2(22, 22));
  const bool hov = ImGui::IsItemHovered();
  if (hov) ImGui::SetTooltip("%s", tip);
  icons::draw(ImGui::GetWindowDrawList(), icons::Id::Windows, ImVec2(p.x + 11, p.y + 11), 12, hov ? u32(kInk) : u32(kMuted), 1.3f);
  ImGui::SetCursorPos(keep);
  return click;
}

bool App::close_button() {
  if (in_kept_) return false;  // a kept card has its own header
  const ImVec2 keep = ImGui::GetCursorPos();
  const float w = ImGui::GetWindowContentRegionMax().x;
  ImGui::SetCursorPos(ImVec2(w - 22, keep.y - 2));
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const bool click = ImGui::InvisibleButton("##close", ImVec2(22, 22));
  const bool hov = ImGui::IsItemHovered();
  if (hov) ImGui::SetTooltip("Close (Esc)");
  icons::draw(ImGui::GetWindowDrawList(), icons::Id::Close, ImVec2(p.x + 11, p.y + 11), 13, hov ? u32(kInk) : u32(kMuted), 1.4f);
  ImGui::SetCursorPos(keep);
  return click;
}

void App::card_head(const char* tag, const char* tag_colour, const char* kind, const std::string& title, const std::string& sub,
                    const std::string& data_line) {
  cap_title(title, kind);
  if (in_kept_) {  // the kept header already names it; keep the sub line for context
    if (!sub.empty()) {
      ImGui::PushTextWrapPos(0);
      ImGui::TextColored(col(kMuted), "%s", sub.c_str());
      ImGui::PopTextWrapPos();
    }
    (void)tag, (void)tag_colour, (void)kind, (void)title, (void)data_line;
    return;
  }
  auto* dl = ImGui::GetWindowDrawList();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const ImVec2 ts = font_mono_->CalcTextSizeA(10.5f, FLT_MAX, 0, tag);
  dl->AddRectFilled(ImVec2(p.x, p.y + 1), ImVec2(p.x + ts.x + 10, p.y + 17), u32(tag_colour), 3);
  dl->AddText(font_mono_, 10.5f, ImVec2(p.x + 5, p.y + 2.5f), u32(kAccentInk), tag);
  dl->AddText(font_mono_, 11, ImVec2(p.x + ts.x + 18, p.y + 2.5f), u32(kMuted), kind);
  ImGui::Dummy(ImVec2(ts.x + 10, 20));
  ImGui::PushFont(font_title_);
  ImGui::PushTextWrapPos(ImGui::GetContentRegionAvail().x - 10);
  ImGui::TextUnformatted(title.c_str());
  ImGui::PopTextWrapPos();
  ImGui::PopFont();
  if (!sub.empty()) {
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(col(kMuted), "%s", sub.c_str());
    ImGui::PopTextWrapPos();
  }
  if (!data_line.empty()) {
    ImGui::PushFont(font_small_);
    ImGui::TextColored(col(kFaint), "Data: %s", data_line.c_str());
    ImGui::PopFont();
  }
}

void App::fn_strip(const std::vector<std::string>& codes) {
  if (in_kept_) return;
  // the first four functions show; the rest fold under More (the website's related-functions menu)
  constexpr size_t kShown = 4;
  ImGui::Spacing();
  ImGui::PushFont(font_mono_);
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(7, 4));
  ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 3);
  auto label = [&](const std::string& code) {
    if (code == "KEEP" && is_kept(cards_.back())) return std::string("KEPT");
    return code;
  };
  auto tip = [&](const std::string& code) {
    const auto* s = commands::find(code);
    if (!s) return;
    ImGui::SetTooltip("%s \xc2\xb7 type %s%s", s->about, code.c_str(), s->ready ? "" : "\nComes in a later milestone");
  };
  for (size_t i = 0; i < codes.size() && i < kShown; ++i) {
    const auto& code = codes[i];
    const auto* s = commands::find(code);
    const bool ready = s && s->ready;
    const std::string l = label(code);
    if (i) ImGui::SameLine(0, 4);
    ImGui::PushID(code.c_str());
    if (chip(l.c_str(), l == "KEPT", ImVec2(ImGui::CalcTextSize(l.c_str()).x + 14, 0), ready)) run_fn(code);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) tip(code);
    ImGui::PopID();
  }
  if (codes.size() > kShown) {
    ImGui::SameLine(0, 4);
    if (chip("More   ", false, ImVec2(ImGui::CalcTextSize("More   ").x + 14, 0))) ImGui::OpenPopup("##morefn");
    {  // a small down chevron in the gap after "More"
      const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
      const float cx = b.x - 13, cy = (a.y + b.y) / 2;
      ImGui::GetWindowDrawList()->AddTriangleFilled(ImVec2(cx - 3.5f, cy - 1.5f), ImVec2(cx + 3.5f, cy - 1.5f),
                                                    ImVec2(cx, cy + 2.5f), u32(kMuted));
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%zu more functions", codes.size() - kShown);
    if (ImGui::BeginPopup("##morefn")) {
      for (size_t i = kShown; i < codes.size(); ++i) {
        const auto* s = commands::find(codes[i]);
        const bool ready = s && s->ready;
        ImGui::BeginDisabled(!ready);
        char line[160];
        std::snprintf(line, sizeof line, "%-7s %s", codes[i].c_str(), s ? s->about : "");
        if (ImGui::Selectable(line)) run_fn(codes[i]);
        ImGui::EndDisabled();
      }
      ImGui::EndPopup();
    }
  }
  // website part 60: "+ Group" on every card's function strip
  ImGui::SameLine(0, 4);
  if (chip("+ Group", false, ImVec2(ImGui::CalcTextSize("+ Group").x + 14, 0))) grp_add_card("");
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("Add this place to your group (GROUP ADD) \xc2\xb7 compare groups under Find \xe2\x80\xba Groups");
  ImGui::PopStyleVar(2);
  ImGui::PopFont();
  ImGui::Spacing();
}

void App::kv_row(const char* k, const std::string& v) {
  cap_row(k, v);
  const float w = ImGui::GetContentRegionAvail().x;
  const ImVec2 p = ImGui::GetCursorScreenPos();
  auto* dl = ImGui::GetWindowDrawList();
  dl->AddText(font_small_, 12.5f, ImVec2(p.x, p.y + 3), u32(kMuted), k);
  const ImVec2 vs = font_mono_->CalcTextSizeA(12, FLT_MAX, 0, v.c_str());
  dl->AddText(font_mono_, 12, ImVec2(p.x + w - vs.x, p.y + 3), u32(kInk), v.c_str());
  dl->AddLine(ImVec2(p.x, p.y + 23), ImVec2(p.x + w, p.y + 23), u32(kLine, 0.6f));
  ImGui::Dummy(ImVec2(w, 24));
}

// A row whose value may be long (school results by year, the ward rank card): wraps under its label.
void App::kv_wrap(const char* k, const std::string& v, bool part) {
  const float w = ImGui::GetContentRegionAvail().x;
  const ImVec2 vs = font_mono_->CalcTextSizeA(12, FLT_MAX, 0, v.c_str());
  const ImVec2 ks = font_small_->CalcTextSizeA(12.5f, FLT_MAX, 0, k);
  if (ks.x + vs.x + 16 <= w) {
    if (!part) {
      kv_row(k, v);
      return;
    }
    const ImVec2 p = ImGui::GetCursorScreenPos();
    auto* dl = ImGui::GetWindowDrawList();
    dl->AddText(font_small_, 12, ImVec2(p.x, p.y + 1), u32(kFaint), k);
    dl->AddText(font_mono_, 11.5f, ImVec2(p.x + w - font_mono_->CalcTextSizeA(11.5f, FLT_MAX, 0, v.c_str()).x, p.y + 1), u32(kMuted), v.c_str());
    ImGui::Dummy(ImVec2(w, 18));
    return;
  }
  if (!part) cap_row(k, v);
  ImGui::PushFont(font_small_);
  ImGui::PushStyleColor(ImGuiCol_Text, col(part ? kFaint : kMuted));
  ImGui::TextUnformatted(k);
  ImGui::PopStyleColor();
  ImGui::PopFont();
  ImGui::PushFont(font_mono_);
  ImGui::PushStyleColor(ImGuiCol_Text, col(kInk));
  ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + w);
  ImGui::TextWrapped("%s", v.c_str());
  ImGui::PopTextWrapPos();
  ImGui::PopStyleColor();
  ImGui::PopFont();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  ImGui::GetWindowDrawList()->AddLine(ImVec2(p.x, p.y + 2), ImVec2(p.x + w, p.y + 2), u32(kLine, 0.6f));
  ImGui::Dummy(ImVec2(w, 6));
}

// ------------------------------------------------------------------ cards

void App::ui_home() {
  ImGui::PushFont(font_title_);
  ImGui::TextUnformatted("Explore South Africa");
  ImGui::PopFont();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const float w = ImGui::GetContentRegionAvail().x;
  ImGui::PushStyleColor(ImGuiCol_Button, col(kHover));
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, col("#1a3340"));
  if (ImGui::Button("##national-profile", ImVec2(w, 58))) open_area("ZA");
  ImGui::PopStyleColor(2);
  auto* dl = ImGui::GetWindowDrawList();
  icons::draw(dl, icons::Id::Globe, ImVec2(p.x + 23, p.y + 29), 23, u32(kAccent));
  dl->PushClipRect(ImVec2(p.x + 44, p.y), ImVec2(p.x + w - 8, p.y + 58), true);
  dl->AddText(font_head_, 16, ImVec2(p.x + 44, p.y + 10), u32(kInk), "National profile");
  dl->AddText(font_ui_, 13, ImVec2(p.x + 44, p.y + 33), u32(kMuted), "Country indicators and provinces");
  dl->PopClipRect();
  const float gap = ImGui::GetStyle().ItemSpacing.x;
  const float action_w = (w - gap) / 2;
  if (chip("Browse layers", false, ImVec2(action_w, 30))) open_panel(Panel::Data);
  ImGui::SameLine(0, gap);
  if (chip("Data sources", sources_open_, ImVec2(action_w, 30))) sources_open_ = true;
  if (!city_samples_.empty()) {
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##city-samples", "Explore a city in 3D")) {
      for (const auto& city : city_samples_) {
        if (ImGui::Selectable(city.name.c_str())) {
          lstate_.buildings = lstate_.terrain = true;
          apply_layers();
          pitch_target_ = 55;
          fly_to(city.lon, city.lat, 15.5);
        }
      }
      ImGui::EndCombo();
    }
  }
  ImGui::Spacing();
  ui_topic_chips();
  if (kept_.empty()) ui_fact();
  ui_start_here();
}

// Wrap the topics as the docked or floating panel changes width.
void App::ui_topic_chips() {
  using I = icons::Id;
  struct TopicChip { const char* id; const char* name; I icon; };
  static constexpr TopicChip chips[] = {
      {"start", "Overview", I::Globe}, {"grid", "Grid", I::Bolt}, {"vote", "Elections", I::Bars},
      {"water", "Water", I::Drop}, {"prop", "Property", I::House}, {"land", "Farms", I::Wheat},
      {"places", "Places", I::Pin}, {"move", "Travel", I::Plane}, {"nature", "Nature", I::Leaf},
      {"risk", "Hazards", I::Alert}};
  ImGui::PushFont(font_head_);
  ImGui::TextUnformatted("Map topics");
  ImGui::PopFont();
  const float avail = ImGui::GetContentRegionAvail().x;
  const float gap = ImGui::GetStyle().ItemSpacing.x;
  const int cols = std::clamp(int((avail + gap) / 96), 1, 5);
  const float width = (avail - float(cols - 1) * gap) / float(cols);
  int column = 0;
  for (const auto& tp : layers::topics()) {
    const char* nm = tp.name;
    I icon = I::Layers;
    for (const auto& def : chips) {
      if (std::string_view(tp.id) == def.id) { nm = def.name; icon = def.icon; break; }
    }
    if (column) ImGui::SameLine(0, gap);
    const std::string id = std::string("##tc") + tp.id;
    const bool selected = lstate_.topic == tp.id;
    if (chip(id.c_str(), selected, ImVec2(width, 28))) set_topic(tp.id);
    const auto pos = ImGui::GetItemRectMin();
    const auto label = ImGui::CalcTextSize(nm);
    const float left = pos.x + (width - label.x - 20) * 0.5f;
    auto* dl = ImGui::GetWindowDrawList();
    icons::draw(dl, icon, {left + 7, pos.y + 14}, 14, u32(selected ? kAccent : kMuted));
    dl->AddText({left + 20, pos.y + (28 - label.y) * 0.5f}, u32(selected ? kInk : kMuted), nm);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s (%s)", tp.blurb, tp.key);
    column = (column + 1) % cols;
  }
  ImGui::Spacing();
}

// "Start here" (website part 2): four steps, Got it hides it for good
void App::ui_start_here() {
  if (settings_->data().value("start_seen", false)) return;
  auto* dl = ImGui::GetWindowDrawList();
  const float w = ImGui::GetContentRegionAvail().x;
  const ImVec2 p = ImGui::GetCursorScreenPos();
  ImGui::SetCursorScreenPos(ImVec2(p.x + 12, p.y + 10));
  ImGui::PushFont(font_head_);
  ImGui::TextUnformatted("Start here");
  ImGui::PopFont();
  static const char* steps[] = {"Pick a topic above, or search any place, plot or substation.",
                                "Click anything on the map for its card and what you can do with it.",
                                "Right-click any spot for everything we hold there.",
                                "Press N to find municipalities that meet your conditions, and compare them."};
  ImGui::PushFont(font_small_);
  for (int i = 0; i < 4; ++i) {
    const ImVec2 q = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos(ImVec2(p.x + 16, q.y + 2));
    ImGui::TextColored(col(kMuted), "%d.", i + 1);
    ImGui::SameLine(0, 0);
    ImGui::SetCursorScreenPos(ImVec2(p.x + 30, q.y + 2));
    ImGui::PushTextWrapPos(p.x + w - 12 - ImGui::GetWindowPos().x);
    ImGui::TextColored(col(kMuted), "%s", steps[i]);
    ImGui::PopTextWrapPos();
  }
  ImGui::PopFont();
  ImGui::SetCursorScreenPos(ImVec2(p.x + 12, ImGui::GetCursorScreenPos().y + 6));
  ImGui::PushFont(font_mono_);
  if (chip("Got it", false, ImVec2(70, 24))) {
    settings_->data()["start_seen"] = true;
    if (opt_.screenshot.empty()) settings_->save();
  }
  ImGui::PopFont();
  const float bottom = ImGui::GetCursorScreenPos().y + 6;
  dl->AddRect(p, ImVec2(p.x + w, bottom), u32(kInk, 0.55f), 4);
  ImGui::SetCursorScreenPos(ImVec2(p.x, bottom + 10));
  ImGui::Dummy(ImVec2(w, 0));
}

// A topic's own card body: what the colours mean, and for the grid what is in view, in place of the
// country list the Overview shows.
void App::ui_topic_key(const layers::Topic& t) {
  auto* dl = ImGui::GetWindowDrawList();
  const float w = ImGui::GetContentRegionAvail().x;
  auto swatch_rows = [&](const std::vector<style::LegendItem>& items, bool round) {
    float lx = 0;
    for (const auto& it : items) {
      const float iw = font_small_->CalcTextSizeA(12, FLT_MAX, 0, it.label.c_str()).x + 24;
      if (lx > 0 && lx + iw < w) ImGui::SameLine(0, 10);
      else lx = 0;
      lx += iw + 10;
      const ImVec2 q = ImGui::GetCursorScreenPos();
      if (round) dl->AddCircleFilled(ImVec2(q.x + 5, q.y + 9), 5, u32(it.colour));
      else dl->AddRectFilled(ImVec2(q.x, q.y + 4), ImVec2(q.x + 11, q.y + 15), u32(it.colour), 2);
      dl->AddText(font_small_, 12, ImVec2(q.x + 16, q.y + 2), u32(kMuted), it.label.c_str());
      ImGui::Dummy(ImVec2(iw, 19));
    }
  };
  auto note = [&](const std::string& s) {
    if (s.empty()) return;
    ImGui::PushFont(font_small_);
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(col(kFaint), "%s", s.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopFont();
  };
  const auto ms = layers::map_style(lstate_);
  auto mw_str = [](double mw) {  // "30 412 MW"
    std::string d = std::to_string(long(std::round(mw)));
    for (int i = int(d.size()) - 3; i > 0; i -= 3) d.insert(size_t(i), " ");
    return d + " MW";
  };
  bool any = false;
  // the colour of the municipalities
  if (ms.fill != style::Topic::Overview) {
    const auto lg = style::legend(ms.fill);
    if (!lg.items.empty()) {
      section(font_mono_, ("KEY \xc2\xb7 " + lg.title).c_str());
      swatch_rows(lg.items, false);
      note(lg.note);
      any = true;
    }
  }
  if (ms.lines || ms.subs) {
    const auto lg = style::legend(style::Topic::Energy);
    section(font_mono_, "KEY \xc2\xb7 LINES AND SUBSTATIONS BY VOLTAGE");
    swatch_rows(lg.items, false);
    note(lg.note);
    any = true;
  }
  // what is in view: power stations by fuel and size, the biggest first
  if (ms.plants || ms.subs) {
    struct Fuel {
      std::string fuel;
      double mw = 0;
      int n = 0;
    };
    std::vector<Fuel> fuels;
    std::vector<const map_labels::FeatureRef*> big;
    int subs = 0;
    double mw_all = 0;
    for (const auto& r : map_->drawn_facilities()) {
      const auto& f = r.feature();
      if (f.str("kind") != "power_station") {
        ++subs;
        continue;
      }
      std::string fu = f.str("fuel");
      if (fu.empty()) fu = "other";
      auto it = std::find_if(fuels.begin(), fuels.end(), [&](const Fuel& x) { return x.fuel == fu; });
      if (it == fuels.end()) it = fuels.insert(fuels.end(), Fuel{fu});
      const double mw = f.num("mw").value_or(0);
      it->mw += mw;
      it->n++;
      mw_all += mw;
      big.push_back(&r);
    }
    section(font_mono_, "IN VIEW");
    if (big.empty() && !subs) {
      note(cam_.zoom < 5.5 ? "Zoom in to a province to count what is in view." : "Nothing from the grid is drawn here.");
    } else {
      kv_row("Substations", std::to_string(subs));
      kv_row("Power stations", std::to_string(big.size()) + (mw_all > 0 ? " \xc2\xb7 " + mw_str(mw_all) : ""));
      std::sort(fuels.begin(), fuels.end(), [](const Fuel& a, const Fuel& b) { return a.mw != b.mw ? a.mw > b.mw : a.n > b.n; });
      std::vector<style::LegendItem> fl;
      for (const auto& x : fuels)
        fl.push_back({x.fuel + (x.mw > 0 ? " " + mw_str(x.mw) : " \xc3\x97" + std::to_string(x.n)),
                      style::plant(x.fuel)});
      if (!fl.empty()) {
        ImGui::Spacing();
        swatch_rows(fl, true);
      }
      std::sort(big.begin(), big.end(), [](auto* a, auto* b) {
        return a->feature().num("mw").value_or(0) > b->feature().num("mw").value_or(0);
      });
      if (!big.empty()) section(font_mono_, "BIGGEST STATIONS IN VIEW");
      for (size_t i = 0; i < big.size() && i < 5; ++i) {
        const auto& f = big[i]->feature();
        std::string name = f.str("name");
        if (name.empty()) name = "(no name)";
        const auto mw = f.num("mw");
        const std::string d = (mw ? mw_str(*mw) : std::string("? MW")) + " \xc2\xb7 " + f.str("fuel");
        ImGui::PushID(big[i]);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const bool click = ImGui::Selectable("##b", false, 0, ImVec2(0, 24));
        dl->AddCircleFilled(ImVec2(p.x + 6, p.y + 12), 4.5f, u32(style::plant(f.str("fuel"))));
        dl->AddText(ImVec2(p.x + 18, p.y + 3), u32(kInk), name.c_str());
        const float dw = font_mono_->CalcTextSizeA(11.5f, FLT_MAX, 0, d.c_str()).x;
        dl->AddText(font_mono_, 11.5f, ImVec2(p.x + w - dw, p.y + 5), u32(kMuted), d.c_str());
        ImGui::PopID();
        if (click) {
          open_facility(*big[i]);
          return;
        }
      }
    }
    any = true;
  }
  // dam levels in view, the emptiest first (the website's dam card, as a list)
  if (lstate_.shows("x:damlvl")) {
    struct Dam {
      std::string name;
      double pct, mcm, wx, wy;
    };
    std::vector<Dam> dams;
    std::set<std::string> seen;
    map_->points("web-water", "x_damlvl", [&](const mvt::Feature& f, double wx, double wy) {
      double sx, sy;
      cam_.to_screen(wx, wy, sx, sy);
      if (sx < side_w() || sx > cam_.w || sy < 0 || sy > cam_.h) return;
      const auto pct = f.num("pct");
      if (!pct || !seen.insert(f.str("name")).second) return;
      dams.push_back({f.str("name"), *pct, f.num("mcm").value_or(0), wx, wy});
    });
    section(font_mono_, ("DAM LEVELS IN VIEW \xc2\xb7 " + std::to_string(dams.size())).c_str());
    if (dams.empty()) note("No dams with a level this week are in view.");
    else {
      double cap = 0, held = 0;
      for (const auto& d : dams) cap += d.mcm, held += d.mcm * d.pct / 100;
      if (cap > 0) kv_row("Full, weighted by size", std::to_string(int(std::round(100 * held / cap))) + "%");
      std::sort(dams.begin(), dams.end(), [](const Dam& a, const Dam& b) { return a.pct < b.pct; });
      for (size_t i = 0; i < dams.size() && i < 6; ++i) {
        const auto& d = dams[i];
        ImGui::PushID(int(i));
        const ImVec2 p = ImGui::GetCursorScreenPos();
        if (ImGui::Selectable("##d", false, 0, ImVec2(0, 24))) fly_to(geo::lon_of(d.wx), geo::lat_of(d.wy), std::max(cam_.zoom, 10.0));
        ImGui::PopID();
        const float bw = 70, bx = p.x + w - bw;
        const char* c = d.pct < 30 ? "#ff5d5d" : d.pct < 60 ? kWarn : kOk;
        dl->AddText(ImVec2(p.x + 2, p.y + 3), u32(kInk), d.name.c_str());
        const std::string v = std::to_string(int(std::round(d.pct))) + "%";
        const float vw = font_mono_->CalcTextSizeA(11.5f, FLT_MAX, 0, v.c_str()).x;
        dl->AddText(font_mono_, 11.5f, ImVec2(bx - vw - 8, p.y + 5), u32(kMuted), v.c_str());
        dl->AddRectFilled(ImVec2(bx, p.y + 9), ImVec2(bx + bw, p.y + 15), u32(kLine), 2);
        dl->AddRectFilled(ImVec2(bx, p.y + 9), ImVec2(bx + bw * float(std::clamp(d.pct, 0.0, 100.0) / 100), p.y + 15), u32(c), 2);
      }
      note("DWS weekly state of dams; the emptiest first. Click one to go there.");
    }
    any = true;
  }
  // the topic's other layers: their swatch and what they are
  std::vector<style::LegendItem> other;
  for (const auto* lid : t.layers) {
    const std::string l = lid;
    if (l == "lines" || l == "subs" || l == "plants" || !lstate_.shows(l)) continue;
    if (l == "c:ward" && ms.fill == style::Topic::Elections) continue;  // the party key above
    if (const auto* d = layers::find(l)) other.push_back({d->name, style::hex(d->colour)});
  }
  if (!other.empty()) {
    section(font_mono_, any ? "ALSO ON THE MAP" : "KEY");
    swatch_rows(other, false);
  }
  ImGui::Spacing();
  note("Click anything on the map to open it. Shift+F clears the filters; the panel below turns layers on and off.");
}

void App::ui_economic_indicators(const json& area) {
  if (const auto* headline = latest_metric(area, "unemployment_rate_pct")) {
    const std::string date = headline->value("as_of", "");
    section(font_mono_, "LABOUR MARKET");
    ImGui::TextWrapped("Stats SA labour force survey, quarter ending %s", date.c_str());
    const std::pair<const char*, const char*> labels[] = {
        {"unemployment_rate_pct", "Official unemployment rate"},
        {"absorption_rate_pct", "Employment-to-population ratio"},
        {"labour_force_participation_pct", "Labour force participation"}};
    for (const auto& [key, label] : labels) {
      const auto* observation = latest_metric(area, key);
      if (observation && observation->value("as_of", "") == date)
        kv_wrap(label, percentage((*observation)["v"].get<double>()));
    }
    for (const auto& prior : area["metrics"]) {
      if (prior.value("metric", "") != "unemployment_rate_pct" || prior.value("as_of", "") >= date ||
          !prior.contains("v") || !prior["v"].is_number()) continue;
      const double change = (*headline)["v"].get<double>() - prior["v"].get<double>();
      ImGui::TextWrapped("Unemployment was %.1f%% on %s (%+.1f percentage points since then).",
                         prior["v"].get<double>(), prior.value("as_of", "").c_str(), change);
      break;
    }
  }
  struct Series { const char* key; const char* label; const char* unit; };
  static constexpr Series series[] = {
      {"real_gdp_growth_pct", "Real GDP growth", "%"},
      {"life_expectancy_years", "Life expectancy at birth", " years"},
      {"urban_population_pct", "Urban population share", "%"}};
  if (!latest_metric(area, series[0].key) && !latest_metric(area, series[1].key) &&
      !latest_metric(area, series[2].key)) return;
  section(font_mono_, "NATIONAL TRENDS");
  ImGui::TextWrapped("World Bank, World Development Indicators");
  for (const auto& item : series) {
    const auto* latest = latest_metric(area, item.key);
    if (!latest) continue;
    const auto format = [&](const json& row) {
      char value[48];
      std::snprintf(value, sizeof value, "%.1f%s", row["v"].get<double>(), item.unit);
      return std::string(value);
    };
    ImGui::PushID(item.key);
    const std::string year = latest->value("as_of", "").substr(0, 4);
    const bool opened = ImGui::TreeNodeEx("series", ImGuiTreeNodeFlags_SpanAvailWidth,
        "%s: %s (%s)", item.label, format(*latest).c_str(), year.c_str());
    if (opened) {
      for (const auto& row : area["metrics"]) {
        if (row.value("metric", "") != item.key || !row.contains("v") || !row["v"].is_number()) continue;
        kv_row(row.value("as_of", "").substr(0, 4).c_str(), format(row));
      }
      ImGui::TreePop();
    }
    ImGui::PopID();
  }
}

void App::ui_area(const std::string& id) {
  if (close_button()) {
    close_top();
    return;
  }
  {  // the website's own municipality and ward cards (app_webcard.cpp)
    double lon = 0, lat = 0;
    if (!ward_pos(id, lon, lat) && fdata_)
      if (const auto* m = fdata_->muni(id)) {
        lon = (m->bb[0] + m->bb[2]) / 2;
        lat = (m->bb[1] + m->bb[3]) / 2;
      }
    if (ui_webcard(id, lon, lat)) return;
    if (webcard_pending(id) && (id.size() == 8 || (fdata_ && fdata_->muni(id)))) {
      ImGui::TextColored(col(kMuted), id.size() == 8 ? "Loading the ward ..." : "Loading the municipality ...");
      return;
    }
  }
  auto it = areas_.find(id);
  if (it == areas_.end()) {
    ImGui::TextColored(col(kMuted), "Loading %s ...", id.c_str());
    return;
  }
  const json& a = it->second;
  if (a.contains("error")) {
    ImGui::TextColored(col(kWarn), "%s", a["error"].get<std::string>().c_str());
    return;
  }
  // breadcrumb
  if (!in_kept_ && a.contains("breadcrumb") && !a["breadcrumb"].empty()) {
    ImGui::PushFont(font_small_);
    bool first = true;
    for (const auto& b : a["breadcrumb"]) {
      if (!first) {
        ImGui::SameLine(0, 2);
        ImGui::TextColored(col(kFaint), "\xe2\x80\xba");
        ImGui::SameLine(0, 2);
      }
      first = false;
      const std::string bid = b["id"];
      ImGui::PushStyleColor(ImGuiCol_Text, col(kMuted));
      ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
      ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(1, 0));
      ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0);
      if (ImGui::SmallButton((b["name"].get<std::string>() + "##bc" + bid).c_str())) open_area(bid);
      ImGui::PopStyleVar(2);
      ImGui::PopStyleColor(2);
    }
    ImGui::PopFont();
  }
  const std::string kind = a.value("kind", "AREA");
  const char* kicker = kind == "COUNTRY" ? "COUNTRY" : kind == "PROV" ? "PROVINCE" : kind == "WARD" ? "WARD" : "MUNICIPALITY";
  std::string sub = id;
  if (a.contains("breadcrumb") && !a["breadcrumb"].empty()) sub += " \xc2\xb7 in " + a["breadcrumb"].back().value("name", "");
  card_head(kind.c_str(), area_tag_colour(kind), kicker, a.value("name", id), sub, "Stats SA 2022 estimates, municipal rolls GV2025");

  // facts
  const auto pop = metric(a, "pop_est");
  const double km2 = a.contains("area_km2") && a["area_km2"].is_number() ? a["area_km2"].get<double>() : 0;
  const auto val = metric(a, "value_median");
  const auto parcels = metric(a, "parcels");
  const auto hh = metric(a, "households");
  struct Fact {
    std::string n, l;
  };
  std::vector<Fact> facts;
  if (pop) facts.push_back({fmt_num(*pop), "people"});
  if (pop && km2 > 0) facts.push_back({fmt_num(*pop / km2), "people per km\xc2\xb2"});
  if (hh) facts.push_back({fmt_num(*hh), "households"});
  if (val) facts.push_back({fmt_rand(*val), "median value"});
  if (parcels) facts.push_back({fmt_num(*parcels), "valued plots"});
  if (km2 > 0) facts.push_back({fmt_num(km2), "km\xc2\xb2"});
  if (!facts.empty()) {
    ImGui::Spacing();
    const float w = (ImGui::GetContentRegionAvail().x - 12) / 3;
    for (size_t i = 0; i < facts.size() && i < 6; ++i) {
      if (i % 3) ImGui::SameLine(0, 6);
      const ImVec2 p = ImGui::GetCursorScreenPos();
      auto* dl = ImGui::GetWindowDrawList();
      dl->AddRect(p, ImVec2(p.x + w, p.y + 50), u32(kLine), 4);
      dl->AddText(font_head_, 15, ImVec2(p.x + 9, p.y + 7), u32(kInk), facts[i].n.c_str());
      dl->AddText(font_small_, 11.5f, ImVec2(p.x + 9, p.y + 29), u32(kMuted), facts[i].l.c_str());
      ImGui::Dummy(ImVec2(w, 50));
    }
  }
  if (kind == "PROV" || kind == "COUNTRY") fn_strip({"NEAR", "KEEP", "WATCH", "REPORT", "GO", "HERE", "MEAS", "COPY", "PNG"});
  else fn_strip({"NEAR", "CMP", "WATCH", "KEEP", "REPORT", "CHK", "GO", "HERE", "MEAS", "REACH", "COPY", "PNG"});

  ui_economic_indicators(a);

  // the parts of this area, ranked by the measure of the topic
  if (a.contains("children") && !a["children"].empty()) {
    const bool by_val = lstate_.topic == "prop";
    const char* measure = by_val ? "value_median" : "pop_est";
    std::vector<Row> rows;
    for (const auto& c : a["children"]) {
      Row r;
      r.name = c["name"];
      r.area = c["id"];
      const bool has = c["metrics"].contains(measure);
      r.x = c["metrics"].value(measure, 0.0);
      r.value = !has ? "no data" : by_val ? fmt_rand(r.x) : fmt_num(r.x);
      r.colour = style::hex(by_val ? "#de4968" : "#3ddc84").packed();
      rows.push_back(r);
    }
    std::sort(rows.begin(), rows.end(), [](const Row& p, const Row& q) { return p.x > q.x; });
    section(font_mono_, (std::to_string(rows.size()) + (by_val ? " PARTS BY MEDIAN VALUE" : " PARTS BY PEOPLE")).c_str());
    rows_list(rows, "kids", 0);
  }
}

void App::ui_facility(Card& c) {
  if (close_button()) {
    close_top();
    return;
  }
  const json& p = c.props;
  if (p.value("layer", "") == "live") {
    ui_live_card(c);
    return;
  }
  if (p.contains("layer")) {
    // a feature of a website layer: tag from its group, kind from the layer
    std::string lid = p["layer"].get<std::string>();
    if (lid == "wards" && p.contains("id") && p["id"].is_string() && ui_webcard(p["id"].get<std::string>(), c.lon, c.lat)) return;
    if (lid == "parcel") {
      // a plot: the cadastre and, where a roll matched, its value (no owner details anywhere)
      const auto* g = layers::group("prop");
      const auto s = [&](const char* k) { return p.contains(k) ? prop_text(p[k]) : std::string(); };
      const auto rand = [&](const char* k) {
        return p.contains(k) && p[k].is_number() ? "R" + find::fmt_num(p[k].get<double>()) : std::string();
      };
      std::string sub = s("town");
      if (!s("muni").empty()) sub += (sub.empty() ? "" : " \xc2\xb7 ") + s("muni");
      std::string title = s("label").empty() ? "Plot" : s("label");
      // website fb102: the roll street address is the title; the erf moves under it
      if (const std::string ra = roll_addr(s("sg21")); !ra.empty()) {
        std::string t = ra;
        bool start = true;
        for (auto& ch : t) {
          const bool alpha = std::isalpha(static_cast<unsigned char>(ch)) != 0;
          ch = char(start && alpha ? std::toupper(static_cast<unsigned char>(ch)) : std::tolower(static_cast<unsigned char>(ch)));
          start = !alpha && !std::isdigit(static_cast<unsigned char>(ch)) && ch != '\'';
        }
        std::string erf = s("label");
        if (!s("town").empty()) erf += (erf.empty() ? "" : ", ") + s("town");
        sub = erf + (erf.empty() ? "" : " \xc2\xb7 ") + "address from the municipal valuation roll";
        title = t;
        c.props["_addr"] = t;
      }
      card_head("PLOTS", g ? g->colour : kAccent, "PLOT", title, sub, "Cadastre: Surveyor-General; values: municipal valuation rolls");
      fn_strip({"NEAR", "KEEP", "CHK", "REPORT", "GO", "MEAS", "REACH", "COPY", "PNG"});
      // website fb102: every building on the plot, listed and outlined on the map
      plot_buildings(c);
      if (c.props.contains("_blds") && !c.props["_blds"].empty()) {
        static const char* const BK[] = {"House", "Flats", "Workplace", "Building"};
        const auto& B = c.props["_blds"];
        double tot = 0, tall = 0;
        std::vector<size_t> ord;
        for (size_t i = 0; i < B.size(); ++i) {
          tot += B[i].value("m2", 0.0);
          tall = std::max(tall, B[i].value("h", 0.0));
          ord.push_back(i);
        }
        std::sort(ord.begin(), ord.end(), [&](size_t x, size_t y) { return B[x].value("m2", 0.0) > B[y].value("m2", 0.0); });
        const double area = p.contains("area") && p["area"].is_number() ? p["area"].get<double>() : 0;
        std::string kick = "ON THIS PLOT: " + std::to_string(B.size()) + " BUILDING" + (B.size() > 1 ? "S" : "") + " \xc2\xb7 " +
                           find::fmt_num(std::round(tot)) + " M\xc2\xb2 FOOTPRINT" +
                           (area > 0 ? " (" + std::to_string(int(std::lround(tot / area * 100))) + "% OF THE PLOT)" : "") +
                           " \xc2\xb7 TALLEST ABOUT " + std::to_string(std::max(1, int(std::lround(tall)))) + " M";
        ImGui::PushFont(font_mono_);
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(col(kMuted), "%s", kick.c_str());
        ImGui::PopTextWrapPos();
        float lx = 0;
        const float W = ImGui::GetContentRegionAvail().x;
        int open_b = -1;
        for (size_t j = 0; j < ord.size() && j < 10; ++j) {
          const auto& b = B[ord[j]];
          const std::string l = std::string(BK[std::clamp(b.value("k", 3), 0, 3)]) + " \xc2\xb7 " + find::fmt_num(std::round(b.value("m2", 0.0))) +
                                " m\xc2\xb2 \xc2\xb7 about " + std::to_string(std::max(1, int(std::lround(b.value("h", 0.0))))) + " m";
          const float cw = ImGui::CalcTextSize(l.c_str()).x + 14;
          if (lx > 0 && lx + cw < W) ImGui::SameLine(0, 4);
          else lx = 0;
          lx += cw + 4;
          ImGui::PushID(int(j));
          if (chip(l.c_str(), false, ImVec2(cw, 22))) open_b = int(ord[j]);
          ImGui::PopID();
        }
        if (B.size() > 10) {
          ImGui::SameLine(0, 6);
          ImGui::TextColored(col(kFaint), "and %zu more", B.size() - 10);
        }
        ImGui::PopFont();
        ImGui::Spacing();
        if (open_b >= 0) {
          const auto& b = B[size_t(open_b)];
          Card bc;
          bc.kind = Card::Facility;
          double cx = 0, cy = 0;
          for (const auto& q : b["r"]) cx += q[0].get<double>(), cy += q[1].get<double>();
          cx /= double(b["r"].size()), cy /= double(b["r"].size());
          bc.lon = geo::lon_of(cx);
          bc.lat = geo::lat_of(cy);
          bc.props = {{"layer", "building"}, {"_ring", b["r"]}, {"h", b["h"]}, {"m2", b["m2"]}, {"k", b["k"]}, {"_plot", card_json(c)}};
          bc.id = "bld:" + std::to_string(bc.lon) + "," + std::to_string(bc.lat);
          cards_.push_back(bc);
          return;
        }
      }
      const std::pair<const char*, std::string> rows[] = {
          {"Market value", rand("value")},  {"Roll", s("roll")},          {"Category", s("cat")},
          {"Use", s("use")},                {"Last sale", rand("sale")},  {"Sale date", s("sale_date")},
          {"Units on roll", s("units")},    {"Address", s("address")},    {"Zoning", s("zoning")},
          {"Scheme", s("scheme")},          {"Type", s("type")},
          {"Area", p.contains("area") && p["area"].is_number() ? find::fmt_num(p["area"].get<double>()) + " m\xc2\xb2" : ""},
          {"SG code", s("sg21")}};
      for (const auto& [k, v] : rows)
        if (!v.empty()) kv_row(k, v);
      if (!p.contains("value")) kv_row("Market value", "no roll matched");
      return;
    }
    if (lid == "building") {  // website fb102: one building, a click from its plot
      static const char* const BK[] = {"House", "Flats", "Workplace", "Building"};
      const auto* g = layers::group("prop");
      const double m2 = p.value("m2", 0.0), h = p.value("h", 0.0);
      const std::string kind = BK[std::clamp(p.value("k", 3), 0, 3)];
      card_head("PLOTS", g ? g->colour : kAccent, "BUILDING", kind,
                find::fmt_num(std::round(m2)) + " m\xc2\xb2 footprint \xc2\xb7 about " + std::to_string(std::max(1, int(std::lround(h)))) + " m tall",
                building_credit_);
      if (p.contains("_plot")) {
        ImGui::PushFont(font_mono_);
        if (chip("Back to the plot", false, ImVec2(130, 22))) {
          const json pl = p["_plot"];
          cards_.pop_back();
          card_restore(pl);
          ImGui::PopFont();
          return;
        }
        ImGui::PopFont();
      }
      fn_strip({"NEAR", "KEEP", "CHK", "MEAS", "COPY", "PNG"});
      kv_row("Kind", kind);
      kv_row("Footprint", find::fmt_num(std::round(m2)) + " m\xc2\xb2");
      kv_row("Height", "about " + std::to_string(std::max(1, int(std::lround(h)))) + " m");
      kv_row("Floors", "about " + std::to_string(std::max(1, int(std::lround(h / 3.0)))));
      char ll[64];
      std::snprintf(ll, sizeof ll, "%.5f, %.5f", c.lat, c.lon);
      kv_row("Position", ll);
      return;
    }
    const layers::Def* d = nullptr;
    for (const auto& x : layers::catalogue())
      if (layers::mvt_name(x.id) == lid) d = &x;
    if (lid == "wards") d = layers::find("wards");
    const auto* g = d ? layers::group(d->group) : nullptr;
    std::string tag = g ? upper(g->name) : "LAYER";
    if (tag.size() > 6) tag = tag.substr(0, 5);
    card_head(tag.c_str(), g ? g->colour : kAccent, d ? upper(d->name).c_str() : lid.c_str(), p.value("name", d ? d->name : "Feature"),
              p.value("detail", std::string()), d ? d->about : "");
    fn_strip({"NEAR", "KEEP", "CHK", "REPORT", "GO", "MEAS", "REACH", "COPY", "PNG"});
    char ll[64];
    std::snprintf(ll, sizeof ll, "%.5f, %.5f", c.lat, c.lon);
    kv_row("Position", ll);
    std::string prov;
    const std::string muni = muni_name_at(geo::mx(c.lon), geo::my(c.lat), &prov);
    if (!muni.empty()) kv_row("Municipality", muni);
    if (p.contains("rows") && p["rows"].is_string()) {
      // layers built with the website's card rows (web_more.py): label TAB value, in the website's order
      const std::string rs = p["rows"].get<std::string>();
      size_t a = 0;
      while (a < rs.size()) {
        size_t b = rs.find('\n', a);
        if (b == std::string::npos) b = rs.size();
        const std::string line = rs.substr(a, b - a);
        a = b + 1;
        const size_t tab = line.find('\t');
        if (tab == std::string::npos) continue;
        std::string k = line.substr(0, tab);
        const bool sub = k.rfind("  ", 0) == 0;  // indented: a part of the row above (vote shares, rank card)
        if (sub) k = "   " + k.substr(2);
        kv_wrap(k.c_str(), line.substr(tab + 1), sub);
      }
    }
    // the website's own cards keep their style numbers and filters out of sight
    static const std::set<std::string> skip = {"name", "detail", "layer", "rows", "src", "url", "label", "maxz", "rgb", "a", "lrgb", "la", "w",
                                               "r", "dash", "minz", "lminz", "labelz", "grp", "y0", "y1", "pass", "learners", "date", "mw", "pop"};
    if (!p.contains("rows"))
      for (const auto& [k, v] : p.items()) {
        if (skip.count(k)) continue;
        kv_row(k.c_str(), prop_text(v));
      }
    if (p.contains("url") && p["url"].is_string()) {
      ImGui::Spacing();
      const std::string url = p["url"].get<std::string>();
      const bool wiki = url.find("wikipedia.org") != std::string::npos, gbif = url.find("gbif.org") != std::string::npos;
      if (chip(lid == "x_news" ? "Read the statement" : wiki ? "Open Wikipedia" : gbif ? "See these records on GBIF" : "Open the source", false))
        open_url(url);
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", url.c_str());
    }
    if (p.contains("src") && p["src"].is_string()) {
      ImGui::Spacing();
      ImGui::PushFont(font_small_);
      ImGui::PushStyleColor(ImGuiCol_Text, col(kFaint));
      ImGui::TextWrapped("%s", p["src"].get<std::string>().c_str());
      ImGui::PopStyleColor();
      ImGui::PopFont();
    }
    return;
  }
  const std::string kind = p.value("kind", std::string());
  const bool station = kind == "power_station" || p.value("tag", "") == "PLANT";
  const double kv = p.contains("kv") && p["kv"].is_number() ? p["kv"].get<double>() : 0;
  const double mw = p.contains("mw") && p["mw"].is_number() ? p["mw"].get<double>() : 0;
  std::string sub;
  char b[64];
  if (station) {
    if (p.contains("fuel")) sub = p["fuel"].get<std::string>();
    if (mw > 0) {
      std::snprintf(b, sizeof b, "%s%.0f MW", sub.empty() ? "" : " \xc2\xb7 ", mw);
      sub += b;
    }
  } else if (kv > 0) {
    std::snprintf(b, sizeof b, "%.0f kV", kv);
    sub = b;
  }
  if (p.contains("operator") && p["operator"].is_string()) sub += (sub.empty() ? "" : " \xc2\xb7 ") + p["operator"].get<std::string>();
  if (sub.empty() && p.contains("detail")) sub = p["detail"].get<std::string>();
  const std::string tag = station ? "PLANT" : "SUB";
  std::string tcs = kWarn;
  if (station) {
    const auto pc = style::plant(p.value("fuel", ""));
    char hx[16];
    std::snprintf(hx, sizeof hx, "#%02x%02x%02x", pc.r, pc.g, pc.b);
    tcs = hx;
  }
  card_head(tag.c_str(), tcs.c_str(), station ? "POWER STATION" : "SUBSTATION", p.value("name", c.id), sub,
            "OpenStreetMap power data, NTCSA GCCA 2025");
  fn_strip({"NEAR", "WATCH", "KEEP", "TR", "REPORT", "CHK", "FAIL", "FEED", "PATH", "WI", "GO", "MEAS", "REACH", "COPY", "PNG"});
  // the website's analysis actions under the facility card (ana_block.js anaActs)
  ImGui::PushFont(font_mono_);
  if (chip("If this fails", false, ImVec2(0, 22))) ana_command("FAIL", "");
  ImGui::SameLine(0, 4);
  if (chip("Fed from", false, ImVec2(0, 22))) ana_command("FEED", "");
  ImGui::SameLine(0, 4);
  if (chip(ana_pick_ >= 0 ? "Pick the other end\xe2\x80\xa6" : "Path to\xe2\x80\xa6", ana_pick_ >= 0, ImVec2(0, 22))) ana_command("PATH", "");
  ImGui::SameLine(0, 4);
  if (chip("Within 50 km", false, ImVec2(0, 22))) ana_command("WI", "");
  ImGui::PopFont();
  ImGui::Spacing();

  // tabs
  static const char* tabs[] = {"Details", "Connections", "Area served"};
  ImGui::PushFont(font_mono_);
  const float tw = (ImGui::GetContentRegionAvail().x - 8) / 3;
  for (int i = 0; i < 3; ++i) {
    if (i) ImGui::SameLine(0, 4);
    if (chip(tabs[i], c.tab == i, ImVec2(tw, 26))) c.tab = i;
  }
  ImGui::PopFont();
  ImGui::Spacing();
  if (c.tab == 0) {
    char ll[64];
    std::snprintf(ll, sizeof ll, "%.5f, %.5f", c.lat, c.lon);
    kv_row("Position", ll);
    std::string prov;
    const std::string muni = muni_name_at(geo::mx(c.lon), geo::my(c.lat), &prov);
    if (!muni.empty()) kv_row("Municipality", muni);
    if (!prov.empty()) kv_row("Province", prov);
    static const std::set<std::string> skip = {"id", "name", "tag", "detail", "kind"};
    for (const auto& [k, v] : p.items()) {
      if (skip.count(k)) continue;
      std::string key = k;
      if (!key.empty()) key[0] = char(std::toupper(static_cast<unsigned char>(key[0])));
      std::replace(key.begin(), key.end(), '_', ' ');
      std::string val = prop_text(v);
      if (k == "kv") val += " kV";
      if (k == "mw") val += " MW";
      kv_row(key.c_str(), val);
    }
  } else {
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(col(kMuted), "%s",
                       c.tab == 1 ? "The lines and substations this one connects to, with TR to trace them. Comes with milestone D."
                                  : "The supply zone this one feeds and who lives in it, with FEED. Comes with milestone D.");
    ImGui::PopTextWrapPos();
  }
}

void App::ui_spot(Card& c) {
  if (close_button()) {
    close_top();
    return;
  }
  const double wx = geo::mx(c.lon), wy = geo::my(c.lat);
  const auto* m = map_->pick(wx, wy, "municipality", std::max(cam_.zoom, 6.0));
  const auto* pv = map_->pick(wx, wy, "province", std::max(cam_.zoom, 6.0));
  char ll[64];
  std::snprintf(ll, sizeof ll, "%.5f, %.5f", c.lat, c.lon);
  const std::string title = m ? m->str("name") : std::string("Outside South Africa");
  std::string sub = ll;
  if (pv) sub = pv->str("name") + " \xc2\xb7 " + sub;
  card_head("SPOT", kAccent, "WHAT IS HERE", title, sub, "");
  fn_strip({"NEAR", "KEEP", "REPORT", "WATCH", "WI", "MEAS", "REACH", "GO", "COPY", "PNG"});
  ImGui::PushFont(font_mono_);
  if (chip("Within 50 km", false, ImVec2(0, 22))) ana_command("WI", "");
  ImGui::PopFont();

  if (m) {
    const std::string id = m->str("id");
    section(font_mono_, "THE MUNICIPALITY");
    if (const json* a = area_data(id)) {
      const auto pop = metric(*a, "pop_est");
      const double km2 = a->contains("area_km2") && (*a)["area_km2"].is_number() ? (*a)["area_km2"].get<double>() : 0;
      if (pop) kv_row("People", fmt_num(*pop));
      if (pop && km2 > 0) kv_row("People per km\xc2\xb2", find::fmt_num(std::round(*pop / km2)));
      if (const auto v = metric(*a, "value_median")) kv_row("Median property value", fmt_rand(*v));
      if (const auto v = metric(*a, "parcels")) kv_row("Valued plots", fmt_num(*v));
      ImGui::Spacing();
      ImGui::PushFont(font_mono_);
      const std::string open_l = "Open " + title + " \xe2\x80\xba";
      if (chip(open_l.c_str(), false, ImVec2(ImGui::CalcTextSize(open_l.c_str()).x + 18, 24))) open_area(id, false);
      ImGui::PopFont();
    } else {
      ImGui::TextColored(col(kMuted), "Loading ...");
    }
  }
  // the website's spot summary from the Find data: town, dam, free capacity, airport, port, your conditions
  if (fdata_) {
    auto lines = find::spot(*fdata_, c.lon, c.lat, rules_);
    // the municipality block above already gives people and property
    lines.erase(std::remove_if(lines.begin(), lines.end(), [](const auto& l) { return l.first == "People and property"; }),
                lines.end());
    if (!lines.empty()) section(font_mono_, "AROUND THIS SPOT");
    for (const auto& [head, text] : lines) {
      ImGui::PushTextWrapPos(0);
      ImGui::TextColored(col(kInk), "%s", text.c_str());
      ImGui::PopTextWrapPos();
      ImGui::PushFont(font_small_);
      ImGui::TextColored(col(kFaint), "%s", head.c_str());
      ImGui::PopFont();
      ImGui::Spacing();
    }
  }
  ui_spot_hazards(c.lon, c.lat);  // fire, burn scars and flood here (website hzx)
  // jobs, income and services in the municipality (Census 2011), solar yield
  if (fdata_)
    if (const auto* fm = fdata_->muni_at(c.lon, c.lat); fm && fm->un >= 0) {
      section(font_mono_, ("JOBS AND SERVICES IN " + upper(fm->name) + " (CENSUS 2011)").c_str());
      for (const char* k : {"un", "inc", "mat", "net", "inf", "wat", "pv"})
        if (const auto* ms = find::measure(k); ms && fm->*ms->field >= 0) kv_row(ms->label, find::fmt_measure(*ms, fm->*ms->field));
    }
  // the nearest school, clinic and police station among the base map's loaded landmarks
  {
    struct Best {
      double km = 1e9;
      std::string name;
    } sch, cli, hos, pol;
    map_->points("base", "poi", [&](const mvt::Feature& f, double px, double py) {
      const std::string k = f.str("k");
      Best* b = k == "school" ? &sch : k == "clinic" ? &cli : k == "hospital" ? &hos : k == "police" ? &pol : nullptr;
      if (!b) return;
      const double d = km_between(c.lon, c.lat, geo::lon_of(px), geo::lat_of(py));
      if (d < b->km) b->km = d, b->name = f.str("name");
    });
    if (sch.km < 1e9 || cli.km < 1e9 || hos.km < 1e9 || pol.km < 1e9) {
      section(font_mono_, "SERVICES NEARBY (ON THE MAP)");
      auto line = [&](const char* l, const Best& b, const char* unnamed) {
        if (b.km < 1e9) kv_row(l, (b.name.empty() ? std::string(unnamed) : b.name) + " \xc2\xb7 " + fmt_km(b.km));
      };
      line("Nearest school", sch, "School");
      line("Nearest clinic", cli, "Clinic");
      line("Nearest hospital", hos, "Hospital");
      line("Nearest police", pol, "Police station");
    }
  }
  // the nearest grid points among what the map has loaded
  struct Near {
    double km;
    const map_labels::FeatureRef* r;
  };
  std::vector<Near> subs, plants;
  for (const auto& r : map_->drawn_facilities()) {
    const double km = km_between(c.lon, c.lat, geo::lon_of(r.wx), geo::lat_of(r.wy));
    (r.feature().str("kind") == "power_station" ? plants : subs).push_back({km, &r});
  }
  auto show = [&](std::vector<Near>& v, const char* head) {
    if (v.empty()) return;
    std::sort(v.begin(), v.end(), [](const Near& a, const Near& b) { return a.km < b.km; });
    section(font_mono_, head);
    for (size_t i = 0; i < v.size() && i < 3; ++i) {
      const auto& f = v[i].r->feature();
      std::string name = f.str("name");
      if (name.empty()) name = "(no name)";
      std::string detail = fmt_km(v[i].km);
      if (const auto kv = f.num("kv")) detail = std::to_string(int(*kv)) + " kV \xc2\xb7 " + detail;
      if (const auto mw = f.num("mw")) detail = std::to_string(int(*mw)) + " MW \xc2\xb7 " + detail;
      ImGui::PushID(v[i].r);
      const ImVec2 p = ImGui::GetCursorScreenPos();
      const float w = ImGui::GetContentRegionAvail().x;
      if (ImGui::Selectable("##n", false, 0, ImVec2(0, 24))) {
        open_facility(*v[i].r);
        ImGui::PopID();
        return;
      }
      auto* dl = ImGui::GetWindowDrawList();
      dl->AddText(ImVec2(p.x + 2, p.y + 3), u32(kInk), name.c_str());
      const float dw = font_mono_->CalcTextSizeA(11.5f, FLT_MAX, 0, detail.c_str()).x;
      dl->AddText(font_mono_, 11.5f, ImVec2(p.x + w - dw, p.y + 5), u32(kMuted), detail.c_str());
      ImGui::PopID();
    }
  };
  show(subs, "NEAREST SUBSTATIONS IN VIEW");
  show(plants, "NEAREST POWER STATIONS IN VIEW");
  if (subs.empty() && plants.empty()) {
    ImGui::Spacing();
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(col(kFaint), "Put Substations or Power stations on the map (key 2) to see the nearest ones here.");
    ImGui::PopTextWrapPos();
  }
}

// ------------------------------------------------------------------ lists

void App::rows_list(std::vector<Row>& rows, const char* id, float height) {
  ImGui::BeginChild(id, ImVec2(0, height));
  double top = 0;
  for (const auto& r : rows) top = std::max(top, r.x);
  const auto& drawn = map_->drawn_facilities();
  for (size_t i = 0; i < rows.size(); ++i) {
    const Row& r = rows[i];
    ImGui::PushID(int(i));
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const float h = r.sub.empty() ? 30.0f : 42.0f;
    if (ImGui::Selectable("##r", false, 0, ImVec2(0, h))) {
      if (!r.ward.empty()) open_ward(r.ward);
      else if (!r.area.empty()) open_area(r.area);
      else if (r.pick >= 0 && size_t(r.pick) < drawn.size()) {
        open_facility(drawn[size_t(r.pick)]);
        fly_to(r.lon, r.lat, std::max(cam_.zoom, 11.0));
      } else if (r.lon != 0) fly_to(r.lon, r.lat, r.zoom > 0 ? r.zoom : std::max(cam_.zoom, 11.0));
    }
    auto* dl = ImGui::GetWindowDrawList();
    const float vw = font_mono_->CalcTextSizeA(12, FLT_MAX, 0, r.value.c_str()).x;
    dl->PushClipRect(p, ImVec2(p.x + w - vw - 10, p.y + h), true);
    dl->AddText(ImVec2(p.x + 2, p.y + 1), u32(kInk), r.name.c_str());
    dl->PopClipRect();
    dl->AddText(font_mono_, 12, ImVec2(p.x + w - vw - 2, p.y + 3), u32(kMuted), r.value.c_str());
    if (!r.sub.empty()) dl->AddText(font_small_, 11.5f, ImVec2(p.x + 2, p.y + 19), u32(kFaint), r.sub.c_str());
    const float by = p.y + h - 7;
    dl->AddRectFilled(ImVec2(p.x + 2, by), ImVec2(p.x + w - 2, by + 3), u32(kLine), 2);
    if (top > 0 && r.x > 0)
      dl->AddRectFilled(ImVec2(p.x + 2, by), ImVec2(p.x + 2 + float((w - 4) * r.x / top), by + 3),
                        r.colour ? r.colour : u32(kAccent), 2);
    ImGui::PopID();
  }
  if (rows.empty()) ImGui::TextColored(col(kFaint), "Nothing to list here yet.");
  ImGui::EndChild();
}

std::vector<App::Row> App::rows_in_view(const std::string& layer) {
  std::vector<Row> rows;
  double x0, y0, x1, y1;
  cam_.to_world(side_width(), 0, x0, y0);
  cam_.to_world(cam_.w, cam_.h - kStatusH, x1, y1);
  if (layer == "subs" || layer == "plants") {
    const auto& drawn = map_->drawn_facilities();
    for (size_t i = 0; i < drawn.size(); ++i) {
      const auto& f = drawn[i].feature();
      const bool st = f.str("kind") == "power_station";
      if (st != (layer == "plants")) continue;
      Row r;
      r.name = f.str("name");
      if (r.name.empty()) r.name = "(no name)";
      r.pick = int(i);
      r.lon = geo::lon_of(drawn[i].wx);
      r.lat = geo::lat_of(drawn[i].wy);
      if (st) {
        r.x = f.num("mw").value_or(0);
        r.value = r.x > 0 ? std::to_string(int(r.x)) + " MW" : "? MW";
        r.sub = f.str("fuel");
        r.colour = u32(style::plant(f.str("fuel")));
      } else {
        r.x = f.num("kv").value_or(0);
        r.value = r.x > 0 ? std::to_string(int(r.x)) + " kV" : "? kV";
        r.colour = u32(style::volt(r.x));
      }
      rows.push_back(r);
    }
  } else {
    // municipalities whose centre is in view
    for (const json* m : all_munis()) {
      if (!m->contains("center")) continue;
      const double wx = geo::mx((*m)["center"][0].get<double>()), wy = geo::my((*m)["center"][1].get<double>());
      if (wx < x0 || wx > x1 || wy < y0 || wy > y1) continue;
      const json& mt = (*m)["metrics"];
      const double km2 = m->value("area_km2", 0.0);
      Row r;
      r.name = (*m)["name"];
      r.area = (*m)["id"];
      if (layer == "val") {
        if (!mt.contains("value_median")) continue;
        r.x = mt["value_median"];
        r.value = fmt_rand(r.x);
        r.colour = style::hex("#de4968").packed();
      } else if (layer == "dens") {
        if (!mt.contains("pop_est") || km2 <= 0) continue;
        r.x = mt["pop_est"].get<double>() / km2;
        r.value = fmt_num(r.x) + " /km\xc2\xb2";
        r.colour = style::hex("#ffb020").packed();
      } else {
        if (!mt.contains("pop_est")) continue;
        r.x = mt["pop_est"];
        r.value = fmt_num(r.x);
        r.colour = style::hex("#3ddc84").packed();
      }
      rows.push_back(r);
    }
  }
  std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.x > b.x; });
  return rows;
}

// ------------------------------------------------------------------ panels

void App::ui_panel_find() {
  if (close_button()) {
    panel_ = Panel::None;
    return;
  }
  // ⧉ left of ×: Find / Rank / Compare floats as its own window (website parts 47, 48)
  if (!in_kept_ && float_button("Float Find / Rank / Compare as its own window (FLOAT find)")) {
    layout_command("FLOAT", "find");
    return;
  }
  static const char* const heads[4][2] = {{"FIND \xc2\xb7 KEY N", "Find places where ..."},
                                          {"RANK \xc2\xb7 SHIFT N", "Rank what is in view"},
                                          {"COMPARE \xc2\xb7 TYPE CMP", "Compare side by side"},
                                          {"GROUPS \xc2\xb7 TYPE GROUP", "Your groups"}};
  find_tab_ = std::clamp(find_tab_, 0, 3);
  if (!in_kept_) {
    ImGui::PushFont(font_mono_);
    ImGui::TextColored(col(kMuted), "%s", heads[find_tab_][0]);
    ImGui::PopFont();
    ImGui::PushFont(font_title_);
    ImGui::TextUnformatted(heads[find_tab_][1]);
    ImGui::PopFont();
    ImGui::Spacing();
  }
  ImGui::PushFont(font_mono_);
  {
    const float tw = (ImGui::GetContentRegionAvail().x - 12) / 4;
    const size_t nc = cmp_.size() + cmp_wards_.size();
    const std::string cl = "Compare" + (nc == 0 ? std::string() : " " + std::to_string(nc));
    const char* labels[4] = {"Find where\xe2\x80\xa6", "Rank", cl.c_str(), "Groups"};
    for (int i = 0; i < 4; ++i) {
      if (i) ImGui::SameLine(0, 4);
      if (chip(labels[i], find_tab_ == i, ImVec2(tw, 26))) find_tab_ = i;
      if (i == 3 && ImGui::IsItemHovered()) ImGui::SetTooltip("Your own groups of places, compared (GROUP)");
    }
  }
  ImGui::PopFont();
  ImGui::Spacing();
  if (find_tab_ == 2) {
    ui_compare();
    return;
  }
  if (find_tab_ == 3) {
    ui_groups();
    return;
  }
  auto copy_csv = [&](const std::vector<Row>& rows) {
    auto q = [](const std::string& v) {
      if (v.find_first_of("\",") == std::string::npos) return v;
      std::string o = "\"";
      for (char ch : v) o += ch == '"' ? std::string("\"\"") : std::string(1, ch);
      return o + "\"";
    };
    std::string csv = "name,value,detail\n";
    for (const auto& r : rows) csv += q(r.name) + "," + q(r.value) + "," + q(r.sub) + "\n";
    ImGui::SetClipboardText(csv.c_str());
    toast(std::to_string(rows.size()) + " rows copied as CSV");
  };

  if (find_tab_ == 1) {
    ui_rank();
    return;
  }

  if (!fdata_) {
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(col(kFaint), fdata_req_.valid() ? "Loading the Find data ..."
                                                       : "Find needs the Find data pack (find.json in the packs folder).");
    ImGui::PopTextWrapPos();
    return;
  }
  const auto& d = *fdata_;
  const bool wx_ready = webcards_.is_object() && webcards_.contains("wx");
  if (find_ward_ && !wx_ready) webcard("");
  {
    const size_t nw = wx_ready ? webcards_["wx"]["w"].size() : 0;
    const std::string head = rules_.empty()            ? (find_ward_ ? "CONDITIONS FROM ANY TOPIC, PER WARD" : "CONDITIONS FROM ANY TOPIC, PER MUNICIPALITY")
                             : find_ward_              ? std::to_string(wpass_.size()) + " OF " + find::fmt_num(double(nw)) + " WARDS MATCH"
                                                       : std::to_string(fpass_.size()) + " OF " + std::to_string(d.munis.size()) + " MUNICIPALITIES MATCH";
    section(font_mono_, head.c_str());
    // test per municipality or per ward (website part 17)
    ImGui::PushFont(font_mono_);
    ImGui::TextColored(col(kMuted), "Test per");
    ImGui::SameLine(0, 8);
    if (chip("municipality##fxm", !find_ward_, ImVec2(100, 22))) set_find_ward(false);
    ImGui::SameLine(0, 4);
    if (chip("ward##fxw", find_ward_, ImVec2(52, 22))) set_find_ward(true);
    ImGui::PopFont();
    ImGui::Spacing();
  }
  // the conditions, each editable in place
  bool changed = false;
  int remove = -1;
  for (size_t i = 0; i < rules_.size(); ++i) {
    auto& r = rules_[i];
    const find::Def* def = find::def(r.k);
    ImGui::PushID(int(i));
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    ImGui::GetWindowDrawList()->AddRectFilled(p0, ImVec2(p0.x + w, p0.y + 58), u32(kHover), 6);
    ImGui::SetCursorScreenPos(ImVec2(p0.x + 8, p0.y + 6));
    ImGui::TextColored(col(kInk), "%s", find::text(r).c_str());
    ImGui::SetCursorScreenPos(ImVec2(p0.x + w - 26, p0.y + 4));
    if (ImGui::SmallButton("x")) remove = int(i);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Remove condition");
    ImGui::SetCursorScreenPos(ImVec2(p0.x + 8, p0.y + 28));
    for (size_t fi = 0; fi < def->fields.size(); ++fi) {
      const auto& f = def->fields[fi];
      const std::string n = f.f;
      if (fi) ImGui::SameLine(0, 10);
      ImGui::PushID(f.f);
      if (n == "p") {
        ImGui::SetNextItemWidth(120);
        if (ImGui::BeginCombo("##p", r.p.c_str())) {
          for (const auto& party : find::parties())
            if (ImGui::Selectable(party.c_str(), party == r.p)) {
              r.p = party;
              changed = true;
            }
          ImGui::EndCombo();
        }
      } else {
        double* v = n == "v" ? &r.v : n == "km" ? &r.km : n == "pct" ? &r.pct : &r.mw;
        ImGui::SetNextItemWidth(def->fields.size() > 1 ? 82.0f : 140.0f);
        if (ImGui::InputDouble("##v", v, 0, 0, "%.0f")) changed = true;
        *v = std::max(0.0, *v);
        ImGui::SameLine(0, 4);
        ImGui::TextColored(col(kFaint), "%s", f.unit);
      }
      ImGui::PopID();
    }
    ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + 62));
    ImGui::Dummy(ImVec2(w, 0));
    ImGui::PopID();
  }
  if (remove >= 0) {
    rules_.erase(rules_.begin() + remove);
    changed = true;
  }
  if (changed) set_rules(rules_);

  // add a condition, grouped like the website's select; or start from a preset
  const float hw = (ImGui::GetContentRegionAvail().x - 6) / 2;
  ImGui::SetNextItemWidth(hw);
  if (ImGui::BeginCombo("##add", "+ Add a condition")) {
    for (const char* g : {"People", "Property", "Jobs and income", "Education", "Services", "Elections", "Water", "Places",
                          "Power", "Transport"}) {
      ImGui::TextColored(col(kFaint), "%s", g);
      for (const auto& def : find::defs())
        if (std::string(def.group) == g && ImGui::Selectable(def.label)) {
          auto r = rules_;
          r.push_back(find::make(def.k));
          set_rules(r);
        }
    }
    ImGui::EndCombo();
  }
  ImGui::SameLine(0, 6);
  ImGui::SetNextItemWidth(hw);
  if (ImGui::BeginCombo("##preset", "Start from ...")) {
    for (const auto& p : find::presets())
      if (ImGui::Selectable(p.name)) {
        set_rules(p.rules);
        toast(std::string(p.name) + ": " + std::to_string(fpass_.size()) + " municipalities match");
      }
    ImGui::EndCombo();
  }
  if (rules_.empty()) {
    ImGui::Spacing();
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(col(kMuted), "Add a condition, or start from a preset such as Solar farm or Data centre. "
                                    "Municipalities that meet every condition stay lit and the rest go dark.");
    ImGui::PopTextWrapPos();
    return;
  }

  if (find_ward_) {
    ui_find_wards();
    return;
  }
  // few municipalities match: offer the ward test (website part 26)
  if (fpass_.size() < 5) {
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(col(kFaint), "%s Whole municipalities average out pockets.",
                       fpass_.empty() ? "No municipality matches." : ("Only " + std::to_string(fpass_.size()) + (fpass_.size() > 1 ? " municipalities match." : " municipality matches.")).c_str());
    ImGui::PopTextWrapPos();
    ImGui::PushFont(font_mono_);
    if (chip("Test the 4 470 wards instead", false, ImVec2(220, 22))) set_find_ward(true);
    ImGui::PopFont();
    ImGui::Spacing();
  }
  std::vector<Row> rows;
  for (const auto& m : d.munis) {
    if (!fpass_.count(m.code)) continue;
    Row r;
    r.name = m.name;
    r.area = m.code;
    r.x = std::max(0.0, m.pop);
    r.value = find::fmt_num(m.pop);
    r.sub = m.prov + " \xc2\xb7 " + find::why(d, m, rules_);
    r.colour = u32(kAccent);
    rows.push_back(std::move(r));
  }
  std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.x > b.x; });
  ImGui::PushFont(font_mono_);
  section(font_mono_, "MUNICIPALITIES THAT MATCH \xc2\xb7 BY PEOPLE");
  if (!rows.empty() && chip("CSV", false, ImVec2(44, 20))) copy_csv(rows);
  ImGui::SameLine(0, 4);
  if (chip("Clear", false, ImVec2(56, 20))) {
    set_rules({});
    ImGui::PopFont();
    return;
  }
  if (rows.size() >= 2) {
    ImGui::SameLine(0, 4);
    if (chip("Compare top 4", false, ImVec2(112, 20))) {
      cmp_.clear();
      for (size_t i = 0; i < rows.size() && i < 4; ++i) cmp_.push_back(rows[i].area);
      find_tab_ = 2;
    }
  }
  ImGui::PopFont();
  if (rows.empty()) ImGui::TextColored(col(kFaint), "No municipality meets every condition. Loosen one.");
  else rows_list(rows, "found", -40);
  ImGui::PushTextWrapPos(0);
  ImGui::TextColored(col(kFaint), "Distances run from the municipal boundary. Click a municipality to fly there, then "
                                  "right-click a spot to check it exactly.");
  ImGui::PopTextWrapPos();
}

void App::ui_panel_list(bool rank) {
  if (!rank) {
    if (close_button()) {
      panel_ = Panel::None;
      return;
    }
    card_head("LIST", kAccent, "F4", "What's in view", "Everything on the map in this view, biggest first.", "");
    ImGui::Spacing();
  }
  struct Opt {
    const char* id;
    const char* name;
  };
  static const Opt opts[] = {{"subs", "Substations"}, {"plants", "Power stations"}, {"pop", "People"}, {"dens", "Density"}, {"val", "Value"}};
  if (list_layer_.empty()) list_layer_ = lstate_.shows("subs") ? "subs" : "pop";
  ImGui::PushFont(font_mono_);
  const float tw = (ImGui::GetContentRegionAvail().x - 16) / 5;
  for (size_t i = 0; i < 5; ++i) {
    if (i) ImGui::SameLine(0, 4);
    if (chip(opts[i].name, list_layer_ == opts[i].id, ImVec2(tw, 24))) list_layer_ = opts[i].id;
  }
  ImGui::PopFont();
  auto rows = rows_in_view(list_layer_);
  const bool fac = list_layer_ == "subs" || list_layer_ == "plants";
  section(font_mono_, (std::to_string(rows.size()) + (fac ? " DRAWN IN VIEW" : " MUNICIPALITIES IN VIEW")).c_str());
  if (fac && rows.empty()) {
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(col(kFaint), "Put the grid on the map (key 2) and zoom in to list substations and power stations.");
    ImGui::PopTextWrapPos();
  }
  rows_list(rows, "inview", 0);
}

void App::ui_panel_areas() {
  if (close_button()) {
    panel_ = Panel::None;
    return;
  }
  card_head("AREAS", kAccent, "PROVINCES AND MUNICIPALITIES", "Areas", "", "");
  const json* za = area_data("ZA");
  if (!za) {
    ImGui::TextColored(col(kMuted), "Loading ...");
    return;
  }
  ImGui::BeginChild("##areas");
  for (const auto& p : (*za)["children"]) {
    const std::string pid = p["id"], pname = p["name"];
    ImGui::PushStyleColor(ImGuiCol_Header, col(kHover));
    const bool open = ImGui::TreeNodeEx(pid.c_str(), ImGuiTreeNodeFlags_SpanAvailWidth, "%s", pname.c_str());
    ImGui::PopStyleColor();
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) open_area(pid);
    if (open) {
      if (ImGui::Selectable(("Open " + pname + "##o" + pid).c_str())) open_area(pid);
      if (const json* pa = area_data(pid)) {
        for (const auto& m : (*pa)["children"]) {
          const std::string mid = m["id"], mname = m["name"];
          const ImVec2 q = ImGui::GetCursorScreenPos();
          if (ImGui::Selectable(("##" + mid).c_str(), false, 0, ImVec2(0, 22))) open_area(mid);
          auto* dl = ImGui::GetWindowDrawList();
          dl->AddText(ImVec2(q.x + 4, q.y + 2), u32(kInk), mname.c_str());
          if (m["metrics"].contains("pop_est")) {
            const std::string v = fmt_num(m["metrics"]["pop_est"].get<double>());
            const float vw = font_mono_->CalcTextSizeA(11.5f, FLT_MAX, 0, v.c_str()).x;
            dl->AddText(font_mono_, 11.5f, ImVec2(q.x + ImGui::GetContentRegionAvail().x - vw, q.y + 4), u32(kMuted), v.c_str());
          }
        }
      } else {
        ImGui::TextColored(col(kMuted), "Loading ...");
      }
      ImGui::TreePop();
    }
  }
  ImGui::EndChild();
}

void App::ui_panel_views() {
  if (close_button()) {
    panel_ = Panel::None;
    return;
  }
  card_head("VIEWS", kAccent, "F6 \xc2\xb7 CTRL S SAVES", "Saved views", "A view keeps the place, zoom, topic and layers.", "");
  ImGui::Spacing();
  ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 90);
  const bool enter = ImGui::InputTextWithHint("##vn", "Name this view", view_name_, sizeof view_name_, ImGuiInputTextFlags_EnterReturnsTrue);
  ImGui::SameLine(0, 6);
  if (chip("Save", true, ImVec2(80, 0)) || enter) {
    save_view(view_name_);
    view_name_[0] = 0;
  }
  auto& v = settings_->data()["views"];
  if (!v.is_array()) v = json::array();
  section(font_mono_, (std::to_string(v.size()) + " SAVED").c_str());
  int remove = -1;
  for (size_t i = 0; i < v.size(); ++i) {
    const auto& e = v[i];
    ImGui::PushID(int(i));
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    if (ImGui::Selectable("##v", false, 0, ImVec2(w - 30, 38))) load_view(e.value("name", ""));
    auto* dl = ImGui::GetWindowDrawList();
    dl->AddText(ImVec2(p.x + 2, p.y + 2), u32(kInk), e.value("name", "").c_str());
    char d[96];
    std::snprintf(d, sizeof d, "%s \xc2\xb7 z%.1f \xc2\xb7 %zu layers", e.value("topic", "start").c_str(), e.value("zoom", 5.0),
                  e.value("on", std::vector<std::string>{}).size());
    dl->AddText(font_small_, 11.5f, ImVec2(p.x + 2, p.y + 20), u32(kFaint), d);
    ImGui::SameLine(0, 4);
    const ImVec2 x0 = ImGui::GetCursorScreenPos();
    if (ImGui::InvisibleButton("##del", ImVec2(24, 38))) remove = int(i);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Delete this view");
    icons::draw(dl, icons::Id::Close, ImVec2(x0.x + 12, x0.y + 19), 12, u32(kMuted), 1.3f);
    ImGui::PopID();
  }
  if (remove >= 0) {
    v.erase(size_t(remove));
    save_settings();
  }
  if (v.empty()) {
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(col(kFaint), "No saved views yet. Type SAVE name in the search box, or press Ctrl S.");
    ImGui::PopTextWrapPos();
  }
}

void App::ui_panel_watch() {
  if (close_button()) {
    panel_ = Panel::None;
    return;
  }
  card_head("WATCH", kAccent, "* WATCHES WHAT IS OPEN \xc2\xb7 SHIFT W", "Watchlist", "", "");
  auto& w = settings_->data()["watch"];
  if (!w.is_array()) w = json::array();
  const auto& mon = settings_->data().value("mon", json::array());
  if (!w.empty()) section(font_mono_, (std::to_string(w.size()) + " WATCHED").c_str());
  int remove = -1;
  for (size_t i = 0; i < w.size(); ++i) {
    const auto& e = w[i];
    ImGui::PushID(int(i));
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float cw = ImGui::GetContentRegionAvail().x;
    if (ImGui::Selectable("##w", false, 0, ImVec2(cw - 30, 38))) {
      Card c;
      c.kind = Card::Facility;
      c.id = e.value("id", "");
      c.lon = e.value("lon", 0.0);
      c.lat = e.value("lat", 0.0);
      c.props = {{"name", e.value("name", "")}, {"kind", e.value("kind", "")}};
      if (e.value("kv", 0.0) > 0) c.props["kv"] = e["kv"];
      if (e.value("mw", 0.0) > 0) c.props["mw"] = e["mw"];
      cards_.push_back(c);
      panel_ = Panel::None;
      fly_to(c.lon, c.lat, std::max(cam_.zoom, 11.0));
    }
    auto* dl = ImGui::GetWindowDrawList();
    const bool st = e.value("kind", "") == "power_station";
    const std::string tag = st ? "PLANT" : "SUB";
    dl->AddText(font_mono_, 10.5f, ImVec2(p.x + 2, p.y + 4), st ? u32(kOk) : u32(kWarn), tag.c_str());
    dl->AddText(ImVec2(p.x + 46, p.y + 2), u32(kInk), e.value("name", "").c_str());
    char d[64];
    if (st) std::snprintf(d, sizeof d, "%.0f MW", e.value("mw", 0.0));
    else std::snprintf(d, sizeof d, "%.0f kV", e.value("kv", 0.0));
    dl->AddText(font_small_, 11.5f, ImVec2(p.x + 46, p.y + 20), u32(kFaint), d);
    // in view or off screen, as on the website
    {
      double sx, sy;
      cam_.to_screen(geo::mx(e.value("lon", 0.0)), geo::my(e.value("lat", 0.0)), sx, sy);
      const bool iv = sx >= side_width() && sx <= cam_.w && sy >= 0 && sy <= cam_.h - kStatusH;
      const ImVec2 dc(p.x + cw - 40, p.y + 19);
      if (iv) dl->AddCircleFilled(dc, 4, u32(kAccent));
      else dl->AddCircle(dc, 4, u32(kFaint), 0, 1.2f);
    }
    ImGui::SameLine(0, 4);
    const ImVec2 x0 = ImGui::GetCursorScreenPos();
    if (ImGui::InvisibleButton("##del", ImVec2(24, 38))) remove = int(i);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Stop watching");
    icons::draw(dl, icons::Id::Close, ImVec2(x0.x + 12, x0.y + 19), 12, u32(kMuted), 1.3f);
    ImGui::PopID();
  }
  if (remove >= 0) {
    w.erase(size_t(remove));
    save_settings();
  }
  if (!w.empty()) {
    ImGui::Spacing();
    ImGui::PushFont(font_mono_);
    if (chip("Fit all", false, ImVec2(80, 26))) {
      double x0 = 180, y0 = 90, x1 = -180, y1 = -90;
      for (const auto& e : w) {
        x0 = std::min(x0, e.value("lon", 0.0));
        x1 = std::max(x1, e.value("lon", 0.0));
        y0 = std::min(y0, e.value("lat", 0.0));
        y1 = std::max(y1, e.value("lat", 0.0));
      }
      fly_to_bbox(x0 - 0.05, y0 - 0.05, x1 + 0.05, y1 + 0.05);
    }
    ImGui::SameLine(0, 4);
    if (chip("Export CSV", false, ImVec2(100, 26))) {
      std::string csv = "name,kind,kv,mw,lat,lon\n";
      for (const auto& e : w) {
        std::string n = e.value("name", "");
        if (n.find_first_of(",\"") != std::string::npos) {
          std::string q = "\"";
          for (char ch : n) q += ch == '"' ? std::string("\"\"") : std::string(1, ch);
          n = q + "\"";
        }
        char b[160];
        std::snprintf(b, sizeof b, ",%s,%.0f,%.0f,%.5f,%.5f\n", e.value("kind", "").c_str(), e.value("kv", 0.0),
                      e.value("mw", 0.0), e.value("lat", 0.0), e.value("lon", 0.0));
        csv += n + b;
      }
      ImGui::SetClipboardText(csv.c_str());
      toast(std::to_string(w.size()) + " watched facilities copied as CSV");
    }
    ImGui::PopFont();
  }
  if (w.empty()) {
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(col(kFaint), "%s", mon.empty() ? "Nothing watched yet. Open a substation, station, municipality, ward or spot and press * or WATCH."
                                                      : "No substations or stations watched yet.");
    ImGui::PopTextWrapPos();
  }
  ui_watch_places();
}

void App::ui_panel_keys() {
  if (close_button()) {
    panel_ = Panel::None;
    return;
  }
  if (!help_code_.empty()) {
    // HELP CODE: one function explained
    const auto* sp = commands::find(help_code_);
    card_head("HELP", kAccent, "FUNCTION", help_code_, sp ? sp->about : "No function has this code.", "");
    if (sp) {
      if (sp->arg[0]) {
        section(font_mono_, "TYPE");
        ImGui::PushFont(font_mono_);
        ImGui::TextColored(col(kAccent), "%s %s", sp->code, sp->arg);
        ImGui::PopFont();
      }
      static const std::map<std::string, std::pair<const char*, const char*>> more = {
          {"KEEP", {"apollo KEEP", "Keeps the open card above the next one you open. Two at most; KEEP again lets it go."}},
          {"CMP", {"tshwane CMP", "Adds the open municipality to Compare (four at most) and shows the table, with the "
                                  "highest and lowest figure in each row marked. Copy it as CSV."}},
          {"REPORT", {"stellenbosch REPORT", "Saves an HTML page with the map as you see it and every figure on the "
                                             "card, in your Documents folder. Open it and print to PDF."}},
          {"NEAR", {"NEAR 50", "Towns, schools, clinics, police, dams, airports, grid room and power stations within "
                               "10, 25, 50 or 100 km of the open card, nearest first."}},
          {"CHK", {"hermanus CHK", "One card for a place: the municipality's people, property, jobs, income and "
                                   "services, plus the nearest town, dam, grid room, airport and port."}},
          {"HIST", {"HIST", "Every change this session, newest first. Ctrl Z undoes, Ctrl Shift Z redoes; click a step "
                            "to go back to just before it."}},
          {"FIND", {"FIND solar", "Conditions across topics, tested per municipality. Presets start you off."}},
          {"RANK", {"RANK unemployment", "Ranks what is in view; the list follows the map."}},
      };
      if (auto it = more.find(help_code_); it != more.end()) {
        section(font_mono_, "EXAMPLE");
        ImGui::PushFont(font_mono_);
        ImGui::TextColored(col(kInk), "%s", it->second.first);
        ImGui::PopFont();
        ImGui::Spacing();
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(col(kMuted), "%s", it->second.second);
        ImGui::PopTextWrapPos();
      }
      ImGui::Spacing();
      ImGui::PushFont(font_mono_);
      if (chip(("Run " + help_code_).c_str(), false, ImVec2(0, 26), sp->ready)) {
        const std::string c = help_code_;
        help_code_.clear();
        run_command(c);
        ImGui::PopFont();
        return;
      }
      ImGui::PopFont();
    }
    ImGui::Spacing();
    if (ImGui::SmallButton("All keys and commands")) help_code_.clear();
    return;
  }
  card_head("KEYS", kAccent, "? OR F1", "Keys and commands", "HELP CODE explains one function, for example HELP CMP.", "");
  section(font_mono_, "KEYS");
  static const std::pair<const char*, const char*> keys[] = {
      {"1 to 0", "Topics: start, grid, vote, water, plots, land, places, move, nature, risk"},
      {"/ or Ctrl K", "Search, or type a command"},
      {"N / Shift N", "Find places / rank what is in view"},
      {"F2", "Add a layer"},
      {"F4", "List what is in view"},
      {"F6 / Ctrl S", "Saved views / save this view"},
      {"M or F7", "Measure"},
      {"W", "What is here (map centre); right-click anywhere"},
      {"Shift W / *", "Watchlist / watch this place"},
      {"[", "Hide or show the sidebar"},
      {"+ - Home", "Zoom in, out, whole country"},
      {"Arrows", "Pan"},
      {"Esc", "Close the top card or panel"},
      {"Ctrl Z", "Undo; Ctrl Shift Z or Ctrl Y redoes"},
      {"Shift F", "Clear every filter"},
      {"Ctrl drag", "Tilt and turn the map (3D)"},
      {"O", "Orbit in 3D (again to stop)"},
  };
  for (const auto& [k, v] : keys) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    auto* dl = ImGui::GetWindowDrawList();
    dl->AddText(font_mono_, 11.5f, ImVec2(p.x, p.y + 3), u32(kAccent), k);
    ImGui::SetCursorScreenPos(ImVec2(p.x + 100, p.y + 1));
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(col(kInk), "%s", v);
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
  }
  section(font_mono_, "COMMANDS");
  for (const auto& s : commands::all()) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    auto* dl = ImGui::GetWindowDrawList();
    const std::string code = std::string(s.code) + (s.arg[0] ? std::string(" ") + s.arg : "");
    dl->AddText(font_mono_, 11.5f, ImVec2(p.x, p.y + 3), s.ready ? u32(kAccent) : u32(kFaint), code.c_str());
    ImGui::SetCursorScreenPos(ImVec2(p.x + 100, p.y + 1));
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(s.ready ? col(kInk) : col(kFaint), "%s%s", s.about, s.ready ? "" : " (later)");
    ImGui::PopTextWrapPos();
    const ImVec2 q = ImGui::GetCursorScreenPos();
    if (ImGui::IsMouseHoveringRect(p, ImVec2(p.x + ImGui::GetContentRegionAvail().x, q.y)) && ImGui::IsWindowHovered()) {
      ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
      if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) help_code_ = s.code;
    }
  }
}

void App::ui_panel_later(const char* title, const char* what, const char* milestone) {
  if (close_button()) {
    panel_ = Panel::None;
    return;
  }
  card_head(upper(title).c_str(), kAccent, "COMING", title, what, "");
  ImGui::Spacing();
  ImGui::PushTextWrapPos(0);
  ImGui::TextColored(col(kWarn), "This panel comes with milestone %s of the desktop build.", milestone);
  ImGui::PopTextWrapPos();
}


// ------------------------------------------------------------------ filter (the website's drawFilters)

void App::ui_panel_filter() {
  if (close_button()) {
    panel_ = Panel::None;
    return;
  }
  card_head("FILTER", kAccent, "F3", "Filters", "Dim or hide what does not match.", "");
  ImGui::PushFont(font_mono_);
  const float tw = (ImGui::GetContentRegionAvail().x - 4) / 2;
  if (chip("Power and grid", !filter_vote_tab_, ImVec2(tw, 26))) filter_vote_tab_ = false;
  ImGui::SameLine(0, 4);
  if (chip("Elections", filter_vote_tab_, ImVec2(tw, 26))) filter_vote_tab_ = true;
  ImGui::PopFont();

  layers::Filters f = filter_;
  bool changed = false;
  // one group of toggle chips, with "Any" to clear it
  auto group = [&](const char* title, auto& set, const auto& values, auto label, auto swatch) {
    ImGui::Spacing();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    section(font_mono_, title);
    if (!set.empty()) {
      const ImVec2 after = ImGui::GetCursorScreenPos();
      ImGui::SetCursorScreenPos(ImVec2(p.x + ImGui::GetContentRegionAvail().x - 40, p.y + 2));
      ImGui::PushID(title);
      if (ImGui::SmallButton("Any")) {
        set.clear();
        changed = true;
      }
      ImGui::PopID();
      ImGui::SetCursorScreenPos(after);
    }
    ImGui::PushFont(font_mono_);
    float x = 0;
    const float avail = ImGui::GetContentRegionAvail().x;
    for (const auto& v : values) {
      const std::string l = label(v);
      const uint32_t sw = swatch(v);
      const float bw = ImGui::CalcTextSize(l.c_str()).x + (sw ? 30.0f : 16.0f);
      if (x > 0 && x + bw > avail) x = 0;
      else if (x > 0) ImGui::SameLine(0, 4);
      x += bw + 4;
      const bool on = set.count(v) != 0;
      ImGui::PushID(l.c_str());
      const ImVec2 c0 = ImGui::GetCursorScreenPos();
      if (chip(sw ? ("   " + l).c_str() : l.c_str(), on, ImVec2(bw, 24))) {
        if (on) set.erase(v);
        else set.insert(v);
        changed = true;
      }
      if (sw) ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(c0.x + 8, c0.y + 8), ImVec2(c0.x + 16, c0.y + 16), sw, 2);
      ImGui::PopID();
    }
    ImGui::PopFont();
  };
  auto none = [](const auto&) { return uint32_t(0); };
  if (!filter_vote_tab_) {
    const std::vector<int> vb = {0, 1, 2, 3, 4, 5};
    static const char* const vcol[6] = {"#b0207e", "#e0302d", "#ef7f1a", "#d9b310", "#2aa36b", "#8a97a3"};
    group("LINE VOLTAGE (KV)", f.volt, vb, [](int i) { return std::string(layers::kVoltBins[i]); },
          [](int i) { return u32(vcol[i]); });
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(col(kFaint), "Applies to power lines and substations. Untagged means OpenStreetMap has no voltage for it.");
    ImGui::PopTextWrapPos();
    std::vector<std::string> fk;
    for (const auto& [k, l] : layers::fuels()) fk.push_back(k);
    group("POWER STATIONS BY FUEL", f.fuel, fk,
          [](const std::string& k) {
            for (const auto& [key, l] : layers::fuels())
              if (key == k) return l;
            return k;
          },
          [](const std::string& k) { return u32(style::plant(k)); });
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(col(kFaint), "Most wind and many solar farms are mapped as areas rather than single points, so few show here.");
    ImGui::PopTextWrapPos();
  } else {
    group("WINNING PARTY, 2026", f.party, layers::top_parties(),
          [](const std::string& p) { return p == "other" ? std::string("Other") : p; },
          [](const std::string& p) { return u32(style::party(p == "other" ? "" : p, 1.0f)); });
    const std::vector<int> tb = {0, 1, 2, 3, 4};
    group("TURNOUT", f.turn, tb, [](int i) { return std::string(layers::kTurnBins[i]); }, none);
    std::vector<std::string> pv(std::begin(layers::kProvinces), std::end(layers::kProvinces));
    group("PROVINCE", f.prov, pv, [](const std::string& p) { return p; }, none);
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(col(kFaint), "Filters the 2026 ward winners (Votes, key 3). Winning margins need the full ward results pack.");
    ImGui::PopTextWrapPos();
    if (!lstate_.shows("c:ward")) {
      ImGui::Spacing();
      if (chip("Show ward winners", false, ImVec2(160, 24))) {
        lstate_.add("c:ward");
        apply_layers();
      }
    }
  }
  ImGui::Spacing();
  if (ImGui::Checkbox("Hide what's filtered out (instead of dimming it)", &f.hide)) changed = true;
  if (changed) set_filter(f);

  // summary of what is active
  std::vector<std::string> parts;
  auto join_set = [](const auto& set, auto label) {
    std::string s;
    for (const auto& v : set) s += (s.empty() ? "" : ", ") + label(v);
    return s;
  };
  if (!filter_.volt.empty()) parts.push_back("lines " + join_set(filter_.volt, [](int i) { return std::string(layers::kVoltBins[i]); }));
  if (!filter_.fuel.empty()) parts.push_back("stations " + join_set(filter_.fuel, [](const std::string& s) { return s; }));
  if (!filter_.party.empty()) parts.push_back("won by " + join_set(filter_.party, [](const std::string& s) { return s; }));
  if (!filter_.turn.empty()) parts.push_back("turnout " + join_set(filter_.turn, [](int i) { return std::string(layers::kTurnBins[i]); }));
  if (!filter_.prov.empty()) parts.push_back("in " + join_set(filter_.prov, [](const std::string& s) { return s; }));
  section(font_mono_, "FILTER RESULT");
  ImGui::PushTextWrapPos(0);
  if (parts.empty()) ImGui::TextColored(col(kMuted), "Nothing filtered. Pick chips above.");
  else {
    std::string s;
    for (const auto& p : parts) s += (s.empty() ? "" : "; ") + p;
    ImGui::TextColored(col(kInk), "%s", s.c_str());
    if (chip("Clear all filters", false, ImVec2(150, 24))) {
      layers::Filters cleared;
      cleared.hide = filter_.hide;
      set_filter(cleared);
    }
  }
  ImGui::PopTextWrapPos();
}

}  // namespace gsa
