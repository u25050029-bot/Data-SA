#include "map_renderer.hpp"

#include <mapbox/earcut.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <chrono>
#include <set>
#include <string_view>

#include "shaders/map_frag.h"
#include "shaders/map_vert.h"
#include "shaders/raster_frag.h"
#include "shaders/raster_vert.h"

namespace gsa {

namespace {
constexpr size_t kMaxTiles = 600;

struct Push {
  float origin[2];
  float k;
  float zoom;
  float inv_half[2];
  float alpha;
  float px;
  // tilt (geo::Camera::tilt), framebuffer pixels
  float centre[2];
  float sin_p, cos_p;
  float dist;
  float zscale;  // framebuffer pixels per metre of height
  float sin_b, cos_b;  // bearing
  float hoff[2];       // raised terrain (map.vert)
  float hk, hs, h0;
  float pad;
};
static_assert(sizeof(Push) == 88);

struct RasterPush {
  float origin[2];
  float k;
  float alpha;
  float inv_half[2];
  float uv0[2];
  float uvk;
  float grid;
  float centre[2];
  float sin_p, cos_p;
  float dist;
  float sin_b, cos_b;
  float hk;
  float hoff[2];
  float hs, h0;
  int32_t order;
  float pad;
};
static_assert(sizeof(RasterPush) == 96);

template <typename P>
void set_tilt(P& pc, const geo::Camera& cam, float dpr) {
  const double t = cam.pitch * geo::kPi / 180;
  pc.centre[0] = float(cam.w / 2 * dpr);
  pc.centre[1] = float(cam.h / 2 * dpr);
  pc.sin_p = float(std::sin(t));
  pc.cos_p = float(std::cos(t));
  pc.dist = float(cam.dist() * dpr);
  const double b = cam.bearing * geo::kPi / 180;
  pc.sin_b = float(std::sin(b));
  pc.cos_b = float(std::cos(b));
}
constexpr uint32_t kMaxImages = 512;      // descriptor sets for image tiles
constexpr int kImageUploadsPerFrame = 12;  // spread big jumps over a few frames
}  // namespace

MapRenderer::MapRenderer(vk::Context& ctx) : ctx_(ctx), pool_(std::make_unique<vk::VertexPool>(ctx)), text_(ctx) {
  style_ptr_ = std::make_shared<const layers::MapStyle>(style_);
  const unsigned hw = std::max(2u, std::thread::hardware_concurrency());
  for (unsigned i = 0; i < std::min(4u, hw - 1); ++i) mesh_threads_.emplace_back([this] { mesh_worker(); });
  const VkDevice dev = ctx.device();
  VkShaderModule vs = ctx.shader(map_vert, sizeof(map_vert)), fs = ctx.shader(map_frag, sizeof(map_frag));

  init_heights();
  VkPushConstantRange pr{VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Push)};
  VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  li.setLayoutCount = 1;
  li.pSetLayouts = &height_set_layout_;
  li.pushConstantRangeCount = 1;
  li.pPushConstantRanges = &pr;
  vk::check(vkCreatePipelineLayout(dev, &li, nullptr, &layout_), "vkCreatePipelineLayout");

  VkPipelineShaderStageCreateInfo st[2]{};
  const VkSpecializationMapEntry entry{0, 0, sizeof(VkBool32)};
  const VkSpecializationInfo height_filter{1, &entry, sizeof(linear_heights_), &linear_heights_};
  st[0] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vs, "main", &height_filter};
  st[1] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fs, "main", nullptr};
  VkVertexInputBindingDescription bind{0, sizeof(mesh::Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
  VkVertexInputAttributeDescription attr[5] = {
      {0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(mesh::Vertex, x)},
      {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(mesh::Vertex, ex)},
      {2, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(mesh::Vertex, rgba)},
      {3, 0, VK_FORMAT_R32_SFLOAT, offsetof(mesh::Vertex, minz)},
      {4, 0, VK_FORMAT_R32_SFLOAT, offsetof(mesh::Vertex, h)},
  };
  VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  vi.vertexBindingDescriptionCount = 1;
  vi.pVertexBindingDescriptions = &bind;
  vi.vertexAttributeDescriptionCount = 5;
  vi.pVertexAttributeDescriptions = attr;
  VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
  ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
  vp.viewportCount = 1;
  vp.scissorCount = 1;
  VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  rs.polygonMode = VK_POLYGON_MODE_FILL;
  rs.cullMode = VK_CULL_MODE_NONE;
  rs.lineWidth = 1.0f;
  VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
  ms.rasterizationSamples = ctx.samples();
  VkPipelineColorBlendAttachmentState cb{};
  cb.blendEnable = VK_TRUE;
  cb.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
  cb.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
  cb.colorBlendOp = VK_BLEND_OP_ADD;
  cb.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
  cb.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
  cb.alphaBlendOp = VK_BLEND_OP_ADD;
  cb.colorWriteMask = 0xf;
  VkPipelineColorBlendStateCreateInfo bs{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
  bs.attachmentCount = 1;
  bs.pAttachments = &cb;
  VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
  VkPipelineDynamicStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
  ds.dynamicStateCount = 2;
  ds.pDynamicStates = dyn;
  VkGraphicsPipelineCreateInfo pi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
  pi.stageCount = 2;
  pi.pStages = st;
  pi.pVertexInputState = &vi;
  pi.pInputAssemblyState = &ia;
  pi.pViewportState = &vp;
  pi.pRasterizationState = &rs;
  pi.pMultisampleState = &ms;
  VkPipelineDepthStencilStateCreateInfo depth{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
  pi.pDepthStencilState = &depth;
  pi.pColorBlendState = &bs;
  pi.pDynamicState = &ds;
  pi.layout = layout_;
  pi.renderPass = ctx.render_pass();
  vk::check(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &pi, nullptr, &pipeline_), "vkCreateGraphicsPipelines");
  depth.depthTestEnable = depth.depthWriteEnable = VK_TRUE;
  depth.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
  vk::check(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &pi, nullptr, &building_pipeline_), "building depth pipeline");
  vkDestroyShaderModule(dev, vs, nullptr);
  vkDestroyShaderModule(dev, fs, nullptr);
  init_raster_pipeline();
}

void MapRenderer::init_raster_pipeline() {
  const VkDevice dev = ctx_.device();
  VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
  si.magFilter = si.minFilter = VK_FILTER_LINEAR;
  si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
  si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  si.maxLod = 0;
  vk::check(vkCreateSampler(dev, &si, nullptr, &raster_sampler_), "vkCreateSampler(raster)");

  VkDescriptorSetLayoutBinding b{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
  VkDescriptorSetLayoutCreateInfo sli{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  sli.bindingCount = 1;
  sli.pBindings = &b;
  vk::check(vkCreateDescriptorSetLayout(dev, &sli, nullptr, &raster_set_layout_), "vkCreateDescriptorSetLayout(raster)");
  VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kMaxImages};
  VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  pi.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
  pi.maxSets = kMaxImages;
  pi.poolSizeCount = 1;
  pi.pPoolSizes = &ps;
  vk::check(vkCreateDescriptorPool(dev, &pi, nullptr, &raster_pool_), "vkCreateDescriptorPool(raster)");

  VkShaderModule vs = ctx_.shader(raster_vert, sizeof(raster_vert)), fs = ctx_.shader(raster_frag, sizeof(raster_frag));
  VkPushConstantRange pr{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(RasterPush)};
  VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  const VkDescriptorSetLayout sets[2] = {raster_set_layout_, height_set_layout_};
  li.setLayoutCount = 2;
  li.pSetLayouts = sets;
  li.pushConstantRangeCount = 1;
  li.pPushConstantRanges = &pr;
  vk::check(vkCreatePipelineLayout(dev, &li, nullptr, &raster_layout_), "vkCreatePipelineLayout(raster)");

  VkPipelineShaderStageCreateInfo st[2]{};
  const VkSpecializationMapEntry entry{0, 0, sizeof(VkBool32)};
  const VkSpecializationInfo height_filter{1, &entry, sizeof(linear_heights_), &linear_heights_};
  st[0] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vs, "main", &height_filter};
  st[1] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fs, "main", nullptr};
  VkPipelineVertexInputStateCreateInfo vin{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
  ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
  vp.viewportCount = 1;
  vp.scissorCount = 1;
  VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  rs.polygonMode = VK_POLYGON_MODE_FILL;
  rs.cullMode = VK_CULL_MODE_NONE;
  rs.lineWidth = 1.0f;
  VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
  ms.rasterizationSamples = ctx_.samples();
  VkPipelineColorBlendAttachmentState cb{};
  cb.blendEnable = VK_TRUE;
  cb.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
  cb.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
  cb.colorBlendOp = VK_BLEND_OP_ADD;
  cb.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
  cb.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
  cb.alphaBlendOp = VK_BLEND_OP_ADD;
  cb.colorWriteMask = 0xf;
  VkPipelineColorBlendStateCreateInfo bs{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
  bs.attachmentCount = 1;
  bs.pAttachments = &cb;
  VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
  VkPipelineDynamicStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
  ds.dynamicStateCount = 2;
  ds.pDynamicStates = dyn;
  VkGraphicsPipelineCreateInfo gpi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
  gpi.stageCount = 2;
  gpi.pStages = st;
  gpi.pVertexInputState = &vin;
  gpi.pInputAssemblyState = &ia;
  gpi.pViewportState = &vp;
  gpi.pRasterizationState = &rs;
  gpi.pMultisampleState = &ms;
  VkPipelineDepthStencilStateCreateInfo depth{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
  gpi.pDepthStencilState = &depth;
  gpi.pColorBlendState = &bs;
  gpi.pDynamicState = &ds;
  gpi.layout = raster_layout_;
  gpi.renderPass = ctx_.render_pass();
  vk::check(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gpi, nullptr, &raster_pipeline_),
            "vkCreateGraphicsPipelines(raster)");
  vkDestroyShaderModule(dev, vs, nullptr);
  vkDestroyShaderModule(dev, fs, nullptr);
}

MapRenderer::~MapRenderer() {
  {
    std::lock_guard<std::mutex> lk(mesh_mu_);
    mesh_stop_ = true;
  }
  mesh_cv_.notify_all();
  for (auto& t : mesh_threads_) t.join();
  const VkDevice dev = ctx_.device();
  vkDeviceWaitIdle(dev);
  for (auto& [k, g] : tiles_) {
    pool_->free(g.buf);
    release(g);
  }
  for (auto& h : hl_) pool_->free(h.buf);
  ctx_.flush_garbage();  // image tiles queued for release free their sets from the pool below
  vkDestroyPipeline(dev, raster_pipeline_, nullptr);
  vkDestroyPipelineLayout(dev, raster_layout_, nullptr);
  vkDestroyDescriptorPool(dev, raster_pool_, nullptr);
  vkDestroyDescriptorSetLayout(dev, raster_set_layout_, nullptr);
  vkDestroySampler(dev, raster_sampler_, nullptr);
  vkDestroyImageView(dev, hf_img_.view, nullptr);
  vkDestroyImage(dev, hf_img_.image, nullptr);
  vkFreeMemory(dev, hf_img_.mem, nullptr);
  vkDestroyDescriptorPool(dev, hf_pool_, nullptr);
  vkDestroyDescriptorSetLayout(dev, height_set_layout_, nullptr);
  vkDestroySampler(dev, hf_sampler_, nullptr);
  vkDestroyPipeline(dev, building_pipeline_, nullptr);
  vkDestroyPipeline(dev, pipeline_, nullptr);
  vkDestroyPipelineLayout(dev, layout_, nullptr);
}

void MapRenderer::release(GpuTile& g) {
  if (!g.img.image) return;
  const VkDevice dev = ctx_.device();
  const GpuImage img = g.img;
  const VkDescriptorPool pool = raster_pool_;
  ctx_.destroy_later([dev, img, pool] {
    if (img.set) vkFreeDescriptorSets(dev, pool, 1, &img.set);
    vkDestroyImageView(dev, img.view, nullptr);
    vkDestroyImage(dev, img.image, nullptr);
    vkFreeMemory(dev, img.mem, nullptr);
  });
  g.img = {};
  g.ready = false;
}

void MapRenderer::upload_image(VkCommandBuffer cmd, GpuTile& g) {
  const VkDevice dev = ctx_.device();
  const Raster& r = *g.raster;
  const VkFormat fmt = VK_FORMAT_R8G8B8A8_UNORM;
  VkDescriptorSetAllocateInfo dai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
  dai.descriptorPool = raster_pool_;
  dai.descriptorSetCount = 1;
  dai.pSetLayouts = &raster_set_layout_;
  VkDescriptorSet set = VK_NULL_HANDLE;
  if (vkAllocateDescriptorSets(dev, &dai, &set) != VK_SUCCESS) return;  // pool full: try again after eviction

  GpuImage& im = g.img;
  im.set = set;
  VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  ii.imageType = VK_IMAGE_TYPE_2D;
  ii.format = fmt;
  ii.extent = {uint32_t(r.w), uint32_t(r.h), 1};
  ii.mipLevels = 1;
  ii.arrayLayers = 1;
  ii.samples = VK_SAMPLE_COUNT_1_BIT;
  ii.tiling = VK_IMAGE_TILING_OPTIMAL;
  ii.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
  ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  vk::check(vkCreateImage(dev, &ii, nullptr, &im.image), "vkCreateImage(tile)");
  VkMemoryRequirements mr;
  vkGetImageMemoryRequirements(dev, im.image, &mr);
  VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  ai.allocationSize = mr.size;
  ai.memoryTypeIndex = ctx_.memory_type(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  vk::check(vkAllocateMemory(dev, &ai, nullptr, &im.mem), "vkAllocateMemory(tile)");
  vkBindImageMemory(dev, im.image, im.mem, 0);
  VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
  vi.image = im.image;
  vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
  vi.format = fmt;
  vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  vk::check(vkCreateImageView(dev, &vi, nullptr, &im.view), "vkCreateImageView(tile)");
  VkDescriptorImageInfo dii{raster_sampler_, im.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
  VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
  w.dstSet = set;
  w.descriptorCount = 1;
  w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  w.pImageInfo = &dii;
  vkUpdateDescriptorSets(dev, 1, &w, 0, nullptr);

  vk::Buffer staging = ctx_.create_buffer(r.rgba.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
  std::memcpy(staging.mapped, r.rgba.data(), r.rgba.size());
  VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
  b.srcAccessMask = 0;
  b.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  b.image = im.image;
  b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr,
                       1, &b);
  VkBufferImageCopy c{};
  c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
  c.imageExtent = {uint32_t(r.w), uint32_t(r.h), 1};
  vkCmdCopyBufferToImage(cmd, staging.buf, im.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
  b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  b.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
  b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  b.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0,
                       nullptr, 1, &b);
  ctx_.destroy_later(staging);
  g.ready = true;
  g.raster.reset();  // the pixels live on the GPU now
}

void MapRenderer::mesh_worker() {
  for (;;) {
    MeshJob j;
    {
      std::unique_lock<std::mutex> lk(mesh_mu_);
      mesh_cv_.wait(lk, [&] { return mesh_stop_ || !mesh_jobs_.empty(); });
      if (mesh_stop_) return;
      j = std::move(mesh_jobs_.front());
      mesh_jobs_.pop_front();
      ++mesh_busy_;
    }
    MeshDone d{j.key, j.gen, {}};
    {
      mesh::Mesh m;
      mesh::build(j.key.pack, *j.tile, *j.style, m, j.key.id.z);
      // copy into GPU memory here, off the main thread: a buildings tile can hold 30 MB of vertices
      if (m.vertex_count()) {
        d.slice = pool_->alloc(m.vertex_count() * sizeof(mesh::Vertex));
        if (d.slice) {
          auto* dst = static_cast<mesh::Vertex*>(d.slice.mapped);
          std::memcpy(dst, m.fill.data(), m.fill.size() * sizeof(mesh::Vertex));
          std::memcpy(dst + m.fill.size(), m.lines.data(), m.lines.size() * sizeof(mesh::Vertex));
          std::memcpy(dst + m.fill.size() + m.lines.size(), m.symbols.data(), m.symbols.size() * sizeof(mesh::Vertex));
          d.fill = uint32_t(m.fill.size());
          d.lines = uint32_t(m.lines.size());
          d.symbols = uint32_t(m.symbols.size());
        }
      }
    }
    std::lock_guard<std::mutex> lk(mesh_mu_);
    --mesh_busy_;
    mesh_done_.push_back(std::move(d));
  }
}

bool MapRenderer::meshing() const {
  std::lock_guard<std::mutex> lk(mesh_mu_);
  return mesh_busy_ > 0 || !mesh_jobs_.empty() || !mesh_done_.empty();
}

void MapRenderer::queue_mesh(const TileKey& k, const GpuTile& g, bool front) {
  MeshJob j{k, g.tile, style_ptr_, gen_};
  std::lock_guard<std::mutex> lk(mesh_mu_);
  if (front) mesh_jobs_.push_front(std::move(j));
  else mesh_jobs_.push_back(std::move(j));
  mesh_cv_.notify_one();
}

void MapRenderer::take_meshes() {
  std::vector<MeshDone> done;
  {
    std::lock_guard<std::mutex> lk(mesh_mu_);
    done.swap(mesh_done_);
  }
  for (auto& d : done) {
    auto it = tiles_.find(d.key);
    // evicted meanwhile, or a mesh of an older style than the one drawing: never drawn, so freed at once
    if (it == tiles_.end() || !it->second.tile || d.gen < it->second.gen) {
      pool_->free(d.slice);
      continue;
    }
    // a mesh of an older style still beats an empty tile; the current one replaces it when ready
    place(it->second, d);
  }
}

void MapRenderer::free_later(vk::Slice& s) {
  if (s) ctx_.destroy_later([p = pool_.get(), s] { p->free(s); });
  s = {};
}

void MapRenderer::place(GpuTile& g, MeshDone& d) {
  free_later(g.buf);
  g.buf = d.slice;
  d.slice = {};
  g.fill = d.fill;
  g.lines = d.lines;
  g.symbols = d.symbols;
  g.meshed = true;
  g.gen = d.gen;
}

void MapRenderer::set_style(const layers::MapStyle& s) {
  take_meshes();
  if (s == style_) return;
  labels_reusable_ = false;
  style_ = s;
  style_ptr_ = std::make_shared<const layers::MapStyle>(style_);
  ++gen_;
  {
    std::lock_guard<std::mutex> lk(mesh_mu_);
    mesh_jobs_.clear();  // queued with the old style
  }
  // tiles on screen first, then the rest; each keeps drawing its old mesh until the new one lands
  std::set<TileKey> first(keys_.begin(), keys_.end());
  for (const auto& k : keys_) {
    auto it = tiles_.find(k);
    if (it != tiles_.end() && it->second.tile && !is_raster_pack(k.pack)) queue_mesh(k, it->second);
  }
  for (auto& [k, g] : tiles_)
    if (g.tile && !is_raster_pack(k.pack) && !first.count(k)) queue_mesh(k, g);
}

void MapRenderer::add(const LoadedTile& t) {
  labels_reusable_ = false;
  auto& g = tiles_[t.key];
  g.tile = t.tile;
  g.used = frame_;
  if (is_raster_pack(t.key.pack)) {
    release(g);
    g.raster = t.raster;
  } else if (g.tile) queue_mesh(t.key, g, true);
  evict();
}

void MapRenderer::evict() {
  // over 600 tiles or 640 MB of vertices: drop the least recently drawn down to three quarters of both,
  // never what the last two frames drew
  constexpr VkDeviceSize kMaxBytes = 640ull << 20;
  if (tiles_.size() <= kMaxTiles && pool_->used() <= kMaxBytes) return;
  std::vector<std::pair<uint64_t, TileKey>> age;
  age.reserve(tiles_.size());
  for (const auto& [k, v] : tiles_) age.emplace_back(v.used, k);
  std::sort(age.begin(), age.end());
  // decoded tiles can be large: free them on a helper thread, not in the middle of a frame
  auto dead = std::make_shared<std::vector<std::shared_ptr<const mvt::Tile>>>();
  for (const auto& [used, k] : age) {
    if (tiles_.size() <= kMaxTiles * 3 / 4 && pool_->used() <= kMaxBytes * 3 / 4) break;
    if (used + 2 > frame_) break;
    if (k.id.z <= 8) continue;  // small, and they stand in for their children anywhere in the country
    auto it = tiles_.find(k);
    free_later(it->second.buf);
    release(it->second);
    dead->push_back(std::move(it->second.tile));
    tiles_.erase(it);
  }
  if (!dead->empty()) std::thread([dead]() mutable { dead.reset(); }).detach();
}

int MapRenderer::tile_zoom(double zoom, const PackZoom& p) {
  return std::clamp(int(std::floor(zoom + 0.25)), p.minzoom, p.maxzoom);
}

std::vector<TileKey> MapRenderer::needed(const geo::Camera& cam, const std::vector<PackZoom>& packs,
                                         bool prefetch) const {
  std::vector<TileKey> out;
  std::set<TileKey> seen;
  auto want = [&](const std::string& pack, const geo::TileId& id) {
    TileKey k{pack, id};
    if (!known(k) && seen.insert(k).second) out.push_back(std::move(k));
  };
  for (const auto& p : packs) {
    if (cam.zoom < p.show_from) continue;
    const int tz = tile_zoom(cam.zoom, p);
    // the parent level first, so something shows quickly when jumping far
    if (tz > p.minzoom)
      for (const auto& id : geo::cover(cam, tz - 1)) want(p.pack, id);
    for (const auto& id : geo::cover(cam, tz)) want(p.pack, id);
  }
  // then a margin around the view, so a short pan finds its tiles already loaded
  if (prefetch && cam.pitch < 30) {
    geo::Camera wide = cam;
    wide.w = cam.w * 1.8;
    wide.h = cam.h * 1.8;
    for (const auto& p : packs) {
      if (cam.zoom < p.show_from) continue;
      for (const auto& id : geo::cover(wide, tile_zoom(cam.zoom, p))) want(p.pack, id);
    }
  }
  return out;
}

std::vector<TileKey> MapRenderer::drawable(const geo::Camera& cam, const std::vector<PackZoom>& packs) const {
  std::vector<TileKey> out;
  std::set<TileKey> seen;
  for (const auto& p : packs) {
    if (cam.zoom < p.show_from) continue;
    const int tz = tile_zoom(cam.zoom, p);
    std::vector<TileKey> fallbacks, exact;
    for (const auto& id : geo::cover(cam, tz)) {
      TileKey k{p.pack, id};
      if (has(k)) {
        if (seen.insert(k).second) exact.push_back(k);
        continue;
      }
      // nearest loaded ancestor stands in until the tile arrives
      for (auto a = id; a.z > p.minzoom;) {
        a = a.parent();
        TileKey ak{p.pack, a};
        if (has(ak)) {
          if (seen.insert(ak).second) fallbacks.push_back(ak);
          break;
        }
      }
    }
    std::sort(fallbacks.begin(), fallbacks.end(), [](const auto& a, const auto& b) { return a.id.z < b.id.z; });
    out.insert(out.end(), fallbacks.begin(), fallbacks.end());
    out.insert(out.end(), exact.begin(), exact.end());
  }
  return out;
}

void MapRenderer::coverage(const geo::Camera& cam, const std::vector<PackZoom>& packs, double& exact, double& holes) const {
  int n = 0, ex = 0, ho = 0;
  for (const auto& p : packs) {
    if (cam.zoom < p.show_from) continue;
    for (const auto& id : geo::cover(cam, tile_zoom(cam.zoom, p))) {
      ++n;
      TileKey k{p.pack, id};
      if (has(k)) {
        ++ex;
        continue;
      }
      bool any = false;
      for (auto a = id; a.z > p.minzoom && !any;) {
        a = a.parent();
        any = has(TileKey{p.pack, a});
      }
      ho += !any;
    }
  }
  exact = n ? double(ex) / n : 1;
  holes = n ? double(ho) / n : 0;
}

bool MapRenderer::load_fonts(const std::string& dir) {
  labels_reusable_ = false;
  fonts_.regular = atlas_.add_font(dir + "/fonts/SpaceGrotesk-Regular.ttf");
  fonts_.medium = atlas_.add_font(dir + "/fonts/SpaceGrotesk-Medium.ttf");
  fonts_.mono = atlas_.add_font(dir + "/fonts/IBMPlexMono-Regular.ttf");
  const bool ok = fonts_.regular >= 0 && fonts_.medium >= 0 && fonts_.mono >= 0;
  // fall back to whichever face loaded
  const int any = std::max({fonts_.regular, fonts_.medium, fonts_.mono});
  for (int* f : {&fonts_.regular, &fonts_.medium, &fonts_.mono})
    if (*f < 0) *f = any;
  // Street labels use the regular face. Bake common characters while loading the
  // fonts so the first city tile can place street names without rasterizing them.
  if (fonts_.regular >= 0)
    for (unsigned char c : std::string_view("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 -.'"))
      atlas_.glyph(fonts_.regular, c);
  return ok;
}

void MapRenderer::prepare(const geo::Camera& cam, const std::vector<PackZoom>& packs,
                          const std::vector<text::Rect>& blockers, double dt) {
  auto next_keys = drawable(cam, packs);
  if (labels_reusable_ && keys_ != next_keys) labels_reusable_ = false;
  keys_ = std::move(next_keys);
  // image layers: every screen tile shows its own image, or the matching part of the nearest loaded ancestor
  raster_draws_.clear();
  for (const auto& rp : style_.rasters) {
    auto p = std::find_if(packs.begin(), packs.end(), [&](const PackZoom& z) { return z.pack == rp; });
    if (p == packs.end() || cam.zoom < p->show_from) continue;
    float alpha = layers::raster_opacity(rp, cam.zoom);
    if (rp == "raster-relief" && cam.raised()) alpha = std::max(alpha, 0.6f);  // the 3D terrain skin (website patch_3d2)
    if (alpha <= 0.01f) continue;
    const int tz = tile_zoom(cam.zoom, *p);
    for (const auto& id : geo::cover(cam, tz)) {
      for (auto a = id;; a = a.parent()) {
        auto it = tiles_.find({rp, a});
        if (it != tiles_.end() && (it->second.ready || it->second.raster)) {
          RasterDraw d{{rp, a}, id, 0, 0, 1, alpha};
          const int dz = id.z - a.z;
          d.uk = 1.0f / float(1u << dz);
          d.u0 = float(id.x - (a.x << dz)) * d.uk;
          d.v0 = float(id.y - (a.y << dz)) * d.uk;
          raster_draws_.push_back(d);
          it->second.used = frame_;
          break;
        }
        if (it != tiles_.end()) break;  // the pack has nothing here
        if (a.z <= p->minzoom) break;
      }
    }
  }
  // The glyph vertices and hit targets share one layout. Terrain height samples
  // can change in place, so only reuse a settled layout on a flat map.
  if (labels_reusable_ && cam == label_camera_ && blockers == label_blockers_) return;
  text_verts_.clear();
  if (atlas_.font_count() == 0) return;
  const int generation = atlas_.generation();
  for (int attempt = 0; attempt < 2; ++attempt) {
    engine_.begin(float(cam.w), float(cam.h), blockers);
    picks_.clear();
    const double scale = cam.scale();
    for (const auto& k : keys_) {
      const auto& g = tiles_.at(k);
      if (!g.tile) continue;
      map_labels::TileOnScreen t;
      t.tile = g.tile;
      t.picks = &picks_;
      t.pack = k.pack;
      t.id = k.id;
      cam.to_flat(k.id.ox(), k.id.oy(), t.ox, t.oy);
      t.k = k.id.size() * scale;
      t.cam = &cam;
      map_labels::collect(t, style_, cam.zoom, fonts_, engine_);
    }
    engine_.finish(dt, text_verts_);
    // the atlas filled up and was cleared mid-frame: lay out once more against the new atlas
    if (atlas_.generation() == generation) break;
  }
  labels_reusable_ = !cam.raised() && !label_hold_ && !engine_.animating() && atlas_.generation() == generation;
  if (labels_reusable_) {
    label_camera_ = cam;
    label_blockers_ = blockers;
  }
}

void MapRenderer::upload(VkCommandBuffer cmd) {
  text_.upload(cmd, atlas_);
  upload_heights(cmd);
  int n = 0;
  for (const auto& d : raster_draws_) {
    auto& g = tiles_.at(d.src);
    if (g.ready || !g.raster || g.raster->w <= 0) continue;
    upload_image(cmd, g);
    if (++n >= kImageUploadsPerFrame) break;
  }
}

void MapRenderer::set_highlights(const std::vector<Highlight>& hs) {
  if (hs == hl_in_) return;
  hl_in_ = hs;
  for (auto& h : hl_) free_later(h.buf);
  hl_.clear();
  for (const auto& h : hs) {
    if (h.ring.size() < 3) continue;
    // each ring lives in the z14 tile under its first point, in that tile's units (it may run past the edges)
    HighlightGpu g;
    g.id.z = 14;
    const double n = double(1u << g.id.z);
    g.id.x = uint32_t(std::clamp(h.ring[0][0] * n, 0.0, n - 1));
    g.id.y = uint32_t(std::clamp(h.ring[0][1] * n, 0.0, n - 1));
    std::vector<std::array<float, 2>> pts;
    mvt::Ring ring;
    for (const auto& q : h.ring) {
      const float x = float((q[0] - g.id.ox()) * n), y = float((q[1] - g.id.oy()) * n);
      pts.push_back({x, y});
      ring.push_back({x, y});
    }
    if (pts.front() == pts.back()) pts.pop_back();
    else ring.push_back(ring.front());
    std::vector<mesh::Vertex> fill, lines;
    if (h.fill) {
      const std::vector<std::vector<std::array<float, 2>>> poly{pts};
      for (uint32_t i : mapbox::earcut<uint32_t>(poly)) fill.push_back({pts[i][0], pts[i][1], 0, 0, h.fill, 0});
    }
    if (h.line) mesh::add_line(ring, h.width / 2, h.line, 0, false, lines);
    if (fill.empty() && lines.empty()) continue;
    g.buf = pool_->alloc((fill.size() + lines.size()) * sizeof(mesh::Vertex));
    if (!g.buf) continue;
    auto* dst = static_cast<mesh::Vertex*>(g.buf.mapped);
    std::memcpy(dst, fill.data(), fill.size() * sizeof(mesh::Vertex));
    std::memcpy(dst + fill.size(), lines.data(), lines.size() * sizeof(mesh::Vertex));
    g.fill = uint32_t(fill.size());
    g.lines = uint32_t(lines.size());
    hl_.push_back(g);
  }
}

void MapRenderer::draw(VkCommandBuffer cmd, const geo::Camera& cam, float dpr) {
  ++frame_;
  const auto& keys = keys_;
  vertices_ = 0;
  building_vertices_ = 0;
  vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
  const VkExtent2D ext = ctx_.extent();
  Push pc{};
  pc.zoom = float(cam.zoom);
  pc.inv_half[0] = 2.0f / float(ext.width);
  pc.inv_half[1] = 2.0f / float(ext.height);
  pc.alpha = 1.0f;
  pc.px = dpr;
  const double scale = cam.scale();
  set_tilt(pc, cam, dpr);
  // metres -> pixels at the centre's latitude (Mercator stretches both ways alike)
  pc.zscale = float(scale * dpr / (40075016.686 * std::cos(geo::lat_of(cam.cy) * geo::kPi / 180)));
  const bool raised = cam.raised() && hf_ && cam.terrain == hf_.get();
  pc.hs = raised ? float(cam.exag) * pc.zscale : 0.0f;
  pc.h0 = float(cam.h0);
  vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 1, &hf_set_, 0, nullptr);

  // three passes so borders and symbols always sit above every tile's fills; images go over the fills
  for (int pass = 0; pass < 3; ++pass) {
    if (pass == 1 && !raster_draws_.empty()) {
      draw_rasters(cmd, cam, dpr);
      vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
      vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 1, &hf_set_, 0, nullptr);
    }
    // standing buildings go after every other tile's lines in 3D: borders, roads and highlights lie on the ground,
    // so the walls cover them instead of the lines painting over the walls (website patch_render102 item 1)
    const bool stand = pass == 1 && style_.extrude;
    // the selected areas: fill after every tile's fills, outline after the ground lines and before standing buildings
    const auto highlights = [&](bool lines) {
      for (const auto& h : hl_) {
        const uint32_t first = lines ? h.fill : 0, count = lines ? h.lines : h.fill;
        if (!count || !h.buf.buf) continue;
        double sx, sy;
        cam.to_flat(h.id.ox(), h.id.oy(), sx, sy);
        pc.origin[0] = float(sx * dpr);
        pc.origin[1] = float(sy * dpr);
        pc.k = float(h.id.size() * scale * dpr);
        if (raised) height_map(h.id, pc.hoff, pc.hk);
        vkCmdPushConstants(cmd, layout_, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Push), &pc);
        const VkDeviceSize off = h.buf.offset;
        vkCmdBindVertexBuffers(cmd, 0, 1, &h.buf.buf, &off);
        vkCmdDraw(cmd, count, 1, first, 0);
        vertices_ += count;
      }
    };
    if (pass == 1) highlights(false);  // after the images, so an image layer does not hide the fill
    for (size_t ki = 0; ki < keys.size() * (stand ? 2 : 1); ++ki) {
      if (stand && ki == keys.size()) {
        highlights(true);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, building_pipeline_);
      }
      const auto& k = keys[ki % keys.size()];
      if (stand && (k.pack == "buildings") != (ki >= keys.size())) continue;
      auto it = tiles_.find(k);
      if (it == tiles_.end()) continue;
      auto& g = it->second;
      g.used = frame_;
      if (!g.buf.buf) continue;
      const uint32_t first = pass == 0 ? 0 : pass == 1 ? g.fill : g.fill + g.lines;
      const uint32_t count = pass == 0 ? g.fill : pass == 1 ? g.lines : g.symbols;
      if (!count) continue;
      double sx, sy;
      cam.to_flat(k.id.ox(), k.id.oy(), sx, sy);
      pc.origin[0] = float(sx * dpr);
      pc.origin[1] = float(sy * dpr);
      pc.k = float(k.id.size() * scale * dpr);
      if (raised) height_map(k.id, pc.hoff, pc.hk);
      vkCmdPushConstants(cmd, layout_, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Push), &pc);
      const VkDeviceSize off = g.buf.offset;
      vkCmdBindVertexBuffers(cmd, 0, 1, &g.buf.buf, &off);
      vkCmdDraw(cmd, count, 1, first, 0);
      vertices_ += count;
      if (k.pack == "buildings") building_vertices_ += count;
    }
    if (pass == 1 && (!stand || keys.empty())) highlights(true);
    if (stand) vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
  }
  text_.draw(cmd, text_verts_, dpr);
  vertices_ += text_verts_.size();
}

void MapRenderer::draw_rasters(VkCommandBuffer cmd, const geo::Camera& cam, float dpr) {
  vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, raster_pipeline_);
  const VkExtent2D ext = ctx_.extent();
  const double scale = cam.scale();
  RasterPush pc{};
  pc.inv_half[0] = 2.0f / float(ext.width);
  pc.inv_half[1] = 2.0f / float(ext.height);
  set_tilt(pc, cam, dpr);
  const bool raised = cam.raised() && hf_ && cam.terrain == hf_.get();
  const double zscale = scale * dpr / (40075016.686 * std::cos(geo::lat_of(cam.cy) * geo::kPi / 180));
  pc.hs = raised ? float(cam.exag * zscale) : 0.0f;
  pc.h0 = float(cam.h0);
  pc.grid = raised ? 16.0f : 1.0f;
  // farthest cells first: the far direction on the flat map is (sin b, -cos b)
  pc.order = std::abs(pc.sin_b) > std::abs(pc.cos_b) ? (1 | (pc.sin_b > 0 ? 2 : 0)) : (pc.cos_b > 0 ? 0 : 2);
  vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, raster_layout_, 1, 1, &hf_set_, 0, nullptr);
  std::vector<const RasterDraw*> order;
  order.reserve(raster_draws_.size());
  for (const auto& d : raster_draws_) order.push_back(&d);
  if (raised) {  // within each image layer, far tiles first
    auto key = [&](const RasterDraw* d) {
      double fx, fy, sx, sy;
      cam.to_flat(d->at.ox() + d->at.size() / 2, d->at.oy() + d->at.size() / 2, fx, fy);
      cam.tilt(fx, fy, 0, sx, sy);
      return sy;
    };
    std::vector<double> ky(order.size());
    for (size_t i = 0; i < order.size(); ++i) ky[i] = key(order[i]);
    std::vector<size_t> idx(order.size());
    for (size_t i = 0; i < idx.size(); ++i) idx[i] = i;
    std::stable_sort(idx.begin(), idx.end(), [&](size_t a, size_t b) {
      if (order[a]->src.pack != order[b]->src.pack) return a < b;
      return ky[a] < ky[b];
    });
    std::vector<const RasterDraw*> o2;
    for (size_t i : idx) o2.push_back(order[i]);
    order.swap(o2);
  }
  const uint32_t nv = uint32_t(6 * pc.grid * pc.grid);
  for (const auto* dp : order) {
    const auto& d = *dp;
    const auto& g = tiles_.at(d.src);
    if (!g.ready) continue;
    double sx, sy;
    cam.to_flat(d.at.ox(), d.at.oy(), sx, sy);
    pc.origin[0] = float(sx * dpr);
    pc.origin[1] = float(sy * dpr);
    pc.k = float(d.at.size() * scale * dpr);
    pc.alpha = d.alpha;
    pc.uv0[0] = d.u0;
    pc.uv0[1] = d.v0;
    pc.uvk = d.uk;
    if (raised) height_map(d.at, pc.hoff, pc.hk);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, raster_layout_, 0, 1, &g.img.set, 0, nullptr);
    vkCmdPushConstants(cmd, raster_layout_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                       sizeof(RasterPush), &pc);
    vkCmdDraw(cmd, nv, 1, 0, 0);
    vertices_ += nv;
  }
}

// ---- raised terrain: one kHeightN x kHeightN float image of ground heights around the view
void MapRenderer::init_heights() {
  const VkDevice dev = ctx_.device();
  VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
  VkFormatProperties properties{};
  vkGetPhysicalDeviceFormatProperties(ctx_.physical(), VK_FORMAT_R32_SFLOAT, &properties);
  linear_heights_ = (properties.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) != 0;
  si.magFilter = si.minFilter = linear_heights_ ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
  si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
  si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  vk::check(vkCreateSampler(dev, &si, nullptr, &hf_sampler_), "vkCreateSampler(heights)");
  VkDescriptorSetLayoutBinding b{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr};
  VkDescriptorSetLayoutCreateInfo sli{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  sli.bindingCount = 1;
  sli.pBindings = &b;
  vk::check(vkCreateDescriptorSetLayout(dev, &sli, nullptr, &height_set_layout_), "vkCreateDescriptorSetLayout(heights)");
  VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1};
  VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  pi.maxSets = 1;
  pi.poolSizeCount = 1;
  pi.pPoolSizes = &ps;
  vk::check(vkCreateDescriptorPool(dev, &pi, nullptr, &hf_pool_), "vkCreateDescriptorPool(heights)");
  VkDescriptorSetAllocateInfo dai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
  dai.descriptorPool = hf_pool_;
  dai.descriptorSetCount = 1;
  dai.pSetLayouts = &height_set_layout_;
  vk::check(vkAllocateDescriptorSets(dev, &dai, &hf_set_), "vkAllocateDescriptorSets(heights)");

  VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  ii.imageType = VK_IMAGE_TYPE_2D;
  ii.format = VK_FORMAT_R32_SFLOAT;
  ii.extent = {uint32_t(kHeightN), uint32_t(kHeightN), 1};
  ii.mipLevels = 1;
  ii.arrayLayers = 1;
  ii.samples = VK_SAMPLE_COUNT_1_BIT;
  ii.tiling = VK_IMAGE_TILING_OPTIMAL;
  ii.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
  ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  vk::check(vkCreateImage(dev, &ii, nullptr, &hf_img_.image), "vkCreateImage(heights)");
  VkMemoryRequirements mr;
  vkGetImageMemoryRequirements(dev, hf_img_.image, &mr);
  VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  ai.allocationSize = mr.size;
  ai.memoryTypeIndex = ctx_.memory_type(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  vk::check(vkAllocateMemory(dev, &ai, nullptr, &hf_img_.mem), "vkAllocateMemory(heights)");
  vkBindImageMemory(dev, hf_img_.image, hf_img_.mem, 0);
  VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
  vi.image = hf_img_.image;
  vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
  vi.format = VK_FORMAT_R32_SFLOAT;
  vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  vk::check(vkCreateImageView(dev, &vi, nullptr, &hf_img_.view), "vkCreateImageView(heights)");
  VkDescriptorImageInfo dii{hf_sampler_, hf_img_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
  VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
  w.dstSet = hf_set_;
  w.descriptorCount = 1;
  w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  w.pImageInfo = &dii;
  vkUpdateDescriptorSets(dev, 1, &w, 0, nullptr);
}

void MapRenderer::set_terrain(std::shared_ptr<const geo::HeightField> f) {
  if (f && f->n != kHeightN) return;
  if (f == hf_) return;
  hf_ = std::move(f);
  hf_dirty_ = true;
}

void MapRenderer::upload_heights(VkCommandBuffer cmd) {
  if (hf_init_ && !hf_dirty_) return;
  const size_t bytes = size_t(kHeightN) * kHeightN * sizeof(float);
  vk::Buffer staging = ctx_.create_buffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
  if (hf_) std::memcpy(staging.mapped, hf_->m.data(), bytes);
  else std::memset(staging.mapped, 0, bytes);
  VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
  b.srcAccessMask = hf_init_ ? VK_ACCESS_SHADER_READ_BIT : 0;
  b.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  b.oldLayout = hf_init_ ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED;
  b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  b.image = hf_img_.image;
  b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  vkCmdPipelineBarrier(cmd, hf_init_ ? VK_PIPELINE_STAGE_VERTEX_SHADER_BIT : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                       VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
  VkBufferImageCopy c{};
  c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
  c.imageExtent = {uint32_t(kHeightN), uint32_t(kHeightN), 1};
  vkCmdCopyBufferToImage(cmd, staging.buf, hf_img_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
  b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  b.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
  b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  b.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_SHADER_BIT, 0, 0, nullptr, 0, nullptr,
                       1, &b);
  ctx_.destroy_later(staging);
  hf_init_ = true;
  hf_dirty_ = false;
}

// where a tile sits in the height image: texel of its origin and texels per tile unit
void MapRenderer::height_map(const geo::TileId& id, float hoff[2], float& hk) const {
  const double n = hf_->n / hf_->span;
  hoff[0] = float((id.ox() - hf_->x0) * n - 0.5);
  hoff[1] = float((id.oy() - hf_->y0) * n - 0.5);
  hk = float(id.size() * n);
}

const map_labels::FeatureRef* MapRenderer::pick_icon(double sx, double sy) const {
  const int i = engine_.hit(float(sx), float(sy));
  return i >= 0 && size_t(i) < picks_.size() ? &picks_[size_t(i)] : nullptr;
}

const mvt::Feature* MapRenderer::pick(double wx, double wy, const std::string& layer, double zoom) const {
  // search from the most detailed loaded tile down
  for (int z = std::min(14, int(std::floor(zoom + 0.25))); z >= 0; --z) {
    const double n = double(1u << z);
    if (wx < 0 || wy < 0 || wx >= 1 || wy >= 1) return nullptr;
    const geo::TileId id{z, uint32_t(wx * n), uint32_t(wy * n)};
    auto it = tiles_.find({"admin", id});
    if (it == tiles_.end() || !it->second.tile) continue;
    const auto* l = it->second.tile->layer(layer);
    if (!l) return nullptr;
    const float tx = float(wx * n - id.x), ty = float(wy * n - id.y);
    for (const auto& f : l->features)
      if (f.type == mvt::GeomType::Polygon && mvt::point_in_polygon(f, tx, ty)) return &f;
    return nullptr;
  }
  return nullptr;
}

void MapRenderer::points(const std::string& pack, const std::string& layer,
                         const std::function<void(const mvt::Feature&, double, double)>& fn) const {
  for (const auto& k : keys_) {
    if (k.pack != pack) continue;
    auto it = tiles_.find(k);
    if (it == tiles_.end() || !it->second.tile) continue;
    const auto* l = it->second.tile->layer(layer);
    if (!l) continue;
    const double n = double(1u << k.id.z);
    for (const auto& f : l->features)
      if (f.type == mvt::GeomType::Point)
        for (const auto& part : f.parts)
          for (const auto& p : part) fn(f, (k.id.x + double(p.x)) / n, (k.id.y + double(p.y)) / n);
  }
}

std::optional<MapRenderer::WebHit> MapRenderer::pick_web(double sx, double sy, const geo::Camera& cam) const {
  double wx, wy;
  cam.to_world(sx, sy, wx, wy);
  if (wx < 0 || wy < 0 || wx >= 1 || wy >= 1) return std::nullopt;
  const double scale = cam.scale();
  for (auto e = style_.extra.rbegin(); e != style_.extra.rend(); ++e) {
    if (e->mode == layers::Extra::Border && (cam.zoom < 9 || cam.zoom >= 14)) continue;  // suburb borders: not clickable from 14
    // the most detailed drawn tile that holds the point
    const TileKey* best = nullptr;
    for (const auto& k : keys_) {
      if (k.pack.rfind("web-", 0) != 0 && !layers::is_plot_pack(k.pack)) continue;
      const double n = double(1u << k.id.z);
      if (uint32_t(wx * n) != k.id.x || uint32_t(wy * n) != k.id.y) continue;
      auto it = tiles_.find(k);
      if (it == tiles_.end() || !it->second.tile || !it->second.tile->layer(e->layer)) continue;
      if (!best || k.id.z > best->id.z) best = &k;
    }
    if (!best) continue;
    const auto& tile = *tiles_.at(*best).tile;
    const double n = double(1u << best->id.z);
    const float tx = float(wx * n - best->id.x), ty = float(wy * n - best->id.y);
    const float tol = float(7.0 / (best->id.size() * scale));
    const mvt::Feature* hit = nullptr;
    float best_d = tol;
    double hx = wx, hy = wy;
    for (const auto& f : tile.layer(e->layer)->features) {
      if (f.num("rgb") && (!mesh::web_pass(*e, f) || f.num("minz").value_or(0) > cam.zoom + 0.01 || f.num("maxz").value_or(99) <= cam.zoom)) continue;  // not drawn
      if (f.type == mvt::GeomType::Polygon) {
        if (!hit && mvt::point_in_polygon(f, tx, ty)) hit = &f;
      } else if (f.type == mvt::GeomType::Point) {
        for (const auto& part : f.parts)
          for (const auto& p : part) {
            const float d = std::hypot(p.x - tx, p.y - ty);
            if (d < best_d) {
              best_d = d;
              hit = &f;
              hx = (best->id.x + double(p.x)) / n;
              hy = (best->id.y + double(p.y)) / n;
            }
          }
      } else if (f.type == mvt::GeomType::Line) {
        for (const auto& part : f.parts)
          for (size_t i = 0; i + 1 < part.size(); ++i) {
            const float ax = part[i].x, ay = part[i].y, bx = part[i + 1].x, by = part[i + 1].y;
            const float dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy;
            const float t = l2 > 0 ? std::clamp(((tx - ax) * dx + (ty - ay) * dy) / l2, 0.0f, 1.0f) : 0.0f;
            const float d = std::hypot(ax + t * dx - tx, ay + t * dy - ty);
            if (d < best_d) {
              best_d = d;
              hit = &f;
            }
          }
      }
    }
    if (hit) return WebHit{hit, e->layer, hx, hy, uint32_t(best->id.z), best->id.x, best->id.y};
  }
  return std::nullopt;
}

namespace {
bool pip_world(const std::vector<std::pair<double, double>>& r, double x, double y) {
  bool in = false;
  for (size_t i = 0, j = r.size() - 1; i < r.size(); j = i++)
    if ((r[i].second > y) != (r[j].second > y) && x < (r[j].first - r[i].first) * (y - r[i].second) / (r[j].second - r[i].second) + r[i].first)
      in = !in;
  return in;
}
}  // namespace

std::vector<std::pair<double, double>> MapRenderer::web_ring(const WebHit& h) const {
  std::vector<std::pair<double, double>> out;
  if (!h.feature || h.feature->type != mvt::GeomType::Polygon || h.feature->parts.empty()) return out;
  const double n = double(1u << h.tz);
  for (const auto& p : h.feature->parts[0]) out.push_back({(h.tx + double(p.x)) / n, (h.ty + double(p.y)) / n});
  return out;
}

std::vector<MapRenderer::Bld> MapRenderer::buildings_in(const std::vector<std::pair<double, double>>& ring) const {
  std::vector<Bld> out;
  if (ring.size() < 3) return out;
  double x0 = 1, y0 = 1, x1 = 0, y1 = 0;
  for (const auto& [x, y] : ring) x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
  const double lat = geo::lat_of((y0 + y1) / 2), mpu = 40075016.686 * std::cos(lat * 3.14159265358979 / 180);  // metres per world unit
  std::set<std::pair<long long, long long>> seen;
  for (const auto& [k, t] : tiles_) {
    if (k.pack != "buildings" || !t.tile) continue;
    const double n = double(1u << k.id.z);
    const double tx0 = k.id.x / n, ty0 = k.id.y / n, tx1 = (k.id.x + 1) / n, ty1 = (k.id.y + 1) / n;
    if (tx1 < x0 || tx0 > x1 || ty1 < y0 || ty0 > y1) continue;
    const auto* l = t.tile->layer("building");
    if (!l) continue;
    for (const auto& f : l->features) {
      if (f.parts.empty() || f.parts[0].size() < 3) continue;
      const auto& r = f.parts[0];
      const double fx = (k.id.x + double(r[0].x)) / n, fy = (k.id.y + double(r[0].y)) / n;
      const double pad = 0.0005 / 360;  // about 50 m
      if (fx < x0 - pad || fx > x1 + pad || fy < y0 - pad || fy > y1 + pad) continue;
      Bld b;
      double cx = 0, cy = 0, a = 0;
      for (const auto& p : r) {
        b.ring.push_back({(k.id.x + double(p.x)) / n, (k.id.y + double(p.y)) / n});
        cx += b.ring.back().first, cy += b.ring.back().second;
      }
      cx /= double(r.size()), cy /= double(r.size());
      if (!pip_world(ring, cx, cy)) continue;
      if (!seen.insert({std::llround(cx * 1e9), std::llround(cy * 1e9)}).second) continue;
      for (size_t i = 0, j = b.ring.size() - 1; i < b.ring.size(); j = i++) a += b.ring[j].first * b.ring[i].second - b.ring[i].first * b.ring[j].second;
      b.m2 = std::abs(a) / 2 * mpu * mpu;
      b.h = f.num("h").value_or(4);
      b.k = int(f.num("k").value_or(3));
      out.push_back(std::move(b));
    }
  }
  return out;
}

std::optional<MapRenderer::Bld> MapRenderer::building_at(double wx, double wy) const {
  const double d = 1e-7;  // a tiny ring around the point: the building whose centre is nearest and holds it
  for (const auto& [k, t] : tiles_) {
    if (k.pack != "buildings" || !t.tile) continue;
    const double n = double(1u << k.id.z);
    if (uint32_t(wx * n) != k.id.x || uint32_t(wy * n) != k.id.y) continue;
    const auto* l = t.tile->layer("building");
    if (!l) continue;
    const float tx = float(wx * n - k.id.x), ty = float(wy * n - k.id.y);
    for (const auto& f : l->features) {
      if (f.parts.empty() || f.parts[0].size() < 3) continue;
      const auto& r0 = f.parts[0][0];
      if (std::abs(r0.x - tx) > 0.01f || std::abs(r0.y - ty) > 0.01f) continue;
      if (!mvt::point_in_polygon(f, tx, ty)) continue;
      std::vector<std::pair<double, double>> ring;
      for (const auto& p : f.parts[0]) ring.push_back({(k.id.x + double(p.x)) / n, (k.id.y + double(p.y)) / n});
      auto v = buildings_in(ring);
      for (auto& b : v)
        if (std::abs(b.ring[0].first - ring[0].first) < d && std::abs(b.ring[0].second - ring[0].second) < d) return b;
      if (!v.empty()) return v[0];
    }
  }
  return std::nullopt;
}

}  // namespace gsa
