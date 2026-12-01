// 3D view: raised terrain from the dem pack and orbit (website patch_3d2 / v93 / patch_render95).
#include <cmath>

#include "app.hpp"

namespace gsa {

namespace {
// relief exaggeration by zoom band, as on the website: a 3 km peak is invisible across a 1,700 km country,
// so the far views stretch height more
double ex_for(double z) { return z < 5.5 ? 5 : z < 7 ? 3.4 : z < 8.5 ? 2.4 : z < 10.5 ? 1.7 : 1.35; }

std::shared_ptr<geo::HeightField> build_field(elev::Store& st, double cx, double cy, double span, int dz) {
  const int N = MapRenderer::kHeightN;
  auto f = std::make_shared<geo::HeightField>();
  f->n = N;
  f->span = span;
  f->x0 = cx - span / 2;
  f->y0 = cy - span / 2;
  f->m.assign(size_t(N) * size_t(N), 0.0f);
  const double nt = double(1 << dz);
  const size_t NN = static_cast<size_t>(N);
  std::vector<int> tx(NN), ty(NN);
  std::vector<double> fx(NN), fy(NN);
  for (int i = 0; i < N; ++i) {
    const double x = std::clamp(f->x0 + (i + 0.5) / N * span, 0.0, 1.0 - 1e-12) * nt;
    const double y = std::clamp(f->y0 + (i + 0.5) / N * span, 0.0, 1.0 - 1e-12) * nt;
    tx[size_t(i)] = int(x), fx[size_t(i)] = x - int(x);
    ty[size_t(i)] = int(y), fy[size_t(i)] = y - int(y);
  }
  std::map<long long, std::shared_ptr<const elev::Heights>> tiles;
  auto get = [&](int x, int y) -> const elev::Heights* {
    const long long k = (long long)x << 32 | (unsigned)y;
    auto it = tiles.find(k);
    if (it == tiles.end()) it = tiles.emplace(k, st.tile(dz, x, y)).first;
    return it->second.get();
  };
  // Many adjacent samples belong to the same source tile. Resolve it once
  // per horizontal run instead of looking it up for all 1,048,576 samples.
  for (int first = 0; first < N;) {
    int end = first + 1;
    while (end < N && tx[size_t(end)] == tx[size_t(first)]) ++end;
    for (int j = 0; j < N; ++j) {
      const auto* t = get(tx[size_t(first)], ty[size_t(j)]);
      if (!t || t->w < 2 || t->h < 2) continue;
      for (int i = first; i < end; ++i)
        f->m[size_t(j) * NN + size_t(i)] = float(std::max(-50.0, elev::sample(*t, fx[size_t(i)], fy[size_t(j)])));
    }
    first = end;
  }
  return f;
}
}  // namespace

void App::terrain_update(double dt) {
  // orbit: 6 degrees a second, as on the website; it stops when the map goes flat
  if (orbit_) {
    if (pitch_target_ <= 0) orbit_ = false;
    else cam_.bearing = std::fmod(cam_.bearing + dt * 6.0 + 540.0, 360.0) - 180.0;
  }
  if (pitch_target_ <= 0 && cam_.bearing != 0) {  // back to 2D: north up again
    const double step = std::max(0.5, dt * 180.0);
    cam_.bearing = std::abs(cam_.bearing) <= step ? 0.0 : cam_.bearing - std::copysign(step, cam_.bearing);
  }
  const bool want = cam_.pitch > 1 && lstate_.terrain && has_dem_;
  if (hf_job_.valid() && hf_job_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    try {
      hf_ = hf_job_.get();
      hf_fade_ = 0;
    } catch (...) {
    }
  }
  if (!want) {
    cam_.terrain = nullptr;
    cam_.exag = 0;
    return;
  }
  // the ground the view covers, ignoring the hills
  geo::Camera flat = cam_;
  flat.terrain = nullptr;
  double x0 = 1, y0 = 1, x1 = 0, y1 = 0;
  for (const auto& [sx, sy] : {std::pair{0.0, 0.0}, {flat.w, 0.0}, {0.0, flat.h}, {flat.w, flat.h}, {flat.w / 2, 0.0}}) {
    double x, y;
    flat.to_world(sx, sy, x, y);
    x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
  }
  const double span = std::clamp(std::max(x1 - x0, y1 - y0) * 1.15, 1e-5, 0.3);
  const int dz = std::clamp(int(std::ceil(std::log2(MapRenderer::kHeightN / (span * 256.0)))), 0, 10);
  const bool inside = hf_ && x0 >= hf_->x0 && y0 >= hf_->y0 && x1 <= hf_->x0 + hf_->span && y1 <= hf_->y0 + hf_->span;
  if ((!inside || dz != hf_dz_) && !hf_job_.valid()) {
    if (!elev_) elev_ = std::make_shared<elev::Store>(opt_.endpoint);
    auto st = elev_;
    const double cx = (x0 + x1) / 2, cy = (y0 + y1) / 2, sp = std::min(0.4, span * 1.5);
    hf_dz_ = dz;
    hf_job_ = std::async(std::launch::async, [st, cx, cy, sp, dz] { return build_field(*st, cx, cy, sp, dz); });
  }
  // A jump can finish before its new elevation field. Do not stretch the
  // edge of the previous city's field across the destination.
  if (!hf_ || cam_.cx < hf_->x0 || cam_.cy < hf_->y0 ||
      cam_.cx > hf_->x0 + hf_->span || cam_.cy > hf_->y0 + hf_->span) {
    cam_.terrain = nullptr;
    cam_.exag = 0;
    return;
  }
  hf_fade_ = std::min(1.0, hf_fade_ + dt / 0.5);  // ease the relief in when it first arrives
  map_->set_terrain(hf_);
  cam_.terrain = hf_.get();
  cam_.exag = ex_for(cam_.zoom) * std::clamp((cam_.pitch - 1) / 20.0, 0.0, 1.0) * hf_fade_;
  cam_.h0 = hf_->at(cam_.cx, cam_.cy);
}

void App::orbit_toggle() {
  if (orbit_) {
    orbit_ = false;
    return;
  }
  orbit_ = true;
  if (cam_.pitch <= 5) {
    pitch_target_ = 60;
    if (cam_.bearing == 0) cam_.bearing = -20;
  }
}

}  // namespace gsa
