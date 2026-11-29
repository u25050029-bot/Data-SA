#include "elev.hpp"

#include <algorithm>
#include <cmath>

#include <stb_image.h>

#include "geo.hpp"

namespace gsa::elev {

std::shared_ptr<const Heights> decode(const std::string& png) {
  int w = 0, h = 0, n = 0;
  unsigned char* px = stbi_load_from_memory(reinterpret_cast<const unsigned char*>(png.data()), int(png.size()), &w, &h, &n, 3);
  if (!px) return nullptr;
  auto t = std::make_shared<Heights>();
  t->w = w;
  t->h = h;
  t->m.resize(size_t(w) * size_t(h));
  for (size_t i = 0; i < t->m.size(); ++i) {
    const double v = (double(px[i * 3]) * 65536 + double(px[i * 3 + 1]) * 256 + double(px[i * 3 + 2])) * 0.1 - 10000;
    t->m[i] = float(std::max(-500.0, v));
  }
  stbi_image_free(px);
  return t;
}

double sample(const Heights& t, double fx, double fy) {
  const double px = std::clamp(fx, 0.0, 1.0) * (t.w - 1), py = std::clamp(fy, 0.0, 1.0) * (t.h - 1);
  const int i = std::min(t.w - 2, int(px)), j = std::min(t.h - 2, int(py));
  const double u = px - i, v = py - j;
  const auto H = [&](int x, int y) { return double(t.m[size_t(y) * size_t(t.w) + size_t(x)]); };
  return H(i, j) * (1 - u) * (1 - v) + H(i + 1, j) * u * (1 - v) + H(i, j + 1) * (1 - u) * v + H(i + 1, j + 1) * u * v;
}

namespace {
long long key(int z, int x, int y) { using LL = long long;
  return (LL(z) << 48) | (LL(x) << 24) | LL(y); }
void tile_of(double lon, double lat, int z, int& x, int& y, double& fx, double& fy) {
  const double n = double(1 << z);
  const double X = (lon + 180) / 360 * n, Y = geo::my(lat) * n;
  x = int(std::floor(X));
  y = int(std::floor(Y));
  fx = X - x;
  fy = Y - y;
}
}  // namespace

std::shared_ptr<const Heights> Store::tile_cached(int z, int x, int y) const {
  std::lock_guard<std::mutex> l(m_);
  const auto it = cache_.find(key(z, x, y));
  return it == cache_.end() ? nullptr : it->second;
}

std::shared_ptr<const Heights> Store::tile(int z, int x, int y) {
  const long long k = key(z, x, y);
  {
    std::lock_guard<std::mutex> l(m_);
    if (have_.count(k)) return cache_[k];
  }
  std::shared_ptr<const Heights> t;
  try {
    api::Client c(ep_);
    const auto r = c.tile("dem", z, uint32_t(x), uint32_t(y));
    if (r.status == 200) t = decode(r.body);
  } catch (...) {
  }
  std::lock_guard<std::mutex> l(m_);
  cache_[k] = t;
  have_[k] = true;
  return t;
}

std::optional<double> Store::height(double lon, double lat, int z) {
  int x, y;
  double fx, fy;
  tile_of(lon, lat, z, x, y, fx, fy);
  const auto t = tile(z, x, y);
  if (!t) return std::nullopt;
  return sample(*t, fx, fy);
}

std::optional<double> Store::peek(double lon, double lat, int z) const {
  int x, y;
  double fx, fy;
  tile_of(lon, lat, z, x, y, fx, fy);
  const auto t = tile_cached(z, x, y);
  if (!t) return std::nullopt;
  return sample(*t, fx, fy);
}

}  // namespace gsa::elev
