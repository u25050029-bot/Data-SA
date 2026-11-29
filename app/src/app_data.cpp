// Website Version 102, part 58: DATA. Every layer we hold, by topic, in one panel opened from the rail (Data) or DATA [word].
// Each row turns the layer on or off; "New" marks the layers added since 25 Nov (x: ids) that this viewer has not tried;
// filter All / On the map / New; search by layer or topic; "Add main" per topic puts its main layers on.
#include <algorithm>

#include "app.hpp"
#include "icons.hpp"
#include "ui_theme.hpp"

namespace gsa {

using namespace ui;

namespace {
std::string lower(std::string s) {
  for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}
}  // namespace

void App::data_used_load() {
  if (!settings_) return;
  const auto& u = settings_->data().value("u58used", nlohmann::json::array());
  for (const auto& v : u)
    if (v.is_string()) data_used_.insert(v.get<std::string>());
  data_filter_ = settings_->data().value("u58f", std::string("all"));
}

// A layer turned on counts as tried: its New badge goes.
void App::data_used_note() {
  bool changed = false;
  for (const auto& id : lstate_.on)
    if (id.rfind("x:", 0) == 0 && data_used_.insert(id).second) changed = true;
  if (changed && settings_) {
    settings_->data()["u58used"] = nlohmann::json(std::vector<std::string>(data_used_.begin(), data_used_.end()));
    if (opt_.screenshot.empty()) settings_->save();
  }
}

bool App::data_is_new(const std::string& id) const { return id.rfind("x:", 0) == 0 && !data_used_.count(id); }

void App::ui_panel_data() {
  if (close_button()) {
    panel_ = Panel::None;
    return;
  }
  const auto& all = layers::catalogue();
  const auto on_map = [&](const std::string& id) { return lstate_.shows(id); };
  size_t n_on = 0, n_new = 0;
  for (const auto& d : all) {
    if (on_map(d.id)) ++n_on;
    if (data_is_new(d.id)) ++n_new;
  }
  ImGui::PushFont(font_mono_);
  ImGui::TextColored(col(kMuted), "DATA \xc2\xb7 TYPE DATA");
  ImGui::PopFont();
  ImGui::PushFont(font_title_);
  ImGui::TextUnformatted("All data on the map");
  ImGui::PopFont();
  ImGui::TextColored(col(kMuted), "%zu layers in %zu topics \xc2\xb7 %zu on the map \xc2\xb7 %zu new to you", all.size(), layers::groups().size(), n_on, n_new);
  ImGui::Spacing();
  ImGui::SetNextItemWidth(-1);
  if (data_focus_) {
    ImGui::SetKeyboardFocusHere();
    data_focus_ = false;
  }
  ImGui::InputTextWithHint("##cq", "Find a layer: schools, fires, rail, dams\xe2\x80\xa6", cat_query_, sizeof cat_query_);
  ImGui::PushFont(font_mono_);
  static const char* const F[3][2] = {{"all", "All"}, {"on", "On the map"}, {"new", "New"}};
  for (int i = 0; i < 3; ++i) {
    if (i) ImGui::SameLine(0, 4);
    if (chip(F[i][1], data_filter_ == F[i][0], ImVec2(i == 1 ? 96 : 54, 24))) {
      data_filter_ = F[i][0];
      if (settings_) settings_->data()["u58f"] = data_filter_;
    }
  }
  ImGui::PopFont();
  ImGui::Spacing();
  const std::string q = lower(cat_query_);
  const auto keep = [&](const layers::Def& d, const layers::Group& g) {
    if (data_filter_ == "on" && !on_map(d.id)) return false;
    if (data_filter_ == "new" && !data_is_new(d.id)) return false;
    if (q.empty()) return true;
    return lower(d.name).find(q) != std::string::npos || lower(d.about).find(q) != std::string::npos || lower(g.name).find(q) != std::string::npos;
  };
  bool any = false;
  ImGui::BeginChild("##datal");
  for (const auto& g : layers::groups()) {
    std::vector<const layers::Def*> ds;
    int tot = 0, on = 0;
    for (const auto& d : all) {
      if (g.id != std::string(d.group)) continue;
      ++tot;
      if (on_map(d.id)) ++on;
      if (keep(d, g)) ds.push_back(&d);
    }
    if (ds.empty()) continue;
    any = true;
    ImGui::Spacing();
    const float x0 = ImGui::GetCursorPosX(), w0 = ImGui::GetContentRegionAvail().x;
    ImGui::PushFont(font_mono_);
    std::string head = std::string(g.name) + " \xc2\xb7 " + std::to_string(tot) + (on ? " \xc2\xb7 " + std::to_string(on) + " on" : "");
    for (auto& c : head) c = char(std::toupper(static_cast<unsigned char>(c)));
    ImGui::TextColored(col(g.colour), "%s", head.c_str());
    // "Add main": the topic's own layers, where the topic has the same id as the group
    const layers::Topic* tp = nullptr;
    for (const auto& t : layers::topics())
      if (g.id == std::string(t.id)) tp = &t;
    if (tp) {
      ImGui::SameLine(x0 + w0 - 76);
      ImGui::PushID(g.id);
      if (chip("Add main", false, ImVec2(76, 20))) {
        for (const auto* id : tp->layers)
          if (avail_.count(id) && !lstate_.shows(id)) {
            lstate_.hidden.erase(id);
            if (std::find(lstate_.on.begin(), lstate_.on.end(), id) == lstate_.on.end()) lstate_.add(id);
          }
        apply_layers();
      }
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("Turn on this topic's main layers");
      ImGui::PopID();
    }
    ImGui::PopFont();
    for (const auto* d : ds) {
      ImGui::PushID(d->id);
      const bool a = on_map(d->id), have = avail_.count(d->id) != 0, nw = data_is_new(d->id);
      const ImVec2 p = ImGui::GetCursorScreenPos();
      const float W = ImGui::GetContentRegionAvail().x;
      if (ImGui::Selectable("##l", a, 0, ImVec2(0, 34))) {
        if (a) lstate_.remove(d->id);
        else {
          lstate_.hidden.erase(d->id);
          if (std::find(lstate_.on.begin(), lstate_.on.end(), d->id) == lstate_.on.end()) lstate_.add(d->id);
        }
        apply_layers();
      }
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", d->about);
      auto* dl = ImGui::GetWindowDrawList();
      icons::swatch(dl, d->swatch, ImVec2(p.x + 10, p.y + 17), 14, u32(d->colour, have ? 1.0f : 0.4f));
      dl->AddText(ImVec2(p.x + 26, p.y + 2), have ? u32(kInk) : u32(kMuted), d->name);
      if (nw) {
        const float nx = p.x + 26 + ImGui::CalcTextSize(d->name).x + 6;
        const ImVec2 ts = font_mono_->CalcTextSizeA(9.5f, FLT_MAX, 0, "NEW");
        dl->AddRectFilled(ImVec2(nx, p.y + 4), ImVec2(nx + ts.x + 8, p.y + 17), u32(kAccent, 0.18f), 3);
        dl->AddText(font_mono_, 9.5f, ImVec2(nx + 4, p.y + 5), u32(kAccent), "NEW");
      }
      dl->AddText(font_small_, 11.5f, ImVec2(p.x + 26, p.y + 19), u32(kFaint), have ? d->about : "Needs its data pack");
      const char* st = a ? "on" : "add";
      const ImVec2 ss = font_mono_->CalcTextSizeA(10.5f, FLT_MAX, 0, st);
      dl->AddText(font_mono_, 10.5f, ImVec2(p.x + W - ss.x - 4, p.y + 4), a ? u32(kAccent) : u32(kMuted), st);
      ImGui::PopID();
    }
  }
  if (!any) {
    ImGui::PushTextWrapPos(0);
    if (!q.empty()) ImGui::TextColored(col(kMuted), "No layer matches \xe2\x80\x9c%s\xe2\x80\x9d.", cat_query_);
    else if (data_filter_ == "on") ImGui::TextColored(col(kMuted), "Nothing on the map yet. Pick a layer below All.");
    else ImGui::TextColored(col(kMuted), "Nothing here.");
    ImGui::PopTextWrapPos();
  }
  ImGui::EndChild();
}

}  // namespace gsa
