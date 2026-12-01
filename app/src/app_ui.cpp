// The website's frame around the map: icon rail, docked sidebar (search, card or panel, the
// On the map list), layer catalogue, breadcrumb, map buttons, status bar, measure overlay.
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cctype>
#include <ctime>
#include <functional>

#include <GLFW/glfw3.h>
#include <imgui.h>

#include "app.hpp"
#include <imgui_internal.h>
#include "commands.hpp"
#include "icons.hpp"
#include "ui_theme.hpp"

namespace gsa {

using nlohmann::json;
using namespace ui;

namespace {

constexpr ImGuiWindowFlags kFixed = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                    ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoFocusOnAppearing;


}  // namespace

void App::block_window() {
  // the map keeps its labels out of every interface window
  const ImVec2 p = ImGui::GetWindowPos(), sz = ImGui::GetWindowSize();
  blockers_.push_back({p.x - 4, p.y - 4, p.x + sz.x + 4, p.y + sz.y + 4});
}

void App::ui() {
  // the open card's place: a ring on the map, as the website marks the selection
  if (const Card& c = cards_.back(); c.kind == Card::Facility || c.kind == Card::Spot) {
    double sx, sy;
    cam_.to_screen(geo::mx(c.lon), geo::my(c.lat), sx, sy);
    auto* dl = ImGui::GetBackgroundDrawList();
    const ImVec2 p{float(sx), float(sy)};
    dl->AddCircle(p, 11, u32(kGround, 0.8f), 0, 4.5f);
    dl->AddCircle(p, 11, u32(kAccent), 0, 2.0f);
    if (c.kind == Card::Spot) dl->AddCircleFilled(p, 3, u32(kAccent));
  }
  if (const Card& c = cards_.back(); c.kind == Card::Near) {
    // the NEAR circle on the ground
    const double km = c.props.value("km", 25.0), dlat = km / 111.0, dlon = dlat / std::cos(c.lat * geo::kPi / 180);
    std::vector<ImVec2> ring;
    for (int i = 0; i < 96; ++i) {
      const double t = i * 2 * geo::kPi / 96;
      double sx, sy;
      cam_.to_screen(geo::mx(c.lon + dlon * std::cos(t)), geo::my(c.lat + dlat * std::sin(t)), sx, sy);
      ring.push_back(ImVec2(float(sx), float(sy)));
    }
    auto* dl = ImGui::GetBackgroundDrawList();
    dl->AddPolyline(ring.data(), int(ring.size()), u32(kAccent, 0.7f), ImDrawFlags_Closed, 1.6f);
    double sx, sy;
    cam_.to_screen(geo::mx(c.lon), geo::my(c.lat), sx, sy);
    dl->AddCircleFilled(ImVec2(float(sx), float(sy)), 3.5f, u32(kAccent));
  }
  live_draw();
  ana_draw();
  rx_draw();
  ui_measure();
  ui_sel_draw();
  // website fb102 (and part 40): while the map moves under the pointer the panels fade (side, key, MAP toggles to 10%,
  // rail, crumb and buttons to 22%) so the map shows through; they come back as soon as it stops
  {
    const bool moving = (dragging_ && drag_moved_ && !ImGui::GetIO().KeyCtrl) || zoom_goal_.has_value() || fling_vx_ != 0 || fling_vy_ != 0;
    const float dt = std::max(1e-3f, ImGui::GetIO().DeltaTime);
    chrome_t_ += ((moving ? 1.0f : 0.0f) - chrome_t_) * std::min(1.0f, dt / 0.15f);
    if (!moving && chrome_t_ < 0.01f) chrome_t_ = 0;
  }
  if (!present_) {  // presentation mode (website map tools): only the map and its key
    ui_rail();
    ui_side();
    ui_crumb();
    ui_filter_strip();
    ui_controls();
    ui_status();
    ui_year_bar();
    ui_msel_bar();
  }
  ui_col_legend();
  ui_map_key();
  if (!present_) {
    ui_windows();
    ui_sources();
    ui_reach();
  }
  if (!hover_name_.empty() && !dragging_ && opt_.screenshot.empty()) {
    ImGui::SetNextWindowBgAlpha(0.96f);
    ImGui::BeginTooltip();
    ImGui::TextUnformatted(hover_name_.c_str());
    ImGui::EndTooltip();
  }
  resume_tick();
  ui_chord();
  ui_toast();
}

// While the map moves the panels fade, as on the website (fb102: side, key and MAP toggles to 10%; part 40: rail, crumb and
// map buttons to 22%). Done on the finished vertices so hand-drawn parts fade with the widgets.
void App::chrome_fade() {
  if (chrome_t_ <= 0) return;
  const float side = 1.0f - 0.9f * chrome_t_, chrome = 1.0f - 0.78f * chrome_t_;
  for (ImGuiWindow* w : ImGui::GetCurrentContext()->Windows) {
    if (!w->WasActive || !w->DrawList) continue;
    const std::string n = w->RootWindow ? w->RootWindow->Name : w->Name;
    float a = 1;
    if (n == "##side" || n == "##sidetab" || n == "##mapkey" || n == "##colleg" || n == "##quick" || n == "##msel") a = side;
    else if (n == "##rail" || n == "##crumb" || n == "##ctrls") a = chrome;
    if (a >= 1) continue;
    for (auto& v : w->DrawList->VtxBuffer) v.col = (v.col & ~IM_COL32_A_MASK) | (ImU32(float(v.col >> IM_COL32_A_SHIFT & 0xFF) * a) << IM_COL32_A_SHIFT);
  }
}

// ------------------------------------------------------------------ rail

void App::ui_rail() {
  // the rail docks to any edge (the website's DOCK rail left|right|top|bottom)
  const float H = float(cam_.h) - kStatusH, W = float(cam_.w);
  const bool horiz = layout_.rail == "top" || layout_.rail == "bottom", fl = layout_.rail == "float";
  if (fl) {  // a floating bar stays on screen
    auto& f = layout_.rail_f;
    f.h = std::clamp(f.h, 420.0f, H);
    f.x = std::clamp(f.x, 0.0f, W - kRailW);
    f.y = std::clamp(f.y, 0.0f, H - f.h);
  }
  const float rx = fl ? layout_.rail_f.x : layout_.rail == "right" ? W - kRailW : 0,
              ry = fl ? layout_.rail_f.y : layout_.rail == "bottom" ? H - rail_h() : 0;
  const float h = horiz ? rail_h() : fl ? layout_.rail_f.h : H;
  ImGui::SetNextWindowPos(ImVec2(rx, ry));
  ImGui::SetNextWindowSize(ImVec2(horiz ? W : kRailW, h));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleColor(ImGuiCol_WindowBg, col(kPanel));
  ImGui::Begin("##rail", nullptr, kFixed);
  auto* dl = ImGui::GetWindowDrawList();
  if (horiz) dl->AddLine(ImVec2(0, layout_.rail == "top" ? h - 0.5f : ry + 0.5f), ImVec2(W, layout_.rail == "top" ? h - 0.5f : ry + 0.5f), u32(kLine));
  else if (fl) dl->AddRect(ImVec2(rx + 0.5f, ry + 0.5f), ImVec2(rx + kRailW - 0.5f, ry + h - 0.5f), u32(kLine), 6);
  else dl->AddLine(ImVec2(layout_.rail == "right" ? rx + 0.5f : kRailW - 0.5f, 0), ImVec2(layout_.rail == "right" ? rx + 0.5f : kRailW - 0.5f, h), u32(kLine));
  // logo
  // the grip (website part 40): click for the layout menu, drag to float the bar
  {
    const ImVec2 ga = horiz ? ImVec2(2, ry + 4) : ImVec2(rx + 14, ry + 2);
    const ImVec2 gs = horiz ? ImVec2(12, h - 8) : ImVec2(32, 18);
    ImGui::SetCursorScreenPos(ga);
    ImGui::InvisibleButton("##grip", gs);
    const bool gh = ImGui::IsItemHovered() || ImGui::IsItemActive();
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 6)) {
      rail_drag_ = true;
      if (fl) {  // a floating bar follows the grip
        layout_.rail_f.x += ImGui::GetIO().MouseDelta.x;
        layout_.rail_f.y += ImGui::GetIO().MouseDelta.y;
      }
    }
    if (ImGui::IsItemDeactivated()) {
      if (rail_drag_) {
        const ImVec2 m = ImGui::GetIO().MousePos;
        // dropped near an edge docks there; anywhere else floats the bar
        const char* edge = m.x < 40 ? "left" : m.x > W - 40 ? "right" : m.y < 30 ? "top" : m.y > H - 30 ? "bottom" : "float";
        if (std::string(edge) == "float" && !fl) {
          layout_.rail_f = WinRect{true, m.x - kRailW / 2, std::max(0.0f, m.y - 20), kRailW, std::min(H - 40, 760.0f)};
        }
        layout_command("DOCK", std::string("rail ") + edge);
      } else dock_menu_ = !dock_menu_;
      rail_drag_ = false;
    }
    if (gh) ImGui::SetTooltip("Drag to move the bar \xc2\xb7 dock to an edge or float it \xc2\xb7 DOCK");
    const ImU32 gc = gh || dock_menu_ ? u32(kInk) : u32(kMuted);
    for (int i = 0; i < 2; ++i)
      for (int j = 0; j < 3; ++j) {
        const ImVec2 c = horiz ? ImVec2(ga.x + 3 + 5.0f * float(i), ga.y + gs.y / 2 - 5 + 5.0f * float(j))
                               : ImVec2(ga.x + gs.x / 2 - 2.5f + 5.0f * float(i), ga.y + 4 + 5.0f * float(j));
        dl->AddCircleFilled(c, 1.1f, gc);
      }
  }
  const float lx = horiz ? 18 : rx + 12, ly = horiz ? ry + 8 : ry + 28, lsz = horiz ? 36 : 36;
  dl->AddRect(ImVec2(lx, ly), ImVec2(lx + lsz, ly + lsz), u32(kAccent), 7, 0, 1.5f);
  const ImVec2 ls = font_head_->CalcTextSizeA(13, FLT_MAX, 0, "SA");
  dl->AddText(font_head_, 13, ImVec2(lx + lsz / 2 - ls.x / 2, ly + lsz / 2 - ls.y / 2), u32(kAccent), "SA");

  struct Item {
    icons::Id icon;
    const char* label;
    std::function<bool()> active;
    std::function<void()> act;
    const char* tip;
  };
  auto topic = [&](icons::Id i, const char* label, const char* id, const char* tip) {
    return Item{i, label, [this, id] { return lstate_.topic == id; }, [this, id] { set_topic(id); }, tip};
  };
  auto panel = [&](icons::Id i, const char* label, Panel p, const char* tip) {
    return Item{i, label, [this, p] { return panel_ == p; }, [this, p] { open_panel(p); }, tip};
  };
  std::vector<Item> top = {
      topic(icons::Id::Globe, "OVERVIEW", "start", "Overview: municipal borders, towns and roads (1)"),
      topic(icons::Id::Bolt, "GRID", "grid", "Power grid (2)"),
      topic(icons::Id::Bars, "VOTE", "vote", "Elections (3)"),
      topic(icons::Id::Drop, "WATER", "water", "Water (4)"),
      topic(icons::Id::House, "PLOTS", "prop", "Property (5)"),
  };
  std::vector<Item> mid = {
      panel(icons::Id::Layers, "DATA", Panel::Data, "Data: every layer we hold, by topic (F2 \xc2\xb7 DATA)"),
      panel(icons::Id::Filter, "FILTER", Panel::Filter, "Filters (F)"),
      Item{icons::Id::Find, "FIND", [this] { return panel_ == Panel::Find; },
           [this] {
             find_tab_ = 0;
             open_panel(Panel::Find);
           },
           "Find places where\xe2\x80\xa6 (N) \xc2\xb7 Rank what is in view (Shift N)"},
      Item{icons::Id::List, "LIST", [this] { return panel_ == Panel::Find && find_tab_ == 1 && rank_key_ == "wflt"; }, [this] { run_command("LIST"); },
           "Results as a list"},
      panel(icons::Id::Map, "AREAS", Panel::Areas, "Areas: province, municipality, suburb (Shift A)"),
      panel(icons::Id::Plane, "LIVE", Panel::Live, "Live planes and ships (V)"),
      panel(icons::Id::Star, "WATCH", Panel::Watch, "Watchlist (Shift W, F10)"),
      panel(icons::Id::Bookmark, "VIEWS", Panel::Views, "Saved views and presets (B saves)"),
      // website part 59: Reach and Measure are one tool; the button lights for either and reopens the last tab
      Item{icons::Id::Ruler, "MEASURE", [this] { return panel_ == Panel::Measure || rx_on_; },
           [this] {
             if (rx_on_) rx_toggle(false);
             else if (panel_ == Panel::Measure) open_panel(Panel::Measure);
             else if (ms_last_reach_) rx_toggle(true);
             else open_panel(Panel::Measure);
           },
           "Measure: distance, area, route or travel time (M \xc2\xb7 G)"},
      panel(icons::Id::Chart, "ANALYSE", Panel::Analyse, "Grid analysis and map tools"),
  };
  std::vector<Item> bottom = {
      panel(icons::Id::Keyboard, "KEYS", Panel::Keys, "Keyboard shortcuts (?)"),
      Item{icons::Id::Moon, "THEME", [] { return false; }, [this] { toast("Light and terminal themes come with the base map (milestone E)"); },
           "Theme"},
  };
  const float n = float(top.size() + mid.size() + bottom.size());
  // vertical: items stack down the rail; horizontal (top or bottom): they run along the bar
  const float ih = horiz ? std::clamp((W - 60 - 24) / n, 40.0f, 58.0f) : std::clamp((h - 82 - 24) / n, fl ? 30.0f : 34.0f, 48.0f);
  auto draw_items = [&](std::vector<Item>& items, float y) {
    for (auto& it : items) {
      const ImVec2 a = horiz ? ImVec2(y, ry + 3) : ImVec2(rx + 4, y);
      const ImVec2 sz = horiz ? ImVec2(ih - 2, h - 6) : ImVec2(52, ih - 2);
      ImGui::SetCursorScreenPos(a);
      ImGui::PushID(it.label);
      const bool click = ImGui::InvisibleButton("##r", sz);
      const bool hov = ImGui::IsItemHovered();
      const bool act = it.active();
      ImGui::PopID();
      const ImVec2 b(a.x + sz.x, a.y + sz.y);
      if (act || hov) dl->AddRectFilled(a, b, u32(kHover), 6);
      if (act) {
        if (horiz) dl->AddRectFilled(ImVec2(a.x + 6, layout_.rail == "top" ? ry + h - 2.5f : ry), ImVec2(b.x - 6, layout_.rail == "top" ? ry + h : ry + 2.5f), u32(kAccent));
        else if (layout_.rail == "right") dl->AddRectFilled(ImVec2(W - 2.5f, y + 6), ImVec2(W, y + ih - 8), u32(kAccent));
        else dl->AddRectFilled(ImVec2(rx, y + 6), ImVec2(rx + 2.5f, y + ih - 8), u32(kAccent));
      }
      const ImU32 c = act ? u32(kAccent) : hov ? u32(kInk) : u32(kMuted);
      const float cx = a.x + sz.x / 2, isz = horiz ? 17.0f : ih * 0.42f;
      icons::draw(dl, it.icon, ImVec2(cx, a.y + sz.y * 0.38f), isz, c, 1.5f);
      const ImVec2 ts = font_mono_->CalcTextSizeA(9, FLT_MAX, 0, it.label);
      dl->AddText(font_mono_, 9, ImVec2(cx - ts.x / 2, a.y + sz.y * 0.66f), c, it.label);
      if (hov) ImGui::SetTooltip("%s", it.tip);
      if (click) it.act();
      y += ih;
    }
    return y;
  };
  if (horiz) {
    float x = draw_items(top, 66);
    dl->AddLine(ImVec2(x + 3, ry + 12), ImVec2(x + 3, ry + h - 12), u32(kLine));
    x = draw_items(mid, x + 6);
    draw_items(bottom, std::max(x + 4, W - ih * float(bottom.size()) - 6));
  } else {
    float y = draw_items(top, ry + 76);
    dl->AddLine(ImVec2(rx + 14, y + 4), ImVec2(rx + 46, y + 4), u32(kLine));
    y = draw_items(mid, y + 8);
    draw_items(bottom, std::max(y + 4, ry + h - ih * float(bottom.size()) - 6));
  }
  block_window();
  ImGui::End();
  ImGui::PopStyleColor();
  ImGui::PopStyleVar();
}

// ------------------------------------------------------------------ sidebar

void App::ui_side() {
  // where the panel sits: left or right of the map (beside the rail), or floating (DOCK panel ...)
  const float H = float(cam_.h) - kStatusH, W = float(cam_.w);
  const bool right = layout_.side == "right", floating = layout_.side == "float";
  const float top = free_top(), h = floating ? 0.0f : H - top - (layout_.rail == "bottom" ? rail_h() : 0.0f);
  const float rail_l = layout_.rail == "left" ? kRailW : 0.0f, rail_r = layout_.rail == "right" ? kRailW : 0.0f;
  if (!side_open_) {
    const float tx = right ? W - rail_r - 16 : rail_l;
    ImGui::SetNextWindowPos(ImVec2(tx, top + (H - top) / 2 - 22));
    ImGui::SetNextWindowSize(ImVec2(16, 44));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("##sidetab", nullptr, kFixed);
    if (ImGui::InvisibleButton("##open", ImVec2(16, 44))) side_open_ = true;
    icons::draw(ImGui::GetWindowDrawList(), right ? icons::Id::ChevronLeft : icons::Id::ChevronRight, ImVec2(tx + 8, top + (H - top) / 2), 14,
                ImGui::IsItemHovered() ? u32(kInk) : u32(kMuted));
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Show the panel ( [ )");
    block_window();
    ImGui::End();
    ImGui::PopStyleVar();
    return;
  }
  float x, y, w, sh;
  if (floating) {
    bool close = false;
    auto& r = layout_.side_f;
    if (r.w <= 0) r = WinRect{true, free_left() + 40, top + 40, side_w(), H - top - 100};
    r.on = true;
    float_frame("##side", "PANEL", r, nullptr, &close);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    x = p.x;
    y = p.y;
    w = r.w;
    sh = r.h - 26;
    if (close) side_open_ = false;
  } else {
    w = side_w();
    x = right ? W - rail_r - w : rail_l;
    y = top;
    sh = h;
    ImGui::SetNextWindowPos(ImVec2(x, y));
    ImGui::SetNextWindowSize(ImVec2(w, sh));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, col(kPanel, 0.97f));
    const bool ring = focus_win_ == "##side" && glfwGetTime() < focus_until_;
    ImGui::Begin("##side", nullptr, kFixed | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    if (ring) ImGui::GetWindowDrawList()->AddRect(ImVec2(x + 1, y + 1), ImVec2(x + w - 1, y + sh - 1), u32(kAccent), 0, 0, 2);
    block_window();
  }
  auto* dl = ImGui::GetWindowDrawList();
  if (!floating) {
    const float ex = right ? x + 0.5f : x + w - 0.5f;
    dl->AddLine(ImVec2(ex, y), ImVec2(ex, y + sh), u32(kLine));
  }
  const bool with_search = !layout_.search.on, with_dock = !layout_.layers.on;
  // the website's Search · Topics sheet heads the panel while nothing else is open (parts 1, 41)
  const bool home_sheet = with_search && panel_ == Panel::None && cards_.back().kind == Card::Home && kept_.empty() && !query_[0];
  const float grip_h = floating ? 0.0f : 16.0f, head_h = home_sheet ? 22.0f : 0.0f;
  const float search_h = with_search ? grip_h + head_h + (home_sheet ? 52.0f : 79.0f) : 0.0f;
  // the On the map dock folds to its header while a panel needs the height (short windows), or
  // whenever the user folds it
  // (the website folds it while any card or panel is open: part 9; click the header to unfold)
  const std::string card_key = cards_.back().kind == Card::Home ? std::string() : std::to_string(int(cards_.back().kind)) + cards_.back().id;
  if (panel_ != dock_panel_ || card_key != dock_card_) {
    dock_panel_ = panel_;
    dock_card_ = card_key;
    dock_force_open_ = false;
  }
  const bool auto_fold = (panel_ != Panel::None && panel_ != Panel::Filter) || (panel_ == Panel::None && !card_key.empty());
  dock_folded_now_ = dock_fold_ || (auto_fold && !dock_force_open_);
  // open: tall enough for the rows on the map (header, tabs and base row are 132 px), at most 42% of the window
  const float dock_max = std::clamp(sh * (sh < 860 ? 0.36f : 0.42f), 230.0f, 330.0f);
  float dock_h = !with_dock ? 0.0f
                 : dock_folded_now_ ? 40.0f
                                    : std::clamp(132.0f + dock_rows_used_ + 8.0f, std::min(190.0f, dock_max), dock_max);
  // website fb102: the split between the panel and the On the map list drags (double-click resets); the size is kept
  if (with_dock && !dock_folded_now_ && split_h_ > 0) dock_h = std::clamp(split_h_, 100.0f, std::max(100.0f, sh - search_h - 120.0f));
  if (!floating) {
    // "⋮⋮ PANEL": drag the panel off to float it, or to the other side (website part 41)
    ImGui::SetCursorScreenPos(ImVec2(x + w / 2 - 40, y));
    ImGui::InvisibleButton("##pgrip", ImVec2(80, grip_h));
    const bool gh = ImGui::IsItemHovered() || ImGui::IsItemActive();
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 6)) panel_drag_ = true;
    if (ImGui::IsItemDeactivated() && panel_drag_) {
      panel_drag_ = false;
      const ImVec2 m = ImGui::GetIO().MousePos;
      if (m.x > float(cam_.w) - 120) layout_command("DOCK", "panel right");
      else if (m.x < 120) layout_command("DOCK", "panel left");
      else {
        layout_.side_f = WinRect{true, m.x - side_w() / 2, std::max(0.0f, m.y - 10), side_w(), H - top - 100};
        layout_command("DOCK", "panel float");
      }
    }
    if (gh) ImGui::SetTooltip("Drag to float the panel or move it to the other side \xc2\xb7 DOCK panel");
    const ImU32 gc = gh ? u32(kInk) : u32(kMuted);
    const float gx = x + w / 2 - 22;
    for (int i = 0; i < 2; ++i)
      for (int j = 0; j < 3; ++j) dl->AddCircleFilled(ImVec2(gx + 4.0f * float(i), y + 4 + 3.6f * float(j)), 0.9f, gc);
    dl->AddText(font_mono_, 9, ImVec2(gx + 12, y + 2), gc, "PANEL");
  }
  if (home_sheet) {
    const float hy = y + grip_h;
    dl->AddText(font_head_, 16, ImVec2(x + 14, hy + 1), u32(kInk), "Grid of SA");
    ImGui::SetCursorScreenPos(ImVec2(x + w - 30, hy + 2));
    if (ImGui::InvisibleButton("##fsearchbtn", ImVec2(20, 20))) layout_command("FLOAT", "search");
    const bool hv = ImGui::IsItemHovered();
    if (hv) ImGui::SetTooltip("Float Search \xc2\xb7 Topics as its own window");
    icons::draw(dl, icons::Id::Windows, ImVec2(x + w - 20, hy + 12), 12, hv ? u32(kInk) : u32(kMuted), 1.3f);
  }
  if (with_search) {
    ui_search(x, y + grip_h + head_h - (home_sheet ? 8.0f : 0.0f), w, !home_sheet);
    dl->AddLine(ImVec2(x, y + search_h), ImVec2(x + w, y + search_h), u32(kLine));
  }
  ui_main(x, y + search_h + (with_search ? 1 : 0), w, sh - search_h - dock_h - 1);
  if (with_dock) {
    dl->AddLine(ImVec2(x, y + sh - dock_h), ImVec2(x + w, y + sh - dock_h), u32(kLine));
    ui_dock(x, y + sh - dock_h, w, dock_h);
    if (!dock_folded_now_) {
      const float hy = y + sh - dock_h - 4;
      ImGui::SetCursorScreenPos(ImVec2(x, hy));
      ImGui::InvisibleButton("##split", ImVec2(w, 9));
      const bool hv = ImGui::IsItemHovered() || ImGui::IsItemActive();
      if (hv) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
      if (ImGui::IsItemHovered() && !ImGui::IsItemActive()) ImGui::SetTooltip("Drag to resize \xc2\xb7 double-click to reset");
      if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1)) {
        split_h_ = std::clamp(dock_h - ImGui::GetIO().MouseDelta.y, 100.0f, std::max(100.0f, sh - search_h - 120.0f));
      }
      if (ImGui::IsItemDeactivated() && settings_) {
        settings_->data()["fbSplit"] = split_h_;
        if (opt_.screenshot.empty()) settings_->save();
      }
      if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
        split_h_ = 0;
        if (settings_) settings_->data()["fbSplit"] = 0;
      }
      dl->AddRectFilled(ImVec2(x + w / 2 - 18, hy + 3), ImVec2(x + w / 2 + 18, hy + 6), hv ? u32(kAccent) : u32(kLine), 2);
    }
  }
  ImGui::End();
  if (floating) return;
  ImGui::PopStyleColor();
  ImGui::PopStyleVar();

  // the tab that hides the panel, on its edge
  const float tx = right ? x - 14 : x + w;
  ImGui::SetNextWindowPos(ImVec2(tx, y + sh / 2 - 22));
  ImGui::SetNextWindowSize(ImVec2(14, 44));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleColor(ImGuiCol_WindowBg, col(kPanel));
  ImGui::Begin("##sidetab", nullptr, kFixed);
  if (ImGui::InvisibleButton("##close", ImVec2(14, 44))) side_open_ = false;
  icons::draw(ImGui::GetWindowDrawList(), right ? icons::Id::ChevronRight : icons::Id::ChevronLeft, ImVec2(tx + 7, y + sh / 2), 12,
              ImGui::IsItemHovered() ? u32(kInk) : u32(kMuted));
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("Hide the panel ( [ )");
  block_window();
  ImGui::End();
  ImGui::PopStyleColor();
  ImGui::PopStyleVar();
}

void App::ui_search(float x, float y, float w, bool asof_line) {
  auto* dl = ImGui::GetWindowDrawList();
  const float bx = x + 14, by = y + 12, bw = w - 28, bh = 34;
  ImGui::SetCursorScreenPos(ImVec2(bx, by));
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(32, 9));
  ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4);
  ImGui::PushStyleColor(ImGuiCol_FrameBg, col(kGround));
  ImGui::SetNextItemWidth(bw);
  if (focus_search_) {
    ImGui::SetKeyboardFocusHere();
    focus_search_ = false;
  }
  const bool enter = ImGui::InputTextWithHint("##q", "Search places or enter a command", query_, sizeof query_,
                                              ImGuiInputTextFlags_EnterReturnsTrue);
  search_active_ = ImGui::IsItemActive();
  const bool focused = ImGui::IsItemFocused();
  ImGui::PopStyleColor();
  ImGui::PopStyleVar(2);
  icons::draw(dl, icons::Id::Search, ImVec2(bx + 16, by + bh / 2), 15, u32(kMuted));
  // the "/" key hint
  const ImVec2 k0(bx + bw - 24, by + 9), k1(bx + bw - 9, by + bh - 9);
  if (!focused && !query_[0]) {
    dl->AddRect(k0, k1, u32(kLine), 3);
    dl->AddText(font_mono_, 10, ImVec2(k0.x + 4, k0.y + 1), u32(kMuted), "/");
  }
  if (asof_line && version_.contains("packs") && version_["packs"].is_object()) {
    const auto count = version_["packs"].size();
    const std::string packs = std::to_string(count) + (count == 1 ? " installed data pack" : " installed data packs");
    dl->AddText(font_mono_, 12, ImVec2(bx, by + bh + 9), u32(kMuted), packs.c_str());
  }

  if (enter && query_[0]) {
    const std::string line = query_;
    const auto p = commands::parse(line);
    if (p.kind != commands::Parsed::Search) {
      run_command(line);
      if (pending_fn_.empty()) {
        query_[0] = 0;
        hits_.clear();
      }
      ImGui::SetWindowFocus(nullptr);
    } else if (!hits_.empty()) {
      const auto h = hits_[size_t(std::clamp(hit_sel_, 0, int(hits_.size()) - 1))];
      run_command(h.label + " GO");
      query_[0] = 0;
      hits_.clear();
      ImGui::SetWindowFocus(nullptr);
    } else if (const auto t = tasks_for(line); !t.empty()) {
      query_[0] = 0;
      run_task(t[0]);
      ImGui::SetWindowFocus(nullptr);
    } else {
      toast("Nothing found for " + line);
    }
  }
  if (focused && !hits_.empty()) {
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) hit_sel_ = std::min(hit_sel_ + 1, int(hits_.size()) - 1);
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) hit_sel_ = std::max(hit_sel_ - 1, 0);
  }
  if (focused && ImGui::IsKeyPressed(ImGuiKey_Escape)) {
    query_[0] = 0;
    hits_.clear();
    ImGui::SetWindowFocus(nullptr);
  }
}

// Search hits, the tasks that fit the words and command suggestions while typing. False when there
// is nothing to show (the panel then shows its card or panel).
bool App::ui_results() {
  const std::string q = query_;
  const auto parsed = commands::parse(q);
  // an all-capitals first word that starts a command code shows the command list
  const std::string first = q.substr(0, q.find(' '));
  const bool caps = !first.empty() && std::all_of(first.begin(), first.end(), [](unsigned char ch) { return std::isupper(ch); });
  const bool cmd_list = parsed.kind == commands::Parsed::Command || (!q.empty() && q[0] == ':') ||
                        (caps && q.find(' ') == std::string::npos && !commands::suggest(q, 1).empty());
  if (!q.empty() && cmd_list) {
    // command suggestions while a command is being typed
    ImGui::PushFont(font_mono_);
    ImGui::TextColored(col(kMuted), "COMMANDS");
    ImGui::PopFont();
    for (const auto* s : commands::suggest(q, 12)) {
      ImGui::PushID(s->code);
      const ImVec2 p = ImGui::GetCursorScreenPos();
      if (ImGui::Selectable("##c", false, 0, ImVec2(0, 26))) {
        std::snprintf(query_, sizeof query_, "%s ", s->code);
        focus_search_ = true;
      }
      auto* dl = ImGui::GetWindowDrawList();
      dl->AddText(font_mono_, 11.5f, ImVec2(p.x + 2, p.y + 6), s->ready ? u32(kInk) : u32(kFaint), s->code);
      dl->AddText(font_small_, 12, ImVec2(p.x + 56, p.y + 5), s->ready ? u32(kMuted) : u32(kFaint), s->about);
      ImGui::PopID();
    }
    ImGui::Spacing();
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(col(kFaint), "A name, then a function also works: \"apollo DES\", \"tshwane NEAR\".");
    ImGui::PopTextWrapPos();
  } else if (query_[0] && (!hits_.empty() || !tasks_for(q).empty())) {
    // what you may want to do: the ranking, preset or tool that fits the words
    const auto tasks = tasks_for(q);
    if (!tasks.empty()) {
      ImGui::PushFont(font_mono_);
      ImGui::TextColored(col(kMuted), "DO THIS");
      ImGui::PopFont();
      for (size_t i = 0; i < tasks.size(); ++i) {
        ImGui::PushID(int(i) + 500);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        if (ImGui::Selectable("##t", false, 0, ImVec2(0, 26))) {
          const Task tk = tasks[i];
          query_[0] = 0;
          hits_.clear();
          run_task(tk);
          ImGui::PopID();
          break;
        }
        auto* dl = ImGui::GetWindowDrawList();
        // website: a play mark, the label, and "in <place>" when the words name one
        dl->AddTriangleFilled(ImVec2(p.x + 4, p.y + 7), ImVec2(p.x + 4, p.y + 19), ImVec2(p.x + 13, p.y + 13), u32(kAccent));
        dl->AddText(ImVec2(p.x + 22, p.y + 4), u32(kInk), tasks[i].label.c_str());
        if (!tasks[i].why.empty()) {
          const float lw = ImGui::CalcTextSize(tasks[i].label.c_str()).x;
          dl->AddText(ImVec2(p.x + 28 + lw, p.y + 4), u32(kMuted), ("in " + tasks[i].why).c_str());
        }
        if (i == 0 && hits_.empty()) {
          const float ew = font_mono_->CalcTextSizeA(10, FLT_MAX, 0, "Enter").x;
          dl->AddText(font_mono_, 10, ImVec2(p.x + ImGui::GetContentRegionAvail().x - ew - 4, p.y + 7), u32(kFaint), "Enter");
        }
        ImGui::PopID();
      }
      ImGui::Spacing();
    }
    if (!hits_.empty()) {
      ImGui::PushFont(font_mono_);
      ImGui::TextColored(col(kMuted), "PLACES");
      ImGui::PopFont();
    }
    for (size_t i = 0; i < hits_.size(); ++i) {
      const auto& hit = hits_[i];
      ImGui::PushID(int(i));
      const ImVec2 p = ImGui::GetCursorScreenPos();
      if (ImGui::Selectable("##h", int(i) == hit_sel_, 0, ImVec2(0, 38))) {
        run_command(hit.label + " GO");
        query_[0] = 0;
        hits_.clear();
        ImGui::PopID();
        break;
      }
      auto* dl = ImGui::GetWindowDrawList();
      const char* tc = hit.kind == "SUB" || hit.kind == "PLANT" ? "#ffb020" : hit.kind == "PROV" ? "#9fb3c8" : "#2e9e4f";
      const ImVec2 ts = font_mono_->CalcTextSizeA(10, FLT_MAX, 0, hit.kind.c_str());
      dl->AddRectFilled(ImVec2(p.x, p.y + 4), ImVec2(p.x + ts.x + 10, p.y + 18), u32(tc), 3);
      dl->AddText(font_mono_, 10, ImVec2(p.x + 5, p.y + 5), u32("#0b0f13"), hit.kind.c_str());
      dl->AddText(ImVec2(p.x + ts.x + 18, p.y + 2), u32(kInk), hit.label.c_str());
      dl->AddText(font_small_, 12, ImVec2(p.x + ts.x + 18, p.y + 20), u32(kMuted), hit.detail.c_str());
      ImGui::PopID();
    }
  } else {
    return false;
  }
  return true;
}

void App::ui_main(float x, float y, float w, float h) {
  ImGui::SetCursorScreenPos(ImVec2(x, y));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 12));
  ImGui::BeginChild("##main", ImVec2(w - 1, h), ImGuiChildFlags_AlwaysUseWindowPadding);
  if (!layout_.search.on && ui_results()) {
  } else if (panel_ != Panel::None) {
    switch (panel_) {
      case Panel::Find: ui_panel_find(); break;
      case Panel::List: ui_panel_list(false); break;
      case Panel::Areas: ui_panel_areas(); break;
      case Panel::Views: ui_panel_views(); break;
      case Panel::Watch: ui_panel_watch(); break;
      case Panel::Keys: ui_panel_keys(); break;
      case Panel::History: ui_panel_history(); break;
      case Panel::Data: ui_panel_data(); break;
      case Panel::Measure: {
        if (close_button()) {
          measuring_ = false;
          panel_ = Panel::None;
          break;
        }
        card_head("MEAS", kAccent, "M", "Measure", "", "");
        using measure::Mode;
        ImGui::PushFont(font_mono_);
        const float mw = (ImGui::GetContentRegionAvail().x - 16) / 5;
        ms_last_reach_ = false;
        if (ms_tabs(mw)) {
          ImGui::PopFont();
          break;
        }
        if (measure_mode_ == Mode::Route) {  // route by (website data-rm)
          const char* rm[] = {"Drive", "Walk", "Cycle"};
          for (int i = 0; i < 3; ++i) {
            if (i) ImGui::SameLine(0, 4);
            if (chip(rm[i], ms_rmode_ == i, ImVec2(std::max(mw, 64.0f), 24))) ms_rmode_ = i;
          }
        }
        ImGui::PopFont();
        ImGui::Spacing();
        const auto ll = measure_ll();
        ImGui::PushFont(font_title_);
        if (measure_mode_ == Mode::Route && ll.size() >= 2)
          ImGui::TextUnformatted(ms_route_.pending ? "Finding the route\xe2\x80\xa6" : measure::fmt_dist(ms_route_.ok ? ms_route_.len : measure::length(ll)).c_str());
        if (measure_mode_ == Mode::Path && ll.size() >= 2) ImGui::TextUnformatted(measure::fmt_dist(measure::length(ll)).c_str());
        if (measure_mode_ == Mode::Area && ll.size() >= 3) ImGui::TextUnformatted(measure::fmt_area(measure::area_m2(ll)).c_str());
        if (measure_mode_ == Mode::Circle && ll.size() == 2)
          ImGui::TextUnformatted((measure::fmt_dist(measure::metres(ll[0], ll[1])) + " radius").c_str());
        ImGui::PopFont();
        if (measure_mode_ == Mode::Route && ms_route_.ok && !ms_route_.pending) {
          ImGui::PushTextWrapPos(0);
          const char* by = ms_rmode_ == 0 ? "drivable road" : "route";
          if (ms_route_.straight)
            ImGui::TextColored(col(kMuted), "%s", ms_route_.straight == ms_route_.legs
                ? (std::string("No ") + by + " found between these points (or none within 800 m), so this is a straight line.").c_str()
                : (std::to_string(ms_route_.straight) + " of " + std::to_string(ms_route_.legs) + " legs have no " + (ms_rmode_ == 0 ? "road" : "path") +
                   " nearby and are straight lines.").c_str());
          if (ms_route_.time > 0)
            ImGui::TextColored(col(kMuted), "About %s %s \xc2\xb7 straight line %s", measure::fmt_time(ms_route_.time).c_str(),
                               ms_rmode_ == 0 ? "driving at midday" : ms_rmode_ == 1 ? "on foot" : "by bike", measure::fmt_dist(measure::length(ll)).c_str());
          ImGui::PopTextWrapPos();
        }
        if (measure_mode_ == Mode::Path)
          for (size_t i = 1; i < ll.size(); ++i) {
            char b[16];
            std::snprintf(b, sizeof b, "%d\xc2\xb0", int(std::lround(measure::bearing(ll[i - 1], ll[i]))));
            kv_row((std::to_string(i) + ". " + measure::fmt_dist(measure::metres(ll[i - 1], ll[i]))).c_str(), b);
          }
        if (measure_mode_ == Mode::Area && ll.size() >= 3) {
          auto ring = ll;
          ring.push_back(ll[0]);
          ImGui::TextColored(col(kMuted), "Perimeter %s%s", measure::fmt_dist(measure::length(ring)).c_str(),
                             measure_done_ ? "" : " \xc2\xb7 click the first point to close");
        }
        if (measure_mode_ == Mode::Circle && ll.size() == 2) {
          const double r = measure::metres(ll[0], ll[1]);
          ImGui::TextColored(col(kMuted), "Area %s \xc2\xb7 circumference %s", measure::fmt_area(3.14159265358979 * r * r).c_str(),
                             measure::fmt_dist(2 * 3.14159265358979 * r).c_str());
        }
        if (measure_mode_ == Mode::Path || measure_mode_ == Mode::Route) {
          ImGui::Spacing();
          ui_ms_profile(ImGui::GetContentRegionAvail().x);
        }
        ImGui::Spacing();
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(col(kFaint), "%s", measure_done_ ? "Click the map to start again." : measure::hint(measure_mode_, ll.size()).c_str());
        ImGui::TextColored(col(kFaint), "Backspace removes the last point, Esc ends.");
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        ImGui::PushFont(font_mono_);
        if (!ll.empty() && chip("Clear", false, ImVec2(70, 26))) measure_reset();
        if (!measure_done_ && ll.size() >= 2 && measure_mode_ != Mode::Circle) {
          ImGui::SameLine(0, 4);
          if (chip("Finish", false, ImVec2(70, 26))) measure_done_ = true;
        }
        if (measure_done_) {
          ImGui::SameLine(0, 4);
          if (chip("Copy", false, ImVec2(70, 26))) {
            glfwSetClipboardString(win_, ms_summary().c_str());
            toast("Copied " + ms_summary());
          }
          ImGui::SameLine(0, 4);
          if (chip("Copy GeoJSON", false, ImVec2(120, 26))) {
            glfwSetClipboardString(win_, measure::geojson(measure_mode_ == Mode::Route ? Mode::Path : measure_mode_, ms_path()).c_str());
            toast("GeoJSON copied");
          }
        }
        ImGui::PopFont();
        break;
      }
      case Panel::Filter: ui_panel_filter(); break;
      case Panel::Layers: ui_panel_later("Layers", "Layer settings.", "C"); break;
      case Panel::Live: ui_panel_live(); break;
      case Panel::Reach: ui_panel_later("Reach", "How far you get by car, transit, walking or cycling.", "F"); break;
      case Panel::Analyse: ui_panel_analyse(); break;
      case Panel::None: break;
    }
  } else {
    // the fact steps aside while a card is open (website part 45)
    if (!kept_.empty()) ui_kept();
    Card& c = cards_.back();
    cap_cur_ = nlohmann::json::object();
    cap_on_ = true;
    switch (c.kind) {
      case Card::Home: ui_home(); break;
      case Card::Area: ui_area(c.id); break;
      case Card::Facility: ui_facility(c); break;
      case Card::Spot: ui_spot(c); break;
      case Card::Near: ui_near(c); break;
    }
    cap_on_ = false;
    cap_last_ = std::move(cap_cur_);
  }
  ImGui::EndChild();
  ImGui::PopStyleVar();
}

void App::ui_dock(float x, float y, float w, float h) {
  auto* dl = ImGui::GetWindowDrawList();
  const float pad = 8;
  // the header folds and unfolds the dock
  ImGui::SetCursorScreenPos(ImVec2(x + 4, y + 4));
  if (ImGui::InvisibleButton("##dockfold", ImVec2(150, 28))) {
    if (dock_folded_now_) {
      dock_fold_ = false;
      dock_force_open_ = true;
    } else {
      dock_fold_ = true;
    }
  }
  if (ImGui::IsItemHovered()) ImGui::SetTooltip(dock_folded_now_ ? "Show the layers on the map" : "Fold the layer list");
  {
    const float cx = x + 16, cy = y + 17;
    if (dock_folded_now_)
      dl->AddTriangleFilled(ImVec2(cx - 3, cy - 4), ImVec2(cx - 3, cy + 4), ImVec2(cx + 3, cy), u32(kMuted));
    else
      dl->AddTriangleFilled(ImVec2(cx - 4, cy - 2.5f), ImVec2(cx + 4, cy - 2.5f), ImVec2(cx, cy + 3.5f), u32(kMuted));
  }
  ImGui::SetCursorScreenPos(ImVec2(x + 26, y + 10));
  ImGui::PushFont(font_mono_);
  if (dock_folded_now_) ImGui::TextColored(col(kMuted), "ON THE MAP \xc2\xb7 %d", int(lstate_.on.size()));
  else ImGui::TextColored(col(kMuted), "ON THE MAP");
  ImGui::PopFont();
  // Clear all, + Add
  ImGui::SetCursorScreenPos(ImVec2(x + w - 192, y + 6));
  ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 12);
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10, 3));
  ImGui::PushFont(font_mono_);
  if (chip("Clear all", false, ImVec2(80, 22))) {
    lstate_.clear();
    apply_layers();
  }
  ImGui::PopFont();
  ImGui::SameLine(0, 10);
  ImGui::PushStyleColor(ImGuiCol_Text, col(kAccent));
  if (chip("+ Add", true, ImVec2(60, 22))) open_panel(Panel::Data);
  ImGui::PopStyleColor();
  ImGui::PopStyleVar(2);
  // ⧉: On the map floats as its own window (website part 49); not inside that window itself
  if (!layout_.layers.on) {
    ImGui::SetCursorScreenPos(ImVec2(x + w - 30, y + 7));
    if (ImGui::InvisibleButton("##flayersbtn", ImVec2(20, 20))) layout_command("FLOAT", "layers");
    const bool hv = ImGui::IsItemHovered();
    if (hv) ImGui::SetTooltip("Float On the map as its own window");
    icons::draw(dl, icons::Id::Windows, ImVec2(x + w - 20, y + 17), 12, hv ? u32(kInk) : u32(kMuted), 1.3f);
  }
  if (dock_folded_now_) return;

  // group tabs, five to a row
  const float tw = (w - 2 * pad - 4 * 4) / 5, th = 24;
  std::vector<std::pair<std::string, std::string>> tabs = {{"on", "On map"}};
  for (const auto& g : layers::groups()) tabs.push_back({g.id, g.name});
  ImGui::PushFont(font_mono_);
  for (size_t i = 0; i < tabs.size(); ++i) {
    const float tx = x + pad + float(i % 5) * (tw + 4), ty = y + 36 + float(i / 5) * (th + 4);
    ImGui::SetCursorScreenPos(ImVec2(tx, ty));
    const int n = tabs[i].first == "on" ? int(lstate_.on.size()) : lstate_.count_in(tabs[i].first);
    std::string label = tabs[i].second;
    if (n) label += " " + std::to_string(n);
    label += "##t" + tabs[i].first;
    if (chip(label.c_str(), group_tab_ == tabs[i].first, ImVec2(tw, th))) group_tab_ = tabs[i].first;
  }
  ImGui::PopFont();

  // layer rows
  const float rows_y = y + 36 + 2 * (th + 4) + 4, base_h = 4;  // website part 53: base map switches live in the MAP strip only
  ImGui::SetCursorScreenPos(ImVec2(x + pad, rows_y));
  ImGui::BeginChild("##rows", ImVec2(w - 2 * pad, h - (rows_y - y) - base_h - 2));
  std::vector<const layers::Def*> rows;
  if (group_tab_ == "on") {
    for (const auto& id : lstate_.on)
      if (const auto* d = layers::find(id)) rows.push_back(d);
  } else {
    for (const auto& d : layers::catalogue())
      if (group_tab_ == d.group) rows.push_back(&d);
  }
  if (rows.empty()) {
    ImGui::Spacing();
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(col(kMuted), "Nothing on the map. Pick a topic on the left, or + Add to put any layer on.");
    ImGui::PopTextWrapPos();
  }
  const float rw = ImGui::GetContentRegionAvail().x;
  for (const auto* d : rows) {
    ImGui::PushID(d->id);
    const bool on = std::find(lstate_.on.begin(), lstate_.on.end(), d->id) != lstate_.on.end();
    const bool hidden = lstate_.hidden.count(d->id) != 0;
    const bool have = avail_.count(d->id) != 0;
    const bool focus = lstate_.focus == d->id;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float bw = 30, rh = 34;
    auto* cdl = ImGui::GetWindowDrawList();
    // the row itself: click makes it the colour layer (or adds it in a group tab)
    if (ImGui::InvisibleButton("##row", ImVec2(rw - 2 * (bw + 4), rh))) {
      if (!on) lstate_.add(d->id);
      else lstate_.focus = d->id;
      apply_layers();
    }
    const bool hov = ImGui::IsItemHovered();
    if (hov) ImGui::SetTooltip("%s%s", d->about, have ? "" : "\nNeeds its data pack (milestone B)");
    cdl->AddRect(p, ImVec2(p.x + rw - 2 * (bw + 4), p.y + rh), focus ? u32(kAccent) : u32(kLine), 3);
    if (hov) cdl->AddRectFilled(ImVec2(p.x + 1, p.y + 1), ImVec2(p.x + rw - 2 * (bw + 4) - 1, p.y + rh - 1), u32(kHover), 3);
    // swatch in a small tile, like the website's icon squares
    cdl->AddRectFilled(ImVec2(p.x + 8, p.y + 8), ImVec2(p.x + 26, p.y + 26), u32(kGround), 4);
    icons::swatch(cdl, d->swatch, ImVec2(p.x + 17, p.y + 17), 15, u32(d->colour, have ? 1.0f : 0.4f));
    const ImU32 tc = !have ? u32(kFaint) : hidden ? u32(kMuted) : u32(kInk);
    cdl->AddText(font_ui_, 13.5f, ImVec2(p.x + 36, p.y + (have ? 8.0f : 3.0f)), tc, d->name);
    if (!have) cdl->AddText(font_small_, 11, ImVec2(p.x + 36, p.y + 19), u32(kFaint), "needs its data pack");
    // eye and remove (or add) buttons
    ImGui::SameLine(0, 4);
    const ImVec2 e0 = ImGui::GetCursorScreenPos();
    if (on) {
      if (ImGui::InvisibleButton("##eye", ImVec2(bw, rh))) {
        lstate_.toggle_hidden(d->id);
        apply_layers();
      }
      if (ImGui::IsItemHovered()) ImGui::SetTooltip(hidden ? "Show" : "Hide for now");
      cdl->AddRect(e0, ImVec2(e0.x + bw, e0.y + rh), u32(kLine), 3);
      icons::draw(cdl, hidden ? icons::Id::EyeOff : icons::Id::Eye, ImVec2(e0.x + bw / 2, e0.y + rh / 2), 15, u32(kMuted), 1.3f);
      ImGui::SameLine(0, 4);
      const ImVec2 x0 = ImGui::GetCursorScreenPos();
      if (ImGui::InvisibleButton("##rm", ImVec2(bw, rh))) {
        lstate_.remove(d->id);
        apply_layers();
      }
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("Take off the map");
      cdl->AddRect(x0, ImVec2(x0.x + bw, x0.y + rh), u32(kLine), 3);
      icons::draw(cdl, icons::Id::Close, ImVec2(x0.x + bw / 2, x0.y + rh / 2), 14, u32(kMuted), 1.3f);
    } else {
      ImGui::Dummy(ImVec2(bw, rh));
      ImGui::SameLine(0, 4);
      const ImVec2 x0 = ImGui::GetCursorScreenPos();
      if (ImGui::InvisibleButton("##add", ImVec2(bw, rh))) {
        lstate_.add(d->id);
        apply_layers();
      }
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("Put on the map");
      cdl->AddRect(x0, ImVec2(x0.x + bw, x0.y + rh), u32(kLine), 3);
      icons::draw(cdl, icons::Id::Plus, ImVec2(x0.x + bw / 2, x0.y + rh / 2), 14, u32(kAccent), 1.3f);
    }
    // the colour layer shows its legend under the row
    // (the topic card above already shows the key, so the dock leaves it out then)
    const bool topic_key = panel_ == Panel::None && !cards_.empty() && cards_.back().kind == Card::Home && lstate_.topic != "start";
    if (focus && have && !hidden && !topic_key) {
      const auto ms = layers::map_style(lstate_);
      style::Legend lg;
      if (layers::is_choropleth(d->id)) lg = style::legend(ms.fill);
      else if (std::string(d->id) == "lines" || std::string(d->id) == "subs") lg = style::legend(style::Topic::Energy);
      if (!lg.items.empty()) {
        ImGui::Indent(8);
        float lx = 0;
        for (const auto& it : lg.items) {
          const float iw = font_small_->CalcTextSizeA(11.5f, FLT_MAX, 0, it.label.c_str()).x + 22;
          if (lx > 0 && lx + iw < rw - 8) ImGui::SameLine(0, 6);
          else lx = 0;
          lx += iw + 6;
          const ImVec2 q = ImGui::GetCursorScreenPos();
          cdl->AddRectFilled(ImVec2(q.x, q.y + 4), ImVec2(q.x + 10, q.y + 14), u32(it.colour), 2);
          cdl->AddText(font_small_, 11.5f, ImVec2(q.x + 14, q.y + 2), u32(kMuted), it.label.c_str());
          ImGui::Dummy(ImVec2(iw, 17));
        }
        if (!lg.note.empty()) {
          ImGui::PushFont(font_small_);
          ImGui::PushTextWrapPos(rw - 8);
          ImGui::TextColored(col(kFaint), "%s", lg.note.c_str());
          ImGui::PopTextWrapPos();
          ImGui::PopFont();
        }
        ImGui::Unindent(8);
      }
    }
    // the website's own filter chips and legend for its newer layers
    if (on && have && !hidden) ui_layer_extras(*d, rw);
    ImGui::PopID();
  }
  dock_rows_used_ = group_tab_ == "on" ? ImGui::GetCursorPosY() : 1e4f;  // the dock shrinks to what it lists
  ImGui::EndChild();

}

// ------------------------------------------------------------------ catalogue

// ------------------------------------------------------------------ map chrome

void App::ui_crumb() {
  // where the centre of the map is: South Africa > province > municipality
  const double cx = (free_left() + free_right()) / 2, cy = (cam_.h - kStatusH) / 2;
  double wx, wy;
  cam_.to_world(cx, cy, wx, wy);
  std::string prov;
  const std::string muni = cam_.zoom >= 6 ? muni_name_at(wx, wy, &prov) : std::string();
  std::vector<std::string> parts = {"South Africa"};
  if (!prov.empty()) parts.push_back(prov);
  if (!muni.empty()) parts.push_back(muni);
  std::string text;
  for (size_t i = 0; i < parts.size(); ++i) text += (i ? "  \xe2\x80\xba  " : "") + parts[i];
  const ImVec2 ts = font_mono_->CalcTextSizeA(12, FLT_MAX, 0, text.c_str());
  const float w = ts.x + 30, x = float(cx) - w / 2, y = free_top() + 12;
  ImGui::SetNextWindowPos(ImVec2(x, y));
  ImGui::SetNextWindowSize(ImVec2(w, 28));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0));
  ImGui::Begin("##crumb", nullptr, kFixed | ImGuiWindowFlags_NoInputs);
  auto* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + 28), u32(kPanel, 0.94f), 14);
  dl->AddRect(ImVec2(x, y), ImVec2(x + w, y + 28), u32(kLine), 14);
  float tx = x + 15;
  for (size_t i = 0; i < parts.size(); ++i) {
    if (i) {
      dl->AddText(font_mono_, 12, ImVec2(tx, y + 7), u32(kFaint), "  \xe2\x80\xba  ");
      tx += font_mono_->CalcTextSizeA(12, FLT_MAX, 0, "  \xe2\x80\xba  ").x;
    }
    dl->AddText(font_mono_, 12, ImVec2(tx, y + 7), i + 1 == parts.size() ? u32(kInk) : u32(kMuted), parts[i].c_str());
    tx += font_mono_->CalcTextSizeA(12, FLT_MAX, 0, parts[i].c_str()).x;
  }
  block_window();
  ImGui::End();
  ImGui::PopStyleColor();
  ImGui::PopStyleVar();
}

void App::ui_controls() {
  const float s = 36, x = free_right() - s - 12;
  float y = float(cam_.h) - kStatusH - 14 - s;
  ImGui::SetNextWindowPos(ImVec2(x, y - 4 * s - 28));
  ImGui::SetNextWindowSize(ImVec2(s, 5 * s + 28));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0));
  ImGui::Begin("##ctrls", nullptr, kFixed);
  auto* dl = ImGui::GetWindowDrawList();
  auto button = [&](const char* id, float by, icons::Id icon, const char* text, const char* tip, bool enabled) {
    ImGui::SetCursorScreenPos(ImVec2(x, by));
    const bool click = ImGui::InvisibleButton(id, ImVec2(s, s));
    const bool hov = ImGui::IsItemHovered();
    dl->AddRectFilled(ImVec2(x, by), ImVec2(x + s, by + s), u32(hov ? kHover : kPanel, 0.96f), 4);
    dl->AddRect(ImVec2(x, by), ImVec2(x + s, by + s), u32(kLine), 4);
    const ImU32 c = !enabled ? u32(kFaint) : hov ? u32(kInk) : u32(kInk, 0.85f);
    if (text) {
      const ImVec2 ts = font_head_->CalcTextSizeA(13, FLT_MAX, 0, text);
      dl->AddText(font_head_, 13, ImVec2(x + s / 2 - ts.x / 2, by + s / 2 - ts.y / 2), c, text);
    } else {
      icons::draw(dl, icon, ImVec2(x + s / 2, by + s / 2), 17, c, 1.5f);
    }
    if (hov) ImGui::SetTooltip("%s", tip);
    return click && enabled;
  };
  // the website's order, top to bottom: 3D, +, -, Home, then the MAP toggles button at the foot
  const float y0 = y - 4 * s - 28;
  if (button("##3d", y0, icons::Id::Cube, cam_.pitch > 1 ? "2D" : "3D", "Tilt the map (3D) with raised terrain; Ctrl+drag tilts and turns it, O orbits", true))
    pitch_target_ = cam_.pitch > 1 ? 0 : 50;
  if (button("##zi", y0 + s + 8, icons::Id::Plus, nullptr, "Zoom in (+)", true)) fly_ = Fly{glfwGetTime(), 0.25, cam_, cam_.cx, cam_.cy, std::min(16.0, cam_.zoom + 1)};
  if (button("##zo", y0 + 2 * s + 8, icons::Id::Minus, nullptr, "Zoom out (-)", true)) fly_ = Fly{glfwGetTime(), 0.25, cam_, cam_.cx, cam_.cy, std::max(3.0, cam_.zoom - 1)};
  if (button("##home", y0 + 3 * s + 16, icons::Id::Home, nullptr, "Whole country (Home)", true)) fly_to(25.2, -28.8, 5.4);
  const float my = y0 + 4 * s + 24;
  if (button("##maptg", my, icons::Id::Layers, nullptr, "Map: quick toggles for terrain, borders, plots, water and streets", true)) {
    quick_open_ = !quick_open_;
    settings_->data()["quick"] = quick_open_;
    if (opt_.screenshot.empty()) settings_->save();
  }
  if (quick_open_) dl->AddRect(ImVec2(x, my), ImVec2(x + s, my + s), u32(kAccent), 4, 0, 1.5f);
  block_window();
  ImGui::End();
  ImGui::PopStyleColor();
  ImGui::PopStyleVar();
  if (quick_open_) ui_quick(x, my);
}

void App::ui_status() {
  const float y = float(cam_.h) - kStatusH, w = float(cam_.w);
  ImGui::SetNextWindowPos(ImVec2(0, y));
  ImGui::SetNextWindowSize(ImVec2(w, kStatusH));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleColor(ImGuiCol_WindowBg, col(kPanel));
  ImGui::Begin("##status", nullptr, kFixed);
  auto* dl = ImGui::GetWindowDrawList();
  dl->AddLine(ImVec2(0, y + 0.5f), ImVec2(w, y + 0.5f), u32(kLine));
  const float ty = y + 10, fs = 11.5f;
  constexpr float source_w = 80;
  // Keep variable-width map details clear of the clock and the Sources button.
  dl->PushClipRect(ImVec2(0, y), ImVec2(std::max(0.0f, w - source_w - 170), y + kStatusH), true);
  float x = 14;
  auto text = [&](const std::string& s, ImU32 c, float gap = 18) {
    dl->AddText(font_mono_, fs, ImVec2(x, ty), c, s.c_str());
    x += font_mono_->CalcTextSizeA(fs, FLT_MAX, 0, s.c_str()).x + gap;
  };
  const size_t loading = loader_->in_flight() + last_need_.size();
  dl->AddCircleFilled(ImVec2(x + 3, ty + 7), 3.5f, loading || !backend_error_.empty() ? u32(kWarn) : u32(kOk));
  x += 12;
  text(!backend_error_.empty() ? "BACK-END DOWN" : loading ? "LOADING " + std::to_string(loading) : "MAP READY",
       backend_error_.empty() ? u32(kInk) : u32(kWarn));
  char zb[16];
  std::snprintf(zb, sizeof zb, "z%.1f", cam_.zoom);
  text(zb, u32(kMuted));
  // where the mouse is
  {
    const ImVec2 m = ImGui::GetIO().MousePos;
    std::string c = "\xe2\x80\x94";
    if (!ImGui::GetIO().WantCaptureMouse && m.x > free_left() && m.x < free_right() && m.y > free_top() && m.y < free_bottom()) {
      double wx, wy;
      cam_.to_world(m.x, m.y, wx, wy);
      char b[48];
      std::snprintf(b, sizeof b, "%.4f, %.4f", geo::lat_of(wy), geo::lon_of(wx));
      c = b;
    }
    text(c, u32(kMuted));
  }
  // scale bar: a round distance about 70 to 140 px long
  {
    double wx, wy;
    cam_.to_world(cam_.w / 2, cam_.h / 2, wx, wy);
    const double km_per_px = 40075.0 * std::cos(geo::lat_of(wy) * geo::kPi / 180) / cam_.scale();
    static const double nice[] = {0.05, 0.1, 0.2, 0.5, 1, 2, 5, 10, 20, 50, 100, 200, 500, 1000};
    double km = nice[0];
    for (double n : nice)
      if (n / km_per_px <= 140) km = n;
    const float px = float(km / km_per_px);
    dl->AddLine(ImVec2(x, ty + 11), ImVec2(x + px, ty + 11), u32(kMuted));
    dl->AddLine(ImVec2(x, ty + 6), ImVec2(x, ty + 11), u32(kMuted));
    dl->AddLine(ImVec2(x + px, ty + 6), ImVec2(x + px, ty + 11), u32(kMuted));
    x += px + 8;
    text(km < 1 ? std::to_string(int(km * 1000)) + " m" : std::to_string(int(km)) + " km", u32(kMuted), 22);
  }
  // what is in view
  {
    int subs = 0, plants = 0;
    for (const auto& r : map_->drawn_facilities()) (r.feature().str("kind") == "power_station" ? plants : subs)++;
    if (subs || plants) {
      std::string s = "IN VIEW ";
      if (subs) s += std::to_string(subs) + " substations";
      if (subs && plants) s += " \xc2\xb7 ";
      if (plants) s += std::to_string(plants) + " stations";
      text(s, u32(kMuted), 22);
    }
  }
  if (measuring_) text("MEASURE \xc2\xb7 click to add points, Esc ends", u32(kWarn), 22);
  // the last command (website part 51)
  if (!history_.empty()) text(history_.back().substr(0, 28), u32(kFaint), 22);
  // right side, as on the website: hints, F-keys, LIVE, the SAST clock and the data dates (click for sources)
  const std::time_t t = std::time(nullptr) + 2 * 3600;  // SAST is UTC+2 all year
  std::tm g{};
#ifdef _WIN32
  gmtime_s(&g, &t);
#else
  gmtime_r(&t, &g);
#endif
  char clock[32];
  std::strftime(clock, sizeof clock, "SAST %H:%M", &g);
  dl->PopClipRect();
  const auto tw = [&](const std::string& s2) { return font_mono_->CalcTextSizeA(fs, FLT_MAX, 0, s2.c_str()).x; };
  float rx = w - 8 - source_w;
  ImGui::SetCursorScreenPos(ImVec2(rx, y + 4));
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6, 2));
  if (chip("Sources", sources_open_, ImVec2(source_w, kStatusH - 8))) sources_open_ = !sources_open_;
  ImGui::PopStyleVar();
  rx -= tw(clock) + 18;
  dl->AddText(font_mono_, fs, ImVec2(rx, ty), u32(kMuted), clock);
  const bool live = planes_.on || ships_.on;
  rx -= tw("LIVE") + 30;
  dl->AddCircleFilled(ImVec2(rx + 3, ty + 7), 3.5f, live ? u32(kOk) : u32(kFaint));
  dl->AddText(font_mono_, fs, ImVec2(rx + 11, ty), live ? u32(kInk) : u32(kMuted), "LIVE");
  // F-keys: keys in ink, words muted
  static const std::pair<const char*, const char*> fk[] = {{"F1", "help"}, {"F2", "layers"}, {"F3", "filters"}, {"F4", "list"},
                                                           {"F5", "live"}, {"F10", "watch \xc2\xb7"}, {":", "command"}};
  float fw = 0;
  for (const auto& [k, v] : fk) fw += tw(k) + tw(v) + 14;
  if (rx - fw - 20 > x) {
    float fx = rx - fw - 20;
    for (const auto& [k, v] : fk) {
      dl->AddText(font_mono_, fs, ImVec2(fx, ty), u32(kInk), k);
      fx += tw(k) + 6;
      dl->AddText(font_mono_, fs, ImVec2(fx, ty), u32(kMuted), v);
      fx += tw(v) + 8;
    }
    rx -= fw + 20;
  }
  // the hint takes what room is left, cut with an ellipsis
  std::string hint = "right-click: what is here \xc2\xb7 R: trace \xc2\xb7 ? keys";
  const float room = rx - 20 - x;
  if (room > 60) {
    while (hint.size() > 4 && tw(hint) > room) {
      hint.pop_back();
      while (!hint.empty() && (static_cast<unsigned char>(hint.back()) & 0xC0) == 0x80) hint.pop_back();
      if (!hint.empty() && (static_cast<unsigned char>(hint.back()) & 0x80)) hint.pop_back();
    }
    if (hint.size() < 47) hint += "\xe2\x80\xa6";
    dl->AddText(font_mono_, fs, ImVec2(rx - 20 - tw(hint), ty), u32(kMuted), hint.c_str());
  }
  block_window();
  ImGui::End();
  ImGui::PopStyleColor();
  ImGui::PopStyleVar();
}

void App::ui_measure() {
  if (!measuring_ && measure_.empty()) return;
  if (!measuring_) return;
  using measure::Mode;
  auto* dl = ImGui::GetBackgroundDrawList();
  const ImU32 ac = IM_COL32(125, 249, 255, 255), soft = IM_COL32(125, 249, 255, 180);
  std::vector<ImVec2> pts;
  for (const auto& [wx, wy] : measure_) {
    double sx, sy;
    cam_.to_screen(wx, wy, sx, sy);
    pts.push_back(ImVec2(float(sx), float(sy)));
  }
  const auto ll = measure_ll();
  // where the next click would go, while the mouse is over the map
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  const bool over_map = !ImGui::GetIO().WantCaptureMouse && mouse.x > side_width() && !measure_done_;
  auto label = [&](ImVec2 p, const std::string& t, float size) {
    const ImVec2 ts = font_mono_->CalcTextSizeA(size, FLT_MAX, 0, t.c_str());
    const ImVec2 a(p.x - ts.x / 2 - 5, p.y - ts.y / 2 - 3), b(p.x + ts.x / 2 + 5, p.y + ts.y / 2 + 3);
    dl->AddRectFilled(a, b, u32(kGround, 0.85f), 4);
    dl->AddText(font_mono_, size, ImVec2(a.x + 5, a.y + 3), ac, t.c_str());
  };
  auto dashed = [&](ImVec2 a, ImVec2 b, ImU32 c) {
    const float len = std::hypot(b.x - a.x, b.y - a.y);
    for (float d = 0; d < len; d += 10) {
      const float e = std::min(len, d + 6);
      dl->AddLine(ImVec2(a.x + (b.x - a.x) * d / len, a.y + (b.y - a.y) * d / len),
                  ImVec2(a.x + (b.x - a.x) * e / len, a.y + (b.y - a.y) * e / len), c, 2);
    }
  };
  if (measure_mode_ == Mode::Circle) {
    if (!pts.empty()) {
      const ImVec2 c = pts[0], e = pts.size() > 1 ? pts[1] : over_map ? mouse : c;
      const float r = std::hypot(e.x - c.x, e.y - c.y);
      if (r > 1) {
        dl->AddCircleFilled(c, r, IM_COL32(125, 249, 255, 36), 96);
        dl->AddCircle(c, r, ac, 96, 2);
        dashed(c, e, ac);
        double wx, wy;
        cam_.to_world(e.x, e.y, wx, wy);
        label(ImVec2((c.x + e.x) / 2, (c.y + e.y) / 2 - 12), measure::fmt_dist(measure::metres(ll[0], {geo::lon_of(wx), geo::lat_of(wy)})), 12);
      }
    }
  } else {
    if (measure_mode_ == Mode::Area && pts.size() >= 2) {
      auto ring = pts;
      if (over_map) ring.push_back(mouse);
      if (ring.size() >= 3) dl->AddConcavePolyFilled(ring.data(), int(ring.size()), IM_COL32(125, 249, 255, 40));
    }
    const bool routed = measure_mode_ == Mode::Route && ms_route_.ok && !ms_route_.pending && ms_route_.path.size() >= 2;
    if (routed) {  // the road route solid, the clicked legs faint (website msRoute)
      for (size_t i = 1; i < pts.size(); ++i) dashed(pts[i - 1], pts[i], IM_COL32(125, 249, 255, 70));
      std::vector<ImVec2> rp;
      rp.reserve(ms_route_.path.size());
      for (const auto& q : ms_route_.path) {
        double sx, sy;
        cam_.to_screen(geo::mx(q[0]), geo::my(q[1]), sx, sy);
        rp.push_back(ImVec2(float(sx), float(sy)));
      }
      dl->AddPolyline(rp.data(), int(rp.size()), IM_COL32(0, 0, 0, 120), 0, 5.5f);
      dl->AddPolyline(rp.data(), int(rp.size()), ac, 0, 3.0f);
    } else
      for (size_t i = 1; i < pts.size(); ++i) dl->AddLine(pts[i - 1], pts[i], ac, 2.5f);
    if (ms_phov_ >= 0) {  // the point hovered on the elevation profile
      double sx, sy;
      cam_.to_screen(geo::mx(ms_phov_ll_[0]), geo::my(ms_phov_ll_[1]), sx, sy);
      dl->AddCircleFilled(ImVec2(float(sx), float(sy)), 6, IM_COL32(255, 210, 80, 255));
      dl->AddCircle(ImVec2(float(sx), float(sy)), 6, u32(kGround), 0, 2);
    }
    if (measure_mode_ == Mode::Area && measure_done_ && pts.size() >= 3) dl->AddLine(pts.back(), pts[0], ac, 2.5f);
    if (over_map && !pts.empty()) {
      dashed(pts.back(), mouse, soft);
      if (measure_mode_ == Mode::Area && pts.size() >= 2) dashed(mouse, pts[0], soft);
    }
    if (measure_mode_ == Mode::Path) {
      for (size_t i = 1; i < pts.size(); ++i)
        label(ImVec2((pts[i - 1].x + pts[i].x) / 2, (pts[i - 1].y + pts[i].y) / 2), measure::fmt_dist(measure::metres(ll[i - 1], ll[i])), 11.5f);
      if (over_map && !pts.empty()) {
        double wx, wy;
        cam_.to_world(mouse.x, mouse.y, wx, wy);
        auto with = ll;
        with.push_back({geo::lon_of(wx), geo::lat_of(wy)});
        label(ImVec2(mouse.x, mouse.y - 18), measure::fmt_dist(measure::length(with)), 12.5f);
      }
    }
  }
  for (const auto& p : pts) {
    dl->AddCircleFilled(p, 4.5f, u32(kGround));
    dl->AddCircle(p, 4.5f, ac, 0, 2);
  }
  // the result pill under the crumb, as on the website
  if (!ll.empty() || measuring_) {
    const std::string t = measure_done_ ? ms_summary() : measure::hint(measure_mode_, ll.size());
    const ImVec2 ts = (measure_done_ ? font_head_ : font_small_)->CalcTextSizeA(measure_done_ ? 15.0f : 13.0f, FLT_MAX, 0, t.c_str());
    const float cx = (free_left() + free_right()) / 2;
    const ImVec2 a(cx - ts.x / 2 - 14, free_top() + 58), b(cx + ts.x / 2 + 14, free_top() + 58 + ts.y + 14);
    dl->AddRectFilled(a, b, u32(kPanel, 0.95f), 8);
    dl->AddRect(a, b, u32(kLine), 8);
    dl->AddText(measure_done_ ? font_head_ : font_small_, measure_done_ ? 15.0f : 13.0f, ImVec2(a.x + 14, a.y + 7),
                measure_done_ ? ac : u32(kInk), t.c_str());
  }
}

void App::ui_toast() {
  if (toast_.empty() || glfwGetTime() >= toast_until_) {
    toast_btn_.clear();
    return;
  }
  const ImVec2 ts = ImGui::CalcTextSize(toast_.c_str());
  const float bw = toast_btn_.empty() ? 0.0f : ImGui::CalcTextSize(toast_btn_.c_str()).x + 22;
  const float cx = (free_left() + free_right()) / 2, w = ts.x + 28 + (bw > 0 ? bw + 10 : 0);
  ImGui::SetNextWindowPos(ImVec2(cx - w / 2, float(cam_.h) - kStatusH - 60));
  ImGui::SetNextWindowSize(ImVec2(w, 36));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14, 8));
  ImGui::Begin("##toast", nullptr, kFixed | (toast_btn_.empty() ? ImGuiWindowFlags_NoInputs : 0));
  ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());  // over the MAP strip and windows
  ImGui::SetCursorPosY(9);
  ImGui::TextUnformatted(toast_.c_str());
  if (!toast_btn_.empty()) {
    ImGui::SameLine(0, 10);
    ImGui::SetCursorPosY(5);
    ImGui::PushStyleColor(ImGuiCol_Text, col(kAccent));
    if (chip(toast_btn_.c_str(), true, ImVec2(bw, 26))) {
      auto act = toast_act_;
      toast_btn_.clear();
      toast_until_ = 0;
      if (act) act();
    }
    ImGui::PopStyleColor();
  }
  block_window();
  ImGui::End();
  ImGui::PopStyleVar(3);
}

// Pick up where you left off (website part 30): the last card is kept; on a fresh start the map
// offers to reopen it for 12 s, if it is under two weeks old.
void App::resume_tick() {
  const Card& c = cards_.back();
  const std::string key = c.kind == Card::Home ? std::string() : std::to_string(int(c.kind)) + "|" + c.id + "|" + std::to_string(c.lon);
  const double t = glfwGetTime();
  if (key != u30_key_) {
    u30_key_ = key;
    u30_at_ = t;
  }
  // keep the card once it has been open for a moment
  if (!key.empty() && u30_at_ > 0 && t - u30_at_ > 0.8 && opt_.screenshot.empty()) {
    u30_at_ = -1;
    std::string title = subject_name();
    if (title.empty()) title = muni_name_at(geo::mx(c.lon), geo::my(c.lat));
    settings_->data()["u30last"] = json{{"kind", int(c.kind)}, {"id", c.id},       {"lon", c.lon},
                                        {"lat", c.lat},       {"props", c.props}, {"t", title}, {"at", long(std::time(nullptr))}};
    settings_->save();
  }
  if (u30_offered_ || (t < 3.5 && opt_.screenshot.empty())) return;
  u30_offered_ = true;
  const json last = settings_->data().value("u30last", json());
  if (!last.is_object() || c.kind != Card::Home || std::time(nullptr) - last.value("at", 0L) > 14 * 86400) return;
  const std::string title = last.value("t", "");
  toast("Pick up where you left off?", 12);
  toast_btn_ = "Reopen " + (title.empty() ? std::string("the last card") : title);
  toast_act_ = [this, last] {
    Card k;
    k.kind = Card::Kind(std::clamp(last.value("kind", 0), 0, int(Card::Near)));
    k.id = last.value("id", "");
    k.lon = last.value("lon", 0.0);
    k.lat = last.value("lat", 0.0);
    k.props = last.value("props", json::object());
    if (k.kind == Card::Area) {
      if (k.id.size() == 8) open_ward(k.id);
      else open_area(k.id);
      return;
    }
    cards_.push_back(k);
    panel_ = Panel::None;
    fly_to(k.lon, k.lat, std::max(cam_.zoom, 11.0));
  };
}

}  // namespace gsa
