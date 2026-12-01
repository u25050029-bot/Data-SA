#include "map_labels.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>

#include "mesh.hpp"

namespace gsa::map_labels {

using style::Topic;

float fade(double zoom, double minz) { return float(std::clamp((zoom - (minz - 0.7)) / 0.7, 0.0, 1.0)); }

namespace {

constexpr int kProvince = 0, kFacility = 10, kMunicipality = 40, kLine = 60;

bool owns(const mvt::Point& p) { return p.x >= 0 && p.y >= 0 && p.x < 1 && p.y < 1; }

// A tile point on the (tilted) screen.
void at(const TileOnScreen& t, double px, double py, float& x, float& y) {
  const double fx = t.ox + px * t.k, fy = t.oy + py * t.k;
  double sx = fx, sy = fy;
  if (t.cam) t.cam->tilt(fx, fy, 0, sx, sy);
  x = float(sx);
  y = float(sy);
}

text::Rect owner_rect(const TileOnScreen& t) {
  float x0, y0, x1, y1, x2, y2, x3, y3;
  at(t, 0, 0, x0, y0);
  at(t, 1, 0, x1, y1);
  at(t, 0, 1, x2, y2);
  at(t, 1, 1, x3, y3);
  return {std::min({x0, x1, x2, x3}), std::min({y0, y1, y2, y3}), std::max({x0, x1, x2, x3}), std::max({y0, y1, y2, y3})};
}

std::string fmt_kv(double kv) { return std::to_string(int(std::lround(kv))) + " kV"; }

void admin(const TileOnScreen& t, double zoom, const Fonts& fonts, text::Engine& engine) {
  const auto* l = t.tile->layer("label");
  if (!l) return;
  const uint32_t halo = style::hex("#0b0f13", 0.92f).packed();
  for (const auto& f : l->features) {
    if (f.type != mvt::GeomType::Point || f.parts.empty() || f.parts[0].empty()) continue;
    const auto& p = f.parts[0][0];
    if (!owns(p)) continue;  // the neighbouring tile owns it
    const int level = int(f.num("level").value_or(3));
    const std::string name = f.str("name");
    if (name.empty()) continue;
    text::PointLabel c;
    c.key = "a" + std::to_string(level) + ":" + name;
    c.text = name;
    at(t, p.x, p.y, c.x, c.y);
    if (level <= 1) {
      if (zoom > 8.5) continue;  // provinces give way to detail
      c.style = {fonts.medium, 15, style::hex("#e6edf3").packed(), halo, 1.6f, 0.02f};
      c.priority = kProvince;
      c.opacity = fade(zoom, 3.0);
    } else {
      c.style = {fonts.regular, 12.5f, style::hex("#b8c2cc").packed(), halo, 1.5f, 0};
      c.priority = kMunicipality;
      c.opacity = fade(zoom, level <= 3 ? 6.6 : 11.0);
    }
    if (c.opacity > 0) engine.add(std::move(c));
  }
}

void grid(const TileOnScreen& t, const layers::MapStyle& ms, double zoom, const Fonts& fonts, text::Engine& engine) {
  const uint32_t bg = style::background().packed();
  const uint32_t halo = style::hex("#0b0f13", 0.92f).packed();
  if (const auto* l = t.tile->layer("facility"); l && (ms.subs || ms.plants)) {
    for (size_t fi = 0; fi < l->features.size(); ++fi) {
      const auto& f = l->features[fi];
      if (f.type != mvt::GeomType::Point || f.parts.empty() || f.parts[0].empty()) continue;
      const auto& p = f.parts[0][0];
      if (!owns(p)) continue;
      const bool station = f.str("kind") == "power_station";
      if (station ? !ms.plants : !ms.subs) continue;
      const double kv = f.num("kv").value_or(0), mw = f.num("mw").value_or(0);
      const bool pass = station ? layers::pass_fuel(ms.filter, f.str("fuel")) : layers::pass_volt(ms.filter, kv);
      if (!pass && ms.filter.hide) continue;
      const double minz = station ? (mw >= 500 ? 4.0 : mw >= 50 ? 6.0 : 7.5) : (kv >= 275 ? 5.5 : kv >= 132 ? 7.0 : 8.0);
      const float opacity = fade(zoom, minz) * (pass ? 1.0f : 0.2f);
      if (opacity <= 0) continue;
      text::PointLabel c;
      c.key = "f:" + f.str("id");
      at(t, p.x, p.y, c.x, c.y);
      c.opacity = opacity;
      text::IconSpec ic;
      ic.kind = station ? text::Icon::Circle : text::Icon::Square;
      ic.radius = station ? float(std::clamp(2.5 + std::sqrt(mw) / 5.0, 3.0, 11.0)) : (kv >= 400 ? 4.6f : kv >= 220 ? 4.0f : 3.2f);
      ic.fill = (station ? style::plant(f.str("fuel")) : style::volt(kv)).packed();
      ic.halo = bg;
      ic.halo_px = 1.4f;
      c.icon = ic;
      // names a little after the symbol, the biggest first
      if (zoom >= minz + (station ? 1.0 : 1.6)) {
        c.text = f.str("name");
        if (station && mw > 0) c.text += "  " + std::to_string(int(std::lround(mw))) + " MW";
      }
      c.style = {fonts.regular, 11.5f, style::hex("#aab6c2").packed(), halo, 1.5f, 0};
      if (t.picks) {
        c.pick = int(t.picks->size());
        const double n = double(1u << t.id.z);
        t.picks->push_back({t.tile, "facility", fi, (double(t.id.x) + double(p.x)) / n, (double(t.id.y) + double(p.y)) / n});
      }
      c.priority = kFacility + (station ? int(std::max(0.0, 20 - std::sqrt(mw) / 3)) : int(std::max(0.0, 25 - kv / 20)));
      engine.add(std::move(c));
    }
  }
  if (const auto* l = t.tile->layer("line"); l && ms.lines) {
    const text::Rect owner = owner_rect(t);
    if (!owner.overlaps(engine.view())) return;
    int fi = 0;
    for (const auto& f : l->features) {
      ++fi;
      if (f.type != mvt::GeomType::Line) continue;
      const double kv = f.num("kv").value_or(0);
      if (kv < 132 || f.num("inferred").value_or(0) > 0 || !layers::pass_volt(ms.filter, kv)) continue;
      const double minz = kv >= 400 ? 7.0 : kv >= 220 ? 8.0 : 9.0;
      const float opacity = fade(zoom, minz);
      if (opacity <= 0) continue;
      int pi = 0;
      for (const auto& part : f.parts) {
        ++pi;
        if (part.size() < 2) continue;
        text::LineLabel c;
        c.key = "l:" + std::to_string(t.id.z) + "/" + std::to_string(t.id.x) + "/" + std::to_string(t.id.y) + ":" +
                std::to_string(fi) + "." + std::to_string(pi);
        c.text = fmt_kv(kv);
        c.pts.reserve(part.size());
        for (const auto& q : part) {
          float qx, qy;
          at(t, q.x, q.y, qx, qy);
          c.pts.push_back({qx, qy});
        }
        c.owner = owner;
        // light ink reads on every line colour; the line itself carries the voltage colour
        c.style = {fonts.mono, 10.5f, style::hex("#d5dde5").packed(), halo, 1.8f, 0.02f};
        c.priority = kLine + int(std::max(0.0, 8 - kv / 60));
        c.opacity = opacity;
        engine.add(std::move(c));
      }
    }
  }
}

// The base map: towns by rank, landmarks from zoom 15 and street names along the roads.
text::Icon landmark_icon(const std::string& kind) {
  using I = text::Icon;
  static const std::unordered_map<std::string, I> symbols{
      {"hospital", I::Health}, {"clinic", I::Health}, {"school", I::Education},
      {"university", I::Education}, {"college", I::Education}, {"library", I::Book},
      {"police", I::Shield}, {"fire_station", I::Flame}, {"townhall", I::Civic}, {"museum", I::Civic},
      {"supermarket", I::Basket}, {"fuel", I::Fuel}, {"station", I::Train}, {"aerodrome", I::Plane},
      {"place_of_worship", I::Worship}, {"cafe", I::Cup}, {"restaurant", I::Dining},
      {"theatre", I::Stage}, {"bus_station", I::Bus}, {"viewpoint", I::Viewpoint}, {"park", I::Tree}};
  const auto it = symbols.find(kind);
  return it == symbols.end() ? I::Pin : it->second;
}

void base(const TileOnScreen& t, const layers::MapStyle& ms, double zoom, const Fonts& fonts, text::Engine& engine) {
  const uint32_t halo = style::hex("#070d12", 0.96f).packed();
  const bool overview = t.id.z < 10;
  if (const auto* l = t.tile->layer("place"); l && ms.names) {
    // the website: cities from the start, towns from 6, villages from 7.5, suburbs and hamlets from 10.5
    for (const auto& f : l->features) {
      if (f.type != mvt::GeomType::Point || f.parts.empty() || f.parts[0].empty()) continue;
      const auto& p = f.parts[0][0];
      if (!owns(p)) continue;
      const int r = int(f.num("r").value_or(4));
      if (!overview && r <= 2) continue;  // the overview's towns stay; regional tiles add the small places
      const double minz = r == 0 ? 4.5 : r == 1 ? 6.0 : r == 2 ? 7.5 : r == 3 ? 10.8 : 12.0;
      const float op = fade(zoom, minz);
      if (op <= 0) continue;
      text::PointLabel c;
      c.text = f.str("name");
      if (c.text.empty()) continue;
      c.key = "p:" + c.text;
      at(t, p.x, p.y, c.x, c.y);
      const float size = (r == 0 ? 15.5f : r == 1 ? 13.0f : r == 2 ? 12.0f : 11.0f) + (zoom > 11 ? 1.0f : 0.0f);
      c.style = {r <= 1 ? fonts.medium : fonts.regular, size, style::hex(r <= 2 ? "#c9d6de" : "#9fb0bc").packed(), halo, 1.6f, 0};
      c.priority = kMunicipality - 12 + r * 6;
      c.opacity = op;
      engine.add(std::move(c));
    }
  }
  if (const auto* l = t.tile->layer("poi"); l && ms.pois && zoom >= 14.3) {
    const uint32_t bg = style::background().packed();
    for (const auto& f : l->features) {
      if (f.type != mvt::GeomType::Point || f.parts.empty() || f.parts[0].empty()) continue;
      const auto& p = f.parts[0][0];
      if (!owns(p)) continue;
      text::PointLabel c;
      at(t, p.x, p.y, c.x, c.y);
      if (!text::Rect{c.x-8, c.y-8, c.x+8, c.y+8}.overlaps(engine.view())) continue;
      c.landmark = true;
      const auto kind = f.str("k");
      const auto id = f.str("id");
      c.key = id.empty() ? "poi:" + std::to_string(t.id.z) + "/" + std::to_string(t.id.x) +
          "/" + std::to_string(t.id.y) + "/" + kind + f.str("name") + std::to_string(int(p.x * 4096)) + "," + std::to_string(int(p.y * 4096)) : "poi:" + id;
      c.text = zoom >= 15.5 ? f.str("name") : std::string();
      text::IconSpec ic;
      ic.kind = landmark_icon(kind);
      ic.radius = 7.5f;
      c.icon_overlap = false;
      ic.fill = style::poi(kind).packed();
      ic.halo = bg;
      ic.halo_px = 1.4f;
      c.icon = ic;
      c.style = {fonts.regular, 10.5f, style::hex("#aab6c2").packed(), halo, 1.5f, 0};
      c.priority = kLine + 20;
      c.opacity = fade(zoom, 15.0);
      engine.add(std::move(c));
    }
  }
  if (const auto* l = t.tile->layer("road"); l && ms.roads && ms.names && ms.street_names && zoom >= 13.3 && !overview) {
    const text::Rect owner = owner_rect(t);
    int fi = 0;
    for (const auto& f : l->features) {
      ++fi;
      if (f.type != mvt::GeomType::Line) continue;
      const int r = int(f.num("r").value_or(7));
      std::string name = f.str("name");
      if (name.empty()) name = f.str("ref");
      if (name.empty() || r > 6) continue;
      const double minz = r <= 2 ? 13.3 : r <= 4 ? 14.3 : 15.3;
      const float op = fade(zoom, minz);
      if (op <= 0) continue;
      int pi = 0;
      for (const auto& part : f.parts) {
        ++pi;
        if (part.size() < 2) continue;
        text::LineLabel c;
        c.key = "r:" + std::to_string(t.id.x) + "/" + std::to_string(t.id.y) + ":" + std::to_string(fi) + "." + std::to_string(pi);
        c.text = name;
        c.pts.reserve(part.size());
        for (const auto& q : part) {
          float qx, qy;
          at(t, q.x, q.y, qx, qy);
          c.pts.push_back({qx, qy});
        }
        c.owner = owner;
        c.style = {fonts.regular, 10.5f, style::hex("#9fb0bc").packed(), halo, 1.6f, 0};
        c.priority = kLine + 10 + r;
        c.opacity = op;
        engine.add(std::move(c));
      }
    }
  }
}

// Labels of website layers that the website names on the map (TextLayer): main places, records,
// beacons, schools, Wikidata places and freight points, each from the website's zoom.
void web(const TileOnScreen& t, const layers::MapStyle& ms, double zoom, const Fonts& fonts, text::Engine& engine) {
  if (!ms.names) return;
  const uint32_t halo = style::hex("#070d12", 0.96f).packed();
  for (const auto& e : ms.extra) {
    double base_minz = -1;
    if (e.layer == "x_mainp") base_minz = 6;
    else if (e.layer == "x_rec") base_minz = 5.5;
    else if (e.layer == "x_aviat") base_minz = 10;
    else if (e.layer == "x_schools") base_minz = 12;
    else if (e.layer == "x_wiki") base_minz = 11;
    else if (e.layer == "x_hubs" || e.layer == "x_fcor" || e.layer == "x_pipe") base_minz = 10;
    else if (e.layer == "x_courts") base_minz = 9;
    if (base_minz < 0 || zoom < base_minz - 0.7) continue;
    const auto* l = t.tile->layer(e.layer);
    if (!l) continue;
    for (const auto& f : l->features) {
      if (f.type != mvt::GeomType::Point || f.parts.empty() || f.parts[0].empty()) continue;
      const auto& p = f.parts[0][0];
      if (!owns(p) || !mesh::web_pass(e, f)) continue;
      double minz = std::max(base_minz, f.num("minz").value_or(0));
      if (e.layer == "x_schools" && !f.num("pass")) minz = 14;
      if (e.layer == "x_wiki" && f.num("r").value_or(0) < 3.5) minz = 13;
      const float op = fade(zoom, minz);
      if (op <= 0) continue;
      text::PointLabel c;
      c.text = f.str("label");
      if (c.text.empty()) c.text = e.layer == "x_wiki" ? f.str("name") : std::string();
      if (c.text.empty()) continue;
      c.key = "w:" + e.layer + ":" + c.text;
      at(t, p.x, p.y, c.x, c.y);
      c.y -= float(f.num("r").value_or(4)) + 9.0f;
      c.style = {e.layer == "x_rec" ? fonts.medium : fonts.regular, e.layer == "x_rec" ? 11.5f : 11.0f, style::hex("#c9d6de").packed(), halo, 1.6f, 0};
      c.priority = kLine - 10;
      c.opacity = op;
      engine.add(std::move(c));
    }
  }
}

}  // namespace

const mvt::Feature& FeatureRef::feature() const { return tile->layer(layer)->features.at(index); }

void collect(const TileOnScreen& t, const layers::MapStyle& ms, double zoom, const Fonts& fonts, text::Engine& engine) {
  if (!t.tile) return;
  if (t.pack == "admin" && ms.names) admin(t, zoom, fonts, engine);
  if (t.pack == "grid") grid(t, ms, zoom, fonts, engine);
  if (t.pack == "base") base(t, ms, zoom, fonts, engine);
  if (t.pack.rfind("web-", 0) == 0) web(t, ms, zoom, fonts, engine);
}

}  // namespace gsa::map_labels
