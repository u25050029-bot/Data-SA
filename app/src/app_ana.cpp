// Analyse (website ana_block.js and ana2_block.js): grid analysis on the mapped network and map tools.
//
// The facility graph (trace.json from scripts/tracegraph.py: substations and power stations joined through the
// line junctions between them) gives If this fails, Fed from, Path to, Trace, critical single lines (bridges)
// and grid islands. ana.json adds the inferred service areas, places of interest and water works for the
// people and services a failure would hit; ana-near.json the plots and farms near lines of 220 kV and up.
// Topology only: no load flow, protection or backup feeders, as the website says.
#include <algorithm>
#include <cmath>
#include <ctime>
#include <numeric>
#include <queue>

#include "app.hpp"
#include "find.hpp"
#include "geo.hpp"
#include "icons.hpp"
#include "style.hpp"
#include "ui_theme.hpp"

namespace gsa {

using json = nlohmann::json;
using namespace ui;

namespace {

ImU32 rgb(int r, int g, int b) { return IM_COL32(r, g, b, 255); }
std::string num(double v) { return find::fmt_num(std::round(v)); }
std::string one(double v) {
  char b[32];
  std::snprintf(b, sizeof b, "%.1f", v);
  return b;
}
std::string rand_short(double v) {  // the website's fR
  if (v >= 1e9) return "R " + one(v / 1e9) + " bn";
  if (v >= 1e6) return "R " + one(v / 1e6) + " m";
  return "R " + num(v);
}
std::string slug(std::string s) {
  std::string o;
  for (char ch : s) {
    const auto c = static_cast<unsigned char>(ch);
    if (std::isalnum(c)) o += char(std::tolower(c));
    else if (!o.empty() && o.back() != '-') o += '-';
  }
  while (!o.empty() && o.back() == '-') o.pop_back();
  return o;
}
bool in_ring(const json& ring, double x, double y) {
  bool in = false;
  const size_t n = ring.size();
  for (size_t i = 0, j = n - 1; i < n; j = i++) {
    const double xi = ring[i][0].get<double>(), yi = ring[i][1].get<double>(), xj = ring[j][0].get<double>(), yj = ring[j][1].get<double>();
    if ((yi > y) != (yj > y) && x < (xj - xi) * (y - yi) / (yj - yi) + xi) in = !in;
  }
  return in;
}
const char* const kSrcNote = "Grid graph: \xc2\xa9 OpenStreetMap contributors (ODbL), with inferred joins. Service areas are inferred. Population: Stats SA ward estimates 2022.";

}  // namespace

// ------------------------------------------------------------------ data

bool App::ana_ready(bool quiet) {
  if (!trace_.f.empty()) return true;
  if (!trace_req_.valid() && !trace_tried_) {
    trace_req_ = fetch("/v1/data/trace");
    trace_tried_ = true;
  }
  if (!quiet) toast("The network map is still loading. Try again in a moment.");
  return false;
}

void App::poll_ana() {
  if (trace_req_.valid() && trace_req_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    auto j = trace_req_.get();
    if (j && j->is_object() && j->contains("f")) {
      Trace t;
      for (const auto& f : (*j)["f"]) {
        Trace::F x;
        x.key = f[0].is_string() ? f[0].get<std::string>() : "";
        x.name = f[1].is_string() ? f[1].get<std::string>() : "";
        x.lon = f[2].get<double>();
        x.lat = f[3].get<double>();
        x.kv = f[4].is_number() ? f[4].get<double>() : 0;
        x.kind = f[5].get<int>();
        x.mw = f[6].is_number() ? f[6].get<double>() : 0;
        x.op = f.size() > 7 && f[7].is_string() ? f[7].get<std::string>() : "";
        t.K[x.key] = int(t.f.size());
        t.f.push_back(std::move(x));
      }
      t.A.resize(t.f.size());
      for (const auto& e : (*j)["e"]) {
        Trace::E x;
        x.a = e[0].get<int>();
        x.b = e[1].get<int>();
        x.kv = e[2].is_number() ? e[2].get<double>() : 0;
        x.km = e[3].get<double>() / 10;
        x.inf = e[4].get<int>() != 0;
        x.g = e[5].get<int>();
        t.A[size_t(x.a)].push_back(int(t.e.size()));
        t.A[size_t(x.b)].push_back(int(t.e.size()));
        t.e.push_back(x);
      }
      for (const auto& g : (*j)["g"]) {  // delta-encoded 1e-4 degree paths
        std::vector<std::array<double, 2>> p;
        long x = 0, y = 0;
        for (size_t k = 0; k + 1 < g.size(); k += 2) {
          x += g[k].get<long>();
          y += g[k + 1].get<long>();
          p.push_back({double(x) / 1e4, double(y) / 1e4});
        }
        t.g.push_back(std::move(p));
      }
      trace_ = std::move(t);
      ana_base_.clear();
      ana_br_.reset();
    } else {
      ana_wait_ = {};
      toast("The network map (trace pack) is not installed, so grid analysis is off");
    }
  }
  if (ana_req_.valid() && ana_req_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    auto j = ana_req_.get();
    ana_data_ = j && j->is_object() ? std::move(*j) : json::object();
    if (ana_ && ana_->kind == "fail") ana_fail(ana_->root, ana_->edge, ana_->title_label, ana_->sub);
    if (ana_ && ana_->kind == "rad") ana_radius(ana_->clon, ana_->clat, ana_->ckm, ana_->title);
  }
  if (near_req_.valid() && near_req_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    auto j = near_req_.get();
    near_ = j && j->is_object() ? std::move(*j) : json::object();
    if (ana_ && ana_->kind == "nears") ana_near();
  }
}

std::string App::fac_name(int i) const {
  const auto& f = trace_.f[size_t(i)];
  return f.name.empty() ? (f.kind == 0 ? "Unnamed substation" : "Unnamed power station") : f.name;
}

std::string App::fac_line(int i) const {
  const auto& f = trace_.f[size_t(i)];
  std::string s = f.kind == 0 ? "Substation" : "Power station";
  if (f.kv > 0) s += " \xc2\xb7 " + num(f.kv) + " kV";
  if (f.mw > 0) s += " \xc2\xb7 " + num(f.mw) + " MW";
  return s;
}

// the graph node for the open facility card: by its OSM key, else the nearest within 500 m
int App::fac_index_current() const {
  if (trace_.f.empty() || cards_.empty() || cards_.back().kind != Card::Facility) return -1;
  const Card& c = cards_.back();
  std::string id = c.id;
  if (const auto p = id.find('/'); p != std::string::npos) id = id.substr(0, 1) + id.substr(p + 1);
  for (const std::string& k : {id, "w" + id, "n" + id, "r" + id})
    if (auto it = trace_.K.find(k); it != trace_.K.end()) return it->second;
  int best = -1;
  double bd = 0.5;
  for (size_t i = 0; i < trace_.f.size(); ++i) {
    const double d = find::km_between(c.lon, c.lat, trace_.f[i].lon, trace_.f[i].lat);
    if (d < bd) {
      bd = d;
      best = int(i);
    }
  }
  return best;
}

// ------------------------------------------------------------------ graph

App::Dij App::ana_dij(int src, int stop) const {
  const size_t N = trace_.f.size();
  Dij r;
  r.dist.assign(N, INFINITY);
  r.pe.assign(N, -1);
  using QI = std::pair<double, int>;
  std::priority_queue<QI, std::vector<QI>, std::greater<>> q;
  r.dist[size_t(src)] = 0;
  q.push({0, src});
  while (!q.empty()) {
    const auto [v, i] = q.top();
    q.pop();
    if (v > r.dist[size_t(i)]) continue;
    if (i == stop) break;
    for (const int ei : trace_.A[size_t(i)]) {
      const auto& e = trace_.e[size_t(ei)];
      const int j = e.a == i ? e.b : e.a;
      const double nv = v + e.km + 0.05;
      if (nv < r.dist[size_t(j)]) {
        r.dist[size_t(j)] = nv;
        r.pe[size_t(j)] = ei;
        q.push({nv, j});
      }
    }
  }
  return r;
}

bool App::ana_route(const Dij& r, int src, int t, std::vector<int>& nodes, std::vector<int>& edges) const {
  nodes = {t};
  edges.clear();
  int x = t, n = 0;
  while (x != src) {
    const int ei = r.pe[size_t(x)];
    if (ei < 0 || ++n > 5000) return false;
    edges.push_back(ei);
    const auto& e = trace_.e[size_t(ei)];
    x = e.a == x ? e.b : e.a;
    nodes.push_back(x);
  }
  std::reverse(nodes.begin(), nodes.end());
  std::reverse(edges.begin(), edges.end());
  return true;
}

// nodes that can reach a power station of 20 MW or more, with one node (bn) or one link (be) taken out
std::vector<uint8_t> App::ana_reach(int bn, int be) const {
  const size_t N = trace_.f.size();
  std::vector<uint8_t> r(N, 0);
  std::vector<int> q;
  for (size_t i = 0; i < N; ++i)
    if (int(i) != bn && ana_src(int(i))) {
      r[i] = 1;
      q.push_back(int(i));
    }
  for (size_t k = 0; k < q.size(); ++k) {
    const int i = q[k];
    for (const int ei : trace_.A[size_t(i)]) {
      if (ei == be) continue;
      const auto& e = trace_.e[size_t(ei)];
      const int j = e.a == i ? e.b : e.a;
      if (j == bn || r[size_t(j)]) continue;
      r[size_t(j)] = 1;
      q.push_back(j);
    }
  }
  return r;
}

bool App::ana_src(int i) const { return trace_.f[size_t(i)].kind != 0 && trace_.f[size_t(i)].mw >= 20; }

App::AnaNode App::ana_node(int i, ImU32 c, float r) const { return AnaNode{trace_.f[size_t(i)].lon, trace_.f[size_t(i)].lat, c, r}; }

// ------------------------------------------------------------------ the results

void App::ana_fit() {
  if (!ana_) return;
  double a = 180, b = 90, c = -180, d = -90;
  const auto add = [&](double x, double y) {
    a = std::min(a, x);
    b = std::min(b, y);
    c = std::max(c, x);
    d = std::max(d, y);
  };
  for (const auto& n : ana_->nodes) add(n.lon, n.lat);
  for (const auto& e : ana_->edges) {
    const auto& g = trace_.g[size_t(trace_.e[size_t(e.e)].g)];
    if (!g.empty()) {
      add(g.front()[0], g.front()[1]);
      add(g.back()[0], g.back()[1]);
    }
  }
  if (ana_->circle) {
    const double k = ana_->ckm, kx = 111 * std::cos(ana_->clat * geo::kPi / 180);
    add(ana_->clon - k / kx, ana_->clat - k / 111);
    add(ana_->clon + k / kx, ana_->clat + k / 111);
  }
  if (a > c) return;
  if (c - a < 0.02) {
    a -= 0.05;
    c += 0.05;
    b -= 0.05;
    d += 0.05;
  }
  fly_to_bbox(a, b, c, d, 12);
}

void App::ana_show(Ana a) {
  ana_ = std::move(a);
  panel_ = Panel::Analyse;
  side_open_ = true;
}

// people, clinics and works inside the service areas of the cut facilities
App::Impact App::ana_impact(const std::vector<int>& cut) {
  Impact im;
  if (!ana_data_.is_object()) {
    if (!ana_req_.valid()) ana_req_ = fetch("/v1/data/ana");
    im.loading = true;
    return im;
  }
  if (!ana_data_.contains("zones")) return im;
  std::set<std::string> keys;
  for (const int j : cut) keys.insert(trace_.f[size_t(j)].key);
  std::vector<const json*> zs;
  for (const auto& z : ana_data_["zones"])
    if (keys.count(z[0].get<std::string>()) || (z[1].is_string() && keys.count(z[1].get<std::string>()))) zs.push_back(&z);
  im.zones = int(zs.size());
  const auto inz = [&](double x, double y) {
    for (const auto* z : zs) {
      const auto& b = (*z)[2];
      if (x < b[0].get<double>() || x > b[2].get<double>() || y < b[1].get<double>() || y > b[3].get<double>()) continue;
      for (const auto& ring : (*z)[3])
        if (in_ring(ring, x, y)) return true;
    }
    return false;
  };
  if (zs.empty()) return im;
  for (const auto* z : zs) im.polys.push_back(z);
  if (webcards_.is_object() && webcards_.contains("wx")) {
    const auto& cols = webcards_["wx"]["cols"];
    size_t ilon = 2, ilat = 3, ipop = 4;
    for (size_t i = 0; i < cols.size(); ++i) {
      if (cols[i] == "lon") ilon = i;
      if (cols[i] == "lat") ilat = i;
      if (cols[i] == "pop") ipop = i;
    }
    for (const auto& [id, r] : webcards_["wx"]["w"].items())
      if (r[ilon].is_number() && inz(r[ilon].get<double>(), r[ilat].get<double>())) {
        im.pop += r[ipop].is_number() ? r[ipop].get<double>() : 0;
        im.wards++;
      }
  } else {
    webcard("");
  }
  const auto& poi = ana_data_["poi"];
  for (const auto& p : poi["p"])
    if (p.size() > 4 && inz(p[0].get<double>() / 1e5, p[1].get<double>() / 1e5)) im.health.push_back(p[4].is_string() ? p[4].get<std::string>() : "Clinic");
  for (const auto& w : ana_data_["works"])
    if (inz(w[0].get<double>(), w[1].get<double>())) im.works++;
  return im;
}

void App::ana_fail(int i, int edge, const std::string& label, const std::string& sub_in) {
  if (!ana_ready()) return;
  const auto& d = trace_;
  if (ana_base_.empty()) ana_base_ = ana_reach(-1, -1);
  const auto after = edge >= 0 ? ana_reach(-1, edge) : ana_reach(i, -1);
  std::vector<int> cut;
  for (size_t j = 0; j < d.f.size(); ++j)
    if (int(j) != i && ana_base_[j] && !after[j]) cut.push_back(int(j));
  Ana a;
  a.kind = "fail";
  a.root = i;
  a.edge = edge;
  a.title_label = label;
  a.kicker = "WHAT FAILS \xc2\xb7 MAPPED GRID";
  a.title = edge >= 0 ? "If the " + label + " line fails" : "If " + fac_name(i) + " fails";
  a.sub = edge >= 0 ? sub_in : fac_line(i);
  if (edge < 0) a.nodes.push_back(ana_node(i, rgb(255, 80, 80), 10));
  for (const int j : cut) a.nodes.push_back(ana_node(j, rgb(255, 120, 90), 5.5f));
  if (edge >= 0) a.edges.push_back({edge, rgb(255, 80, 80), 6});
  double mw = 0;
  for (const int j : cut)
    if (d.f[size_t(j)].kind != 0) mw += d.f[size_t(j)].mw;
  if (edge < 0 && d.f[size_t(i)].kind != 0) mw += d.f[size_t(i)].mw;
  std::vector<int> hit = cut;
  if (edge < 0) hit.push_back(i);
  const Impact im = ana_impact(hit);
  a.polys = im.polys;
  a.stats = {{num(double(cut.size())), "Cut off"},
             {im.loading ? "\xe2\x80\xa6" : im.pop > 0 ? num(std::max(1000.0, std::round(im.pop / 1000) * 1000)) : "0", "People (est.)"},
             {mw > 0 ? num(mw) : "0", "MW stranded"}};
  if (cut.empty()) {
    a.note = std::string("Nothing is cut off. The mapped grid has another route around ") + (edge >= 0 ? "this line" : "it") +
             " to a power station of 20 MW or more.";
  } else if (im.loading) {
    a.note = "Working out service areas and people\xe2\x80\xa6";
  } else {
    a.note = num(im.zones) + " inferred service area" + (im.zones == 1 ? " loses" : "s lose") + " supply" +
             (im.wards ? ", about " + num(im.pop) + " people in " + num(im.wards) + " ward" + (im.wards == 1 ? "" : "s") : std::string()) +
             ". Inside them: " + num(double(im.health.size())) + " clinic" + (im.health.size() == 1 ? "" : "s") + " and hospitals, " +
             num(im.works) + " water, sewage or pump works.";
    if (!im.health.empty()) {
      std::string h;
      for (size_t k = 0; k < im.health.size() && k < 12; ++k) h += (k ? ", " : "") + im.health[k];
      a.rows.push_back({"Clinics and hospitals inside", h + (im.health.size() > 12 ? " and more" : "")});
    }
  }
  a.list_head = "Cut off from every mapped power station";
  auto list = cut;
  std::sort(list.begin(), list.end(), [&](int x, int y) { return d.f[size_t(x)].kv > d.f[size_t(y)].kv; });
  for (size_t k = 0; k < list.size() && k < 40; ++k) {
    const auto& f = d.f[size_t(list[k])];
    a.items.push_back({list[k], -1, fac_name(list[k]), (f.kv > 0 ? num(f.kv) + " kV" : "kV?") + (f.mw > 0 ? " \xc2\xb7 " + num(f.mw) + " MW" : ""), rgb(255, 120, 90)});
  }
  if (cut.size() > 40) a.more = "and " + num(double(cut.size() - 40)) + " more in the CSV";
  a.csv_name = "if-fails-" + slug(edge >= 0 ? label : fac_name(i)) + ".csv";
  a.csv = {{"name", "kind", "kv", "mw", "operator", "lon", "lat"}};
  for (const int j : cut) {
    const auto& f = d.f[size_t(j)];
    a.csv.push_back({fac_name(j), f.kind == 0 ? "substation" : "power station", f.kv > 0 ? num(f.kv) : "", f.mw > 0 ? num(f.mw) : "", f.op,
                     std::to_string(f.lon), std::to_string(f.lat)});
  }
  a.csv.push_back({});
  a.csv.push_back({"Service areas affected", num(im.zones)});
  a.csv.push_back({"People in those areas (est.)", num(im.pop)});
  a.csv.push_back({"Clinics and hospitals", num(double(im.health.size()))});
  a.csv.push_back({"Water and sewage works", num(im.works)});
  a.csv.push_back({"Source: OpenStreetMap grid graph (ODbL) with inferred joins; inferred service areas; Stats SA ward estimates 2022. Topology only: no load flow, no protection, no backup feeders."});
  a.back = edge < 0 ? i : -1;
  a.src = "Topology only: it removes this one from the mapped network and checks what can still reach a power station of 20 MW or more. Real "
          "outages depend on protection, backup feeders and load, and lines missing from OpenStreetMap can make the result look worse than it is.";
  const bool refit = !ana_ || ana_->kind != "fail" || ana_->root != i || ana_->edge != edge;
  ana_show(std::move(a));
  if (!cut.empty() && refit) ana_fit();
}

void App::ana_path(int s, int t) {
  if (!ana_ready()) return;
  const auto& d = trace_;
  const auto r = ana_dij(s, t);
  Ana a;
  a.kind = "path";
  a.kicker = "SHORTEST PATH ALONG MAPPED LINES";
  a.title = fac_name(s) + " \xe2\x86\x92 " + fac_name(t);
  std::vector<int> nodes, edges;
  if (!std::isfinite(r.dist[size_t(t)]) || !ana_route(r, s, t, nodes, edges)) {
    a.kicker = "PATH";
    a.note = "No mapped connection between these two. They sit on separate pieces of the mapped grid, usually because a line is missing from OpenStreetMap.";
    ana_show(std::move(a));
    return;
  }
  double km = 0, min_kv = 1e9;
  int inf = 0;
  for (const int ei : edges) {
    const auto& e = d.e[size_t(ei)];
    km += e.km;
    if (e.inf) ++inf;
    if (e.kv > 0) min_kv = std::min(min_kv, e.kv);
  }
  for (size_t k = 0; k < nodes.size(); ++k) {
    const bool end = k == 0 || k + 1 == nodes.size();
    a.nodes.push_back(ana_node(nodes[k], end ? rgb(125, 249, 255) : rgb(255, 255, 255), end ? 9 : 5));
  }
  for (const int ei : edges) a.edges.push_back({ei, rgb(125, 249, 255), 5});
  a.stats = {{num(km), "km of line"}, {num(double(edges.size())), "Hops"}, {min_kv < 1e9 ? num(min_kv) + " kV" : "?", "Lowest voltage"}};
  if (inf) a.note = std::to_string(inf) + " of the links " + (inf == 1 ? "is an inferred join." : "are inferred joins.");
  a.csv_name = "path-" + slug(fac_name(s)) + "-to-" + slug(fac_name(t)) + ".csv";
  a.csv = {{"step", "name", "kind", "kv", "lon", "lat", "link_kv", "link_km", "link_inferred"}};
  for (size_t k = 0; k < nodes.size(); ++k) {
    const auto& f = d.f[size_t(nodes[k])];
    const Trace::E* e = k ? &d.e[size_t(edges[k - 1])] : nullptr;
    a.items.push_back({nodes[k], -1, fac_name(nodes[k]),
                       e ? (e->kv > 0 ? num(e->kv) + " kV" : "kV?") + " \xc2\xb7 " + one(e->km) + " km" + (e->inf ? " \xc2\xb7 inferred" : "") : "start",
                       u32(kAccent)});
    a.csv.push_back({std::to_string(k), fac_name(nodes[k]), f.kind == 0 ? "substation" : "power station", f.kv > 0 ? num(f.kv) : "",
                     std::to_string(f.lon), std::to_string(f.lat), e ? num(e->kv) : "", e ? one(e->km) : "", e ? (e->inf ? "yes" : "no") : ""});
  }
  a.src = "Shortest by line length. Power does not follow one path in a meshed grid; this shows how the two are connected.";
  ana_show(std::move(a));
  ana_fit();
}

void App::ana_fed(int i) {
  if (!ana_ready()) return;
  const auto& d = trace_;
  const auto r = ana_dij(i, -1);
  std::vector<int> st;
  for (size_t j = 0; j < d.f.size(); ++j)
    if (int(j) != i && ana_src(int(j)) && r.dist[j] < 1200) st.push_back(int(j));
  std::sort(st.begin(), st.end(), [&](int x, int y) { return r.dist[size_t(x)] < r.dist[size_t(y)]; });
  if (st.size() > 6) st.resize(6);
  static const ImU32 C[] = {rgb(125, 249, 255), rgb(255, 196, 0), rgb(180, 140, 255), rgb(120, 230, 140), rgb(255, 140, 180), rgb(255, 160, 80)};
  Ana a;
  a.kind = "fed";
  a.kicker = "FED FROM \xc2\xb7 NEAREST LARGE STATIONS ALONG THE LINES";
  a.title = fac_name(i);
  a.sub = fac_line(i);
  a.nodes.push_back(ana_node(i, rgb(125, 249, 255), 9));
  a.csv_name = "fed-from-" + slug(fac_name(i)) + ".csv";
  a.csv = {{"rank", "power station", "mw", "km_along_lines", "hops", "lon", "lat"}};
  for (size_t k = 0; k < st.size(); ++k) {
    std::vector<int> nodes, edges;
    if (!ana_route(r, i, st[k], nodes, edges)) continue;
    double km = 0;
    for (const int ei : edges) km += d.e[size_t(ei)].km;
    a.nodes.push_back(ana_node(st[k], C[k], 8));
    for (const int ei : edges) a.edges.push_back({ei, C[k], k == 0 ? 5.0f : 3.2f});
    const auto& f = d.f[size_t(st[k])];
    a.items.push_back({st[k], -1, fac_name(st[k]), num(f.mw) + " MW \xc2\xb7 " + num(km) + " km \xc2\xb7 " + std::to_string(edges.size()) + " hops", C[k]});
    a.csv.push_back({std::to_string(k + 1), fac_name(st[k]), num(f.mw), one(km), std::to_string(edges.size()), std::to_string(f.lon), std::to_string(f.lat)});
  }
  if (a.items.empty()) a.note = "No power station of 20 MW or more is connected to this one on the mapped grid.";
  a.back = i;
  a.src = "The six nearest power stations of 20 MW or more, measured along mapped lines. In a meshed grid all of them can feed this point; nearer "
          "and bigger ones usually matter most.";
  ana_show(std::move(a));
  ana_fit();
}

// TR n: everything within n hops along the mapped lines
void App::ana_trace(int i, int hops) {
  if (!ana_ready()) return;
  const auto& d = trace_;
  std::vector<int> depth(d.f.size(), -1), q = {i};
  depth[size_t(i)] = 0;
  Ana a;
  a.kind = "trace";
  a.kicker = "TRACE \xc2\xb7 " + std::to_string(hops) + " HOPS ALONG MAPPED LINES";
  a.title = fac_name(i);
  a.sub = fac_line(i);
  for (size_t k = 0; k < q.size(); ++k) {
    const int x = q[k];
    if (depth[size_t(x)] >= hops) continue;
    for (const int ei : d.A[size_t(x)]) {
      const auto& e = d.e[size_t(ei)];
      const int j = e.a == x ? e.b : e.a;
      if (depth[size_t(j)] < 0) {
        depth[size_t(j)] = depth[size_t(x)] + 1;
        q.push_back(j);
        a.edges.push_back({ei, u32(style::volt(e.kv)), 4});
      }
    }
  }
  a.nodes.push_back(ana_node(i, rgb(125, 249, 255), 9));
  a.csv_name = "trace-" + slug(fac_name(i)) + ".csv";
  a.csv = {{"hop", "name", "kind", "kv", "mw", "lon", "lat"}};
  for (size_t k = 1; k < q.size(); ++k) {
    const auto& f = d.f[size_t(q[k])];
    a.nodes.push_back(ana_node(q[k], rgb(255, 255, 255), 5));
    if (a.items.size() < 60) a.items.push_back({q[k], -1, fac_name(q[k]), std::to_string(depth[size_t(q[k])]) + (depth[size_t(q[k])] == 1 ? " hop" : " hops") + (f.kv > 0 ? " \xc2\xb7 " + num(f.kv) + " kV" : ""), u32(kAccent)});
    a.csv.push_back({std::to_string(depth[size_t(q[k])]), fac_name(q[k]), f.kind == 0 ? "substation" : "power station", f.kv > 0 ? num(f.kv) : "", f.mw > 0 ? num(f.mw) : "",
                     std::to_string(f.lon), std::to_string(f.lat)});
  }
  a.stats = {{num(double(q.size() - 1)), "Reached"}, {std::to_string(hops), "Hops"}, {num(double(d.A[size_t(i)].size())), "Direct links"}};
  a.back = i;
  a.src = "Follows mapped lines and inferred joins outward from here, one hop per substation or station.";
  ana_show(std::move(a));
  ana_fit();
}

void App::ana_radius(double lon, double lat, double km, const std::string& label) {
  Ana a;
  a.kind = "rad";
  a.circle = true;
  a.clon = lon;
  a.clat = lat;
  a.ckm = km;
  a.kicker = "WITHIN " + num(km) + " KM";
  a.title = label.empty() ? "This spot" : label;
  char sb[64];
  std::snprintf(sb, sizeof sb, "%.3f\xc2\xb0 S %.3f\xc2\xb0 E", std::fabs(lat), lon);
  a.sub = sb;
  const auto K = [&](double x, double y) { return find::km_between(x, y, lon, lat) <= km; };
  // substations and power stations: from the network graph (the website counts what the grid layer holds)
  int subs = 0, pl = 0;
  double mw = 0;
  std::map<std::string, int> kv;
  std::vector<int> big;
  if (ana_ready(true)) {
    for (size_t i = 0; i < trace_.f.size(); ++i) {
      const auto& f = trace_.f[i];
      if (!K(f.lon, f.lat)) continue;
      if (f.kind == 0) {
        ++subs;
        const char* b = f.kv >= 400 ? "400 kV+" : f.kv >= 220 ? "220\xe2\x80\x93" "399 kV" : f.kv >= 88 ? "88\xe2\x80\x93" "219 kV" : f.kv > 0 ? "under 88 kV" : "kV not tagged";
        kv[b]++;
      } else {
        ++pl;
        mw += f.mw;
        big.push_back(int(i));
      }
    }
  }
  std::sort(big.begin(), big.end(), [&](int x, int y) { return trace_.f[size_t(x)].mw > trace_.f[size_t(y)].mw; });
  if (big.size() > 6) big.resize(6);
  for (const int j : big) a.nodes.push_back(ana_node(j, rgb(255, 196, 0), 6));
  double pop = 0;
  int nw = 0;
  if (webcards_.is_object() && webcards_.contains("wx")) {
    const auto& cols = webcards_["wx"]["cols"];
    size_t ilon = 2, ilat = 3, ipop = 4;
    for (size_t i = 0; i < cols.size(); ++i) {
      if (cols[i] == "lon") ilon = i;
      if (cols[i] == "lat") ilat = i;
      if (cols[i] == "pop") ipop = i;
    }
    for (const auto& [id, r] : webcards_["wx"]["w"].items())
      if (r[ilon].is_number() && K(r[ilon].get<double>(), r[ilat].get<double>())) {
        pop += r[ipop].is_number() ? r[ipop].get<double>() : 0;
        ++nw;
      }
  } else {
    webcard("");
  }
  std::map<std::string, int> pc;
  int works = 0;
  if (ana_data_.is_object() && ana_data_.contains("poi")) {
    const auto& C = ana_data_["poi"]["C"];
    for (const auto& p : ana_data_["poi"]["p"]) {
      const double y = p[1].get<double>() / 1e5;
      if (std::fabs(y - lat) * 111 > km) continue;
      if (K(p[0].get<double>() / 1e5, y)) pc[C[p[2].get<size_t>()].get<std::string>()]++;
    }
    for (const auto& w : ana_data_["works"])
      if (K(w[0].get<double>(), w[1].get<double>())) ++works;
  } else if (!ana_req_.valid()) {
    ana_req_ = fetch("/v1/data/ana");
  }
  a.stats = {{num(std::round(pop / 100) * 100), "People (est.)"}, {num(subs), "Substations"}, {mw > 0 ? num(mw) : "0", "MW of stations"}};
  std::string kvs;
  for (const auto& [k, v] : kv) kvs += (kvs.empty() ? "" : " \xc2\xb7 ") + k + " \xc2\xb7 " + std::to_string(v);
  a.rows.push_back({"Substations by voltage", kvs.empty() ? "none mapped" : kvs});
  std::string bl;
  for (size_t k = 0; k < big.size() && k < 3; ++k) bl += (k ? ", " : "") + fac_name(big[k]);
  a.rows.push_back({"Power stations", pl ? num(pl) + (bl.empty() ? "" : " \xc2\xb7 biggest " + bl) : "none mapped"});
  a.rows.push_back({"Water, sewage and pump works", works ? num(works) : "none mapped"});
  static const std::pair<const char*, const char*> POIG[] = {{"health", "Clinics and hospitals"}, {"education", "Schools and colleges"},
                                                             {"safety", "Police, courts and fire"}, {"government", "Government offices"},
                                                             {"transport", "Stations and terminals"}};
  for (const auto& [k, l] : POIG)
    if (pc.count(k)) a.rows.push_back({l, num(pc[k])});
  a.radius_chips = true;
  a.csv_name = "within-" + num(km) + "km-" + slug(label.empty() ? "point" : label) + ".csv";
  a.csv = {{"measure", "value"}, {"centre lon", std::to_string(lon)}, {"centre lat", std::to_string(lat)}, {"radius km", num(km)},
           {"substations", num(subs)}, {"power stations", num(pl)}, {"power station MW (tagged)", num(mw)},
           {"people (est., wards whose centre is inside)", num(pop)}, {"wards", num(nw)}, {"water, sewage and pump works", num(works)}};
  for (const auto& [k, v] : kv) a.csv.push_back({"substations " + k, num(v)});
  for (const auto& [k, v] : pc) a.csv.push_back({k, num(v)});
  a.src = "People count wards whose centre falls inside the circle, so edges are approximate. Stations, substations and works: \xc2\xa9 OpenStreetMap contributors.";
  const bool refit = !ana_ || ana_->kind != "rad" || ana_->ckm != km || ana_->clon != lon;
  ana_show(std::move(a));
  if (refit) ana_fit();
}

// grid islands and critical single lines (bridges), from one iterative DFS
const App::Bridges& App::ana_bridges() {
  if (ana_br_) return *ana_br_;
  const auto& d = trace_;
  const size_t N = d.f.size();
  Bridges R;
  std::vector<int> tin(N, -1), low(N, 0), sz(N, 0), sr(N, 0), pe(N, -1);
  R.comp.assign(N, -1);
  R.tin.assign(N, -1);
  R.ord.assign(N, 0);
  int t = 0;
  for (size_t s = 0; s < N; ++s) {
    if (tin[s] >= 0) continue;
    const int ci = int(R.comps.size());
    R.comps.push_back({});
    auto& cm = R.comps.back();
    std::vector<std::pair<int, size_t>> st = {{int(s), 0}};
    tin[s] = low[s] = t;
    R.ord[size_t(t++)] = int(s);
    R.comp[s] = ci;
    while (!st.empty()) {
      auto& top = st.back();
      const int i = top.first;
      if (top.second < d.A[size_t(i)].size()) {
        const int ei = d.A[size_t(i)][top.second++];
        if (ei == pe[size_t(i)]) continue;
        const auto& e = d.e[size_t(ei)];
        const int j = e.a == i ? e.b : e.a;
        if (tin[size_t(j)] < 0) {
          tin[size_t(j)] = low[size_t(j)] = t;
          R.ord[size_t(t++)] = j;
          pe[size_t(j)] = ei;
          R.comp[size_t(j)] = ci;
          st.push_back({j, 0});
        } else if (tin[size_t(j)] < low[size_t(i)]) {
          low[size_t(i)] = tin[size_t(j)];
        }
      } else {
        st.pop_back();
        sz[size_t(i)] += 1;
        if (ana_src(i)) {
          sr[size_t(i)] += 1;
          cm.src++;
          cm.mw += d.f[size_t(i)].mw;
        }
        cm.n++;
        cm.nodes.push_back(i);
        if (!st.empty()) {
          const int p = st.back().first;
          if (low[size_t(i)] < low[size_t(p)]) low[size_t(p)] = low[size_t(i)];
          sz[size_t(p)] += sz[size_t(i)];
          sr[size_t(p)] += sr[size_t(i)];
          if (low[size_t(i)] > tin[size_t(p)]) R.br.push_back({pe[size_t(i)], p, i});
        }
      }
    }
  }
  R.main = 0;
  for (size_t k = 0; k < R.comps.size(); ++k)
    if (R.comps[k].n > R.comps[size_t(R.main)].n) R.main = int(k);
  for (auto& b : R.br) {
    const auto& cm = R.comps[size_t(R.comp[size_t(b.c)])];
    b.cut = sr[size_t(b.c)] == 0 ? sz[size_t(b.c)] : (cm.src - sr[size_t(b.c)] == 0 ? cm.n - sz[size_t(b.c)] : 0);
    b.ci = R.comp[size_t(b.c)];
  }
  R.tin = tin;
  std::vector<Bridges::Br> keep;
  for (const auto& b : R.br)
    if (b.cut > 0 && R.comps[size_t(b.ci)].src > 0) keep.push_back(b);
  std::sort(keep.begin(), keep.end(), [](const auto& x, const auto& y) { return x.cut > y.cut; });
  R.br = std::move(keep);
  ana_br_ = std::move(R);
  return *ana_br_;
}

void App::ana_critical() {
  if (!ana_ready()) return;
  const auto& R = ana_bridges();
  const auto& d = trace_;
  Ana a;
  a.kind = "crit";
  a.kicker = "CRITICAL SINGLE LINES \xc2\xb7 WHOLE MAPPED GRID";
  a.title = "Lines with no mapped backup";
  int ten = 0, mx = 0;
  for (const auto& b : R.br) {
    if (b.cut >= 10) ++ten;
    mx = std::max(mx, b.cut);
  }
  a.stats = {{num(double(R.br.size())), "Single points"}, {num(ten), "Cut off 10+"}, {num(mx), "Largest cut"}};
  a.list_head = "Worst 60 \xc2\xb7 open one to see what it cuts off";
  a.csv_name = "critical-single-lines.csv";
  a.csv = {{"rank", "line", "kv", "km", "inferred", "substations_and_stations_cut_off", "lon", "lat"}};
  for (size_t k = 0; k < R.br.size(); ++k) {
    const auto& b = R.br[k];
    const auto& e = d.e[size_t(b.ei)];
    const std::string nm = fac_name(b.p) + " \xe2\x80\x93 " + fac_name(b.c);
    const ImU32 c = b.cut >= 10 ? rgb(255, 60, 60) : b.cut >= 3 ? rgb(255, 150, 40) : rgb(255, 220, 90);
    if (k < 60) {
      a.edges.push_back({b.ei, c, b.cut >= 10 ? 6.0f : 4.0f});
      a.items.push_back({-1, int(k), nm, (e.kv > 0 ? num(e.kv) + " kV" : "kV?") + " \xc2\xb7 " + one(e.km) + " km \xc2\xb7 cuts off " + num(b.cut) + (e.inf ? " \xc2\xb7 inferred" : ""), c});
    }
    const auto& f = d.f[size_t(b.c)];
    a.csv.push_back({std::to_string(k + 1), nm, e.kv > 0 ? num(e.kv) : "", one(e.km), e.inf ? "yes" : "no", num(b.cut), std::to_string(f.lon), std::to_string(f.lat)});
  }
  a.src = "A single line whose loss separates substations from every mapped power station of 20 MW or more (a bridge in the network graph). Many are "
          "radial feeders that really are single, others are lines missing from OpenStreetMap.";
  ana_show(std::move(a));
  fly_to(25, -29, 5.4);
}

void App::ana_islands() {
  if (!ana_ready()) return;
  const auto& R = ana_bridges();
  const auto& d = trace_;
  std::vector<int> isl;
  int lone = 0;
  for (size_t k = 0; k < R.comps.size(); ++k) {
    if (int(k) == R.main) continue;
    if (R.comps[k].n >= 2) isl.push_back(int(k));
    else ++lone;
  }
  std::sort(isl.begin(), isl.end(), [&](int x, int y) {
    const auto &a = R.comps[size_t(x)], &b = R.comps[size_t(y)];
    return a.n != b.n ? a.n > b.n : a.mw > b.mw;
  });
  const auto big = [&](const Bridges::Comp& c) {
    int m = c.nodes[0];
    for (const int j : c.nodes)
      if (d.f[size_t(j)].kv > d.f[size_t(m)].kv) m = j;
    return m;
  };
  Ana a;
  a.kind = "isl";
  a.kicker = "GRID ISLANDS \xc2\xb7 PIECES NOT JOINED TO THE MAIN GRID";
  a.title = num(double(isl.size())) + " separate pieces";
  a.sub = "plus " + num(lone) + " substations and stations not joined to any mapped line";
  int in_pieces = 0, gen = 0;
  for (const int k : isl) {
    const auto& c = R.comps[size_t(k)];
    in_pieces += c.n;
    if (c.src) ++gen;
    for (const int j : c.nodes) a.nodes.push_back(ana_node(j, c.src ? rgb(120, 230, 140) : rgb(255, 176, 32), c.n >= 10 ? 5.0f : 3.5f));
  }
  a.stats = {{num(100.0 * R.comps[size_t(R.main)].n / double(d.f.size())) + "%", "Nodes in the main grid"}, {num(in_pieces), "Nodes in pieces"}, {num(gen), "Pieces with generation"}};
  a.list_head = "Biggest 40";
  a.csv_name = "grid-islands.csv";
  a.csv = {{"rank", "largest_node", "nodes", "power_stations_20mw", "mw", "lon", "lat"}};
  for (size_t k = 0; k < isl.size(); ++k) {
    const auto& c = R.comps[size_t(isl[k])];
    const int j = big(c);
    if (k < 40)
      a.items.push_back({j, -1, fac_name(j), num(c.n) + (c.n > 1 ? " nodes" : " node") + (c.src ? " \xc2\xb7 " + num(c.mw) + " MW own generation" : " \xc2\xb7 no power station"),
                         c.src ? rgb(120, 230, 140) : rgb(255, 176, 32)});
    const auto& f = d.f[size_t(j)];
    a.csv.push_back({std::to_string(k + 1), fac_name(j), num(c.n), num(c.src), num(c.mw), std::to_string(f.lon), std::to_string(f.lat)});
  }
  a.src = "Amber pieces have no mapped power station: nearly always a line missing from OpenStreetMap rather than a real island. Green ones have their "
          "own generation (mines, smelters, municipal plants, or neighbouring grids).";
  ana_show(std::move(a));
  fly_to(25, -29, 5.4);
}

// totals in the current view: line km by voltage, substations, MW by fuel, people
void App::ana_view() {
  double w, s, e, n;
  cam_.to_world(free_left(), free_bottom(), w, s);
  cam_.to_world(free_right(), free_top(), e, n);
  const double W = geo::lon_of(w), S = geo::lat_of(s), E = geo::lon_of(e), N = geo::lat_of(n);
  const auto inb = [&](double x, double y) { return x >= W && x <= E && y >= S && y <= N; };
  static const char* const B[] = {"400 kV and up", "220 to 399 kV", "88 to 219 kV", "44 to 87 kV", "under 44 kV", "voltage not tagged"};
  const auto band = [](double v) { return v >= 400 ? 0 : v >= 220 ? 1 : v >= 88 ? 2 : v >= 44 ? 3 : v > 0 ? 4 : 5; };
  double km[6] = {0, 0, 0, 0, 0, 0};
  int subs = 0, pl = 0;
  double mw = 0;
  std::map<std::string, double> fu;
  if (ana_ready(true)) {
    for (const auto& ed : trace_.e) {
      const auto& g = trace_.g[size_t(ed.g)];
      for (size_t k = 1; k < g.size(); ++k) {
        const double mx = (g[k - 1][0] + g[k][0]) / 2, my = (g[k - 1][1] + g[k][1]) / 2;
        if (inb(mx, my)) km[band(ed.kv)] += find::km_between(g[k - 1][0], g[k - 1][1], g[k][0], g[k][1]);
      }
    }
    for (const auto& f : trace_.f)
      if (inb(f.lon, f.lat)) {
        if (f.kind == 0) ++subs;
      }
  }
  // stations and fuels from what the grid layer draws (it carries the fuel)
  for (const auto& r : map_->drawn_facilities()) {
    const auto& f = r.feature();
    if (f.str("kind") != "power_station") continue;
    const double x = geo::lon_of(r.wx), y = geo::lat_of(r.wy);
    if (!inb(x, y)) continue;
    ++pl;
    const double m = f.num("mw").value_or(0);
    mw += m;
    std::string k = f.str("fuel");
    fu[k.empty() ? "not tagged" : k] += m;
  }
  if (pl == 0 && !trace_.f.empty())
    for (const auto& f : trace_.f)
      if (f.kind != 0 && inb(f.lon, f.lat)) {
        ++pl;
        mw += f.mw;
      }
  double pop = 0;
  if (webcards_.is_object() && webcards_.contains("wx")) {
    const auto& cols = webcards_["wx"]["cols"];
    size_t ilon = 2, ilat = 3, ipop = 4;
    for (size_t i = 0; i < cols.size(); ++i) {
      if (cols[i] == "lon") ilon = i;
      if (cols[i] == "lat") ilat = i;
      if (cols[i] == "pop") ipop = i;
    }
    for (const auto& [id, r] : webcards_["wx"]["w"].items())
      if (r[ilon].is_number() && inb(r[ilon].get<double>(), r[ilat].get<double>())) pop += r[ipop].is_number() ? r[ipop].get<double>() : 0;
  } else {
    webcard("");
  }
  Ana a;
  a.kind = "view";
  a.kicker = "TOTALS IN THIS VIEW";
  const double tot = km[0] + km[1] + km[2] + km[3] + km[4] + km[5];
  a.title = num(tot) + " km of power line";
  a.stats = {{num(subs), "Substations"}, {num(mw), "MW of stations"}, {webcards_.contains("wx") ? num(std::round(pop / 1000) * 1000) : "\xe2\x80\xa6", "People (est.)"}};
  const double mx = std::max({1.0, km[0], km[1], km[2], km[3], km[4], km[5]});
  static const double kvs[] = {450, 300, 132, 66, 22, 0};
  for (int k = 0; k < 6; ++k) a.bars.push_back({B[k], km[k] / mx, num(km[k]), u32(style::volt(kvs[k]))});
  std::vector<std::pair<std::string, double>> fs(fu.begin(), fu.end());
  std::sort(fs.begin(), fs.end(), [](const auto& x, const auto& y) { return x.second > y.second; });
  std::string fl;
  for (size_t k = 0; k < fs.size() && k < 8; ++k)
    if (fs[k].second > 0) fl += (fl.empty() ? "" : " \xc2\xb7 ") + fs[k].first + " " + num(fs[k].second) + " MW";
  if (!fs.empty()) a.rows.push_back({"Station capacity by fuel (as tagged)", fl.empty() ? "no capacity tagged" : fl});
  a.recount = true;
  a.csv_name = "totals-in-view.csv";
  a.csv = {{"measure", "value"}, {"west", std::to_string(W)}, {"south", std::to_string(S)}, {"east", std::to_string(E)}, {"north", std::to_string(N)}};
  for (int k = 0; k < 6; ++k) a.csv.push_back({std::string("line km ") + B[k], one(km[k])});
  a.csv.push_back({"substations", num(subs)});
  a.csv.push_back({"power stations", num(pl)});
  a.csv.push_back({"MW tagged", num(mw)});
  for (const auto& [k, v] : fs) a.csv.push_back({"MW " + k, num(v)});
  a.csv.push_back({"people (est.)", num(pop)});
  a.src = "Counts what is drawn from OpenStreetMap inside the visible map. People count wards whose centre is in view.";
  ana_show(std::move(a));
}

void App::ana_near() {
  if (!near_.is_object()) {
    if (!near_req_.valid()) near_req_ = fetch("/v1/data/ana-near");
    Ana a;
    a.kind = "nears";
    a.kicker = "NEAR LINES OF 220 KV AND UP \xc2\xb7 WHOLE COUNTRY";
    a.title = "Plots and farms near big lines";
    a.note = "Loading the plots near big lines\xe2\x80\xa6";
    ana_show(std::move(a));
    return;
  }
  if (!near_.contains("rows")) return;
  struct M {
    int cr = 0, f2 = 0, f5 = 0;
    double v = 0;
  };
  std::map<std::string, M> by;
  int cr = 0, f2 = 0, f5 = 0;
  double v2 = 0, ha2 = 0;
  for (const auto& r : near_["rows"]) {
    const std::string m = r[11].is_string() ? r[11].get<std::string>() : "";
    auto& e = by[m];
    const double kmv = r[8].is_number() ? r[8].get<double>() : 99;
    const bool farm = r[6].is_number() && r[6].get<int>() != 0;
    if (kmv == 0) {
      ++cr;
      ++e.cr;
    }
    if (farm && kmv <= 2) {
      ++f2;
      ++e.f2;
      const double val = r[10].is_number() ? r[10].get<double>() : 0;
      v2 += val;
      ha2 += r[7].is_number() ? r[7].get<double>() : 0;
      e.v += val;
    }
    if (farm && kmv <= 5) {
      ++f5;
      ++e.f5;
    }
  }
  std::vector<std::pair<std::string, M>> top(by.begin(), by.end());
  std::sort(top.begin(), top.end(), [](const auto& x, const auto& y) { return x.second.f2 > y.second.f2; });
  if (top.size() > 25) top.resize(25);
  Ana a;
  a.kind = "nears";
  a.kicker = "NEAR LINES OF 220 KV AND UP \xc2\xb7 WHOLE COUNTRY";
  a.title = "Plots and farms near big lines";
  a.stats = {{num(cr), "Plots crossed"}, {num(f2), "Farms within 2 km"}, {num(f5), "Farms within 5 km"}};
  a.rows.push_back({"Farms within 2 km", num(ha2) + " ha" + (v2 > 0 ? " \xc2\xb7 " + rand_short(v2) + " on parsed rolls" : "")});
  a.list_head = "Municipalities with most farms within 2 km";
  for (const auto& [m, e] : top) {
    std::string name = m;
    if (fdata_)
      if (const auto* mu = fdata_->muni(m)) name = mu->name;
    a.items.push_back({-1, -1, name, num(e.f2) + " farms \xc2\xb7 " + num(e.cr) + " crossed" + (e.v > 0 ? " \xc2\xb7 " + rand_short(e.v) : ""), u32(kAccent)});
  }
  a.show_near = true;
  a.csv_name = "plots-near-big-lines.csv";
  a.csv = {{"sg21", "name", "parcel", "portion", "farm", "ha", "km_to_line", "line_kv", "roll_value", "municipality", "lon", "lat"}};
  const auto s = [](const json& v) { return v.is_string() ? v.get<std::string>() : v.is_number() ? (std::fabs(v.get<double>() - std::round(v.get<double>())) < 1e-9 ? std::to_string(v.get<long>()) : std::to_string(v.get<double>())) : std::string(); };
  for (const auto& r : near_["rows"])
    a.csv.push_back({s(r[2]), s(r[3]), s(r[4]), s(r[5]), r[6].is_number() && r[6].get<int>() ? "yes" : "no", s(r[7]), s(r[8]), s(r[9]), s(r[10]), s(r[11]), s(r[0]), s(r[1])});
  a.src = "Existing lines only: planned Eskom corridors (TDP) are not public as data. Distances are from the plot edge to the mapped line.";
  ana_show(std::move(a));
}

// ------------------------------------------------------------------ the panel

void App::ui_panel_analyse() {
  if (close_button()) {
    panel_ = Panel::None;
    ana_.reset();
    return;
  }
  if (!trace_.f.empty() || trace_req_.valid()) {
  } else {
    ana_ready(true);
  }
  auto* dl = ImGui::GetWindowDrawList();
  if (!ana_) {
    card_head("ANA", kAccent, "ANALYSE", "Grid analysis and map tools",
              !trace_.f.empty() ? "On the mapped network: " + num(double(trace_.f.size())) + " substations and stations, " + num(double(trace_.e.size())) + " links"
                                : std::string("The network map is loading"),
              "");
    section(font_mono_, "WHOLE COUNTRY");
    ImGui::PushFont(font_mono_);
    if (chip("Critical single lines", false, ImVec2(0, 24))) ana_critical();
    ImGui::SameLine(0, 4);
    if (chip("Grid islands", false, ImVec2(0, 24))) ana_islands();
    if (chip("Totals in this view", false, ImVec2(0, 24))) ana_view();
    ImGui::SameLine(0, 4);
    if (chip("Plots and farms near big lines", false, ImVec2(0, 24))) ana_near();
    ImGui::PopFont();
    section(font_mono_, "ONE PLACE");
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(col(kMuted), "Open a substation or power station for If this fails, Fed from, Path to and Within 50 km. "
                                    "Right-click anywhere (or press W) for Within 50 km of that spot.");
    ImGui::PopTextWrapPos();
    section(font_mono_, "MAP TOOLS");
    ImGui::PushFont(font_mono_);
    if (chip("Save map as PNG", false, ImVec2(0, 24))) png();
    ImGui::SameLine(0, 4);
    if (chip("Presentation mode \xc2\xb7 Shift P", false, ImVec2(0, 24))) set_present(true);
    if (chip(cb_safe_ ? "\xe2\x9c\x93 Colour-blind safe line colours" : "Colour-blind safe line colours", cb_safe_, ImVec2(0, 24))) set_cb_safe(!cb_safe_);
    ImGui::PopFont();
    return;
  }
  Ana& a = *ana_;
  ImGui::PushFont(font_mono_);
  ImGui::TextColored(col(kMuted), "%s", a.kicker.c_str());
  ImGui::PopFont();
  ImGui::PushFont(font_title_);
  ImGui::PushTextWrapPos(0);
  ImGui::TextUnformatted(a.title.c_str());
  ImGui::PopTextWrapPos();
  ImGui::PopFont();
  if (!a.sub.empty()) ImGui::TextColored(col(kMuted), "%s", a.sub.c_str());
  if (a.radius_chips) {
    ImGui::PushFont(font_mono_);
    for (const double r : {10.0, 25.0, 50.0, 100.0}) {
      if (r != 10.0) ImGui::SameLine(0, 4);
      if (chip((num(r) + " km").c_str(), a.ckm == r, ImVec2(64, 22))) {
        ana_radius(a.clon, a.clat, r, a.title);
        ImGui::PopFont();
        return;
      }
    }
    ImGui::PopFont();
  }
  ImGui::Spacing();
  if (!a.stats.empty()) {
    const float w = ImGui::GetContentRegionAvail().x, cw = (w - 12) / 3;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    for (size_t k = 0; k < a.stats.size() && k < 3; ++k) {
      const float x = p.x + float(k) * (cw + 6);
      dl->AddRect(ImVec2(x, p.y), ImVec2(x + cw, p.y + 54), u32(kLine), 5);
      dl->AddText(font_title_, 19, ImVec2(x + 8, p.y + 6), u32(kInk), a.stats[k].first.c_str());
      dl->AddText(font_small_, 11.5f, ImVec2(x + 8, p.y + 34), u32(kMuted), a.stats[k].second.c_str());
    }
    ImGui::Dummy(ImVec2(w, 60));
  }
  if (!a.note.empty()) {
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(col(kMuted), "%s", a.note.c_str());
    ImGui::PopTextWrapPos();
  }
  if (!a.bars.empty()) {
    section(font_mono_, "LINE LENGTH BY VOLTAGE");
    for (const auto& b : a.bars) {
      const ImVec2 p = ImGui::GetCursorScreenPos();
      const float w = ImGui::GetContentRegionAvail().x;
      dl->AddText(font_small_, 12, p, u32(kInk), b.label.c_str());
      const float bx = p.x + 124, bw = w - 124 - 70;
      dl->AddRectFilled(ImVec2(bx, p.y + 4), ImVec2(bx + std::max(1.0f, bw * float(b.share)), p.y + 12), b.c, 2);
      const float tw = font_mono_->CalcTextSizeA(11, FLT_MAX, 0, b.value.c_str()).x;
      dl->AddText(font_mono_, 11, ImVec2(p.x + w - tw, p.y + 1), u32(kMuted), b.value.c_str());
      ImGui::Dummy(ImVec2(w, 18));
    }
  }
  for (const auto& [k, v] : a.rows) kv_wrap(k.c_str(), v);
  if (!a.items.empty()) {
    if (!a.list_head.empty()) section(font_mono_, a.list_head.c_str());
    int open_br = -1, go = -1;
    for (size_t k = 0; k < a.items.size(); ++k) {
      const auto& it = a.items[k];
      ImGui::PushID(int(k));
      const ImVec2 p = ImGui::GetCursorScreenPos();
      const float w = ImGui::GetContentRegionAvail().x;
      if (ImGui::Selectable("##it", ana_focus_ == it.node && it.node >= 0, 0, ImVec2(w, 34))) {
        if (it.br >= 0) open_br = it.br;
        else if (it.node >= 0) go = it.node;
      }
      dl->AddCircle(ImVec2(p.x + 7, p.y + 17), 5, it.c, 0, 2);
      dl->AddText(ImVec2(p.x + 20, p.y + 1), u32(kInk), it.name.c_str());
      dl->AddText(font_small_, 11.5f, ImVec2(p.x + 20, p.y + 18), u32(kMuted), it.meta.c_str());
      ImGui::PopID();
    }
    if (!a.more.empty()) ImGui::TextColored(col(kFaint), "%s", a.more.c_str());
    if (go >= 0) {
      ana_focus_ = go;
      fly_to(trace_.f[size_t(go)].lon, trace_.f[size_t(go)].lat, std::max(cam_.zoom, 10.5));
    }
    if (open_br >= 0 && ana_br_ && size_t(open_br) < ana_br_->br.size()) {
      const auto b = ana_br_->br[size_t(open_br)];
      const auto& e = trace_.e[size_t(b.ei)];
      const std::string nm = fac_name(b.p) + " \xe2\x80\x93 " + fac_name(b.c);
      ana_fail(-1, b.ei, nm, (e.kv > 0 ? num(e.kv) + " kV" : "kV not tagged") + " \xc2\xb7 " + one(e.km) + " km" + (e.inf ? " \xc2\xb7 inferred join" : "") + " \xc2\xb7 " + num(b.cut) + " cut off");
      return;
    }
  }
  ImGui::Spacing();
  ImGui::PushFont(font_mono_);
  if (!a.nodes.empty() || !a.edges.empty() || a.circle) {
    if (chip("Fit to result", false, ImVec2(0, 24))) ana_fit();
    ImGui::SameLine(0, 4);
  }
  if (a.recount) {
    if (chip("Recount for the current view", false, ImVec2(0, 24))) {
      ImGui::PopFont();
      ana_view();
      return;
    }
    ImGui::SameLine(0, 4);
  }
  if (a.show_near) {
    if (chip("Show on the map", false, ImVec2(0, 24)) && !lstate_.shows("x:near") && avail_.count("x:near")) {
      lstate_.add("x:near");
      apply_layers();
    }
    ImGui::SameLine(0, 4);
  }
  if (!a.csv.empty() && chip(a.show_near ? "Export all as CSV" : "Export CSV", false, ImVec2(0, 24))) {
    std::string t;
    for (const auto& r : a.csv) {
      for (size_t k = 0; k < r.size(); ++k) {
        std::string c = r[k];
        if (c.find_first_of(",\"\n") != std::string::npos) {
          std::string q = "\"";
          for (char ch : c) q += ch == '"' ? std::string("\"\"") : std::string(1, ch);
          c = q + "\"";
        }
        t += (k ? "," : "") + c;
      }
      t += "\n";
    }
    ImGui::SetClipboardText(t.c_str());
    toast(std::to_string(a.csv.size()) + " rows copied as CSV (" + a.csv_name + ")");
  }
  if (a.back >= 0) {
    ImGui::SameLine(0, 4);
    if (chip(trace_.f[size_t(a.back)].kind == 0 ? "Back to substation" : "Back to station", false, ImVec2(0, 24))) {
      const auto& f = trace_.f[size_t(a.back)];
      ana_.reset();
      panel_ = Panel::None;
      fly_to(f.lon, f.lat, std::max(cam_.zoom, 11.0));
    }
  }
  ImGui::SameLine(0, 4);
  if (chip("Analyse", false, ImVec2(0, 24))) ana_.reset();
  ImGui::PopFont();
  ImGui::Spacing();
  ImGui::PushFont(font_small_);
  ImGui::PushTextWrapPos(0);
  if (!a.src.empty()) ImGui::TextColored(col(kFaint), "%s", a.src.c_str());
  ImGui::TextColored(col(kFaint), "%s", kSrcNote);
  ImGui::PopTextWrapPos();
  ImGui::PopFont();
}

// the result on the map: service areas, lines and points
void App::ana_draw() {
  if (!ana_ || (panel_ != Panel::Analyse && !ana_keep_)) return;
  auto* dl = ImGui::GetBackgroundDrawList();
  const auto S = [&](double lon, double lat) {
    double x, y;
    cam_.to_screen(geo::mx(lon), geo::my(lat), x, y);
    return ImVec2(float(x), float(y));
  };
  for (const auto* z : ana_->polys)
    for (const auto& ring : (*z)[3]) {
      std::vector<ImVec2> pts;
      for (const auto& c : ring) pts.push_back(S(c[0].get<double>(), c[1].get<double>()));
      if (pts.size() >= 3) dl->AddPolyline(pts.data(), int(pts.size()), IM_COL32(255, 120, 90, 200), ImDrawFlags_Closed, 1.5f);
    }
  if (ana_->circle) {
    const ImVec2 c = S(ana_->clon, ana_->clat);
    const ImVec2 e = S(ana_->clon, ana_->clat + ana_->ckm / 111);
    const float r = std::fabs(e.y - c.y);
    dl->AddCircleFilled(c, r, IM_COL32(125, 249, 255, 22), 96);
    dl->AddCircle(c, r, IM_COL32(125, 249, 255, 200), 96, 1.6f);
  }
  for (const auto& ed : ana_->edges) {
    const auto& g = trace_.g[size_t(trace_.e[size_t(ed.e)].g)];
    std::vector<ImVec2> pts;
    for (const auto& p : g) pts.push_back(S(p[0], p[1]));
    if (pts.size() >= 2) {
      dl->AddPolyline(pts.data(), int(pts.size()), IM_COL32(0, 0, 0, 140), 0, ed.w + 2.5f);
      dl->AddPolyline(pts.data(), int(pts.size()), ed.c, 0, ed.w);
    }
  }
  for (const auto& n : ana_->nodes) {
    const ImVec2 p = S(n.lon, n.lat);
    dl->AddCircleFilled(p, n.r, n.c);
    dl->AddCircle(p, n.r, IM_COL32(10, 14, 18, 230), 0, 1.5f);
  }
}


// ------------------------------------------------------------------ commands (website TR, FAIL, FEED, PATH, WI, ANA)

int App::fac_find(const std::string& q_in) const {
  std::string q;
  for (char ch : q_in) q += char(std::tolower(static_cast<unsigned char>(ch)));
  int best = -1;
  double bs = -1;
  for (size_t i = 0; i < trace_.f.size(); ++i) {
    std::string n;
    for (char ch : trace_.f[i].name) n += char(std::tolower(static_cast<unsigned char>(ch)));
    const auto p = n.find(q);
    if (q.empty() || p == std::string::npos) continue;
    const double sc = (p == 0 ? 2000 : 0) + (n.size() == q.size() ? 4000 : 0) + trace_.f[i].kv + trace_.f[i].mw / 10;
    if (sc > bs) {
      bs = sc;
      best = int(i);
    }
  }
  return best;
}

void App::ana_command(const std::string& c, const std::string& a) {
  if (c == "ANA") {  // ANA, or ANA CRIT | ISL | VIEW | NEAR | CB | PRES
    std::string w;
    for (char ch : a) w += char(std::tolower(static_cast<unsigned char>(ch)));
    if (w.rfind("crit", 0) == 0 || w.rfind("isl", 0) == 0) {
      if (trace_.f.empty()) {
        ana_ready(true);
        ana_wait_ = {c, a};
        return;
      }
      if (w[0] == 'c') ana_critical();
      else ana_islands();
    } else if (w.rfind("view", 0) == 0 || w.rfind("tot", 0) == 0) {
      ana_view();
    } else if (w.rfind("near", 0) == 0 || w.rfind("plot", 0) == 0) {
      ana_near();
    } else if (w == "cb") {
      set_cb_safe(!cb_safe_);
    } else if (w.rfind("pres", 0) == 0) {
      set_present(!present_);
    } else {
      ana_.reset();
      open_panel(Panel::Analyse);
      ana_ready(true);
    }
    return;
  }
  if (c == "WI") {
    double lon = 0, lat = 0;
    std::string label = subject_name();
    if (!subject_pos(lon, lat) || cards_.back().kind == Card::Home) {
      lon = geo::lon_of(cam_.cx);
      lat = geo::lat_of(cam_.cy);
      label = "Map centre";
    }
    double km = 50;
    try {
      if (!a.empty()) km = std::clamp(std::stod(a), 1.0, 500.0);
    } catch (...) {
    }
    if (!ana_data_.is_object() && !ana_req_.valid()) ana_req_ = fetch("/v1/data/ana");
    ana_radius(lon, lat, km, label);
    return;
  }
  if (trace_.f.empty()) {
    ana_ready(true);
    ana_wait_ = {c, a};
    toast("Loading the network map\xe2\x80\xa6");
    return;
  }
  int i = (c == "FAIL" && !a.empty()) ? fac_find(a) : fac_index_current();
  if (i < 0) {
    toast(c == "FAIL" && !a.empty() ? "FAIL: no substation or power station called " + a
                                    : c + " works on a substation or power station: open one first");
    return;
  }
  if (c == "FAIL") {
    if (!ana_data_.is_object() && !ana_req_.valid()) ana_req_ = fetch("/v1/data/ana");
    ana_fail(i, -1, "", "");
  } else if (c == "FEED") {
    ana_fed(i);
  } else if (c == "TR") {
    int d = 2;
    try {
      if (!a.empty()) d = std::clamp(std::stoi(a), 1, 3);
    } catch (...) {
    }
    ana_trace(i, d);
  } else if (c == "PATH") {
    if (a.empty()) {
      ana_pick_ = i;
      toast("Path from " + fac_name(i) + ": open the second substation or station");
      return;
    }
    const int j = fac_find(a);
    if (j < 0 || j == i) {
      toast("PATH: no other substation or power station called " + a);
      return;
    }
    ana_path(i, j);
  }
}

// once a frame: the queued command after the graph loads, and PATH's second pick
void App::ana_tick() {
  if (!trace_.f.empty() && !ana_wait_.first.empty()) {
    const auto w = ana_wait_;
    ana_wait_ = {};
    ana_command(w.first, w.second);
  }
  if (ana_pick_ >= 0 && !trace_.f.empty()) {
    const int j = fac_index_current();
    if (j >= 0 && j != ana_pick_) {
      const int i = ana_pick_;
      ana_pick_ = -1;
      ana_path(i, j);
    }
  }
}

// ------------------------------------------------------------------ map tools

void App::set_present(bool on) {
  present_ = on;
  if (on) toast("Presentation mode \xc2\xb7 Shift P or Esc to leave");
}

void App::set_cb_safe(bool on) {
  cb_safe_ = on;
  style::set_cb_safe(on);
  settings_->data()["cbsafe"] = on;
  if (opt_.screenshot.empty()) settings_->save();
  apply_layers();
  toast(on ? "Colour-blind safe line colours on" : "Standard line colours");
}

}  // namespace gsa
