// Measure v2 as on the website: a path, an area, a circle or a route along roads, with the website's distance
// and area formats and the elevation profile of a path or route.
#pragma once

#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace gsa::measure {

enum class Mode { Path, Area, Circle, Route };
using LonLat = std::array<double, 2>;

double metres(const LonLat& a, const LonLat& b);          // great circle (haversine)
double bearing(const LonLat& a, const LonLat& b);         // degrees from north, 0..360
double length(const std::vector<LonLat>& pts);            // along the path
double area_m2(const std::vector<LonLat>& ring);          // spherical polygon area
std::string fmt_dist(double m);                            // 850 m, 1.25 km, 12.5 km
std::string fmt_area(double m2);                           // 900 m², 4.5 ha, 12.5 km²
// The one-line result once a measurement is finished ("12.5 km", "4.5 ha · perimeter 1.2 km" ...).
std::string summary(Mode mode, const std::vector<LonLat>& pts);
// What to do next while measuring ("Click to start", "Keep clicking · click the first point to close").
std::string hint(Mode mode, size_t points);
std::string fmt_time(double s);                            // 25 min, 1 h 5 min

// Elevation profile (website msProfile): n+1 evenly spaced points along a path (n 40..300, one per ~30 m),
// sampled from tiles of zoom z (10 under 60 km, 8 under 300 km, else 6).
struct Sample {
  double d = 0;  // metres from the start
  LonLat c{};
  double h = NAN;  // metres, NAN where there is no elevation
};
std::vector<Sample> profile_points(const std::vector<LonLat>& path, int& z);
struct Profile {
  double up = 0, down = 0, hi = 0, lo = 0, grade = 0;  // climb, descent, highest, lowest (m), steepest % over 100 m
  bool any = false;
};
Profile profile_stats(const std::vector<Sample>& s);

// GeoJSON of the measurement, for Copy.
std::string geojson(Mode mode, const std::vector<LonLat>& pts);

}  // namespace gsa::measure
