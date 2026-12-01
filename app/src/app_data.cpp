// Website Version 102, part 58: DATA. Every layer we hold, by topic, in one panel opened from the rail (Data) or DATA [word].
// Each row turns the layer on or off; "New" marks the layers added since 25 Nov (x: ids) that this viewer has not tried;
// Filter the catalogue by installed packs, map state or new layers.
#include <algorithm>
#include <cctype>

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
  data_filter_ = settings_->data().value("u58f", std::string("installed"));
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
  const auto on_map = [&](const std::string& id) { return avail_.count(id) && lstate_.shows(id); };
  size_t installed = 0, total = 0;
  for (const auto& d : all) {
    if (std::string_view(d.group) == "base") continue;  // base map toggles live in the dock
    ++total;
    if (avail_.count(d.id)) ++installed;
  }
  ImGui::PushFont(font_title_);
  ImGui::TextUnformatted("Map layers");
  ImGui::PopFont();
  ImGui::TextColored(col(kMuted), "%zu of %zu topic layers installed", installed, total);
  if (chip("Data sources", sources_open_)) sources_open_ = true;
  ImGui::SetNextItemWidth(-1);
  if (data_focus_) {
    ImGui::SetKeyboardFocusHere();
    data_focus_ = false;
  }
  ImGui::InputTextWithHint("##cq", "Search layers or topics", cat_query_, sizeof cat_query_);
  const auto select_filter = [&](const char* value) {
    data_filter_ = value;
    if (settings_) {
      settings_->data()["u58f"] = data_filter_;
      if (opt_.screenshot.empty()) settings_->save();
    }
  };
  const float width = ImGui::GetContentRegionAvail().x;
  float used = 0;
  static constexpr const char* filters[][2] = {{"installed", "Installed"}, {"on", "On map"}, {"all", "All"}, {"new", "New"}};
  for (const auto& filter : filters) {
    const float bw = ImGui::CalcTextSize(filter[1]).x + 22;
    if (used && used + bw <= width) ImGui::SameLine(0, 4);
    else used = 0;
    if (chip(filter[1], data_filter_ == filter[0], ImVec2(bw, 26))) {
      select_filter(filter[0]);
    }
    used += bw + 4;
  }
  ImGui::Spacing();
  const std::string q = lower(cat_query_);
  const auto keep = [&](const layers::Def& d, const layers::Group& g) {
    if (data_filter_ == "installed" && !avail_.count(d.id)) return false;
    if (data_filter_ == "on" && !on_map(d.id)) return false;
    if (data_filter_ == "new" && !data_is_new(d.id)) return false;
    if (q.empty()) return true;
    return lower(d.name).find(q) != std::string::npos || lower(d.about).find(q) != std::string::npos || lower(g.name).find(q) != std::string::npos;
  };
  bool any = false;
  ImGui::BeginChild("##datal");
  for (const auto& g : layers::groups()) {
    std::vector<const layers::Def*> ds;
    for (const auto& d : all) {
      if (g.id != std::string(d.group)) continue;
      if (keep(d, g)) ds.push_back(&d);
    }
    if (ds.empty()) continue;
    any = true;
    ImGui::Spacing();
    const float x0 = ImGui::GetCursorPosX(), w0 = ImGui::GetContentRegionAvail().x;
    ImGui::PushFont(font_head_);
    ImGui::TextColored(col(kInk), "%s (%zu)", g.name, ds.size());
    ImGui::PopFont();
    // "Add main": the topic's own layers, where the topic has the same id as the group
    const layers::Topic* tp = nullptr;
    for (const auto& t : layers::topics())
      if (g.id == std::string(t.id)) tp = &t;
    if (tp && std::any_of(tp->layers.begin(), tp->layers.end(), [&](const char* id) { return avail_.count(id) && !on_map(id); })) {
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
    for (const auto* d : ds) {
      ImGui::PushID(d->id);
      const bool a = on_map(d->id), have = avail_.count(d->id) != 0, nw = data_is_new(d->id);
      const ImVec2 p = ImGui::GetCursorScreenPos();
      const float W = ImGui::GetContentRegionAvail().x;
      const bool selected = lstate_.shows(d->id);
      if (ImGui::Selectable("##l", a, !have && !selected ? ImGuiSelectableFlags_Disabled : 0, ImVec2(0, 39))) {
        if (selected) lstate_.remove(d->id);
        else {
          lstate_.hidden.erase(d->id);
          if (std::find(lstate_.on.begin(), lstate_.on.end(), d->id) == lstate_.on.end()) lstate_.add(d->id);
        }
        apply_layers();
      }
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", d->about);
      auto* dl = ImGui::GetWindowDrawList();
      icons::swatch(dl, d->swatch, ImVec2(p.x + 10, p.y + 18), 14, u32(d->colour, have ? 1.0f : 0.5f));
      const char* state = a ? "On map" : have ? "Add" : selected ? "Remove" : "";
      const float right = p.x + W - 4;
      const float state_w = font_mono_->CalcTextSizeA(12, FLT_MAX, 0, state).x;
      dl->PushClipRect(ImVec2(p.x + 26, p.y), ImVec2(right - state_w - 6, p.y + 20), true);
      dl->AddText(ImVec2(p.x + 26, p.y + 2), have ? u32(kInk) : u32(kMuted), d->name);
      dl->PopClipRect();
      dl->AddText(font_mono_, 12, ImVec2(right - state_w, p.y + 3), a ? u32(kAccent) : u32(kMuted), state);
      const std::string detail = std::string(nw ? "New \xc2\xb7 " : "") + (have ? d->about : "Requires a data pack");
      dl->AddText(font_small_, 12, ImVec2(p.x + 26, p.y + 22), u32(kMuted), detail.c_str());
      ImGui::PopID();
    }
  }
  if (!any) {
    ImGui::PushTextWrapPos(0);
    if (!q.empty()) ImGui::TextColored(col(kMuted), "No layers match this search and filter.");
    else if (data_filter_ == "on") ImGui::TextColored(col(kMuted), "No installed topic layers are on the map.");
    else if (data_filter_ == "installed") ImGui::TextColored(col(kMuted), "No topic layers are installed.");
    else ImGui::TextColored(col(kMuted), "No new layers to show.");
    ImGui::PopTextWrapPos();
    if (chip("Show all layers", false)) {
      cat_query_[0] = 0;
      select_filter("all");
    }
  }
  ImGui::EndChild();
}

}  // namespace gsa
