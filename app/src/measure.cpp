#include "measure.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace gsa::measure {

namespace {
constexpr double kR = 6371008.8, kPi = 3.14159265358979323846, kRad = kPi / 180;

std::string fmt1(double v) {
  // one decimal under 100, none above (the website's fmt1)
  char b[32];
  std::snprintf(b, sizeof b, v < 100 ? "%.1f" : "%.0f", v);
  return b;
}
}  // namespace

double metres(const LonLat& a, const LonLat& b) {
  const double la1 = a[1] * kRad, la2 = b[1] * kRad, dl = (b[0] - a[0]) * kRad;
  const double s = std::pow(std::sin((la2 - la1) / 2), 2) + std::cos(la1) * std::cos(la2) * std::pow(std::sin(dl / 2), 2);
  return 2 * kR * std::asin(std::sqrt(s));
}

double bearing(const LonLat& a, const LonLat& b) {
  const double la1 = a[1] * kRad, la2 = b[1] * kRad, dl = (b[0] - a[0]) * kRad;
  const double y = std::sin(dl) * std::cos(la2), x = std::cos(la1) * std::sin(la2) - std::sin(la1) * std::cos(la2) * std::cos(dl);
  return std::fmod(std::atan2(y, x) / kRad + 360, 360);
}

double length(const std::vector<LonLat>& p) {
  double s = 0;
  for (size_t i = 1; i < p.size(); ++i) s += metres(p[i - 1], p[i]);
  return s;
}

double area_m2(const std::vector<LonLat>& r) {
  double s = 0;
  for (size_t i = 0; i < r.size(); ++i) {
    const auto& a = r[i];
    const auto& b = r[(i + 1) % r.size()];
    s += (b[0] - a[0]) * kRad * (2 + std::sin(a[1] * kRad) + std::sin(b[1] * kRad));
  }
  return std::abs(s * kR * kR / 2);
}

std::string fmt_dist(double m) {
  char b[32];
  if (m >= 10000) return fmt1(m / 1000) + " km";
  if (m >= 1000) {
    std::snprintf(b, sizeof b, "%.2f km", m / 1000);
    return b;
  }
  std::snprintf(b, sizeof b, "%d m", int(std::lround(m)));
  return b;
}

std::string fmt_area(double m2) {
  if (m2 >= 1e6) return fmt1(m2 / 1e6) + " km\xc2\xb2";
  if (m2 >= 1e4) return fmt1(m2 / 1e4) + " ha";
  return std::to_string(std::lround(m2)) + " m\xc2\xb2";
}

std::string summary(Mode mode, const std::vector<LonLat>& p) {
  if (mode == Mode::Circle && p.size() == 2) {
    const double r = metres(p[0], p[1]);
    return "Radius " + fmt_dist(r) + " \xc2\xb7 area " + fmt_area(kPi * r * r);
  }
  if (mode == Mode::Area && p.size() >= 3) {
    auto ring = p;
    ring.push_back(p[0]);
    return fmt_area(area_m2(p)) + " \xc2\xb7 perimeter " + fmt_dist(length(ring));
  }
  return fmt_dist(length(p));
}

std::string fmt_time(double sec) {
  const long m = std::lround(sec / 60);
  return m >= 60 ? std::to_string(m / 60) + " h " + std::to_string(m % 60) + " min" : std::to_string(m) + " min";
}

std::vector<Sample> profile_points(const std::vector<LonLat>& P, int& z) {
  std::vector<Sample> S;
  if (P.size() < 2) return S;
  std::vector<double> cum{0};
  for (size_t i = 1; i < P.size(); ++i) cum.push_back(cum.back() + metres(P[i - 1], P[i]));
  const double L = cum.back();
  const int n = int(std::min(300.0, std::max(40.0, std::round(L / 30))));
  z = L < 60000 ? 10 : L < 300000 ? 8 : 6;
  size_t seg = 0;
  for (int k = 0; k <= n; ++k) {
    const double d = L * k / n;
    while (seg + 2 < P.size() && cum[seg + 1] < d) ++seg;
    const double f = cum[seg + 1] > cum[seg] ? (d - cum[seg]) / (cum[seg + 1] - cum[seg]) : 0;
    Sample s;
    s.d = d;
    s.c = {P[seg][0] + (P[seg + 1][0] - P[seg][0]) * f, P[seg][1] + (P[seg + 1][1] - P[seg][1]) * f};
    S.push_back(s);
  }
  return S;
}

Profile profile_stats(const std::vector<Sample>& S) {
  Profile p;
  p.hi = -1e9;
  p.lo = 1e9;
  const Sample* last = nullptr;
  std::vector<const Sample*> V;
  for (const auto& s : S) {
    if (std::isnan(s.h)) continue;
    const double h = std::round(s.h);
    if (last) {
      const double dh = h - std::round(last->h);
      if (dh > 0) p.up += dh;
      else p.down -= dh;
    }
    last = &s;
    p.hi = std::max(p.hi, h);
    p.lo = std::min(p.lo, h);
    V.push_back(&s);
  }
  p.any = !V.empty();
  for (size_t i = 0, j = 0; i < V.size(); ++i) {
    while (j < V.size() && V[j]->d - V[i]->d < 100) ++j;
    if (j < V.size()) p.grade = std::max(p.grade, std::fabs(std::round(V[j]->h) - std::round(V[i]->h)) / (V[j]->d - V[i]->d) * 100);
  }
  return p;
}

std::string hint(Mode mode, size_t n) {
  if (mode == Mode::Circle) return n ? "Click to set the radius" : "Click the centre";
  if (n == 0) return "Click to start";
  if (mode == Mode::Area) return "Keep clicking \xc2\xb7 click the first point to close";
  return "Keep clicking \xc2\xb7 Enter or click the last point to finish";
}

std::string geojson(Mode mode, const std::vector<LonLat>& p) {
  auto pt = [](const LonLat& c) {
    char b[64];
    std::snprintf(b, sizeof b, "[%.6f,%.6f]", c[0], c[1]);
    return std::string(b);
  };
  std::string coords;
  for (const auto& c : p) coords += (coords.empty() ? "" : ",") + pt(c);
  if (mode == Mode::Area && p.size() >= 3)
    return R"({"type":"Feature","properties":{"area_m2":)" + std::to_string(std::lround(area_m2(p))) +
           R"(},"geometry":{"type":"Polygon","coordinates":[[)" + coords + "," + pt(p[0]) + "]]}}";
  if (mode == Mode::Circle && p.size() == 2)
    return R"({"type":"Feature","properties":{"radius_m":)" + std::to_string(std::lround(metres(p[0], p[1]))) +
           R"(},"geometry":{"type":"Point","coordinates":)" + pt(p[0]) + "}}";
  return R"({"type":"Feature","properties":{"length_m":)" + std::to_string(std::lround(length(p))) +
         R"(},"geometry":{"type":"LineString","coordinates":[)" + coords + "]}}";
}

}  // namespace gsa::measure
