// Ground height from the dem pack (the website's terrain tiles: Copernicus DEM GLO-30, Mapbox terrain-RGB,
// z0-10). Used by the Measure elevation profile and the raised 3D terrain.
#pragma once

#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

#include "api_client.hpp"

namespace gsa::elev {

struct Heights {
  int w = 0, h = 0;
  std::vector<float> m;  // metres, row-major, north first
};

// decode one terrain-RGB PNG tile (height = (R*65536 + G*256 + B) * 0.1 - 10000)
std::shared_ptr<const Heights> decode(const std::string& png);

class Store {
 public:
  explicit Store(api::Endpoint ep) : ep_(std::move(ep)) {}
  // Height at a point from zoom z tiles (fetched and cached as needed; blocks, so call it from a worker).
  // nullopt where the pack has no tile (the sea) or the pack is missing.
  std::optional<double> height(double lon, double lat, int z);
  // The same from tiles already cached, without fetching (for the frame loop).
  std::optional<double> peek(double lon, double lat, int z) const;
  // a cached tile, or null (nothing fetched)
  std::shared_ptr<const Heights> tile_cached(int z, int x, int y) const;
  std::shared_ptr<const Heights> tile(int z, int x, int y);  // fetches (blocking)

 private:
  api::Endpoint ep_;
  mutable std::mutex m_;
  std::map<long long, std::shared_ptr<const Heights>> cache_;  // null: no tile there
  std::map<long long, bool> have_;
};

// bilinear sample of a tile at fractional tile coordinates fx, fy (0..1)
double sample(const Heights& t, double fx, double fy);

}  // namespace gsa::elev
