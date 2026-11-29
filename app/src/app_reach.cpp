// Reach (website reach_block.js with the v2 visuals of reach2_raster.js / patch_reach2.py): how far you get by car,
// public transport, walking or cycling in a given time, plus the road speed-limit view.
//
// Routing data is the website's own: z10 detail tiles and the national major-road graph (tools/reach/build_reach_pack.py
// puts them in reach.pmtiles, major at 0/0/0) and the transit route patterns (reach-transit.json). The search, the
// time raster, the band fill, the contour lines and the reached roads follow the page code step for step; the work
// runs off the UI thread and the card shows "Loading roads..." meanwhile.
#include <algorithm>
#include <cmath>
#include <limits>
#include <cstring>
#include <mutex>
#include <unordered_map>

#include "api_client.hpp"
#include "app.hpp"
#include "find.hpp"
#include "geo.hpp"
#include "ui_theme.hpp"

namespace gsa {

using json = nlohmann::json;
using namespace ui;

namespace rx {

constexpr double kWalk = 1.33, kOff = 1.1, kPi = geo::kPi;
constexpr int kZ = 10;
enum Mode { Car, Veh, Walk, Bike };
enum Tod { Peak, Day, Eve, Free };

struct Tile {
  int nN = 0, nE = 0, nG = 0;
  bool major = false;
  std::vector<int32_t> nx, ny, gx, gy;
  std::vector<uint32_t> a, b, go;
  std::vector<float> len, ft, pt;
  std::vector<uint16_t> gc;
  std::vector<uint8_t> cls, fl, free, peak, lim, meta;
};

std::shared_ptr<const Tile> parse(const std::string& buf) {
  const auto* p = reinterpret_cast<const uint8_t*>(buf.data());
  const size_t n = buf.size();
  if (n < 16) return nullptr;
  int32_t h[4];
  std::memcpy(h, p, 16);
  auto t = std::make_shared<Tile>();
  t->major = uint32_t(h[0]) == 0x52454348u;
  t->nN = h[1];
  t->nE = h[2];
  t->nG = h[3];
  size_t o = 16;
  bool ok = true;
  const auto take = [&](auto& v, int cnt) {
    using T = typename std::decay_t<decltype(v)>::value_type;
    const size_t bytes = size_t(cnt) * sizeof(T);
    if (cnt < 0 || o + bytes > n) {
      ok = false;
      return;
    }
    v.resize(size_t(cnt));
    std::memcpy(v.data(), p + o, bytes);
    o += bytes;
  };
  take(t->nx, t->nN);
  take(t->ny, t->nN);
  take(t->a, t->nE);
  take(t->b, t->nE);
  take(t->len, t->nE);
  if (t->major) {
    take(t->ft, t->nE);
    take(t->pt, t->nE);
  }
  take(t->gx, t->nG);
  take(t->gy, t->nG);
  take(t->gc, t->nE);
  if ((size_t(t->nE) * 2) % 4) o += 2;
  take(t->cls, t->nE);
  take(t->fl, t->nE);
  take(t->free, t->nE);
  take(t->peak, t->nE);
  take(t->lim, t->nE);
  take(t->meta, t->nE);
  if (!ok) return nullptr;
  t->go.assign(size_t(t->nE) + 1, 0);
  for (int i = 0; i < t->nE; ++i) t->go[size_t(i) + 1] = t->go[size_t(i)] + t->gc[size_t(i)];
  return t;
}

struct Route {
  std::string n, m, col;
  int hw[3] = {-1, -1, -1};
  std::vector<std::array<double, 2>> s, g;
  std::vector<std::string> sn;
  std::vector<double> t;
};

// tile maths
std::pair<int, int> txy(double lon, double lat) {
  const int n = 1 << kZ;
  const double lr = lat * kPi / 180;
  return {int(std::floor((lon + 180) / 360 * n)), int(std::floor((1 - std::log(std::tan(lr) + 1 / std::cos(lr)) / kPi) / 2 * n))};
}
std::vector<std::string> tiles_around(double lon, double lat, double rM) {
  const double dLat = rM / 110574, dLon = rM / (111320 * std::cos(lat * kPi / 180));
  const auto [x0, y0] = txy(lon - dLon, lat + dLat);
  const auto [x1, y1] = txy(lon + dLon, lat - dLat);
  std::vector<std::string> out;
  for (int x = x0; x <= x1; ++x)
    for (int y = y0; y <= y1; ++y) out.push_back(std::to_string(x) + "_" + std::to_string(y));
  return out;
}

struct Graph {
  int N = 0, NE = 0;
  std::vector<int32_t> nx, ny, ea, eb, adj;
  std::vector<float> len, ft, pt;
  std::vector<uint8_t> cls, fl, lim, meta;
  std::vector<uint16_t> et;
  std::vector<uint32_t> ei, off;
  std::vector<std::shared_ptr<const Tile>> tiles;
};

Graph build(const std::vector<std::shared_ptr<const Tile>>& tiles) {
  Graph G;
  G.tiles = tiles;
  size_t NE = 0, NN = 0;
  for (const auto& t : tiles) {
    NE += size_t(t->nE);
    NN += size_t(t->nN);
  }
  std::unordered_map<int64_t, int> key;
  key.reserve(NN);
  G.nx.reserve(NN);
  G.ny.reserve(NN);
  G.ea.resize(NE);
  G.eb.resize(NE);
  G.len.resize(NE);
  G.ft.resize(NE);
  G.pt.resize(NE);
  G.cls.resize(NE);
  G.fl.resize(NE);
  G.lim.resize(NE);
  G.meta.resize(NE);
  G.et.resize(NE);
  G.ei.resize(NE);
  size_t e = 0;
  for (size_t ti = 0; ti < tiles.size(); ++ti) {
    const Tile& t = *tiles[ti];
    std::vector<int> map(size_t(t.nN));
    for (int i = 0; i < t.nN; ++i) {
      const int64_t k = int64_t(t.nx[size_t(i)]) * 10000000LL + (int64_t(t.ny[size_t(i)]) + 5000000LL);
      auto [it, fresh] = key.try_emplace(k, G.N);
      if (fresh) {
        G.nx.push_back(t.nx[size_t(i)]);
        G.ny.push_back(t.ny[size_t(i)]);
        ++G.N;
      }
      map[size_t(i)] = it->second;
    }
    for (int j = 0; j < t.nE; ++j, ++e) {
      const auto J = size_t(j);
      G.ea[e] = map[t.a[J]];
      G.eb[e] = map[t.b[J]];
      G.len[e] = t.len[J];
      G.cls[e] = t.cls[J];
      G.fl[e] = t.fl[J];
      G.lim[e] = t.lim[J];
      G.meta[e] = t.meta[J];
      G.et[e] = uint16_t(ti);
      G.ei[e] = uint32_t(j);
      if (t.major) {
        G.ft[e] = t.ft[J];
        G.pt[e] = t.pt[J];
      } else {
        G.ft[e] = t.free[J] ? float(t.len[J] / (t.free[J] / 3.6)) : 0.0f;
        G.pt[e] = t.peak[J] ? float(t.len[J] / (t.peak[J] / 3.6)) : 0.0f;
      }
    }
  }
  G.NE = int(NE);
  // CSR adjacency: each edge listed at both ends, ~j = traversed backwards
  G.off.assign(size_t(G.N) + 1, 0);
  for (size_t j = 0; j < NE; ++j) {
    G.off[size_t(G.ea[j]) + 1]++;
    G.off[size_t(G.eb[j]) + 1]++;
  }
  for (int i = 0; i < G.N; ++i) G.off[size_t(i) + 1] += G.off[size_t(i)];
  G.adj.resize(G.off[size_t(G.N)]);
  std::vector<uint32_t> fill(G.off.begin(), G.off.end() - 1);
  for (size_t j = 0; j < NE; ++j) {
    G.adj[fill[size_t(G.ea[j])]++] = int32_t(j);
    G.adj[fill[size_t(G.eb[j])]++] = ~int32_t(j);
  }
  return G;
}

// travel cost (seconds) of edge j for a mode, or -1 when it cannot be used that way
double cost(const Graph& G, Mode mode, size_t j, bool back, Tod tod) {
  const int c = G.cls[j], f = G.fl[j];
  if (mode == Car || mode == Veh) {
    if ((f & 4) || c >= 16 || (mode == Veh && c > 10)) return -1;
    if (!back && (f & 2)) return -1;
    if (back && (f & 1)) return -1;
    const double a = G.ft[j], b = G.pt[j];
    if (a == 0) return -1;
    const double k = tod == Peak ? 1 : tod == Day ? 0.45 : tod == Eve ? 0.2 : 0;
    return (a + (b - a) * k) * (mode == Veh ? 1.3 : 1) + (mode == Veh ? 4 : 0);
  }
  if (mode == Walk) {
    if (c <= 1 || (f & 8) || G.tiles[G.et[j]]->major) return -1;
    return G.len[j] / (c == 20 ? 0.7 : kWalk);
  }
  if (mode == Bike) {
    if (c <= 1 || (f & 16) || G.tiles[G.et[j]]->major) return -1;
    if (c <= 15 && ((!back && (f & 2)) || (back && (f & 1)))) return -1;
    const double v = c == 20 ? 0.8 : (c == 16 || c == 17) ? 2.2 : (c == 14 || (f & 96)) ? 3.0 : c == 19 ? 4.7 : 4.4;
    return G.len[j] / v;
  }
  return -1;
}

bool usable(const Graph& G, Mode m, int v) {
  for (uint32_t q = G.off[size_t(v)]; q < G.off[size_t(v) + 1]; ++q) {
    const int a = G.adj[q];
    const size_t j = size_t(a < 0 ? ~a : a);
    if (cost(G, m, j, false, Day) >= 0 || cost(G, m, j, true, Day) >= 0) return true;
  }
  return false;
}

struct Snap {
  int v = -1;
  double m = 0;
};

Snap nearest(const Graph& G, double lon, double lat, Mode m, double maxM) {
  const double X = lon * 1e5, Y = lat * 1e5, cl = std::cos(lat * kPi / 180);
  int best = -1;
  double bd = INFINITY;
  for (int v = 0; v < G.N; ++v) {
    const double dx = (G.nx[size_t(v)] - X) * cl, dy = G.ny[size_t(v)] - Y, d = dx * dx + dy * dy;
    if (d < bd && usable(G, m, v)) {
      bd = d;
      best = v;
    }
  }
  const double mm = std::sqrt(bd) * 1.11;
  return mm <= maxM ? Snap{best, mm} : Snap{};
}

using Spatial = std::unordered_map<int64_t, std::vector<int>>;
int64_t skey(int64_t kx, int64_t ky) { return kx * 100000 + ky; }
int64_t fdiv(double v) { return int64_t(std::floor(v / 300)); }

Spatial spatial(const Graph& G, Mode m) {
  Spatial S;
  for (int v = 0; v < G.N; ++v)
    if (usable(G, m, v)) S[skey(fdiv(G.nx[size_t(v)]), fdiv(G.ny[size_t(v)]))].push_back(v);
  return S;
}

Snap snap(const Graph& G, const Spatial& S, double lon, double lat, double maxM) {
  const double X = lon * 1e5, Y = lat * 1e5, cl = std::cos(lat * kPi / 180);
  const int64_t kx = fdiv(X), ky = fdiv(Y);
  int best = -1;
  double bd = INFINITY;
  for (int dx = -1; dx <= 1; ++dx)
    for (int dy = -1; dy <= 1; ++dy) {
      auto it = S.find(skey(kx + dx, ky + dy));
      if (it == S.end()) continue;
      for (const int v : it->second) {
        const double ex = (G.nx[size_t(v)] - X) * cl, ey = G.ny[size_t(v)] - Y, d = ex * ex + ey * ey;
        if (d < bd) {
          bd = d;
          best = v;
        }
      }
    }
  const double m = std::sqrt(bd) * 1.11;
  return best >= 0 && m <= maxM ? Snap{best, m} : Snap{};
}

std::vector<std::array<double, 2>> edge_path(const Graph& G, size_t j) {
  const Tile& t = *G.tiles[G.et[j]];
  const uint32_t i = G.ei[j];
  std::vector<std::array<double, 2>> P;
  P.push_back({G.nx[size_t(G.ea[j])] / 1e5, G.ny[size_t(G.ea[j])] / 1e5});
  for (uint32_t q = t.go[i]; q < t.go[i + 1]; ++q) P.push_back({t.gx[q] / 1e5, t.gy[q] / 1e5});
  P.push_back({G.nx[size_t(G.eb[j])] / 1e5, G.ny[size_t(G.eb[j])] / 1e5});
  return P;
}

// nearest point on a usable road edge (not just the nearest junction)
struct EdgeSnap {
  bool ok = false;
  size_t j = 0;
  double d = 0, frac = 0, fw = -1, bw = -1;
  std::array<double, 2> p{};
};
EdgeSnap snap_edge(const Graph& G, const Spatial& S, double lon, double lat, Mode mode, double maxM) {
  const double X = lon * 1e5, Y = lat * 1e5, cl = std::cos(lat * kPi / 180);
  const int64_t kx = fdiv(X), ky = fdiv(Y);
  const int R = int(std::ceil(maxM / (300 * 1.11 * cl))) + 1;
  EdgeSnap best;
  std::vector<uint8_t> seen(size_t(G.NE), 0);
  for (int r = 0; r <= R; ++r) {
    for (int dx = -r; dx <= r; ++dx)
      for (int dy = -r; dy <= r; ++dy) {
        if (std::max(std::abs(dx), std::abs(dy)) != r) continue;
        auto it = S.find(skey(kx + dx, ky + dy));
        if (it == S.end()) continue;
        for (const int v : it->second)
          for (uint32_t q = G.off[size_t(v)]; q < G.off[size_t(v) + 1]; ++q) {
            const int ad = G.adj[q];
            const size_t j = size_t(ad < 0 ? ~ad : ad);
            if (seen[j]) continue;
            seen[j] = 1;
            const double fw = cost(G, mode, j, false, Day), bw = cost(G, mode, j, true, Day);
            if (fw < 0 && bw < 0) continue;
            const auto P = edge_path(G, j);
            std::vector<double> segL;
            double tot = 0, acc = 0;
            for (size_t i = 1; i < P.size(); ++i) {
              const double l = std::hypot((P[i][0] - P[i - 1][0]) * 111320 * cl, (P[i][1] - P[i - 1][1]) * 110574);
              segL.push_back(l);
              tot += l;
            }
            for (size_t i = 1; i < P.size(); ++i) {
              const double ax = (P[i - 1][0] - lon) * 111320 * cl, ay = (P[i - 1][1] - lat) * 110574, bx = (P[i][0] - lon) * 111320 * cl,
                           by = (P[i][1] - lat) * 110574, vx = bx - ax, vy = by - ay, L2 = vx * vx + vy * vy;
              const double u = L2 > 0 ? std::clamp(-(ax * vx + ay * vy) / L2, 0.0, 1.0) : 0, qx = ax + u * vx, qy = ay + u * vy, d = std::hypot(qx, qy);
              if (!best.ok || d < best.d) {
                best = EdgeSnap{true, j, d, tot > 0 ? (acc + u * segL[i - 1]) / tot : 0, fw, bw,
                                {P[i - 1][0] + (P[i][0] - P[i - 1][0]) * u, P[i - 1][1] + (P[i][1] - P[i - 1][1]) * u}};
              }
              acc += segL[i - 1];
            }
          }
      }
    if (best.ok && best.d < r * 300 * 1.11 * cl - 300) break;
  }
  if (best.ok && best.d > maxM) best.ok = false;
  return best;
}

// binary heap keyed by double
struct Heap {
  std::vector<double> k;
  std::vector<int> v;
  void push(double key, int val) {
    k.push_back(key);
    v.push_back(val);
    size_t i = k.size() - 1;
    while (i > 0) {
      const size_t p = (i - 1) / 2;
      if (k[p] <= key) break;
      k[i] = k[p];
      v[i] = v[p];
      i = p;
    }
    k[i] = key;
    v[i] = val;
  }
  bool empty() const { return k.empty(); }
  std::pair<double, int> pop() {
    const auto top = std::make_pair(k[0], v[0]);
    const double key = k.back();
    const int val = v.back();
    k.pop_back();
    v.pop_back();
    const size_t n = k.size();
    if (n > 0) {
      size_t i = 0;
      for (;;) {
        size_t l = 2 * i + 1;
        if (l >= n) break;
        const size_t r = l + 1;
        if (r < n && k[r] < k[l]) l = r;
        if (k[l] >= key) break;
        k[i] = k[l];
        v[i] = v[l];
        i = l;
      }
      k[i] = key;
      v[i] = val;
    }
    return top;
  }
};

struct Start {
  int v;
  double t;
};
struct RouteUse {
  const Route* r;
  double wait;
  std::vector<Snap> sn;
};
struct SearchOpt {
  Mode mode = Car;  // Walk for public transport (the on-foot part)
  bool transit = false, taxi = false;
  Tod tod = Day;
  double budget = 0;
  std::vector<Start> starts;
  std::vector<RouteUse> routes;
  std::vector<uint8_t> taxi_board;
  double taxi_wait = 0;
  bool prev = false;  // keep the edge each node was reached by (Measure routes)
  int target = -1;    // stop once this node is settled
};
struct SearchRes {
  std::vector<double> dist;
  std::vector<std::array<double, 3>> seeds;
  std::vector<int> pe;  // with SearchOpt::prev: the adjacency entry (edge, ~edge when backwards) that reached the node
  int N = 0;
  bool taxi = false;
  double t(int v) const { return std::min(dist[size_t(v)], taxi ? dist[size_t(N + v)] : INFINITY); }
};

SearchRes search(const Graph& G, const SearchOpt& o) {
  const int N = G.N;
  const bool TX = o.transit && o.taxi;
  const int S0 = TX ? 2 * N : N;
  std::vector<int> rbase;
  int NS = S0;
  for (const auto& r : o.routes) {
    rbase.push_back(NS);
    NS += int(r.r->s.size());
  }
  SearchRes R;
  R.N = N;
  R.taxi = TX;
  R.dist.assign(size_t(NS), INFINITY);
  if (o.prev) R.pe.assign(size_t(N), std::numeric_limits<int>::min());
  Heap H;
  for (const auto& s : o.starts)
    if (s.t < R.dist[size_t(s.v)]) {
      R.dist[size_t(s.v)] = s.t;
      H.push(s.t, s.v);
    }
  std::unordered_map<int, std::vector<std::pair<int, double>>> board;
  if (o.transit)
    for (size_t ri = 0; ri < o.routes.size(); ++ri) {
      const auto& r = o.routes[ri];
      for (size_t i = 0; i + 1 < r.r->s.size(); ++i)
        if (r.sn[i].v >= 0) board[r.sn[i].v].push_back({rbase[ri] + int(i), r.wait + r.sn[i].m / kWalk});
    }
  const auto relax = [&](int w, double nd) {
    if (nd < R.dist[size_t(w)]) {
      R.dist[size_t(w)] = nd;
      H.push(nd, w);
    }
  };
  while (!H.empty()) {
    const auto [du, u] = H.pop();
    if (du > R.dist[size_t(u)]) continue;
    if (du > o.budget || u == o.target) break;
    if (u < N) {
      for (uint32_t q = G.off[size_t(u)]; q < G.off[size_t(u) + 1]; ++q) {
        const int a = G.adj[q];
        const bool back = a < 0;
        const size_t j = size_t(back ? ~a : a);
        const double c = cost(G, o.mode, j, back, o.tod);
        if (c < 0) continue;
        const int w = back ? G.ea[j] : G.eb[j];
        if (o.prev && du + c < R.dist[size_t(w)]) R.pe[size_t(w)] = a;
        relax(w, du + c);
      }
      if (TX && o.taxi_board[size_t(u)]) relax(N + u, du + o.taxi_wait);
      if (o.transit)
        if (auto it = board.find(u); it != board.end())
          for (const auto& [s, wt] : it->second) relax(s, du + wt);
    } else if (u < S0) {  // in a minibus taxi
      const int v = u - N;
      relax(v, du + 30);
      for (uint32_t q = G.off[size_t(v)]; q < G.off[size_t(v) + 1]; ++q) {
        const int a = G.adj[q];
        const bool back = a < 0;
        const size_t j = size_t(back ? ~a : a);
        const double c = cost(G, Veh, j, back, o.tod);
        if (c < 0) continue;
        relax(N + (back ? G.ea[j] : G.eb[j]), du + c);
      }
    } else {  // riding a route, at stop i
      const size_t ri = size_t(std::upper_bound(rbase.begin(), rbase.end(), u) - rbase.begin()) - 1;
      const auto& r = o.routes[ri];
      const size_t i = size_t(u - rbase[ri]);
      if (i + 1 < r.r->s.size()) relax(u + 1, du + (r.r->t[i + 1] - r.r->t[i]) * 60);
      if (i > 0) {
        R.seeds.push_back({r.r->s[i][0], r.r->s[i][1], du + 30});
        if (r.sn[i].v >= 0) relax(r.sn[i].v, du + 30 + r.sn[i].m / kWalk);
      }
    }
  }
  return R;
}

std::vector<int> bands_for(int T) {
  const int steps = T <= 15 ? 5 : T <= 30 ? 5 : T <= 60 ? 10 : T <= 120 ? 20 : 30;
  std::vector<int> b;
  for (int t = steps; t < T; t += steps) b.push_back(t);
  b.push_back(T);
  return b;
}
const uint8_t kBands[6][3] = {{253, 231, 37}, {122, 209, 81}, {34, 168, 132}, {42, 120, 142}, {65, 68, 135}, {68, 1, 84}};
const uint8_t* band_col(int b, int n) { return kBands[int(std::lround(b * 5.0 / std::max(1, n - 1)))]; }
double merc_y(double lat) {
  const double s = std::sin(lat * kPi / 180);
  return std::log((1 + s) / (1 - s)) / 2;
}
double lat_of(double m) { return std::atan(std::sinh(m)) * 180 / kPi; }

}  // namespace rx

// ------------------------------------------------------------------ shared state for the worker

struct App::Reach {
  std::mutex m;
  std::map<std::string, std::shared_ptr<const rx::Tile>> tiles;  // nullptr = no tile there
  std::deque<std::string> order;
  std::shared_ptr<const std::vector<rx::Route>> routes;
  api::Endpoint endpoint;
  std::shared_ptr<const rx::Tile> tile(api::Client& c, const std::string& key) {
    {
      std::lock_guard<std::mutex> l(m);
      if (auto it = tiles.find(key); it != tiles.end()) return it->second;
    }
    std::shared_ptr<const rx::Tile> t;
    api::Response r;
    if (key == "major") r = c.tile("reach", 0, 0, 0);
    else {
      const auto u = key.find('_');
      r = c.tile("reach", rx::kZ, uint32_t(std::stoul(key.substr(0, u))), uint32_t(std::stoul(key.substr(u + 1))));
    }
    if (r.status == 200) t = rx::parse(r.body);
    std::lock_guard<std::mutex> l(m);
    tiles[key] = t;
    order.push_back(key);
    while (order.size() > 64) {
      tiles.erase(order.front());
      order.pop_front();
    }
    return t;
  }
  std::shared_ptr<const std::vector<rx::Route>> transit(api::Client& c) {
    {
      std::lock_guard<std::mutex> l(m);
      if (routes) return routes;
    }
    auto out = std::make_shared<std::vector<rx::Route>>();
    if (auto j = c.get_json("/v1/data/reach-transit"); j && j->contains("routes"))
      for (const auto& r : (*j)["routes"]) {
        rx::Route x;
        x.n = r.value("n", "");
        x.m = r.value("m", "");
        x.col = r.value("col", "");
        for (int k = 0; k < 3 && k < int(r["hw"].size()); ++k) x.hw[k] = r["hw"][size_t(k)].is_number() ? r["hw"][size_t(k)].get<int>() : -1;
        for (const auto& p : r["s"]) x.s.push_back({p[0].get<double>(), p[1].get<double>()});
        for (const auto& p : r.value("g", json::array())) x.g.push_back({p[0].get<double>(), p[1].get<double>()});
        for (const auto& p : r["sn"]) x.sn.push_back(p.is_string() ? p.get<std::string>() : "");
        for (const auto& p : r["t"]) x.t.push_back(p.get<double>());
        if (x.s.size() >= 2 && x.t.size() == x.s.size()) out->push_back(std::move(x));
      }
    std::lock_guard<std::mutex> l(m);
    routes = out;
    return routes;
  }
};

namespace {

struct Job {
  double lon, lat;
  int min, mode;  // 0 car, 1 transit, 2 walk, 3 bike
  int tod;        // 0 peak, 1 day, 2 eve, 3 free
  bool tr[4];     // rail, brt, bus, taxi
};

App::ReachRes compute(const std::vector<std::shared_ptr<const rx::Tile>>& tiles, const Job& J,
                      const std::vector<rx::Route>* routes, std::vector<std::array<double, 3>>* seeds_out) {
  using namespace rx;
  App::ReachRes out;
  const double T = J.min * 60.0;
  const Graph G = build(tiles);
  const Mode sm = J.mode == 0 ? Car : J.mode == 3 ? Bike : Walk;
  const Tod tod = Tod(J.tod);
  const Spatial sp = spatial(G, sm);
  const auto sn = snap_edge(G, sp, J.lon, J.lat, sm, 3000);
  SearchOpt o;
  double st_m = 0, st_t = 0;
  std::array<double, 2> st_p{};
  if (sn.ok) {
    const double acc = sn.d / (sm == Car ? 4.2 : sm == Bike ? 3 : kOff);
    if (sn.bw >= 0) o.starts.push_back({G.ea[sn.j], acc + sn.bw * sn.frac});
    if (sn.fw >= 0) o.starts.push_back({G.eb[sn.j], acc + sn.fw * (1 - sn.frac)});
    st_m = sn.d;
    st_p = sn.p;
    st_t = acc;
  } else {
    const auto s0 = nearest(G, J.lon, J.lat, sm, 3000);
    if (s0.v < 0) return out;
    o.starts.push_back({s0.v, s0.m / kOff});
    st_m = s0.m;
    st_p = {G.nx[size_t(s0.v)] / 1e5, G.ny[size_t(s0.v)] / 1e5};
    st_t = s0.m / kOff;
  }
  if (o.starts.empty()) return out;
  o.mode = sm;
  o.tod = tod;
  o.budget = T;
  if (J.mode == 1 && routes) {
    o.transit = true;
    const int hi = tod == Peak ? 0 : tod == Day ? 1 : 2;
    for (const auto& r : *routes) {
      const int k = r.m == "rail" || r.m == "gautrain" ? 0 : r.m == "brt" ? 1 : r.m == "taxi" ? 3 : 2;
      if (!J.tr[k]) continue;
      const int h = r.hw[hi];
      if (h < 0) continue;
      bool near = false;
      for (const auto& p : r.s)
        if (std::fabs(p[0] - J.lon) < 3 && std::fabs(p[1] - J.lat) < 3) {
          near = true;
          break;
        }
      if (!near) continue;
      RouteUse u{&r, std::min(h * 30.0, 30 * 60.0), {}};
      for (const auto& p : r.s) u.sn.push_back(snap(G, sp, p[0], p[1], 400));
      o.routes.push_back(std::move(u));
    }
    if (J.tr[3]) {
      o.taxi = true;
      static const int tw[3] = {8, 12, 25};
      o.taxi_wait = tw[hi] * 60 / 2.0 + 60;
      o.taxi_board.assign(size_t(G.N), 0);
      for (size_t j = 0; j < size_t(G.NE); ++j) {
        const int c = G.cls[j];
        if (c >= 2 && c <= 10 && !(G.fl[j] & 4)) {
          o.taxi_board[size_t(G.ea[j])] = 1;
          o.taxi_board[size_t(G.eb[j])] = 1;
        }
      }
    }
  }
  const SearchRes res = search(G, o);
  if (seeds_out) *seeds_out = res.seeds;
  const auto bands = bands_for(J.min);
  const int nb = int(bands.size());
  out.bands = bands;
  out.start_m = st_m;
  out.start_lon = st_p[0];
  out.start_lat = st_p[1];
  out.tiles = int(tiles.size());
  // ---- raster (reach2_raster.js)
  const double cap = J.mode == 0 ? 600 : J.mode == 1 ? 500 : J.mode == 3 ? 400 : 350;
  const double holeKm2 = J.mode == 0 ? 60 : J.mode == 2 ? 1 : J.mode == 3 ? 6 : 8;
  double w = 1e9, e = -1e9, s = 1e9, n = -1e9;
  for (int v = 0; v < G.N; ++v)
    if (res.t(v) <= T) {
      const double x = G.nx[size_t(v)] / 1e5, y = G.ny[size_t(v)] / 1e5;
      w = std::min(w, x);
      e = std::max(e, x);
      s = std::min(s, y);
      n = std::max(n, y);
    }
  for (const auto& sd : res.seeds)
    if (sd[2] <= T) {
      w = std::min(w, sd[0]);
      e = std::max(e, sd[0]);
      s = std::min(s, sd[1]);
      n = std::max(n, sd[1]);
    }
  if (!(e > w)) {
    out.ok = true;
    return out;
  }
  const double padM = cap + 600, padLat = padM / 110574, padLon = padM / (111320 * std::cos((s + n) / 2 * kPi / 180));
  w -= padLon;
  e += padLon;
  s -= padLat;
  n += padLat;
  const double clat = std::cos((s + n) / 2 * kPi / 180), my0 = merc_y(s), my1 = merc_y(n), spanX = (e - w) * kPi / 180, spanY = my1 - my0;
  const double cell = std::max(std::max(spanX, spanY) / 900, 22 / (6371008.8 * clat));
  const int W = std::max(8, int(std::ceil(spanX / cell))), H = std::max(8, int(std::ceil(spanY / cell)));
  const double mPerCell = cell * 6371008.8 * clat;
  const size_t NC = size_t(W) * size_t(H);
  std::vector<float> tt(NC, INFINITY), dd(NC, INFINITY), tu(NC, INFINITY);
  const auto put = [&](double lon, double lat, double t) {
    const int i = int(std::floor((lon - w) * kPi / 180 / cell)), j = int(std::floor((my1 - merc_y(lat)) / cell));
    if (i < 0 || j < 0 || i >= W || j >= H) return;
    const size_t k = size_t(j) * size_t(W) + size_t(i);
    if (t < tt[k]) {
      tt[k] = float(t);
      dd[k] = 0;
      tu[k] = float(t);
    }
  };
  const double step = mPerCell * 0.6;
  for (size_t j = 0; j < size_t(G.NE); ++j) {
    const int a = G.ea[j], b = G.eb[j];
    const double ta = res.t(a), tb = res.t(b);
    if (ta > T && tb > T) continue;
    const double L = G.len[j], fw = cost(G, sm, j, false, tod), bw = cost(G, sm, j, true, tod);
    const double v = fw > 0 ? L / fw : bw > 0 ? L / bw : 0;
    if (v == 0) {
      if (ta <= T) put(G.nx[size_t(a)] / 1e5, G.ny[size_t(a)] / 1e5, ta);
      if (tb <= T) put(G.nx[size_t(b)] / 1e5, G.ny[size_t(b)] / 1e5, tb);
      continue;
    }
    const auto P = edge_path(G, j);
    std::vector<double> segs;
    double tot = 0;
    for (size_t i = 1; i < P.size(); ++i) {
      const double d = std::hypot((P[i][0] - P[i - 1][0]) * 111320 * std::cos(P[i][1] * kPi / 180), (P[i][1] - P[i - 1][1]) * 110574);
      segs.push_back(d);
      tot += d;
    }
    const double sc = L / (tot > 0 ? tot : 1);
    double acc = 0;
    for (size_t i = 1; i < P.size(); ++i) {
      const double sl = segs[i - 1] * sc;
      const int k = std::max(1, int(std::ceil(sl / step)));
      for (int q = 0; q <= k; ++q) {
        const double f = double(q) / k, s2 = acc + sl * f;
        const double t = std::min(fw > 0 ? ta + s2 / v : INFINITY, bw > 0 ? tb + (L - s2) / v : INFINITY);
        if (t <= T) put(P[i - 1][0] + (P[i][0] - P[i - 1][0]) * f, P[i - 1][1] + (P[i][1] - P[i - 1][1]) * f, t);
      }
      acc += sl;
    }
  }
  for (const auto& sd : res.seeds)
    if (sd[2] <= T) put(sd[0], sd[1], sd[2]);
  for (int q = 0; q <= 40; ++q) {  // the access leg from the clicked point to the road
    const double fq = q / 40.0;
    put(J.lon + (st_p[0] - J.lon) * fq, J.lat + (st_p[1] - J.lat) * fq, st_t * fq);
  }
  // chamfer spread on foot: tt capped at `cap` metres off the network, tu not (for enclosed holes)
  const float c1 = float(mPerCell / kOff), c2 = c1 * 1.41421356f, d1 = float(mPerCell), d2 = d1 * 1.41421356f, capf = float(cap);
  const auto relax = [&](size_t k, size_t k2, float ct, float cd) {
    const float t = tt[k2] + ct;
    if (t < tt[k] && dd[k2] + cd <= capf) {
      tt[k] = t;
      dd[k] = dd[k2] + cd;
    }
    const float u = tu[k2] + ct;
    if (u < tu[k]) tu[k] = u;
  };
  const size_t Wz = size_t(W);
  for (int pass = 0; pass < 2; ++pass) {
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x) {
        const size_t k = size_t(y) * Wz + size_t(x);
        if (x > 0) relax(k, k - 1, c1, d1);
        if (y > 0) {
          relax(k, k - Wz, c1, d1);
          if (x > 0) relax(k, k - Wz - 1, c2, d2);
          if (x < W - 1) relax(k, k - Wz + 1, c2, d2);
        }
      }
    for (int y = H - 1; y >= 0; --y)
      for (int x = W - 1; x >= 0; --x) {
        const size_t k = size_t(y) * Wz + size_t(x);
        if (x < W - 1) relax(k, k + 1, c1, d1);
        if (y < H - 1) {
          relax(k, k + Wz, c1, d1);
          if (x < W - 1) relax(k, k + Wz + 1, c2, d2);
          if (x > 0) relax(k, k + Wz - 1, c2, d2);
        }
      }
  }
  // the field: reached cells keep their time; small unreached pockets fully enclosed by reached land are filled
  const float BIG = float(T * 1.3), Tf = float(T);
  std::vector<float> f(NC);
  std::vector<int> lab(NC, 0), Q(NC);
  const double cellKm2 = std::pow(mPerCell / 1000, 2);
  const size_t holeMax = size_t(std::max(4.0, std::round(holeKm2 / cellKm2)));
  for (size_t k = 0; k < NC; ++k) f[k] = tt[k] <= Tf ? tt[k] : BIG;
  int comp = 0;
  for (size_t k0 = 0; k0 < NC; ++k0) {
    if (f[k0] <= Tf || lab[k0]) continue;
    ++comp;
    size_t h = 0, t2 = 0;
    Q[t2++] = int(k0);
    lab[k0] = comp;
    bool edge = false;
    while (h < t2) {
      const size_t k = size_t(Q[h++]);
      const int x = int(k % Wz), y = int(k / Wz);
      if (x == 0 || y == 0 || x == W - 1 || y == H - 1) edge = true;
      const auto go = [&](size_t k2) {
        if (!lab[k2] && f[k2] > Tf) {
          lab[k2] = comp;
          Q[t2++] = int(k2);
        }
      };
      if (x > 0) go(k - 1);
      if (x < W - 1) go(k + 1);
      if (y > 0) go(k - Wz);
      if (y < H - 1) go(k + Wz);
    }
    if (!edge && t2 <= holeMax)
      for (size_t q = 0; q < t2; ++q) f[size_t(Q[q])] = std::min(tu[size_t(Q[q])], Tf);
  }
  // blur twice (3x3 box)
  std::vector<float> tmp(NC);
  for (int it = 0; it < 2; ++it) {
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x) {
        float a = 0;
        int c = 0;
        for (int dx = -1; dx <= 1; ++dx) {
          const int xx = x + dx;
          if (xx < 0 || xx >= W) continue;
          a += f[size_t(y) * Wz + size_t(xx)];
          ++c;
        }
        tmp[size_t(y) * Wz + size_t(x)] = a / float(c);
      }
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x) {
        float a = 0;
        int c = 0;
        for (int dy = -1; dy <= 1; ++dy) {
          const int yy = y + dy;
          if (yy < 0 || yy >= H) continue;
          a += tmp[size_t(yy) * Wz + size_t(x)];
          ++c;
        }
        f[size_t(y) * Wz + size_t(x)] = a / float(c);
      }
  }
  std::vector<float> thr;
  for (const int b : bands) thr.push_back(float(b * 60));
  out.area.assign(size_t(nb), 0);
  for (int y = 0; y < H; ++y) {
    const double ck = std::pow(cell * 6371.0088 * std::cos(lat_of(my1 - (y + 0.5) * cell) * kPi / 180), 2);
    for (int x = 0; x < W; ++x) {
      const float v = f[size_t(y) * Wz + size_t(x)];
      if (v > Tf) continue;
      int b = 0;
      while (b < nb - 1 && v > thr[size_t(b)]) ++b;
      out.area[size_t(b)] += ck;
    }
  }
  // world coordinates (0..1 web mercator) of a cell-centre grid position
  const double wx0 = geo::mx(w), kx = cell / (2 * kPi);
  const auto WX = [&](double gx) { return wx0 + gx * kx; };
  const auto WY = [&](double gy) { return 0.5 - (my1 - gy * cell) / (2 * kPi); };
  // soft fill, upsampled with bilinear interpolation of the field, as row runs per band
  const int K = std::max(1, std::min(2, int(1400 / std::max(W, H))));
  const int CW = W * K, CH = H * K;
  for (int py = 0; py < CH; ++py) {
    double gy = (py + 0.5) / K - 0.5;
    gy = std::clamp(gy, 0.0, H - 1.001);
    const int j = int(gy);
    const double vv = gy - j;
    int run_b = -1, run_x = 0;
    const auto flush = [&](int x_end) {
      if (run_b >= 0) out.fill.push_back({WX(double(run_x) / K - 0.5), WY(double(py) / K - 0.5), WX(double(x_end) / K - 0.5), WY(double(py + 1) / K - 0.5), uint8_t(run_b)});
    };
    for (int qx = 0; qx < CW; ++qx) {
      double gx = (qx + 0.5) / K - 0.5;
      gx = std::clamp(gx, 0.0, W - 1.001);
      const int i = int(gx);
      const double u = gx - i;
      const size_t k = size_t(j) * Wz + size_t(i);
      const double val = f[k] * (1 - u) * (1 - vv) + f[k + 1] * u * (1 - vv) + f[k + Wz] * (1 - u) * vv + f[k + Wz + 1] * u * vv;
      int b = -1;
      if (val <= T) {
        b = 0;
        while (b < nb - 1 && val > thr[size_t(b)]) ++b;
      }
      if (b != run_b) {
        flush(qx);
        run_b = b;
        run_x = qx;
      }
    }
    flush(CW);
  }
  // contour lines at each band edge (marching squares on cell centres)
  for (int b = 0; b < nb; ++b) {
    const float th = thr[size_t(b)];
    for (int y = 0; y < H - 1; ++y)
      for (int x = 0; x < W - 1; ++x) {
        const size_t k = size_t(y) * Wz + size_t(x);
        const float tl = f[k], tr = f[k + 1], bl = f[k + Wz], br = f[k + Wz + 1];
        const int code = (tl <= th ? 8 : 0) | (tr <= th ? 4 : 0) | (br <= th ? 2 : 0) | (bl <= th ? 1 : 0);
        if (code == 0 || code == 15) continue;
        const auto P = [&](int ed) {
          float a, c;
          double xa, ya, xb, yb;
          if (ed == 0) a = tl, c = tr, xa = x, ya = y, xb = x + 1, yb = y;
          else if (ed == 1) a = tr, c = br, xa = x + 1, ya = y, xb = x + 1, yb = y + 1;
          else if (ed == 2) a = bl, c = br, xa = x, ya = y + 1, xb = x + 1, yb = y + 1;
          else a = tl, c = bl, xa = x, ya = y, xb = x, yb = y + 1;
          const double t = std::fabs(c - a) < 1e-6f ? 0.5 : (th - a) / double(c - a);
          return std::array<double, 2>{WX(xa + (xb - xa) * t), WY(ya + (yb - ya) * t)};
        };
        const auto seg = [&](int p, int q) {
          const auto A = P(p), B = P(q);
          out.lines.push_back({A[0], A[1], B[0], B[1], uint8_t(b)});
        };
        switch (code) {
          case 1: case 14: seg(3, 2); break;
          case 2: case 13: seg(2, 1); break;
          case 3: case 12: seg(3, 1); break;
          case 4: case 11: seg(0, 1); break;
          case 6: case 9: seg(0, 2); break;
          case 7: case 8: seg(3, 0); break;
          case 5: seg(3, 0); seg(2, 1); break;
          case 10: seg(0, 1); seg(3, 2); break;
          default: break;
        }
      }
  }
  out.raster = true;
  // reached roads, coloured by time
  const size_t lim = J.mode == 0 ? 90000 : 60000;
  for (size_t j = 0; j < size_t(G.NE) && out.edges.size() < lim; ++j) {
    const double t = std::min(res.t(G.ea[j]), res.t(G.eb[j]));
    if (t > T) continue;
    if (cost(G, sm, j, false, tod) < 0 && cost(G, sm, j, true, tod) < 0 && !(o.taxi && cost(G, Veh, j, false, tod) >= 0)) continue;
    int bi = 0;
    while (bi < nb - 1 && t > bands[size_t(bi)] * 60) ++bi;
    App::ReachRes::Edge E;
    E.band = uint8_t(bi);
    E.cls = G.cls[j];
    for (const auto& p : edge_path(G, j)) E.p.push_back({geo::mx(p[0]), geo::my(p[1])});
    out.edges.push_back(std::move(E));
  }
  for (const auto& r : o.routes) {
    App::ReachRes::Line L;
    for (const auto& p : r.r->g) L.p.push_back({geo::mx(p[0]), geo::my(p[1])});
    L.rail = r.r->m == "rail" || r.r->m == "gautrain";
    unsigned cr = 230, cg = 230, cb = 230, ca = 170;
    std::string c = r.r->col;
    if (!c.empty() && c[0] == '#') c = c.substr(1);
    if (c.size() == 6 && std::all_of(c.begin(), c.end(), [](char ch) { return std::isxdigit(static_cast<unsigned char>(ch)); })) {
      const unsigned long v = std::stoul(c, nullptr, 16);
      cr = unsigned(v >> 16) & 255;
      cg = unsigned(v >> 8) & 255;
      cb = unsigned(v) & 255;
      ca = 200;
    }
    L.c = IM_COL32(cr, cg, cb, ca);
    out.routes.push_back(std::move(L));
  }
  out.ok = true;
  return out;
}

}  // namespace

// ------------------------------------------------------------------ running

// Website part 59: one Measure tool. The tabs over both cards; a tab of the other card swaps the tool in place.
bool App::ms_tabs(float) {
  using measure::Mode;
  const std::pair<Mode, const char*> modes[] = {{Mode::Path, "Path"}, {Mode::Area, "Area"}, {Mode::Circle, "Circle"}, {Mode::Route, "Along roads"}};
  bool switched = false;
  for (const auto& [mo, label] : modes) {
    if (chip(label, !rx_on_ && measure_mode_ == mo, ImVec2(ImGui::CalcTextSize(label).x + 14, 26))) {
      measure_mode_ = mo;
      if (rx_on_) {
        rx_toggle(false);
        panel_ = Panel::Measure;
        measuring_ = true;
        side_open_ = true;
        switched = true;
      }
      measure_reset();
    }
    ImGui::SameLine(0, 4);
  }
  if (chip("Travel time", rx_on_, ImVec2(ImGui::CalcTextSize("Travel time").x + 14, 26)) && !rx_on_) {
    rx_toggle(true);
    switched = true;
  }
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("How far you can get in a given time (G)");
  return switched;
}

void App::rx_toggle(bool on) {
  rx_on_ = on;
  if (on) ms_last_reach_ = true;
  if (on && measuring_) {
    measuring_ = false;
    if (panel_ == Panel::Measure) panel_ = Panel::None;
  }
}

void App::rx_run() {
  if (!rx_has_o_) return;
  if (!rx_) {
    rx_ = std::make_shared<Reach>();
    rx_->endpoint = opt_.endpoint;
  }
  rx_busy_ = true;
  rx_msg_ = "Loading roads\xe2\x80\xa6";
  const int gen = ++rx_gen_;
  Job J{rx_lon_, rx_lat_, rx_min_, rx_mode_, rx_tod_, {rx_tr_[0], rx_tr_[1], rx_tr_[2], rx_tr_[3]}};
  auto sh = rx_;
  rx_job_ = std::async(std::launch::async, [sh, J, gen]() {
    api::Client c(sh->endpoint);
    const double T = J.min * 60.0;
    const double rDet = J.mode == 2 ? T * rx::kWalk + 800 : J.mode == 3 ? T * 4.6 + 800 : J.mode == 0 ? std::min(T * 15, 16000.0) : std::min(T * rx::kWalk + 800, 5000.0);
    auto keys = rx::tiles_around(J.lon, J.lat, rDet);
    if (J.mode == 1 && J.tr[3]) keys = rx::tiles_around(J.lon, J.lat, std::min(T * 9, 12000.0));
    if ((J.mode == 0 && T * 30 > rDet) || (J.mode == 1 && J.tr[3] && T * 12 > 12000)) keys.push_back("major");
    std::shared_ptr<const std::vector<rx::Route>> routes;
    if (J.mode == 1) routes = sh->transit(c);
    std::vector<std::shared_ptr<const rx::Tile>> tiles;
    for (const auto& k : keys)
      if (auto t = sh->tile(c, k)) tiles.push_back(t);
    ReachRes out;
    out.gen = gen;
    if (tiles.empty()) {
      out.msg = "No roads or paths near this point.";
      return out;
    }
    std::vector<std::array<double, 3>> seeds;
    out = compute(tiles, J, routes.get(), &seeds);
    if (J.mode == 1 && out.ok) {  // load the roads around far stops reached with time to spare, then run again
      std::vector<std::string> more;
      for (const auto& sd : seeds)
        if (sd[2] < T - 240)
          for (const auto& k : rx::tiles_around(sd[0], sd[1], std::min((T - sd[2]) * rx::kWalk, 2500.0)))
            if (std::find(keys.begin(), keys.end(), k) == keys.end() && std::find(more.begin(), more.end(), k) == more.end()) more.push_back(k);
      if (more.size() > 24) more.resize(24);
      if (!more.empty()) {
        for (const auto& k : more)
          if (auto t = sh->tile(c, k)) tiles.push_back(t);
        out = compute(tiles, J, routes.get(), nullptr);
      }
    }
    out.gen = gen;
    if (!out.ok) out.msg = "No roads or paths near this point.";
    return out;
  });
}

void App::rx_poll() {
  if (rx_job_.valid() && rx_job_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    auto r = rx_job_.get();
    if (r.gen == rx_gen_) {
      rx_busy_ = false;
      rx_msg_ = r.msg;
      rx_res_ = std::move(r);
    } else if (!rx_job_.valid()) {
      rx_busy_ = false;
    }
  }
  // speed-limit view: roads around the view centre (every street from zoom 10.5, the major roads below)
  if (rx_on_ && rx_lim_) {
    const double z = cam_.zoom, lon = geo::lon_of(cam_.cx), lat = geo::lat_of(cam_.cy);
    std::vector<std::string> keys;
    if (z >= 10.5) {
      keys = rx::tiles_around(lon, lat, z >= 12 ? 4000 : 9000);
      if (keys.size() > 9) keys.resize(9);
    } else keys = {"major"};
    std::string k;
    for (const auto& s : keys) k += s + ",";
    k += z < 7 ? "lo" : "hi";
    if (k != rx_lim_want_) {
      rx_lim_want_ = k;
      rx_lim_moved_ = ImGui::GetTime();
    }
    if (k != rx_lim_key_ && !rx_lim_job_.valid() && (ImGui::GetTime() - rx_lim_moved_ > 0.35 || rx_lim_key_.empty())) {
      rx_lim_key_ = k;
      if (!rx_) {
        rx_ = std::make_shared<Reach>();
        rx_->endpoint = opt_.endpoint;
      }
      auto sh = rx_;
      const bool lo = z < 7;
      rx_lim_job_ = std::async(std::launch::async, [sh, keys, lo]() {
        api::Client c(sh->endpoint);
        std::vector<LimEdge> out;
        for (const auto& key : keys) {
          const auto t = sh->tile(c, key);
          if (!t) continue;
          for (int j = 0; j < t->nE; ++j) {
            const auto J = size_t(j);
            if (t->cls[J] >= 16 || (t->fl[J] & 4) || !t->lim[J]) continue;
            if (t->major && t->cls[J] >= 9 && lo) continue;
            LimEdge e;
            e.p.push_back({geo::mx(t->nx[t->a[J]] / 1e5), geo::my(t->ny[t->a[J]] / 1e5)});
            for (uint32_t q = t->go[J]; q < t->go[J + 1]; ++q) e.p.push_back({geo::mx(t->gx[q] / 1e5), geo::my(t->gy[q] / 1e5)});
            e.p.push_back({geo::mx(t->nx[t->b[J]] / 1e5), geo::my(t->ny[t->b[J]] / 1e5)});
            e.lim = t->lim[J];
            e.tg = t->major ? -1 : (t->meta[J] & 1);
            e.cls = t->cls[J];
            e.free = t->free[J];
            e.peak = t->peak[J];
            e.src = t->major ? 0 : (t->meta[J] >> 2) & 3;
            out.push_back(std::move(e));
          }
        }
        return out;
      });
    }
  }
  if (rx_lim_job_.valid() && rx_lim_job_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) rx_lim_edges_ = rx_lim_job_.get();
}

void App::rx_click(double lon, double lat) {
  rx_lon_ = lon;
  rx_lat_ = lat;
  rx_has_o_ = true;
  rx_run();
}

// ------------------------------------------------------------------ drawing

namespace {
const uint8_t kLimC[6][4] = {{20, 170, 120, 255}, {40, 140, 110, 255}, {60, 70, 150, 255}, {80, 40, 200, 200}, {100, 245, 200, 40}, {120, 255, 120, 40}};
ImU32 lim_col(int v, int a) {
  const uint8_t* c = kLimC[0];
  for (const auto& k : kLimC)
    if (v >= k[0]) c = k;
  return IM_COL32(c[1], c[2], c[3], a);
}
const char* const kCls[] = {"Freeway", "Freeway ramp", "Trunk road", "Trunk ramp", "Main road", "Main road ramp", "Secondary road", "Ramp",
                            "Tertiary road", "Ramp", "Minor road", "Residential street", "Living street", "Service road", "Track", "Road"};
}  // namespace

void App::rx_draw() {
  if (!rx_on_) return;
  auto* dl = ImGui::GetBackgroundDrawList();
  const auto S = [&](double wx, double wy) {
    double x, y;
    cam_.to_screen(wx, wy, x, y);
    return ImVec2(float(x), float(y));
  };
  const float sw = float(cam_.w), sh = float(cam_.h);
  const auto off = [&](const ImVec2& a, const ImVec2& b) {
    return std::max(a.x, b.x) < 0 || std::min(a.x, b.x) > sw || std::max(a.y, b.y) < 0 || std::min(a.y, b.y) > sh;
  };
  // speed limits
  rx_lim_hover_ = -1;
  if (rx_lim_ && !rx_lim_edges_.empty()) {
    const ImVec2 mp = ImGui::GetIO().MousePos;
    float bd = 6;
    std::vector<ImVec2> pts;
    for (size_t i = 0; i < rx_lim_edges_.size(); ++i) {
      const auto& e = rx_lim_edges_[i];
      pts.clear();
      for (const auto& p : e.p) pts.push_back(S(p[0], p[1]));
      bool any = false;
      for (const auto& p : pts)
        if (p.x >= -50 && p.x <= sw + 50 && p.y >= -50 && p.y <= sh + 50) {
          any = true;
          break;
        }
      if (!any) continue;
      const float wdt = e.cls <= 1 ? 3.2f : e.cls <= 5 ? 2.6f : e.cls <= 9 ? 2.0f : 1.3f;
      dl->AddPolyline(pts.data(), int(pts.size()), lim_col(e.lim, e.tg == 0 ? 150 : 235), 0, wdt);
      for (size_t k = 1; k < pts.size(); ++k) {
        const ImVec2 a = pts[k - 1], b = pts[k];
        const float vx = b.x - a.x, vy = b.y - a.y, L2 = vx * vx + vy * vy;
        const float u = L2 > 0 ? std::clamp(((mp.x - a.x) * vx + (mp.y - a.y) * vy) / L2, 0.0f, 1.0f) : 0;
        const float d = std::hypot(a.x + u * vx - mp.x, a.y + u * vy - mp.y);
        if (d < bd) {
          bd = d;
          rx_lim_hover_ = int(i);
        }
      }
    }
    if (rx_lim_hover_ >= 0 && !ImGui::GetIO().WantCaptureMouse) {
      const auto& e = rx_lim_edges_[size_t(rx_lim_hover_)];
      pts.clear();
      for (const auto& p : e.p) pts.push_back(S(p[0], p[1]));
      dl->AddPolyline(pts.data(), int(pts.size()), IM_COL32(255, 255, 255, 160), 0, 4);
      ImGui::BeginTooltip();
      ImGui::Text("%d km/h limit \xc2\xb7 %s", e.lim, e.tg == 1 ? "signposted (OpenStreetMap)" : e.tg == 0 ? "legal default" : "lowest limit on this stretch");
      std::string l = e.cls < 16 ? kCls[e.cls] : "Road";
      if (e.free) l += " \xc2\xb7 typical " + std::to_string(e.free) + " km/h, rush hour " + std::to_string(e.peak) + " km/h";
      ImGui::TextUnformatted(l.c_str());
      if (e.src) ImGui::TextUnformatted("Traffic from measured counts");
      ImGui::EndTooltip();
    }
  }
  if (const auto& r = rx_res_; r.ok && r.raster) {
    const int nb = int(r.bands.size());
    // soft band fill (alpha 62 as on the website)
    for (const auto& f : r.fill) {
      const ImVec2 a = S(f.x0, f.y0), b = S(f.x1, f.y1);
      if (off(a, b)) continue;
      const uint8_t* c = rx::band_col(f.b, nb);
      dl->AddRectFilled(ImVec2(std::floor(a.x), std::floor(a.y)), ImVec2(std::ceil(b.x), std::ceil(b.y)), IM_COL32(c[0], c[1], c[2], 62));
    }
    for (const auto& L : r.routes) {
      std::vector<ImVec2> pts;
      for (const auto& p : L.p) pts.push_back(S(p[0], p[1]));
      if (pts.size() >= 2) dl->AddPolyline(pts.data(), int(pts.size()), L.c, 0, L.rail ? 2.5f : 1.5f);
    }
    if (cam_.zoom >= 10.5) {
      const int al = cam_.zoom >= 12.5 ? 190 : 140;
      std::vector<ImVec2> pts;
      for (const auto& e : r.edges) {
        pts.clear();
        bool any = false;
        for (const auto& p : e.p) {
          pts.push_back(S(p[0], p[1]));
          const auto& q = pts.back();
          if (q.x >= 0 && q.x <= sw && q.y >= 0 && q.y <= sh) any = true;
        }
        if (!any) continue;
        const uint8_t* c = rx::band_col(e.band, nb);
        dl->AddPolyline(pts.data(), int(pts.size()), IM_COL32(c[0], c[1], c[2], al), 0, e.cls <= 5 ? 1.8f : 1.0f);
      }
    }
    for (const auto& l : r.lines) {
      const ImVec2 a = S(l.ax, l.ay), b = S(l.bx, l.by);
      if (off(a, b)) continue;
      const uint8_t* c = rx::band_col(l.b, nb);
      dl->AddLine(a, b, IM_COL32(c[0], c[1], c[2], 240), l.b == nb - 1 ? 2.2f : 1.4f);
    }
    if (r.start_m > 15 && rx_has_o_) {  // the dashed access leg
      const ImVec2 a = S(geo::mx(rx_lon_), geo::my(rx_lat_)), b = S(geo::mx(r.start_lon), geo::my(r.start_lat));
      const float L = std::hypot(b.x - a.x, b.y - a.y);
      for (float t = 0; t < L; t += 7) {
        const float t2 = std::min(L, t + 4);
        dl->AddLine(ImVec2(a.x + (b.x - a.x) * t / L, a.y + (b.y - a.y) * t / L), ImVec2(a.x + (b.x - a.x) * t2 / L, a.y + (b.y - a.y) * t2 / L),
                    IM_COL32(255, 255, 255, 200), 1.5f);
      }
    }
  }
  if (rx_has_o_) {
    const ImVec2 o = S(geo::mx(rx_lon_), geo::my(rx_lat_));
    dl->AddCircleFilled(o, 8, IM_COL32(255, 255, 255, 255));
    dl->AddCircle(o, 8, IM_COL32(20, 20, 20, 255), 0, 3);
  }
}

// ------------------------------------------------------------------ the card (website #rxp toolcard)

void App::ui_reach() {
  if (!rx_on_) return;
  const float left = free_left() + 12;
  ImGui::SetNextWindowPos(ImVec2(left, float(cam_.h) - 44), ImGuiCond_Always, ImVec2(0, 1));
  ImGui::SetNextWindowSize(ImVec2(400, 0), ImGuiCond_Always);
  ImGui::SetNextWindowSizeConstraints(ImVec2(400, 0), ImVec2(400, float(cam_.h) - 120));
  ImGui::PushStyleColor(ImGuiCol_WindowBg, col(kPanel));
  ImGui::PushStyleColor(ImGuiCol_Border, col(kLine));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12, 10));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1);
  ImGui::Begin("##reach", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse);
  auto* dl = ImGui::GetWindowDrawList();
  bool rerun = false;
  ImGui::PushFont(font_head_);
  ImGui::TextUnformatted("Measure");
  ImGui::PopFont();
  ImGui::SameLine(0, 8);
  ImGui::AlignTextToFramePadding();
  ImGui::TextColored(col(kMuted), "Travel time: how far can you get?");
  ImGui::SameLine(ImGui::GetWindowWidth() - 34);
  if (ImGui::SmallButton("\xc3\x97##rx")) rx_toggle(false);
  // website part 59: the Measure tabs, Travel time pressed
  ImGui::PushFont(font_mono_);
  const bool sw = ms_tabs(0);
  ImGui::PopFont();
  if (sw || !rx_on_) {
    ImGui::End();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
    return;
  }
  // mode
  static const char* const M[] = {"Car", "Public transport", "Walk", "Cycle"};
  ImGui::PushFont(font_mono_);
  for (int i = 0; i < 4; ++i) {
    if (i) ImGui::SameLine(0, 4);
    if (chip(M[i], rx_mode_ == i, ImVec2(i == 1 ? 130 : 72, 24))) {
      rx_mode_ = i;
      if (i == 2 && rx_min_ > 90) rx_min_ = 60;
      if (i != 0 && rx_tod_ == 3) rx_tod_ = 1;
      rerun = true;
    }
  }
  ImGui::PopFont();
  // minutes
  const int mx = rx_mode_ == 0 ? 180 : rx_mode_ == 2 ? 90 : 120;
  rx_min_ = std::min(rx_min_, mx);
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted("In");
  ImGui::SameLine();
  ImGui::SetNextItemWidth(280);
  int steps = rx_min_ / 5;
  if (ImGui::SliderInt("##rxmin", &steps, 1, mx / 5, "")) rx_min_ = steps * 5;
  if (ImGui::IsItemDeactivatedAfterEdit()) rerun = true;
  ImGui::SameLine();
  ImGui::Text("%d min", rx_min_);
  if (rx_mode_ <= 1) {
    static const char* const L[] = {"Weekday rush hour (7:30)", "Weekday midday", "Evening (20:00)", "Empty roads (no traffic)"};
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Leaving");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(260);
    if (ImGui::BeginCombo("##rxtod", L[rx_tod_])) {
      for (int i = 0; i < (rx_mode_ == 0 ? 4 : 3); ++i)
        if (ImGui::Selectable(L[i], rx_tod_ == i)) {
          rx_tod_ = i;
          rerun = true;
        }
      ImGui::EndCombo();
    }
  }
  if (rx_mode_ == 1) {
    static const char* const TR[] = {"Trains", "BRT", "Buses", "Minibus taxis (modelled)"};
    for (int i = 0; i < 4; ++i) {
      if (i) ImGui::SameLine();
      if (ImGui::Checkbox(TR[i], &rx_tr_[i])) rerun = true;
    }
  }
  // message
  ImGui::PushTextWrapPos(0);
  if (rx_busy_) {
    const float t = float(ImGui::GetTime());
    const ImVec2 p = ImGui::GetCursorScreenPos();
    dl->PathArcTo(ImVec2(p.x + 7, p.y + 8), 5, t * 6, t * 6 + 4.2f, 12);
    dl->PathStroke(u32(kAccent), 0, 2);
    ImGui::Dummy(ImVec2(16, 14));
    ImGui::SameLine();
    ImGui::TextColored(col(kMuted), "%s", rx_msg_.c_str());
  } else if (!rx_has_o_) {
    ImGui::TextColored(col(kMuted), "Click the map to choose where you start.");
  } else if (!rx_msg_.empty()) {
    ImGui::TextColored(col(kMuted), "%s", rx_msg_.c_str());
  }
  ImGui::PopTextWrapPos();
  // legend with km² per band
  const auto bands = rx::bands_for(rx_min_);
  const auto& r = rx_res_;
  const bool have = r.ok && r.raster && r.bands == bands;
  {
    float x = 0;
    const float w = ImGui::GetContentRegionAvail().x;
    ImGui::PushFont(font_small_);
    for (size_t i = 0; i < bands.size(); ++i) {
      char b[96];
      if (have) std::snprintf(b, sizeof b, "%d\xe2\x80\x93%d min \xc2\xb7 %.1f km\xc2\xb2", i ? bands[i - 1] : 0, bands[i], r.area[i]);
      else std::snprintf(b, sizeof b, "%d\xe2\x80\x93%d min", i ? bands[i - 1] : 0, bands[i]);
      const float tw = ImGui::CalcTextSize(b).x + 14;
      if (i > 0 && x + 10 + tw <= w) {
        ImGui::SameLine(0, 10);
        x += 10;
      } else x = 0;
      x += tw;
      const ImVec2 p = ImGui::GetCursorScreenPos();
      const uint8_t* c = rx::band_col(int(i), int(bands.size()));
      dl->AddRectFilled(ImVec2(p.x, p.y + 3), ImVec2(p.x + 10, p.y + 13), IM_COL32(c[0], c[1], c[2], 255), 2);
      ImGui::Dummy(ImVec2(14, 1));
      ImGui::SameLine(0, 0);
      ImGui::TextUnformatted(b);
    }
    ImGui::PopFont();
  }
  if (have) {
    double tot = 0;
    for (const double a : r.area) tot += a;
    char b[200];
    std::snprintf(b, sizeof b, "About %.1f km\xc2\xb2 reachable", tot);
    std::string s = b;
    if (r.start_m > 60)
      s += " \xc2\xb7 start is " + std::to_string(int(std::lround(r.start_m))) + " m from the nearest " + (rx_mode_ == 0 ? "road" : "path") + " (dashed line)";
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(s.c_str());
    ImGui::PopTextWrapPos();
  }
  if (ImGui::Checkbox("Show road speed limits", &rx_lim_)) {
    rx_lim_key_.clear();
    if (!rx_lim_) rx_lim_edges_.clear();
  }
  if (rx_lim_) {
    ImGui::PushFont(font_small_);
    for (int i = 0; i < 6; ++i) {
      if (i) ImGui::SameLine(0, 8);
      const ImVec2 p = ImGui::GetCursorScreenPos();
      dl->AddRectFilled(ImVec2(p.x, p.y + 3), ImVec2(p.x + 10, p.y + 13), lim_col(kLimC[i][0], 255), 2);
      ImGui::SetCursorScreenPos(ImVec2(p.x + 14, p.y));
      ImGui::Text("%d km/h", kLimC[i][0]);
    }
    ImGui::TextColored(col(kMuted), "faint = legal default, not signposted%s", cam_.zoom < 10.5 ? " \xc2\xb7 zoom in for every street" : "");
    ImGui::PopFont();
  }
  if (ImGui::CollapsingHeader("How this is worked out")) {
    static const char* const HOW[] = {
        "Driving speeds start from the posted limit on OpenStreetMap where it is tagged (about 6% of roads by length) and otherwise the legal "
        "default in South Africa: 120 km/h on freeways, 100 km/h outside towns and 60 km/h in towns (town areas are estimated from street "
        "density). Typical speeds are a share of the limit by road type and setting, slower on gravel and tracks. Traffic: on national roads "
        "and on provincial roads in Mpumalanga and Limpopo the slowdown comes from measured traffic counts (SANRAL 2003\xe2\x80\x93" "2005 grown to today "
        "at 2% a year, Mpumalanga 2016\xe2\x80\x93" "2019, Limpopo 2016) through a standard volume-delay curve. Elsewhere it is a generic town rush-hour "
        "factor by road type. Treat times as approximate, plus or minus 20% or more.",
        "Walking at 4.8 km/h to a stop, waiting half the time between services, riding, then walking from the stop. Routes and stops come from "
        "OpenStreetMap (Metrorail in Gauteng, Western Cape, KwaZulu-Natal and Eastern Cape, Gautrain trains and buses, MyCiTi, Rea Vaya, A Re "
        "Yeng, GoGeorge, Harambee, PeopleMover and others) and from published timetables for Algoa Bus (Gqeberha, 2026) and Stellenbosch (2023). "
        "Where no timetable is published, the time between services is assumed by type (for example trains every 20 minutes at rush hour, BRT "
        "every 10). Minibus taxis have no public route data, so they are modelled: a taxi can be caught on any main road after a typical wait "
        "and drives about 30% slower than a car, on main and minor roads only (you walk the residential streets). Real taxi routes, safety and "
        "Metrorail reliability are not captured.",
        "Walking at 4.8 km/h on every street and path that allows people on foot (not on freeways), slower on steps. Hills are not taken into "
        "account yet. The coloured area spreads up to 350 m off the mapped paths.",
        "Cycling at about 16 km/h on roads and cycle paths, 11 km/h on gravel and tracks and 8 km/h on footpaths, not on freeways, obeying "
        "one-way streets. Hills are not taken into account yet."};
    ImGui::PushTextWrapPos(0);
    ImGui::PushFont(font_small_);
    ImGui::TextColored(col(kMuted), "%s Road network: OpenStreetMap contributors (ODbL).", HOW[rx_mode_]);
    ImGui::PopFont();
    ImGui::PopTextWrapPos();
  }
  rx_card_h_ = ImGui::GetWindowHeight();
  ImGui::End();
  ImGui::PopStyleVar(3);
  ImGui::PopStyleColor(2);
  if (rerun) rx_run();
}

// ------------------------------------------------------------------ G-chords (website term_block.js)

bool App::chord_key() {
  const double now = ImGui::GetTime();
  if (chord_until_ > 0) {
    if (now > chord_until_) {  // G alone: Reach
      chord_until_ = 0;
      rx_toggle(!rx_on_);
      return false;
    }
    static const std::pair<ImGuiKey, char> keys[] = {
        {ImGuiKey_S, 's'}, {ImGuiKey_T, 't'}, {ImGuiKey_L, 'l'}, {ImGuiKey_K, 'k'}, {ImGuiKey_V, 'v'}, {ImGuiKey_W, 'w'}, {ImGuiKey_I, 'i'},
        {ImGuiKey_A, 'a'}, {ImGuiKey_H, 'h'}, {ImGuiKey_F, 'f'}, {ImGuiKey_R, 'r'}, {ImGuiKey_M, 'm'}, {ImGuiKey_G, 'g'}};
    static const ImGuiKey digits[] = {ImGuiKey_1, ImGuiKey_2, ImGuiKey_3, ImGuiKey_4, ImGuiKey_5, ImGuiKey_6, ImGuiKey_7, ImGuiKey_8, ImGuiKey_9};
    for (int d = 0; d < 9; ++d)
      if (ImGui::IsKeyPressed(digits[d], false)) {
        chord_until_ = 0;
        const auto& v = settings_->data().value("views", json::array());
        if (size_t(d) < v.size()) load_view(v[size_t(d)].value("name", ""));
        else toast("No view " + std::to_string(d + 1));
        return true;
      }
    for (const auto& [k, c] : keys) {
      if (!ImGui::IsKeyPressed(k, false)) continue;
      chord_until_ = 0;
      switch (c) {
        case 's': open_panel(Panel::Data); break;
        case 't': ana_command("TR", ""); break;
        case 'l': run_command("LIST"); break;
        case 'k': open_panel(Panel::Keys); break;
        case 'v': open_panel(Panel::Live); break;
        case 'w': open_panel(Panel::Watch); break;
        case 'i': open_spot(geo::lon_of(cam_.cx), geo::lat_of(cam_.cy)); break;
        case 'a': ana_command("ANA", ""); break;
        case 'h': fly_to(25.2, -28.8, 5.4); break;
        case 'f': open_panel(Panel::Filter); break;
        case 'm': open_panel(Panel::Measure); break;
        default: rx_toggle(!rx_on_); break;  // r, g
      }
      return true;
    }
    for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_GamepadStart; ++k) {
      const auto key = ImGuiKey(k);
      if (key == ImGuiKey_LeftShift || key == ImGuiKey_RightShift || key == ImGuiKey_G) continue;
      if (ImGui::IsKeyPressed(key, false)) {
        chord_until_ = 0;
        toast(std::string("G ") + ImGui::GetKeyName(key) + " is not a chord. G alone opens Reach");
        return true;
      }
    }
    return true;
  }
  if (ImGui::IsKeyPressed(ImGuiKey_G, false) && !ImGui::GetIO().KeyShift && !measuring_) {
    chord_until_ = now + 0.9;
    return true;
  }
  return false;
}

void App::ui_chord() {
  if (chord_until_ <= 0) return;
  const char* t = "G then S layers \xc2\xb7 T trace \xc2\xb7 L list \xc2\xb7 V live \xc2\xb7 W watch \xc2\xb7 I what is here \xc2\xb7 A analyse \xc2\xb7 H home \xc2\xb7 1\xe2\x80\x93" "9 views \xc2\xb7 alone: Reach";
  auto* dl = ImGui::GetForegroundDrawList();
  const ImVec2 ts = ImGui::CalcTextSize(t);
  const float cx = (free_left() + free_right()) / 2, y = float(cam_.h) - 90;
  const ImVec2 a(cx - ts.x / 2 - 14, y), b(cx + ts.x / 2 + 14, y + ts.y + 14);
  dl->AddRectFilled(a, b, u32(kPanel, 0.97f), 6);
  dl->AddRect(a, b, u32(kLine), 6);
  dl->AddText(ImVec2(a.x + 14, a.y + 7), u32(kInk), t);
}


// ------------------------------------------------------------------ Measure along roads, elevation profile (website Measure v2)

std::vector<measure::LonLat> App::ms_path() const {
  if (measure_mode_ == measure::Mode::Route && !ms_route_.path.empty() && !ms_route_.pending) return ms_route_.path;
  return measure_ll();
}

std::string App::ms_summary() const {
  const auto ll = measure_ll();
  if (measure_mode_ != measure::Mode::Route || !ms_route_.ok) return measure::summary(measure_mode_ == measure::Mode::Route ? measure::Mode::Path : measure_mode_, ll);
  std::string t = measure::fmt_dist(ms_route_.len) + (ms_route_.straight == ms_route_.legs ? " straight line" : ms_rmode_ == 0 ? " by road" : " by path");
  if (ms_route_.time > 0) t += " \xc2\xb7 about " + measure::fmt_time(ms_route_.time) + (ms_rmode_ == 0 ? " driving" : " walking");
  return t;
}

void App::ms_route_run() {
  const auto pts = measure_ll();
  if (pts.size() < 2) {
    ms_route_ = {};
    return;
  }
  if (!rx_) {
    rx_ = std::make_shared<Reach>();
    rx_->endpoint = opt_.endpoint;
  }
  const int gen = ++ms_gen_;
  ms_route_ = {};
  ms_route_.gen = gen;
  ms_route_.pending = true;
  ms_route_.path = pts;
  ms_route_.len = measure::length(pts);
  ms_prof_ = {};
  const rx::Mode mode = ms_rmode_ == 1 ? rx::Walk : ms_rmode_ == 2 ? rx::Bike : rx::Car;
  auto sh = rx_;
  ms_route_job_ = std::async(std::launch::async, [sh, pts, mode, gen]() {
    api::Client c(sh->endpoint);
    // the road tiles within 3 km of every point, and the national major roads for long legs (website msGraphFor)
    std::vector<std::string> keys;
    double span = 0;
    for (size_t i = 0; i < pts.size(); ++i) {
      for (const auto& k : rx::tiles_around(pts[i][0], pts[i][1], 3000))
        if (std::find(keys.begin(), keys.end(), k) == keys.end()) keys.push_back(k);
      if (i) span = std::max(span, measure::metres(pts[i - 1], pts[i]));
    }
    if (keys.size() > 30) keys.resize(30);
    if (span > 15000) keys.push_back("major");
    std::vector<std::shared_ptr<const rx::Tile>> tiles;
    for (const auto& k : keys)
      if (auto t = sh->tile(c, k)) tiles.push_back(t);
    MsRoute R;
    R.gen = gen;
    R.legs = int(pts.size()) - 1;
    R.ok = true;
    const auto straight = [&](size_t i) {
      R.path.push_back(pts[i - 1]);
      R.path.push_back(pts[i]);
      R.len += measure::metres(pts[i - 1], pts[i]);
      ++R.straight;
    };
    if (tiles.empty()) {
      for (size_t i = 1; i < pts.size(); ++i) straight(i);
      return R;
    }
    const rx::Graph G = rx::build(tiles);
    const rx::Spatial S = rx::spatial(G, mode);
    for (size_t i = 1; i < pts.size(); ++i) {
      const auto a = rx::snap(G, S, pts[i - 1][0], pts[i - 1][1], 800), b = rx::snap(G, S, pts[i][0], pts[i][1], 800);
      if (a.v < 0 || b.v < 0) {
        straight(i);
        continue;
      }
      rx::SearchOpt o;
      o.mode = mode;
      o.tod = rx::Day;
      o.budget = 6 * 3600;
      o.starts = {{a.v, 0}};
      o.prev = true;
      o.target = b.v;
      const auto r = rx::search(G, o);
      if (!(r.dist[size_t(b.v)] < INFINITY)) {
        straight(i);
        continue;
      }
      R.time += r.dist[size_t(b.v)];
      R.path.push_back(pts[i - 1]);
      R.len += a.m;
      std::vector<int> seq;  // adjacency entries from a to b
      for (int v = b.v; v != a.v && r.pe[size_t(v)] != std::numeric_limits<int>::min();) {
        const int e = r.pe[size_t(v)];
        seq.push_back(e);
        const size_t j = size_t(e < 0 ? ~e : e);
        v = e < 0 ? G.eb[j] : G.ea[j];
      }
      std::reverse(seq.begin(), seq.end());
      for (const int e : seq) {
        const size_t j = size_t(e < 0 ? ~e : e);
        auto P = rx::edge_path(G, j);
        if (e < 0) std::reverse(P.begin(), P.end());
        R.path.insert(R.path.end(), P.begin() + (R.path.empty() ? 0 : 1), P.end());
        R.len += G.len[j];
      }
      R.path.push_back(pts[i]);
      R.len += b.m;
    }
    return R;
  });
}

void App::ms_prof_run() {
  const auto P = ms_path();
  if (P.size() < 2) return;
  if (!elev_) elev_ = std::make_shared<elev::Store>(opt_.endpoint);
  const int gen = ms_gen_;
  ms_prof_ = {};
  ms_prof_.gen = gen;
  ms_prof_.st = 1;
  auto ev = elev_;
  ms_prof_job_ = std::async(std::launch::async, [ev, P, gen]() {
    MsProf out;
    out.gen = gen;
    int z = 10;
    out.S = measure::profile_points(P, z);
    for (auto& s : out.S)
      if (const auto h = ev->height(s.c[0], s.c[1], z)) s.h = *h;
    out.p = measure::profile_stats(out.S);
    out.st = out.p.any ? 3 : 2;
    return out;
  });
}

void App::ms_poll() {
  // a point added or removed, another mode: route again, and read the profile once the line is finished
  std::string sig = std::to_string(int(measure_mode_)) + "|" + std::to_string(ms_rmode_) + "|" + (measuring_ ? "1" : "0");
  for (const auto& [x, y] : measure_) sig += "|" + std::to_string(x) + "," + std::to_string(y);
  if (sig != ms_sig_) {
    ms_sig_ = sig;
    ++ms_gen_;
    ms_route_ = {};
    ms_prof_ = {};
    if (measuring_ && measure_mode_ == measure::Mode::Route && measure_.size() >= 2) ms_route_run();
  }
  const bool line = measure_mode_ == measure::Mode::Path || measure_mode_ == measure::Mode::Route;
  if (measuring_ && measure_done_ && line && ms_prof_.st == 0 && measure_.size() >= 2 &&
      (measure_mode_ != measure::Mode::Route || (ms_route_.ok && !ms_route_.pending)))
    ms_prof_run();
  const auto ready = [](auto& f) { return f.valid() && f.wait_for(std::chrono::seconds(0)) == std::future_status::ready; };
  if (ready(ms_route_job_)) {
    auto r = ms_route_job_.get();
    if (r.gen == ms_gen_) {
      ms_route_ = std::move(r);
      if (measure_done_) ms_prof_run();
    }
  }
  if (ready(ms_prof_job_)) {
    auto p = ms_prof_job_.get();
    if (p.gen == ms_gen_) ms_prof_ = std::move(p);
  }
}

// the website's profile chart: filled area under the line, low and high on the left, 0 and the length below;
// the hovered point shows its distance and height and is marked on the map
void App::ui_ms_profile(float w) {
  if (ms_prof_.st == 1) {
    ImGui::TextColored(col(kMuted), "Reading elevation\xe2\x80\xa6");
    return;
  }
  if (ms_prof_.st == 2) {
    ImGui::TextColored(col(kMuted), "No elevation here.");
    return;
  }
  if (ms_prof_.st != 3) return;
  std::vector<const measure::Sample*> S;
  for (const auto& s : ms_prof_.S)
    if (!std::isnan(s.h)) S.push_back(&s);
  if (S.size() < 2) return;
  const auto& p = ms_prof_.p;
  const float H = 96;
  const double L = S.back()->d > 0 ? S.back()->d : 1, lo = std::floor(p.lo / 10) * 10, hi = std::max(lo + 20, std::ceil(p.hi / 10) * 10);
  const ImVec2 o = ImGui::GetCursorScreenPos();
  const float x0 = o.x + 44, x1 = o.x + w - 4, y0 = o.y + 6, y1 = o.y + H - 14;
  const auto X = [&](double d) { return float(x0 + d / L * (x1 - x0)); };
  const auto Y = [&](double h) { return float(y1 - (h - lo) / (hi - lo) * (y1 - y0)); };
  auto* dl = ImGui::GetWindowDrawList();
  const ImU32 ac = u32(kAccent), fill = u32(kAccent, 0.16f);
  for (size_t i = 1; i < S.size(); ++i) {
    const float xa = X(S[i - 1]->d), xb = X(S[i]->d), ya = Y(S[i - 1]->h), yb = Y(S[i]->h);
    dl->AddQuadFilled(ImVec2(xa, ya), ImVec2(xb, yb), ImVec2(xb, y1), ImVec2(xa, y1), fill);
  }
  std::vector<ImVec2> line;
  for (const auto* s : S) line.emplace_back(X(s->d), Y(s->h));
  dl->AddPolyline(line.data(), int(line.size()), ac, 0, 1.6f);
  const auto ax = [&](float x, float y, const std::string& t, bool right = false) {
    const float tw = right ? font_mono_->CalcTextSizeA(10, FLT_MAX, 0, t.c_str()).x : 0;
    dl->AddText(font_mono_, 10, ImVec2(x - tw, y - 6), u32(kMuted), t.c_str());
  };
  ax(o.x + 2, Y(hi), std::to_string(int(hi)) + " m");
  ax(o.x + 2, y1 - 6, std::to_string(int(lo)) + " m");
  ax(x0, o.y + H - 6, "0");
  ax(x1, o.y + H - 6, measure::fmt_dist(L), true);
  ImGui::InvisibleButton("##msprof", ImVec2(w, H));
  ms_phov_ = -1;
  if (ImGui::IsItemHovered()) {
    const float mx = ImGui::GetIO().MousePos.x;
    const double d = std::clamp(double((mx - x0) / (x1 - x0)), 0.0, 1.0) * L;
    size_t k = 0;
    for (size_t i = 0; i < S.size(); ++i)
      if (std::fabs(S[i]->d - d) < std::fabs(S[k]->d - d)) k = i;
    dl->AddLine(ImVec2(X(S[k]->d), y0), ImVec2(X(S[k]->d), y1), u32(kInk, 0.5f));
    ms_phov_ = int(k);
    ms_phov_ll_ = S[k]->c;
    ImGui::SetTooltip("%s \xc2\xb7 %d m", measure::fmt_dist(S[k]->d).c_str(), int(std::lround(S[k]->h)));
  }
  char b[160];
  std::snprintf(b, sizeof b, "Climb %d m \xc2\xb7 descent %d m \xc2\xb7 %d\xe2\x80\x93%d m \xc2\xb7 steepest %d%%", int(p.up), int(p.down), int(p.lo),
                int(p.hi), int(std::lround(p.grade)));
  ImGui::PushTextWrapPos(0);
  ImGui::TextColored(col(kMuted), "%s", b);
  ImGui::PopTextWrapPos();
}

}  // namespace gsa
