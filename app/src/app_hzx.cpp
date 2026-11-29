// Sharper hazards (website hzx, 29 Nov 2026): the "what is here" lines for fire history, 2019 burn scars and
// flood zones, read from one pixel of each image pack at its most detailed zoom (palette colour -> code, hzx.json).
#include <cmath>
#include <map>

#include <stb_image.h>

#include "app.hpp"
#include "ui_theme.hpp"

namespace gsa {

using namespace ui;

namespace {
using Lines = std::vector<std::pair<std::string, std::string>>;

// the RGBA pixel under lon/lat in pack `pack` at zoom z; alpha 0 where nothing is drawn
std::array<int, 4> pixel(api::Client& c, const std::string& pack, int z, double lon, double lat) {
  const double n = double(1 << z), X = (lon + 180) / 360 * n, Y = geo::my(lat) * n;
  const auto tx = uint32_t(std::floor(X)), ty = uint32_t(std::floor(Y));
  std::array<int, 4> out{0, 0, 0, 0};
  const auto r = c.tile(pack, z, tx, ty);
  if (r.status != 200) return out;
  int w = 0, h = 0, ch = 0;
  unsigned char* px = stbi_load_from_memory(reinterpret_cast<const unsigned char*>(r.body.data()), int(r.body.size()), &w, &h, &ch, 4);
  if (!px) return out;
  const int x = std::clamp(int((X - tx) * w), 0, w - 1), y = std::clamp(int((Y - ty) * h), 0, h - 1);
  const unsigned char* p = px + (size_t(y) * size_t(w) + size_t(x)) * 4;
  out = {p[0], p[1], p[2], p[3]};
  stbi_image_free(px);
  return out;
}

const nlohmann::json* find_pal(const nlohmann::json& pal, const std::array<int, 4>& p) {
  if (p[3] == 0 || !pal.is_array()) return nullptr;
  for (const auto& e : pal)
    if (e.is_array() && e.size() >= 4 && e[0] == p[0] && e[1] == p[1] && e[2] == p[2]) return &e;
  return nullptr;
}

Lines look(const api::Endpoint& ep, double lon, double lat) {
  Lines out;
  api::Client c(ep);
  const auto hz = c.get_json("/v1/data/hzx");
  if (!hz || !hz->is_object()) return out;
  static const char* mon[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
  if (const auto* f = find_pal((*hz)["fire"]["pal"], pixel(c, "raster-fire", 10, lon, lat)); f && f->size() >= 5)
    out.push_back({"Fire seen in " + std::to_string((*f)[3].get<int>()) + " of 14 years",
                   "last in " + std::to_string((*f)[4].get<int>()) + " \xc2\xb7 NASA VIIRS, 375 m footprints, 2012\xe2\x80\x93" "2025"});
  else
    out.push_back({"No fire seen 2012\xe2\x80\x93" "2025", "NASA VIIRS, 375 m footprints"});
  if (const auto* b = find_pal((*hz)["b19"]["pal"], pixel(c, "raster-b19", 12, lon, lat))) {
    const int m = std::clamp((*b)[3].get<int>(), 1, 12);
    out.push_back({std::string("Burned in ") + mon[m - 1] + " 2019", "Sentinel-2 burn scar, 20 m \xc2\xb7 ESA Fire_cci"});
  }
  if (const auto* l = find_pal((*hz)["flood"]["pal"], pixel(c, "raster-flood", 12, lon, lat)); l && l->size() >= 5) {
    const int k = (*l)[3].get<int>(), d = (*l)[4].get<int>();
    if (k <= 6) {
      static const int rp[] = {10, 20, 50, 100, 200, 500};
      static const char* dep[] = {"", "under 0.5 m", "0.5\xe2\x80\x93" "1 m", "1\xe2\x80\x93" "2 m", "more than 2 m"};
      out.push_back({"River flood zone: floods in a 1-in-" + std::to_string(rp[std::clamp(k, 1, 6) - 1]) + "-year flood",
                     std::string(d >= 1 && d <= 4 ? std::string(dep[d]) + " deep in a 1-in-100-year flood \xc2\xb7 " : "") +
                         "JRC GloFAS model, sharpened to 30 m; check the official flood lines"});
    } else {
      out.push_back({std::string("Low ground near a stream: ") + (k == 7 ? "under 2 m" : "2\xe2\x80\x93" "5 m") + " above it",
                     "30 m terrain model, indicative only; check the official flood lines"});
    }
  } else {
    out.push_back({"Not in the modelled flood zone", "JRC river flood model and 30 m low-ground model"});
  }
  return out;
}
}  // namespace

void App::ui_spot_hazards(double lon, double lat) {
  if (hzx_lon_ != lon || hzx_lat_ != lat) {
    if (!hzx_job_.valid()) {
      hzx_lon_ = lon;
      hzx_lat_ = lat;
      hzx_lines_.clear();
      const auto ep = opt_.endpoint;
      hzx_job_ = std::async(std::launch::async, [ep, lon, lat] { return look(ep, lon, lat); });
    }
  }
  if (hzx_job_.valid() && hzx_job_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    try {
      hzx_lines_ = hzx_job_.get();
    } catch (...) {
    }
  }
  if (hzx_lines_.empty()) return;
  section(font_mono_, "FIRE AND FLOOD HERE");
  for (const auto& [head, text] : hzx_lines_) {
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(col(kInk), "%s", head.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PushFont(font_small_);
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(col(kFaint), "%s", text.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopFont();
    ImGui::Spacing();
  }
}

}  // namespace gsa
