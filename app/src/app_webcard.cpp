// Municipality and ward cards exactly as the website draws them.
//
// tools/webcards/extract.js opens every municipality and ward card on the website and saves it as plain
// blocks (cards.json, served at /v1/data/cards): the header, the function strip, In numbers / Where it
// stands with ranks, climate with sparklines, council seats, results, the 2024 ballot, news and sources.
// This file draws those blocks with the website's layout, and wires the parts you can click: a number
// colours the map by it (COL), "More details" folds, links open in the browser.
#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <map>

#include <imgui.h>

#include "app.hpp"
#include "commands.hpp"
#include "find.hpp"
#include "icons.hpp"
#include "ui_theme.hpp"

namespace gsa {

using json = nlohmann::json;
using namespace ui;

namespace {

constexpr float kLabelW = 116;  // the website's dt column

ImU32 web_colour(const std::string& c, float a = 1.0f) {
  if (c == "muted") return u32(kMuted, a);
  if (c == "accent") return u32(kAccent, a);
  if (c == "ink" || c.empty()) return u32(kInk, a);
  return u32(c.c_str(), a);
}

std::string str(const json& j, const char* k) {
  if (!j.is_object() || !j.contains(k)) return {};
  const auto& v = j[k];
  if (v.is_string()) return v.get<std::string>();
  if (v.is_number()) {
    char b[32];
    std::snprintf(b, sizeof b, "%g", v.get<double>());
    return b;
  }
  return {};
}

std::string upper(std::string s) {
  for (auto& c : s)
    if (static_cast<unsigned char>(c) < 0x80) c = char(std::toupper(static_cast<unsigned char>(c)));
  return s;
}

}  // namespace

// Lays out text segments word by word inside width `w` from `p`; returns the height used.
// Each segment keeps its own font, size and colour (the website's "R 2.1 bn across 1 343 plots").
float App::flow(ImVec2 p, float w, const std::vector<Seg>& segs, bool draw) {
  auto* dl = ImGui::GetWindowDrawList();
  float x = 0, y = 0, line_h = 0;
  for (const auto& s : segs) {
    ImFont* f = s.font ? s.font : font_ui_;
    const float sz = s.size > 0 ? s.size : f->FontSize;
    const float space = f->CalcTextSizeA(sz, FLT_MAX, 0, " ").x;
    line_h = std::max(line_h, sz + 3);
    size_t i = 0;
    const std::string& t = s.text;
    while (i < t.size()) {
      size_t j = t.find(' ', i);
      if (j == std::string::npos) j = t.size();
      const std::string word = t.substr(i, j - i);
      const float ww = f->CalcTextSizeA(sz, FLT_MAX, 0, word.c_str()).x;
      if (x > 0 && x + ww > w) {
        x = 0;
        y += line_h;
      }
      if (draw && !word.empty()) dl->AddText(f, sz, ImVec2(p.x + x, p.y + y), s.colour, word.c_str());
      x += ww + space;
      i = j + 1;
    }
    x += s.gap;
  }
  return y + line_h;
}

void App::poll_webcards() {
  // Drain completed requests even if the source window or its tab was closed.
  for (auto [request, result] : {std::pair{&sources_req_, &sources_}, std::pair{&source_notes_req_, &source_notes_}}) {
    if (request->valid() && request->wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
      auto response = request->get();
      *result = response ? std::move(*response) : json(false);
    }
  }
  // the card blocks, one file per group (cards-m, cards-w1 .. cards-w9)
  for (auto& [name, f] : card_parts_req_)
    if (f.valid() && f.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
      auto j = f.get();
      card_parts_[name] = j && j->is_object() ? std::move(*j) : json::object();
    }
  if (!webcards_req_.valid() || webcards_req_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
  if (auto j = webcards_req_.get(); j && j->is_object()) webcards_ = std::move(*j);
  else webcards_ = json{{"error", true}};
  if (find_ward_ && !rules_.empty()) run_wards();
}

// The pack's source register and optional editorial notes are independent.
void App::ui_sources() {
  if (!sources_open_) return;
  static WinRect r;
  if (r.w <= 0) r = WinRect{true, free_right() - 560, free_top() + 60, 520, std::min(float(cam_.h) - kStatusH - 120, 640.0f)};
  bool close = false;
  float_frame("##sources", "DATA SOURCES", r, nullptr, &close);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14, 10));
  ImGui::BeginChild("##srcbody", ImVec2(r.w - 2, r.h - 26 - 4), ImGuiChildFlags_AlwaysUseWindowPadding);
  if (ImGui::BeginTabBar("##source-tabs")) {
    if (ImGui::BeginTabItem("Source register")) {
      if (sources_.is_null() && !sources_req_.valid()) sources_req_ = fetch("/v1/sources");
      if (sources_req_.valid()) ImGui::TextUnformatted("Loading source records...");
      else if (!sources_.is_array()) {
        ImGui::TextWrapped("The source register could not be read from the data pack.");
        if (chip("Retry", false)) sources_ = nullptr;
      } else {
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##source-query", "Search by dataset or publisher", source_query_, sizeof source_query_);
        ImGui::BeginChild("##source-list");
        const auto query = upper(source_query_);
        size_t matches = 0;
        ImGui::PushTextWrapPos(0);
        for (const auto& s : sources_) {
          const auto id = str(s, "source_id"), title = str(s, "title"), publisher = str(s, "publisher");
          if (id.empty() || upper(title + " " + publisher + " " + id).find(query) == std::string::npos) continue;
          if (matches++) ImGui::Separator();
          ImGui::PushID(id.c_str());
          ImGui::PushFont(font_head_);
          ImGui::TextUnformatted(title.empty() ? id.c_str() : title.c_str());
          ImGui::PopFont();
          if (!publisher.empty()) ImGui::TextColored(col(kAccent), "%s", publisher.c_str());
          const auto licence = str(s, "licence"), cadence = str(s, "cadence"), url = str(s, "url");
          ImGui::TextColored(col(kMuted), "Licence: %s", licence.empty() ? "Unspecified" : licence.c_str());
          if (!cadence.empty()) ImGui::TextColored(col(kMuted), "Update frequency: %s", cadence.c_str());
          if (url.rfind("https://", 0) == 0 && chip("Open source", false)) open_url(url);
          ImGui::PopID();
        }
        if (!matches) {
          ImGui::TextUnformatted(query.empty() ? "This pack lists no source records." : "No matching datasets or publishers.");
          if (!query.empty() && chip("Clear search", false)) source_query_[0] = 0;
        }
        ImGui::PopTextWrapPos();
        ImGui::EndChild();
      }
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Coverage notes")) {
      if (source_notes_.is_null() && !source_notes_req_.valid()) source_notes_req_ = fetch("/v1/data/sources");
      if (source_notes_req_.valid()) ImGui::TextUnformatted("Loading coverage notes...");
      else if (source_notes_.contains("sources") && source_notes_["sources"].is_array() && !source_notes_["sources"].empty()) {
        ImGui::PushTextWrapPos(0);
        for (const auto& note : source_notes_["sources"]) {
          if (!note.is_array() || note.size() < 2 || !note[0].is_string() || !note[1].is_string()) continue;
          const auto& title = note[0].get_ref<const std::string&>();
          if (!title.empty()) {
            ImGui::PushFont(font_head_);
            ImGui::TextUnformatted(title.c_str());
            ImGui::PopFont();
          }
          ImGui::TextColored(col(kMuted), "%s", note[1].get_ref<const std::string&>().c_str());
          ImGui::Spacing();
        }
        ImGui::PopTextWrapPos();
      } else {
        ImGui::TextWrapped("No coverage notes are available for this pack.");
        if (chip("Reload notes", false)) source_notes_ = nullptr;
      }
      ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
  }
  ImGui::EndChild();
  ImGui::PopStyleVar();
  ImGui::End();
  if (close) sources_open_ = false;
}

// true while the card for this id is still on its way
bool App::webcard_pending(const std::string& id) const {
  if (webcards_req_.valid()) return true;
  if (!webcards_.is_object() || webcards_.contains("error") || webcards_.contains("munis")) return false;
  const bool ward = id.size() == 8 && std::isdigit(static_cast<unsigned char>(id[0]));
  const std::string part = ward ? std::string("cards-w") + id[0] : std::string("cards-m");
  const auto it = card_parts_req_.find(part);
  return !card_parts_.count(part) && it != card_parts_req_.end() && it->second.valid();
}

const json* App::webcard(const std::string& id) {
  if (webcards_.is_null() && !webcards_req_.valid()) webcards_req_ = fetch("/v1/data/cards");
  if (id.empty()) return nullptr;
  if (!webcards_.is_object()) return nullptr;
  // older single-file packs carry the blocks in cards.json itself
  for (const char* g : {"munis", "wards"})
    if (webcards_.contains(g) && webcards_[g].contains(id)) return &webcards_[g][id];
  if (webcards_.contains("munis")) return nullptr;
  const bool ward = id.size() == 8 && std::isdigit(static_cast<unsigned char>(id[0]));
  const std::string part = ward ? std::string("cards-w") + id[0] : std::string("cards-m");
  const auto it = card_parts_.find(part);
  if (it == card_parts_.end()) {
    if (!card_parts_req_[part].valid()) card_parts_req_[part] = fetch("/v1/data/" + part);
    return nullptr;
  }
  const auto c = it->second.find(id);
  return c == it->second.end() ? nullptr : &*c;
}

std::string App::webcard_def(int i) const {
  if (!webcards_.is_object() || !webcards_.contains("defs") || i < 0 || i >= int(webcards_["defs"].size())) return {};
  const auto& d = webcards_["defs"][size_t(i)];
  return d.size() >= 2 ? d[0].get<std::string>() + ": " + d[1].get<std::string>() : std::string();
}

// The website's card function strip: CODE and name, the best four first and +N for the rest.
void App::web_fn_strip(const json& fns) {
  if (in_kept_ || !fns.is_array()) return;
  ImGui::Spacing();
  int hidden = 0;
  for (const auto& f : fns)
    if (f.value("more", false)) ++hidden;
  const float W = ImGui::GetContentRegionAvail().x;
  float x = 0;
  bool first = true;
  const auto button = [&](const std::string& code, const std::string& label, bool on) {
    const ImVec2 cs = font_mono_->CalcTextSizeA(11.5f, FLT_MAX, 0, code.c_str());
    const ImVec2 ls = label.empty() ? ImVec2(0, 0) : font_small_->CalcTextSizeA(12, FLT_MAX, 0, label.c_str());
    const float bw = cs.x + (label.empty() ? 0 : ls.x + 5) + 14;
    if (!first && x + bw + 4 <= W) ImGui::SameLine(0, 4);
    else x = 0;
    first = false;
    x += bw + 4;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushID(code.c_str());
    const bool click = ImGui::InvisibleButton("##fn", ImVec2(bw, 26));
    const bool hov = ImGui::IsItemHovered();
    ImGui::PopID();
    auto* dl = ImGui::GetWindowDrawList();
    dl->AddRect(p, ImVec2(p.x + bw, p.y + 26), on ? u32(kAccent) : hov ? u32(kMuted) : u32(kLine), 3);
    if (hov) dl->AddRectFilled(ImVec2(p.x + 1, p.y + 1), ImVec2(p.x + bw - 1, p.y + 25), u32(kHover), 3);
    dl->AddText(font_mono_, 11.5f, ImVec2(p.x + 7, p.y + 6.5f), u32(kInk), code.c_str());
    if (!label.empty()) dl->AddText(font_small_, 12, ImVec2(p.x + 7 + cs.x + 5, p.y + 6), u32(kMuted), label.c_str());
    return std::pair<bool, bool>(click, hov);
  };
  for (const auto& f : fns) {
    if (f.value("more", false) && !fn_more_) continue;
    std::string code = str(f, "code");
    const std::string fn = str(f, "fn");
    if (code.empty()) continue;
    const bool on = (code == "KEEP" && !cards_.empty() && is_kept(cards_.back())) || (code == "WATCH" && watched_current());
    const auto [click, hov] = button(code, str(f, "l"), on);
    if (hov) {
      const auto* s = commands::find(code);
      if (s) ImGui::SetTooltip("%s \xc2\xb7 type %s", s->about, code.c_str());
    }
    if (click) run_fn(code);
  }
  {  // website part 60: "+ Group" on every card
    const auto [click, hov] = button("GRP", "+ Group", false);
    if (hov) ImGui::SetTooltip("Add this place to your group (GROUP ADD) \xc2\xb7 compare groups under Find \xe2\x80\xba Groups");
    if (click) grp_add_card("");
  }
  if (hidden) {
    const std::string more = fn_more_ ? std::string("\xe2\x88\x92") : "+" + std::to_string(hidden);
    const auto [click, hov] = button(more, "", false);
    if (hov) ImGui::SetTooltip(fn_more_ ? "Fewer functions" : "%d more functions", hidden);
    if (click) {
      fn_more_ = !fn_more_;
      save_settings();
    }
  }
  ImGui::Spacing();
}

// Sparkline from the website's SVG path: points 0..1 of its box, labels under it.
void App::web_spark(const json& s, float w) {
  const float h = 46;
  const ImVec2 p = ImGui::GetCursorScreenPos();
  auto* dl = ImGui::GetWindowDrawList();
  std::vector<ImVec2> run;
  const auto flush = [&] {
    if (run.size() >= 2) dl->AddPolyline(run.data(), int(run.size()), u32(kAccent), 0, 2.0f);
    run.clear();
  };
  for (const auto& q : s.value("pts", json::array())) {
    if (q.size() < 3) continue;
    if (q[0].get<int>() == 1) flush();
    run.emplace_back(p.x + q[1].get<float>() * w, p.y + q[2].get<float>() * h);
  }
  flush();
  const std::string a = str(s, "a"), b = str(s, "b");
  dl->AddText(font_mono_, 9.5f, ImVec2(p.x + 2, p.y + h - 10), u32(kMuted), a.c_str());
  const float bw = font_mono_->CalcTextSizeA(9.5f, FLT_MAX, 0, b.c_str()).x;
  dl->AddText(font_mono_, 9.5f, ImVec2(p.x + w - bw - 2, p.y + h - 10), u32(kMuted), b.c_str());
  ImGui::Dummy(ImVec2(w, h));
}

// dt / dd rows: the label in the left column, the value (and its small note) on the right.
void App::web_dl(const json& rows, const std::string& key, bool numbers) {
  const float W = ImGui::GetContentRegionAvail().x;
  const float vx = kLabelW + 10, vw = W - vx;
  int i = 0;
  for (const auto& r : rows) {
    ImGui::PushID(i++);
    const std::string k = str(r, "k"), v = str(r, "v"), n = str(r, "n"), kc = str(r, "kc"), href = str(r, "href");
    cap_row(k, v);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float kh = flow(ImVec2(p.x, p.y + 1), kLabelW, {{k, font_small_, 13, u32(kMuted)}}, false);
    float vh = 0;
    std::vector<Seg> vs;
    if (!v.empty()) vs.push_back({v, font_mono_, numbers ? 13.0f : 12.5f, href.empty() ? u32(kInk) : u32(kAccent), 6});
    if (!n.empty() && !numbers) vs.push_back({n, font_mono_, 10.5f, u32(kFaint)});
    if (!vs.empty()) vh = flow(ImVec2(p.x + vx, p.y), vw, vs, false);
    float extra = 0;
    if (numbers && r.contains("p")) extra += 10;
    if (numbers && !n.empty()) extra += flow(ImVec2(0, 0), vw, {{n, font_mono_, 10.5f, u32(kMuted)}}, false);
    const bool has_spark = r.contains("spark") && r["spark"].is_object();
    if (has_spark) vh = std::max(vh, 48.0f);
    const float h = std::max(kh, vh + extra) + 5;
    // hit area: a number you can click colours the map by it (the website's drill-down)
    const bool clickable = !kc.empty() || !href.empty();
    const bool click = ImGui::InvisibleButton("##row", ImVec2(W, h));
    const bool hov = ImGui::IsItemHovered();
    auto* dl = ImGui::GetWindowDrawList();
    if (hov && clickable) dl->AddRectFilled(ImVec2(p.x - 4, p.y - 2), ImVec2(p.x + W + 2, p.y + h - 2), u32(kHover), 3);
    flow(ImVec2(p.x, p.y + 1), kLabelW, {{k, font_small_, 13, hov && clickable ? u32(kInk) : u32(kMuted)}}, true);
    float y = p.y;
    if (has_spark) {
      ImGui::SetCursorScreenPos(ImVec2(p.x + vx, p.y));
      web_spark(r["spark"], vw);
    } else if (!vs.empty()) {
      y += flow(ImVec2(p.x + vx, y), vw, vs, true);
    }
    if (numbers && r.contains("p")) {
      const float tx = p.x + vx, ty = y + 2, tw = 52;
      dl->AddRectFilled(ImVec2(tx, ty + 2), ImVec2(tx + tw, ty + 5), u32(kLine), 1.5f);
      const float px = tx + tw * std::clamp(r["p"].get<float>(), 0.0f, 100.0f) / 100.0f;
      dl->AddRectFilled(ImVec2(px - 1.5f, ty - 1), ImVec2(px + 1.5f, ty + 8), u32(kAccent), 1);
      y += 10;
    }
    if (numbers && !n.empty()) flow(ImVec2(p.x + vx, y), vw, {{n, font_mono_, 10.5f, u32(kMuted)}}, true);
    if (hov) {
      const std::string def = r.contains("def") ? webcard_def(r["def"].get<int>()) : std::string();
      if (kc == "muni") ImGui::SetTooltip("%s%sColour the map and rank all municipalities by this", def.c_str(), def.empty() ? "" : "\n\n");
      else if (kc == "ward") ImGui::SetTooltip("%s%sRank wards by this", def.c_str(), def.empty() ? "" : "\n\n");
      else if (!href.empty()) ImGui::SetTooltip("Open %s", href.c_str());
      else if (!def.empty()) ImGui::SetTooltip("%s", def.c_str());
    }
    if (click) {
      if (!href.empty()) open_url(href);
      else if (!kc.empty()) drill(k, kc);
    }
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + h));
    ImGui::PopID();
  }
  (void)key;
}

void App::web_rule() {
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const float W = ImGui::GetContentRegionAvail().x;
  ImGui::GetWindowDrawList()->AddLine(ImVec2(p.x - 16, p.y + 6), ImVec2(p.x + W + 16, p.y + 6), u32(kLine));
  ImGui::Dummy(ImVec2(W, 13));
}

void App::web_kick(const std::string& t, const std::string& sub) {
  const float W = ImGui::GetContentRegionAvail().x;
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const float h = flow(p, W, {{upper(t), font_mono_, 11, u32(kMuted), 8}, {sub, font_mono_, 10.5f, u32(kFaint)}}, true);
  ImGui::Dummy(ImVec2(W, h + 4));
}

namespace {
// the leading figure of a value: "R1 170 000 9th highest" -> "1170000" (website part 55)
std::string lead_num(const std::string& v) {
  std::string out;
  size_t i = 0;
  while (i < v.size() && !std::isdigit(static_cast<unsigned char>(v[i]))) ++i;
  while (i < v.size()) {
    const unsigned char c = static_cast<unsigned char>(v[i]);
    if (std::isdigit(c)) out += char(c), ++i;
    else if ((c == ' ' || c == ',') && i + 3 < v.size() &&
             std::isdigit(static_cast<unsigned char>(v[i + 1])) && std::isdigit(static_cast<unsigned char>(v[i + 2])) &&
             std::isdigit(static_cast<unsigned char>(v[i + 3])) && (i + 4 >= v.size() || !std::isdigit(static_cast<unsigned char>(v[i + 4]))))
      ++i;
    else if (c == '.' && i + 1 < v.size() && std::isdigit(static_cast<unsigned char>(v[i + 1]))) out += '.', ++i;
    else break;
  }
  return out;
}

std::string lower_ascii(std::string s) {
  for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}
}  // namespace

void App::web_blocks(const json& blocks, const std::string& key, double lon, double lat, bool nested) {
  int bi = 0;
  bool had_rule = false;
  // website part 55: a row of "In numbers" repeated later with the same figure shows once
  std::map<std::string, std::string> in_numbers;
  bool seen_num = false;
  for (size_t ix = 0; ix < blocks.size(); ++ix) {
    const auto& b = blocks[ix];
    const std::string t = str(b, "t");
    const std::string bkey = key + "/" + std::to_string(bi++);
    const float W = ImGui::GetContentRegionAvail().x;
    auto* dl = ImGui::GetWindowDrawList();
    ImGui::PushID(bkey.c_str());
    if (t == "top") {
      if (in_kept_) {
        ImGui::PopID();
        continue;
      }
      const ImVec2 p = ImGui::GetCursorScreenPos();
      const std::string tag = str(b, "tag"), kind = upper(str(b, "kind"));
      cap_title(str(b, "h"), kind);
      const ImVec2 ts = font_mono_->CalcTextSizeA(10.5f, FLT_MAX, 0, tag.c_str());
      dl->AddRectFilled(ImVec2(p.x, p.y + 1), ImVec2(p.x + ts.x + 10, p.y + 17), web_colour(str(b, "tagc")), 3);
      dl->AddText(font_mono_, 10.5f, ImVec2(p.x + 5, p.y + 2.5f), u32(kAccentInk), tag.c_str());
      dl->AddText(font_mono_, 11, ImVec2(p.x + ts.x + 18, p.y + 2.5f), u32(kAccent), kind.c_str());
      ImGui::Dummy(ImVec2(W, 22));
      ImGui::PushFont(font_title_);
      ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + W - 24);
      ImGui::TextUnformatted(str(b, "h").c_str());
      ImGui::PopTextWrapPos();
      ImGui::PopFont();
      if (const auto s = str(b, "sub"); !s.empty()) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(col(kMuted), "%s", s.c_str());
        ImGui::PopTextWrapPos();
      }
      if (const auto v = str(b, "vint"); !v.empty()) {
        ImGui::PushFont(font_mono_);
        ImGui::TextColored(col(kMuted), "%s", v.c_str());
        ImGui::PopFont();
      }
    } else if (t == "fn") {
      web_fn_strip(b["fns"]);
      if (!nested) {
        web_rule();
        had_rule = true;
      }
    } else if (t == "num") {
      if (!had_rule) web_rule();
      web_kick(str(b, "h"), str(b, "hs"));
      seen_num = true;
      for (const auto& r : b.value("rows", json::array())) in_numbers[lower_ascii(str(r, "k"))] = lead_num(str(r, "v"));
      web_dl(b.value("rows", json::array()), bkey, true);
      if (const auto h = str(b, "hint"); !h.empty()) {
        ImGui::PushFont(font_small_);
        ImGui::TextColored(col(kMuted), "%s", h.c_str());
        ImGui::PopFont();
      }
      web_rule();
      had_rule = true;
    } else if (t == "kick") {
      if (!had_rule && !nested) web_rule();
      web_kick(str(b, "text"));
    } else if (t == "dl") {
      json rows = json::array();
      for (const auto& r : b.value("rows", json::array())) {
        const auto it = nested ? in_numbers.end() : in_numbers.find(lower_ascii(str(r, "k")));
        if (it != in_numbers.end() && !it->second.empty() && it->second == lead_num(str(r, "v"))) continue;
        rows.push_back(r);
      }
      web_dl(rows, bkey, false);
      had_rule = false;
    } else if (t == "hero") {
      // website part 55: the council result after In numbers opens its own labelled section, with a smaller headline
      const bool council = seen_num && ix + 1 < blocks.size() && str(blocks[ix + 1], "t") == "seats";
      if (council) {
        if (!had_rule) web_rule();
        web_kick("Council \xc2\xb7 2026 election");
      }
      ImGui::Spacing();
      const ImVec2 p = ImGui::GetCursorScreenPos();
      const float fs = council ? 21.0f : b.value("fs", 26.0f);
      float x = p.x;
      if (const auto sw = str(b, "sw"); !sw.empty()) {
        dl->AddRectFilled(ImVec2(x, p.y + fs * 0.3f), ImVec2(x + fs * 0.5f, p.y + fs * 0.8f), web_colour(sw), 2);
        x += fs * 0.5f + 8;
      }
      const std::string big = str(b, "big");
      dl->AddText(font_title_, fs, ImVec2(x, p.y), u32(kInk), big.c_str());
      x += font_title_->CalcTextSizeA(fs, FLT_MAX, 0, big.c_str()).x + 10;
      float h = fs + 4;
      if (const auto st = str(b, "status"); !st.empty()) {
        const float sw = W - (x - p.x);
        if (sw > 120) flow(ImVec2(x, p.y + fs * 0.45f), sw, {{st, font_small_, 13, u32(kMuted)}}, true);
        else h += flow(ImVec2(p.x, p.y + h), W, {{st, font_small_, 13, u32(kMuted)}}, true);
      }
      ImGui::Dummy(ImVec2(W, h));
      had_rule = false;
    } else if (t == "seats") {
      const auto& lbl = b.value("lbl", json::array());
      ImVec2 p = ImGui::GetCursorScreenPos();
      if (lbl.size() >= 2) {
        const std::string a = lbl[0].get<std::string>(), c = lbl[1].get<std::string>();
        dl->AddText(font_small_, 13, p, u32(kMuted), a.c_str());
        const float cw = font_small_->CalcTextSizeA(13, FLT_MAX, 0, c.c_str()).x;
        dl->AddText(font_small_, 13, ImVec2(p.x + W - cw, p.y), u32(kMuted), c.c_str());
        p.y += 19;
      }
      const float bh = 10;
      dl->AddRectFilled(ImVec2(p.x, p.y), ImVec2(p.x + W, p.y + bh), u32(kLine), 5);
      float x = p.x;
      const auto& parts = b.value("parts", json::array());
      std::string tip;
      for (size_t i = 0; i < parts.size(); ++i) {
        const float pw = W * parts[i].value("w", 0.0f) / 100.0f;
        const ImDrawFlags fl = i == 0 ? ImDrawFlags_RoundCornersLeft : i + 1 == parts.size() ? ImDrawFlags_RoundCornersRight : ImDrawFlags_RoundCornersNone;
        dl->AddRectFilled(ImVec2(x, p.y), ImVec2(x + pw, p.y + bh), web_colour(str(parts[i], "c")), 5, fl);
        if (ImGui::IsMouseHoveringRect(ImVec2(x, p.y), ImVec2(x + pw, p.y + bh))) tip = str(parts[i], "ti");
        x += pw;
      }
      dl->AddLine(ImVec2(p.x + W / 2, p.y - 2), ImVec2(p.x + W / 2, p.y + bh + 2), u32(kInk), 2);
      if (!tip.empty()) ImGui::SetTooltip("%s", tip.c_str());
      ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + bh + 8));
      ImGui::Dummy(ImVec2(W, 1));
    } else if (t == "mini") {
      for (const auto& it : b.value("items", json::array())) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        dl->AddRectFilled(ImVec2(p.x, p.y + 4), ImVec2(p.x + 10, p.y + 14), web_colour(str(it, "c")), 2);
        dl->AddText(font_small_, 13, ImVec2(p.x + 18, p.y + 1), u32(kInk), str(it, "nm").c_str());
        const std::string n = str(it, "n");
        const float nw = font_mono_->CalcTextSizeA(12, FLT_MAX, 0, n.c_str()).x;
        dl->AddText(font_mono_, 12, ImVec2(p.x + W - nw, p.y + 2), u32(kMuted), n.c_str());
        ImGui::Dummy(ImVec2(W, 20));
      }
      ImGui::Spacing();
    } else if (t == "bars") {
      for (const auto& r : b.value("rows", json::array())) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float nw = W * 0.45f, vw = 52, bx = p.x + nw + 6, bw = W - nw - vw - 12;
        std::string nm = str(r, "nm");
        ImGui::PushClipRect(p, ImVec2(p.x + nw, p.y + 18), true);
        dl->AddText(font_small_, 13, ImVec2(p.x, p.y + 1), u32(kInk), nm.c_str());
        ImGui::PopClipRect();
        dl->AddRectFilled(ImVec2(bx, p.y + 6), ImVec2(bx + bw, p.y + 12), u32(kLine), 3);
        dl->AddRectFilled(ImVec2(bx, p.y + 6), ImVec2(bx + bw * std::clamp(r.value("w", 0.0f), 0.0f, 100.0f) / 100.0f, p.y + 12),
                          web_colour(str(r, "c")), 3);
        const std::string v = str(r, "v");
        const float tw = font_mono_->CalcTextSizeA(12, FLT_MAX, 0, v.c_str()).x;
        dl->AddText(font_mono_, 12, ImVec2(p.x + W - tw, p.y + 2), u32(kMuted), v.c_str());
        ImGui::Dummy(ImVec2(W, 18));
        if (ImGui::IsItemHovered()) {
          const std::string ti = str(r, "ti");
          ImGui::SetTooltip("%s%s%s", nm.c_str(), ti.empty() ? "" : ": ", ti.c_str());
        }
      }
    } else if (t == "note" || t == "warn") {
      const ImVec2 p = ImGui::GetCursorScreenPos();
      const float h = flow(p, W, {{str(b, "text"), font_small_, 13, t == "warn" ? u32(kWarn) : u32(kMuted)}}, true);
      ImGui::Dummy(ImVec2(W, h + 2));
    } else if (t == "src") {
      if (!nested) web_rule();
      const ImVec2 p = ImGui::GetCursorScreenPos();
      const float h = flow(p, W, {{str(b, "text"), font_small_, 12, u32(kMuted)}}, true);
      ImGui::Dummy(ImVec2(W, h + 4));
    } else if (t == "details") {
      const bool open = web_open_.count(key + "#" + bkey) > 0;
      const ImVec2 p = ImGui::GetCursorScreenPos();
      const std::string s = str(b, "s"), sb = str(b, "sb");
      std::vector<Seg> segs;
      if (!sb.empty() && s.rfind(sb, 0) == 0) {
        segs = {{sb, font_head_, 13.5f, u32(kInk)}, {s.substr(sb.size()), font_small_, 13, u32(kMuted)}};
      } else {
        segs = {{s, font_small_, 13.5f, u32(kAccent)}};
      }
      const float h = flow(ImVec2(p.x + 14, p.y), W - 14, segs, false);
      const bool click = ImGui::InvisibleButton("##det", ImVec2(W, h + 4));
      const bool hov = ImGui::IsItemHovered();
      const float cy = p.y + 8;
      if (open) dl->AddTriangleFilled(ImVec2(p.x + 1, cy - 3), ImVec2(p.x + 9, cy - 3), ImVec2(p.x + 5, cy + 2), u32(kAccent));
      else dl->AddTriangleFilled(ImVec2(p.x + 2, cy - 4.5f), ImVec2(p.x + 2, cy + 3.5f), ImVec2(p.x + 8, cy - 0.5f), u32(sb.empty() ? kAccent : kInk));
      if (hov) segs[0].colour = u32(kInk);
      flow(ImVec2(p.x + 14, p.y), W - 14, segs, true);
      if (click) {
        if (open) web_open_.erase(key + "#" + bkey);
        else web_open_.insert(key + "#" + bkey);
      }
      if (open) web_blocks(b.value("blocks", json::array()), bkey, lon, lat, true);
      ImGui::Spacing();
    } else if (t == "news") {
      if (!had_rule) web_rule();
      web_kick(str(b, "h"));
      const auto item = [&](const json& it, int idx) {
        ImGui::PushID(idx);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const std::string title = str(it, "title"), sm = str(it, "s"), url = str(it, "url");
        const float th = flow(p, W, {{title, font_small_, 13.5f, u32(kInk)}}, false);
        const bool click = ImGui::InvisibleButton("##n", ImVec2(W, th + 17));
        const bool hov = ImGui::IsItemHovered();
        flow(p, W, {{title, font_small_, 13.5f, hov ? u32(kAccent) : u32(kInk)}}, true);
        dl->AddText(font_mono_, 10.5f, ImVec2(p.x, p.y + th), u32(kMuted), sm.c_str());
        if (hov) ImGui::SetTooltip("Read it on gov.za");
        if (click && !url.empty()) open_url(url);
        ImGui::Dummy(ImVec2(W, 4));
        ImGui::PopID();
      };
      int idx = 0;
      for (const auto& it : b.value("items", json::array())) item(it, idx++);
      const auto& more = b.value("more", json::array());
      if (!more.empty()) {
        const std::string mk = key + "#news";
        const bool open = web_open_.count(mk) > 0;
        if (open)
          for (const auto& it : more) item(it, idx++);
        if (ImGui::SmallButton(open ? "Fewer" : str(b, "ms").c_str())) {
          if (open) web_open_.erase(mk);
          else web_open_.insert(mk);
        }
      }
      ImGui::Spacing();
    } else if (t == "acts") {
      ImGui::Spacing();
      bool firsta = true;
      for (const auto& a : b.value("items", json::array())) {
        const std::string act = str(a, "act"), l = str(a, "l");
        if (!firsta) ImGui::SameLine(0, 6);
        firsta = false;
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 14);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12, 6));
        if (chip(l.c_str(), false)) web_act(act, lon, lat);
        ImGui::PopStyleVar(2);
      }
      ImGui::Spacing();
    }
    ImGui::PopID();
  }
}

// The buttons at the foot of a card.
void App::web_act(const std::string& act, double lon, double lat) {
  const Card& c = cards_.back();
  if (act == "gmap") {
    char u[160];
    std::snprintf(u, sizeof u, "https://www.google.com/maps?q=%.6f,%.6f", lat, lon);
    open_url(u);
  } else if (act == "wardsof") {
    // the municipality's wards: ward outlines on, zoomed to the municipality
    if (!lstate_.shows("wards")) {
      lstate_.add("wards");
      apply_layers();
    }
    run_fn("GO");
  } else if (act == "fit") {
    run_fn("GO");
  } else if (act == "muni") {
    const auto* m = fdata_ ? fdata_->muni_at(lon, lat) : nullptr;
    if (m) open_area(m->code);
  } else if (act == "down" || act == "dup") {
    toast("Follow the river from the river's own card");
  } else {
    toast("Not in the desktop app yet: " + act);
  }
  (void)c;
}

// Draws the website's card for a municipality or ward; false when there is none (yet).
bool App::ui_webcard(const std::string& id, double lon, double lat) {
  const json* blocks = webcard(id);
  if (!blocks) return false;
  web_blocks(*blocks, id, lon, lat, false);
  return true;
}

}  // namespace gsa

namespace gsa {

bool App::watched_current() const {
  if (cards_.empty()) return false;
  const auto& w = settings_->data().value("watch", nlohmann::json::array());
  for (const auto& e : w)
    if (e.value("id", "") == cards_.back().id) return true;
  return mon_has(mon_entry());
}

}  // namespace gsa
