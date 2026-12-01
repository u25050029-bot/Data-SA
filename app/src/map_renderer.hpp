// Draws vector tiles with one Vulkan pipeline (fills, lines and symbols share a vertex format).
#pragma once

#include <array>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <memory>
#include <optional>
#include <vector>

#include "geo.hpp"
#include "vertex_pool.hpp"
#include "map_labels.hpp"
#include "mesh.hpp"
#include "text/atlas.hpp"
#include "text/labels.hpp"
#include "text_renderer.hpp"
#include "style.hpp"
#include "tiles.hpp"
#include "vk_context.hpp"

namespace gsa {

struct PackZoom {
  std::string pack;
  int minzoom = 0, maxzoom = 14;
  double show_from = 0;  // no tiles are fetched or drawn below this zoom (buildings: 13)
};

class MapRenderer {
 public:
  explicit MapRenderer(vk::Context& ctx);
  ~MapRenderer();

  void set_style(const layers::MapStyle& s);
  const layers::MapStyle& map_style() const { return style_; }
  void add(const LoadedTile& t);
  // The tile can be drawn (its mesh is built, or the pack has nothing there).
  bool has(const TileKey& k) const {
    auto it = tiles_.find(k);
    return it != tiles_.end() && (it->second.meshed || it->second.raster || it->second.ready || !it->second.tile);
  }
  // The tile has arrived (it may still be meshing): the loader need not fetch it again.
  bool known(const TileKey& k) const { return tiles_.count(k) != 0; }
  // Share of the view's tiles drawn at their own zoom (1 = sharp everywhere), and of those with nothing
  // drawn at all, not even a parent (holes). For the --bench report.
  void coverage(const geo::Camera& cam, const std::vector<PackZoom>& packs, double& exact, double& holes) const;
  // Meshes are being built on the worker threads (new tiles or a style change).
  bool meshing() const;

  // Tiles the view needs (for the loader), best first; with `prefetch`, then a margin around the view.
  std::vector<TileKey> needed(const geo::Camera& cam, const std::vector<PackZoom>& packs, bool prefetch = false) const;

  // Loads the label fonts from the assets folder; returns false when one is missing.
  bool load_fonts(const std::string& assets_dir);
  // Before the frame: picks the tiles to draw and places labels clear of `blockers` (interface
  // rectangles, logical pixels). dt < 0 skips label fades.
  void set_label_hold(bool hold) {
    if (hold != label_hold_) labels_reusable_ = false;
    label_hold_ = hold;
    engine_.set_hold(hold);
  }
  // Selected areas on the ground (an open plot, the ctrl-click selection), drawn by the map itself so they lie on the
  // terrain under the buildings in 3D (website patch_render102): fill with the tile fills, outline before the buildings.
  struct Highlight {
    std::vector<std::array<double, 2>> ring;  // world units
    uint32_t fill = 0, line = 0;              // packed RGBA as ImGui's IM_COL32; 0 = none
    float width = 2;                          // outline width in pixels
    bool operator==(const Highlight&) const = default;
  };
  void set_highlights(const std::vector<Highlight>& hs);
  void prepare(const geo::Camera& cam, const std::vector<PackZoom>& packs, const std::vector<text::Rect>& blockers,
               double dt);
  // Outside the render pass: uploads the glyph atlas when it changed, and new image tiles.
  void upload(VkCommandBuffer cmd);
  // Inside the render pass: fills, image layers, lines, then icons and text.
  void draw(VkCommandBuffer cmd, const geo::Camera& cam, float dpr);
  // raised 3D terrain: the ground heights the shaders use (n must be kHeightN); null = flat
  static constexpr int kHeightN = 1024;
  void set_terrain(std::shared_ptr<const geo::HeightField> f);

  bool labels_animating() const { return engine_.animating(); }
  size_t landmarks_drawn() const { return engine_.landmarks_drawn(); }
  size_t labels_placed() const { return engine_.placed(); }
  // The facility icon under a screen point (logical pixels), from the last prepare().
  const map_labels::FeatureRef* pick_icon(double sx, double sy) const;
  // Facilities drawn in the last frame (for lists and ranking).
  const std::vector<map_labels::FeatureRef>& drawn_facilities() const { return picks_; }
  // Municipality / province feature under a world point, from loaded admin tiles.
  const mvt::Feature* pick(double wx, double wy, const std::string& layer, double zoom) const;
  // The top website-layer feature under a screen point (points and lines within a few pixels).
  struct WebHit {
    const mvt::Feature* feature = nullptr;
    std::string layer;
    double wx = 0, wy = 0;  // world position of the feature (point) or of the click
    uint32_t tz = 0, tx = 0, ty = 0;  // the tile it came from
  };
  // A polygon hit's outer ring in world units (website fb102: the plot of a house, and its outline).
  std::vector<std::pair<double, double>> web_ring(const WebHit& h) const;
  // The buildings whose centre lies in a world-unit ring, from the buildings pack tiles loaded now.
  struct Bld {
    std::vector<std::pair<double, double>> ring;
    double h = 0, m2 = 0;
    int k = 3;  // 0 house, 1 flats, 2 workplace, 3 other
  };
  std::vector<Bld> buildings_in(const std::vector<std::pair<double, double>>& ring) const;
  std::optional<Bld> building_at(double wx, double wy) const;
  std::optional<WebHit> pick_web(double sx, double sy, const geo::Camera& cam) const;
  // Point features of one layer in the tiles drawn last frame, with their world position. A spot can
  // come twice (a parent tile stands in next to a loaded child), so callers dedupe.
  void points(const std::string& pack, const std::string& layer,
              const std::function<void(const mvt::Feature&, double wx, double wy)>& fn) const;
  size_t tile_count() const { return tiles_.size(); }
  size_t vertex_count() const { return vertices_; }
  size_t building_vertices() const { return building_vertices_; }

 private:
  struct GpuImage {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory mem = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkDescriptorSet set = VK_NULL_HANDLE;
  };
  struct GpuTile {
    std::shared_ptr<const mvt::Tile> tile;
    std::shared_ptr<const Raster> raster;  // image packs: kept until uploaded
    vk::Slice buf;
    GpuImage img;
    bool ready = false;  // image uploaded
    bool meshed = false;  // buf holds a mesh (maybe of an older style while the new one builds)
    uint64_t gen = 0;     // style generation of buf
    uint32_t fill = 0, lines = 0, symbols = 0;
    uint64_t used = 0;
  };
  // One image tile, or the matching part of a loaded ancestor, on one screen tile.
  struct RasterDraw {
    TileKey src;
    geo::TileId at;
    float u0 = 0, v0 = 0, uk = 1;
    float alpha = 1;
  };
  void queue_mesh(const TileKey& k, const GpuTile& g, bool front = false);
  void take_meshes();
  void mesh_worker();
  void upload_image(VkCommandBuffer cmd, GpuTile& g);
  void release(GpuTile& g);
  void init_raster_pipeline();
  void init_heights();
  void upload_heights(VkCommandBuffer cmd);
  void height_map(const geo::TileId& id, float hoff[2], float& hk) const;
  void draw_rasters(VkCommandBuffer cmd, const geo::Camera& cam, float dpr);
  std::vector<TileKey> drawable(const geo::Camera& cam, const std::vector<PackZoom>& packs) const;
  static int tile_zoom(double zoom, const PackZoom& p);

  vk::Context& ctx_;
  std::unique_ptr<vk::VertexPool> pool_;
  struct HighlightGpu {
    geo::TileId id;
    vk::Slice buf;
    uint32_t fill = 0, lines = 0;
  };
  std::vector<Highlight> hl_in_;
  std::vector<HighlightGpu> hl_;
  void free_later(vk::Slice& s);
  void evict();  // back to the pool once the frames in flight are done with it
  VkPipelineLayout layout_ = VK_NULL_HANDLE;
  VkPipeline building_pipeline_ = VK_NULL_HANDLE;
  VkPipeline pipeline_ = VK_NULL_HANDLE;
  VkPipelineLayout raster_layout_ = VK_NULL_HANDLE;
  VkPipeline raster_pipeline_ = VK_NULL_HANDLE;
  VkDescriptorSetLayout raster_set_layout_ = VK_NULL_HANDLE;
  VkDescriptorPool raster_pool_ = VK_NULL_HANDLE;
  VkSampler raster_sampler_ = VK_NULL_HANDLE;
  VkDescriptorSetLayout height_set_layout_ = VK_NULL_HANDLE;
  VkDescriptorPool hf_pool_ = VK_NULL_HANDLE;
  VkDescriptorSet hf_set_ = VK_NULL_HANDLE;
  VkBool32 linear_heights_ = VK_FALSE;
  VkSampler hf_sampler_ = VK_NULL_HANDLE;
  GpuImage hf_img_;
  std::shared_ptr<const geo::HeightField> hf_;
  bool hf_init_ = false, hf_dirty_ = false;
  std::vector<RasterDraw> raster_draws_;  // from prepare()
  layers::MapStyle style_;
  std::vector<map_labels::FeatureRef> picks_;
  std::map<TileKey, GpuTile> tiles_;
  std::vector<TileKey> keys_;  // drawn this frame, from prepare()
  geo::Camera label_camera_;
  std::vector<text::Rect> label_blockers_;
  bool labels_reusable_ = false, label_hold_ = false;
  text::Atlas atlas_;
  text::Engine engine_{atlas_};
  TextRenderer text_;
  map_labels::Fonts fonts_;
  std::vector<text::Vertex> text_verts_;
  size_t vertices_ = 0, building_vertices_ = 0;
  uint64_t frame_ = 0;

  // mesh building on worker threads: jobs carry the style they were queued with
  struct MeshJob {
    TileKey key;
    std::shared_ptr<const mvt::Tile> tile;
    std::shared_ptr<const layers::MapStyle> style;
    uint64_t gen = 0;
  };
  struct MeshDone {  // a tile's mesh, already copied into GPU memory by the worker
    TileKey key;
    uint64_t gen = 0;
    vk::Slice slice;
    uint32_t fill = 0, lines = 0, symbols = 0;
  };
  void place(GpuTile& g, MeshDone& d);  // a finished mesh replaces the tile's old one
  std::shared_ptr<const layers::MapStyle> style_ptr_;
  uint64_t gen_ = 1;
  mutable std::mutex mesh_mu_;
  std::condition_variable mesh_cv_;
  std::deque<MeshJob> mesh_jobs_;
  std::vector<MeshDone> mesh_done_;
  int mesh_busy_ = 0;
  bool mesh_stop_ = false;
  std::vector<std::thread> mesh_threads_;
};

}  // namespace gsa
