// The desktop app: window, input, map and the website's interface (icon rail, docked sidebar
// with search and command line, cards with type tags and functions, the On the map list,
// breadcrumb, map buttons and status bar).
#pragma once

#include <array>
#include <chrono>
#include <deque>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <imgui.h>
#include <nlohmann/json.hpp>

#include "api_client.hpp"
#include "geo.hpp"
#include "find.hpp"
#include "elev.hpp"
#include "measure.hpp"
#include "layers.hpp"
#include "map_renderer.hpp"
#include "settings.hpp"
#include "style.hpp"
#include "tiles.hpp"
#include "vk_context.hpp"

struct GLFWwindow;
struct ImFont;

namespace gsa {

struct AppOptions {
  api::Endpoint endpoint;
  int width = 1600, height = 1000;
  bool validation = false;
  std::string assets_dir;
  std::string settings_path;   // empty = the per-user default
  // scripted runs (screenshots, smoke tests)
  std::string screenshot;      // write a PNG here once tiles are loaded, then quit
  std::string topic;           // start topic: start grid vote water prop land places move nature risk (or old names)
  std::string select;          // area id to open, for example WC053
  std::string panel;           // rail panel to open: find rank list areas views watch keys
  std::string command;         // command lines to run at start, separated by ";" ("apollo DES; KEEP")
  std::optional<double> lon, lat, zoom;
  std::optional<double> pitch;  // tilt in degrees (3D), 0 to 60
  std::optional<double> bearing;  // degrees, the compass direction at the top
  bool orbit = false;
  std::optional<std::pair<double, double>> spot;  // right-click spot to open (lon, lat)
  std::string measure;  // "area:lon,lat,lon,lat,...": a finished measurement (for screenshots)
  bool bench3d = false;
  bool bench_cities = false;
  bool bench = false;          // fly a fixed tour and print frame timings and tile coverage
  int max_frames = 0;          // quit after this many frames (0 = run until closed)
};

class App {
 public:
  explicit App(AppOptions opt);
  ~App();
  int run();

  // Reach (app_reach.cpp): a finished travel-time search, ready to draw
  struct ReachRes {
    struct Run { double x0, y0, x1, y1; uint8_t b; };
    struct Seg { double ax, ay, bx, by; uint8_t b; };
    struct Edge { std::vector<std::array<double, 2>> p; uint8_t band = 0, cls = 0; };
    struct Line { std::vector<std::array<double, 2>> p; ImU32 c = 0; bool rail = false; };
    int gen = 0, tiles = 0;
    bool ok = false, raster = false;
    std::string msg;
    std::vector<int> bands;
    std::vector<double> area;
    std::vector<Run> fill;
    std::vector<Seg> lines;
    std::vector<Edge> edges;
    std::vector<Line> routes;
    double start_m = 0, start_lon = 0, start_lat = 0;
  };
  struct LimEdge { std::vector<std::array<double, 2>> p; int lim = 0, tg = -1, cls = 0, free = 0, peak = 0, src = 0; };
  struct Reach;

 private:
  struct Card {
    enum Kind { Home, Area, Facility, Spot, Near } kind = Home;  // Near: props km, label
    std::string id;           // area id, or facility id
    nlohmann::json props;     // facility properties
    double lon = 0, lat = 0;  // facility or spot position
    int tab = 0;
  };
  enum class Panel { None, Find, List, Areas, Views, Watch, Keys, Measure, Filter, Layers, Live, Reach, Analyse, History, Data };
  struct Row {  // one row of a list or ranking
    std::string name, value, sub;
    double x = 0;     // sort key / bar
    uint32_t colour = 0;
    double lon = 0, lat = 0, zoom = 0;
    std::string area;  // open this area instead of flying
    int pick = -1;     // index into map facilities, to open its card
    std::string ward;  // open this ward's card
  };
  using JsonFuture = std::future<std::optional<nlohmann::json>>;

  // setup and loop
  void init_imgui();
  void frame();
  void handle_input();
  void poll_async();
  JsonFuture fetch(const std::string& path);

  // interface
  void ui();
  void ui_rail();
  void ui_side();
  void ui_search(float x, float y, float w, bool asof_line = true);
  void ui_main(float x, float y, float w, float h);
  void ui_dock(float x, float y, float w, float h);
  void ui_crumb();
  void ui_controls();
  void ui_status();
  void ui_measure();
  void ui_toast();
  void block_window();
  // cards
  void ui_home();
  void ui_topic_key(const layers::Topic& t);  // a topic's legend and what is in view, under its card
  void ui_area(const std::string& id);
  void ui_facility(Card& c);
  void ui_spot(Card& c);
  void card_head(const char* tag, const char* tag_colour, const char* kind, const std::string& title,
                 const std::string& sub, const std::string& data_line);
  void fn_strip(const std::vector<std::string>& codes);
  void kv_row(const char* k, const std::string& v);
  void kv_wrap(const char* k, const std::string& v, bool part = false);
  void ui_economic_indicators(const nlohmann::json& area);
  static void open_url(const std::string& url);  // https links only, in the system browser
  bool close_button();
  bool float_button(const char* tip);
  // panels
  void ui_panel_find();
  void ui_panel_list(bool rank);
  void ui_panel_areas();
  void ui_panel_views();
  void ui_panel_watch();
  void ui_panel_keys();
  void ui_panel_later(const char* title, const char* what, const char* milestone);
  void rows_list(std::vector<Row>& rows, const char* id, float height);
  std::vector<Row> rows_in_view(const std::string& layer);
  std::vector<const nlohmann::json*> all_munis();  // every municipality, loading provinces as needed
  const nlohmann::json* area_data(const std::string& id);  // loaded area, or nullptr (and a request)

  // actions
  void set_topic(const std::string& id);
  void apply_layers();
  void open_area(const std::string& id, bool fly = true);
  void open_facility(const map_labels::FeatureRef& r);
  void open_web(const MapRenderer::WebHit& h);
  void open_spot(double lon, double lat);
  bool open_building(double wx, double wy);  // a building under the click, while plots are off (website fb102)
  void open_panel(Panel p);
  void close_top();
  bool run_command(const std::string& line);
  void run_fn(const std::string& code);
  void save_view(const std::string& name);
  bool load_view(const std::string& name);
  void watch_current();

  // ---- website v70+ functions (app_extra.cpp)
  // KEEP: up to two cards stay open above the live card
  struct Kept {
    Card card;
    std::string title, kind;
    bool open = true;
  };
  std::vector<Kept> kept_;
  bool in_kept_ = false;  // drawing a kept card: no close button or function strip
  void keep_current();
  bool is_kept(const Card& c) const;
  void ui_kept();
  // Compare: up to four municipalities side by side
  std::vector<std::string> cmp_;
  void cmp_add(const std::string& code);
  void ui_compare();
  std::string current_muni_code() const;  // the open municipality card's code, or ""
  // undo / redo over layers, filters, Find conditions, Compare and kept cards
  struct Snap {
    layers::State l;
    layers::Filters f;
    std::vector<find::Rule> rules;
    std::vector<std::string> cmp;
    std::vector<std::string> kept;  // titles only: kept cards are restored by title from `kept_all`
    std::string label;
    double t = 0;
  };
  std::vector<Snap> undo_, redo_;
  std::optional<Snap> last_snap_;
  std::vector<Kept> kept_all_;  // every card kept this session, for undo
  Snap snap_now() const;
  void track_changes();
  void restore(const Snap& s);
  void undo();
  void redo();
  void ui_panel_history();
  // one strip of every active filter, over the map
  void ui_filter_strip();
  // REPORT: an HTML page of the open card with the map, in the Documents folder
  void report();
  void report_now();
  bool report_ready() const;
  bool report_pending_ = false;
  std::function<void(const std::vector<uint8_t>&, uint32_t, uint32_t)> on_png_;
  // CHK / NEAR: the everyday answers around a point
  void ui_near(Card& c);
  void open_near(double lon, double lat, double km, const std::string& label);
  float side_w() const;  // the docked panel's width (wider while Compare shows 3 or 4 places)
  // HELP CODE
  std::string help_code_;
  // search that understands tasks ("unemployment", "dam levels", "compare")
  struct Task {
    std::string label, command, why;
  };
  std::vector<Task> tasks_for(const std::string& q) const;
  void run_task(const Task& t);
  void task_tick();
  std::string task_after_;
  double task_at_ = 0;
  std::vector<std::array<double, 3>> back_;  // BACK: earlier map views (centre x, y, zoom)
  // ---- live planes and ships (app_live.cpp), from the back-end's /v1/live
  struct LiveItem {
    std::string kind, id, name;  // kind: plane or ship
    double lon = 0, lat = 0, alt = -1, spd = -1, hdg = -1, t = 0;  // m, m/s, degrees, unix seconds
    bool watched = false;
    nlohmann::json extra = nlohmann::json::object();
  };
  struct LiveFeed {
    bool on = false;
    std::vector<LiveItem> items;
    nlohmann::json sources;
    std::string etag, query, note;
    double next = 0, fetched = 0;
    std::future<api::Response> req;
  };
  struct LiveTrack {
    std::vector<std::array<double, 6>> fixes;  // t, lon, lat, alt, spd, hdg
    std::string name;
    double next = 0;
    std::future<api::Response> req;
  };
  LiveFeed planes_, ships_;
  std::map<std::string, LiveTrack> tracks_;  // "plane/abc123"
  std::vector<LiveItem> watched_;
  double watch_next_ = 0, status_next_ = 0;
  std::future<api::Response> watch_req_, status_req_;
  std::vector<std::future<api::Response>> live_sends_;
  nlohmann::json live_status_;
  std::future<api::Response> live_get(const std::string& path, const std::string& etag = "");
  void live_send(const std::string& method, const std::string& path, const std::string& body = "");
  static std::string live_key(const std::string& kind, const std::string& id);
  const LiveItem* live_find(const std::string& kind, const std::string& id) const;
  bool live_is_watched(const std::string& kind, const std::string& id) const;
  void live_set(bool planes, bool ships);
  void live_watch(const std::string& kind, const std::string& id, bool on, const std::string& label);
  void live_poll();
  void live_draw();
  const LiveItem* live_pick(double sx, double sy) const;
  void open_live(const LiveItem& it);
  void ui_live_card(Card& c);
  void ui_panel_live();
  // card strip: the functions that fit, the rest under More
  std::vector<std::string> card_lines(const Card& c);  // facts of a card as "label: value" (REPORT)
  void save_settings();
  void fly_to_bbox(double lon0, double lat0, double lon1, double lat1, double max_zoom = 11);
  void fly_to(double lon, double lat, double zoom);
  void toast(const std::string& s, double secs = 2.5);
  float side_width() const;  // rail plus panel, logical pixels
  bool subject_pos(double& lon, double& lat) const;
  std::string subject_name() const;
  std::string muni_name_at(double wx, double wy, std::string* prov = nullptr) const;
  void png();

  AppOptions opt_;
  GLFWwindow* win_ = nullptr;
  std::unique_ptr<vk::Context> vk_;
  std::unique_ptr<MapRenderer> map_;
  std::unique_ptr<TileLoader> loader_;
  std::unique_ptr<api::Client> api_;
  std::unique_ptr<settings::Store> settings_;
  VkDescriptorPool imgui_pool_ = VK_NULL_HANDLE;
  ImFont* font_ui_ = nullptr;     // body, 13.5
  ImFont* font_small_ = nullptr;  // 12
  ImFont* font_mono_ = nullptr;   // 11.5
  ImFont* font_title_ = nullptr;  // card title, 21
  ImFont* font_head_ = nullptr;   // section heads, 15

  geo::Camera cam_;
  struct Fly {
    double t0, dur;
    geo::Camera from;
    double cx, cy, zoom;
  };
  std::optional<Fly> fly_;
  double pitch_target_ = 0;  // the tilt eases towards this
  // 3D: raised terrain and orbit (app_3d.cpp)
  void terrain_update(double dt);
  void orbit_toggle();
  bool orbit_ = false;
  std::shared_ptr<geo::HeightField> hf_;
  std::future<std::shared_ptr<geo::HeightField>> hf_job_;
  int hf_dz_ = -1;
  double hf_fade_ = 0;
  bool dragging_ = false, drag_moved_ = false;
  double gesture_t_ = 0, hover_t_ = 0;  // last drag movement; last 3D hover pick
  double drag_x_ = 0, drag_y_ = 0;
  std::vector<PackZoom> packs_;      // tile packs drawn now: admin, the web packs in use, grid
  std::vector<PackZoom> all_packs_;  // every vector tile pack the back-end serves
  std::map<std::string, std::vector<std::string>> pack_layers_;  // pack id -> vector layer names
  nlohmann::json version_;
  std::string building_credit_;
  bool has_dem_ = false;
  struct CitySample { std::string name; double lon, lat; };
  std::vector<CitySample> city_samples_;
  std::string backend_error_;

  layers::State lstate_;
  std::set<std::string> avail_;
  bool side_open_ = true;
  bool dock_fold_ = false, dock_force_open_ = false, dock_folded_now_ = false;
  Panel dock_panel_ = Panel::None;
  float dock_rows_used_ = 200;  // height of the dock's rows last frame
  Panel panel_ = Panel::None;
  int find_tab_ = 0;  // Find panel tab: 0 Find, 1 Rank, 2 Compare
  // Find and Rank (find.hpp) over the Find data pack
  std::optional<find::Data> fdata_;
  std::future<std::optional<find::Data>> fdata_req_;
  std::vector<find::Rule> rules_;
  std::set<std::string> fpass_;
  // Find per ward (website part 17): every condition tested on the 4 470 wards
  bool find_ward_ = false;
  std::set<std::string> wpass_;
  bool wpass_ready_ = false;
  void set_find_ward(bool on);
  void run_wards();
  bool ward_muni(const std::string& id, find::Muni& out) const;
  void ui_find_wards();
  std::string rank_key_;  // empty: municipalities, or substations when the grid is on
  std::string find_toast_;
  layers::Filters filter_;
  bool filter_vote_tab_ = false;
  void set_filter(const layers::Filters& f);
  void ui_panel_filter();
  void refresh_rules();
  void refresh_province_filter();
  void refresh_colours();
  void set_rules(std::vector<find::Rule> r);
  layers::MapStyle map_style_now() const;
  char view_name_[64] = {};
  std::string list_layer_;
  std::vector<Card> cards_{Card{}};
  std::string group_tab_ = "on";
  bool catalogue_open_ = false;  // unused since v102: the catalogue is the Data panel
  std::set<std::string> data_used_;
  std::string data_filter_ = "all";
  bool data_focus_ = false;
  void data_used_load();
  void data_used_note();
  bool data_is_new(const std::string& id) const;
  void ui_panel_data();
  char cat_query_[64] = {};
  std::map<std::string, nlohmann::json> areas_;
  std::map<std::string, JsonFuture> area_req_;

  char query_[200] = {};
  std::string last_query_;
  std::future<std::vector<api::SearchHit>> search_req_;
  std::vector<api::SearchHit> hits_;
  int hit_sel_ = 0;
  bool focus_search_ = false;
  bool search_active_ = false;
  std::string pending_fn_;  // "name CODE": run CODE once the subject opens
  std::vector<std::string> history_;

  bool measuring_ = false;
  std::vector<std::pair<double, double>> measure_;  // world points
  measure::Mode measure_mode_ = measure::Mode::Path;
  bool measure_done_ = false;
  std::vector<measure::LonLat> measure_ll() const;
  void measure_click(double sx, double sy, double wx, double wy);
  void measure_reset() {
    measure_.clear();
    measure_done_ = false;
    ++ms_gen_;
    ms_route_ = {};
    ms_prof_ = {};
  }

  std::string hover_name_;
  std::string toast_;
  double toast_until_ = 0;
  double last_frame_t_ = 0;
  std::vector<text::Rect> blockers_;  // interface windows this frame, logical pixels
  int frames_ = 0;
  int settled_frames_ = 0;
  struct Profile {  // printed with scripted screenshots
    double t_start = 0, t_settled = 0, worst_ms = 0, add_ms = 0, prep_ms = 0;
    int slow = 0;
  } prof_;
  struct BenchFrame {
    double cpu_ms, frame_ms, take_ms, need_ms, ui_ms, prep_ms, exact, holes;
    const char* stop = nullptr;
    size_t building_vertices = 0, landmarks = 0;
    bool relief = false;
  };
  const char* bench_stop_ = nullptr;
  std::vector<BenchFrame> bench_;
  double bench_t0_ = 0;
  double bench_last_present_ = 0;
  int bench_leg_ = 0;
  bool bench_step();  // places the camera on the tour; false once it is over
  void bench_report();
  std::vector<TileKey> last_need_;
  std::deque<std::string> script_;  // --command steps still to run
  std::string fly_on_load_;
  bool want_png_ = false;
  std::optional<double> zoom_goal_;  // wheel zoom glides here
  double zoom_ax_ = 0, zoom_ay_ = 0;  // ... around this screen point
  double fling_vx_ = 0, fling_vy_ = 0, fling_t_ = 0;  // glide after a flick, px/s

  // ---- website v71 to v93 (app_windows.cpp): docking and floating windows, quick map toggles,
  // fact of the day, records, SA as 100 people, the year slider and the layers' own controls
  nlohmann::json extras_;  // /v1/data/extras: facts, SA as 100 people, records, timeline, news by municipality
  JsonFuture extras_req_;
  int fact_i_ = -1;
  bool fact_hidden_ = false, quick_open_ = true, sources_open_ = false, p100_open_ = false, records_open_ = false;
  bool year_play_ = false;
  double year_next_ = 0;
  struct WinRect {
    bool on = false;
    float x = 0, y = 0, w = 0, h = 0;
    // the spot the user chose, while a smaller window, monitor or DPI pushes the window into view (kw 0: none)
    float kx = 0, ky = 0, kw = 0, kh = 0;
    float lx = 0, ly = 0, lw = 0, lh = 0;  // where it was last drawn: any other change (TILE, step aside) is a new spot
  };
  struct Layout {
    std::string rail = "left", side = "left";  // rail: left right top bottom; panel: left right float
    WinRect side_f, search, layers, find;      // the floating panel and the windows split off it
    WinRect rail_f;                            // the bar when it floats (DOCK rail float)
  } layout_;
  bool find_float_open_ = false;
  struct PopWin {
    Kept k;
    WinRect r;
    int id = 0;
  };
  std::vector<PopWin> pops_;  // cards popped out into their own windows (POP)
  int pop_seq_ = 0;
  std::string focus_win_;  // Ctrl+`: the window with the focus ring
  double focus_until_ = 0;
  bool dock_menu_ = false, rail_drag_ = false, panel_drag_ = false;
  std::optional<std::pair<double, double>> pick_at_;  // PICK lon,lat (scripts): open what is drawn there once tiles load
  void ui_fact();
  // the toast can carry one button (Reopen the last card: website part 30)
  std::string toast_btn_;
  std::function<void()> toast_act_;
  std::string u30_key_;
  double u30_at_ = 0;
  bool u30_offered_ = false;
  void resume_tick();
  void ui_map_key();
  bool map_key_on_ = false;
  void ui_sources();
  nlohmann::json sources_, source_notes_;
  char source_query_[96] = {};
  void ui_topic_chips();
  void ui_start_here();
  void ui_quick(float x, float y);
  void ui_year_bar();
  void ui_layer_extras(const layers::Def& d, float rw);
  void ui_windows();
  void ui_dock_menu();
  bool ui_results();  // search hits and command suggestions while typing; false when there are none
  bool float_frame(const char* id, const char* title, WinRect& r, bool* dock, bool* close);
  bool layout_command(const std::string& code, const std::string& arg);
  void pop_current();
  int tile_windows();
  nlohmann::json layout_json() const;
  void layout_from(const nlohmann::json& j);
  void cycle_focus(int dir = 1);
  void windows_step_aside();
  std::string aside_sig_;
  void poll_extras();

  // the website's municipality and ward cards (app_webcard.cpp, data from tools/webcards)
  struct Seg {
    std::string text;
    ImFont* font = nullptr;
    float size = 0;
    ImU32 colour = 0xffffffff;
    float gap = 0;
  };
  float flow(ImVec2 p, float w, const std::vector<Seg>& segs, bool draw);
  void poll_webcards();
  // watched places (website parts 10, 31)
  double mon_value(const nlohmann::json& e, const std::string& k, std::string* text) const;
  nlohmann::json mon_now(const nlohmann::json& e) const;
  std::string mon_diff(const nlohmann::json& e, int* dir = nullptr) const;
  void mon_check();
  nlohmann::json mon_entry() const;
  bool mon_has(const nlohmann::json& e) const;
  bool mon_toggle();
  void ui_watch_places();
  bool mon_checked_ = false;
  const nlohmann::json* webcard(const std::string& id);
  std::string webcard_def(int i) const;
  bool ui_webcard(const std::string& id, double lon, double lat);
  void web_blocks(const nlohmann::json& blocks, const std::string& key, double lon, double lat, bool nested);
  void web_fn_strip(const nlohmann::json& fns);
  void web_spark(const nlohmann::json& s, float w);
  void web_dl(const nlohmann::json& rows, const std::string& key, bool numbers);
  void web_rule();
  void web_kick(const std::string& t, const std::string& sub = "");
  void web_act(const std::string& act, double lon, double lat);
  bool watched_current() const;
  void drill(const std::string& label, const std::string& kc);  // a clicked number: colour and rank by it
  nlohmann::json webcards_;
  JsonFuture webcards_req_, sources_req_, source_notes_req_;
  std::map<std::string, nlohmann::json> card_parts_;
  std::map<std::string, JsonFuture> card_parts_req_;
  bool webcard_pending(const std::string& id) const;
  std::set<std::string> web_open_;  // folded parts opened on a card ("More details")
  bool fn_more_ = false;            // the card strip shows every function (+N)

  // Rank and COL (app_rank.cpp)
  static const char* col_label(const std::string& key);
  std::string col_fmt(double v) const;
  void set_col(const std::string& key);
  void ui_col_legend();
  std::string party_short(const std::string& name) const;
  uint32_t party_colour(const std::string& name) const;
  bool ward_pos(const std::string& id, double& lon, double& lat) const;
  void open_ward(const std::string& id);
  std::vector<Row> rank_rows(const std::string& k, const double b[4], bool& loading);
  bool ward_passes_filters(const std::string& win, double mg, double to, const std::string& mc) const;
  void ui_rank();
  void rank_list(std::vector<Row>& rows, float height);
  void ui_compare_wards();
  bool cmp_ward_current();
  void open_peers(const std::string& code);
  std::string col_key_;                      // COL: municipalities coloured by this measure
  std::map<std::string, uint32_t> col_map_;  // municipality -> band colour
  std::array<double, 4> col_br_{};
  double col_min_ = 0, col_max_ = 0;
  std::string rank_q_;  // Search this list
  int rank_focus_ = -1, rank_more_ = 0;
  std::string rank_hover_, rank_hover_ward_;  // the row under the pointer or keyboard: outlined on the map
  void ui_spot_hazards(double lon, double lat);  // app_hzx.cpp
  double hzx_lon_ = 1e9, hzx_lat_ = 1e9;
  std::future<std::vector<std::pair<std::string, std::string>>> hzx_job_;
  std::vector<std::pair<std::string, std::string>> hzx_lines_;
  void cmp_names(const std::string& names);  // CMP stellenbosch, george (website part 56)
  std::string cmp_names_wait_;               // asked before the Find data loaded
  std::vector<std::string> cmp_wards_;        // Compare wards (ui21)
  std::string dock_card_;                     // the card the dock last folded for
  float rail_h() const;  // the rail's height when docked to the top or bottom, else 0
  float free_left() const;
  float free_right() const;
  float free_top() const;
  float free_bottom() const;
  // Analyse (app_ana.cpp, website ana_block.js / ana2_block.js)
  struct Trace {
    struct F { std::string key, name, op; double lon = 0, lat = 0, kv = 0, mw = 0; int kind = 0; };
    struct E { int a = 0, b = 0, g = 0; double kv = 0, km = 0; bool inf = false; };
    std::vector<F> f;
    std::vector<E> e;
    std::vector<std::vector<std::array<double, 2>>> g;
    std::vector<std::vector<int>> A;
    std::map<std::string, int> K;
  };
  struct Dij { std::vector<double> dist; std::vector<int> pe; };
  struct Bridges {
    struct Br { int ei = 0, p = 0, c = 0, cut = 0, ci = 0; };
    struct Comp { int n = 0, src = 0; double mw = 0; std::vector<int> nodes; };
    std::vector<Br> br;
    std::vector<Comp> comps;
    std::vector<int> comp, tin, ord;
    int main = 0;
  };
  struct AnaNode { double lon = 0, lat = 0; ImU32 c = 0; float r = 5; };
  struct AnaEdge { int e = 0; ImU32 c = 0; float w = 3; };
  struct AnaItem { int node = -1, br = -1; std::string name, meta; ImU32 c = 0; };
  struct AnaBar { std::string label; double share = 0; std::string value; ImU32 c = 0; };
  struct Impact { bool loading = false; int zones = 0, wards = 0, works = 0; double pop = 0; std::vector<std::string> health; std::vector<const nlohmann::json*> polys; };
  struct Ana {
    std::string kind, kicker, title, sub, note, list_head, more, src, csv_name, title_label;
    std::vector<std::pair<std::string, std::string>> stats, rows;
    std::vector<AnaItem> items;
    std::vector<AnaBar> bars;
    std::vector<std::vector<std::string>> csv;
    std::vector<AnaNode> nodes;
    std::vector<AnaEdge> edges;
    std::vector<const nlohmann::json*> polys;
    bool circle = false, radius_chips = false, recount = false, show_near = false;
    double clon = 0, clat = 0, ckm = 50;
    int root = -1, edge = -1, back = -1;
  };
  Trace trace_;
  JsonFuture trace_req_, ana_req_, near_req_;
  bool trace_tried_ = false, ana_keep_ = false, present_ = false, cb_safe_ = false;
  nlohmann::json ana_data_, near_;
  std::vector<uint8_t> ana_base_;
  std::optional<Bridges> ana_br_;
  std::optional<Ana> ana_;
  int ana_focus_ = -1, ana_pick_ = -1;  // ana_pick_: PATH waits for the second facility
  bool ana_ready(bool quiet = false);
  void poll_ana();
  std::string fac_name(int i) const;
  std::string fac_line(int i) const;
  int fac_index_current() const;
  Dij ana_dij(int src, int stop) const;
  bool ana_route(const Dij& r, int src, int t, std::vector<int>& nodes, std::vector<int>& edges) const;
  std::vector<uint8_t> ana_reach(int bn, int be) const;
  bool ana_src(int i) const;
  AnaNode ana_node(int i, ImU32 c, float r) const;
  void ana_fit();
  void ana_show(Ana a);
  Impact ana_impact(const std::vector<int>& cut);
  void ana_fail(int i, int edge, const std::string& label, const std::string& sub);
  void ana_path(int s, int t);
  void ana_fed(int i);
  void ana_trace(int i, int hops);
  void ana_radius(double lon, double lat, double km, const std::string& label);
  const Bridges& ana_bridges();
  void ana_critical();
  void ana_islands();
  void ana_view();
  void ana_near();
  void ui_panel_analyse();
  void ana_draw();
  void set_present(bool on);
  void set_cb_safe(bool on);
  int fac_find(const std::string& q) const;
  void ana_command(const std::string& c, const std::string& a);
  void ana_tick();
  // Reach
  std::shared_ptr<Reach> rx_;
  // Measure along roads and the elevation profile (website Measure v2, app_reach.cpp)
  struct MsRoute {
    int gen = 0;
    bool pending = false, ok = false;
    std::vector<measure::LonLat> path;
    double len = 0, time = 0;
    int straight = 0, legs = 0;
  };
  struct MsProf {
    int gen = 0, st = 0;  // 0 none, 1 reading, 2 no elevation here, 3 ready
    std::vector<measure::Sample> S;
    measure::Profile p;
  };
  int ms_rmode_ = 0;  // 0 drive, 1 walk, 2 cycle
  int ms_gen_ = 0;
  MsRoute ms_route_;
  MsProf ms_prof_;
  std::future<MsRoute> ms_route_job_;
  std::future<MsProf> ms_prof_job_;
  std::shared_ptr<elev::Store> elev_;
  void ms_route_run();
  void ms_prof_run();
  void ms_poll();
  std::vector<measure::LonLat> ms_path() const;
  std::string ms_summary() const;  // the website's msSummary  // the drawn line: the route along roads when there is one
  void ui_ms_profile(float w);
  int ms_phov_ = -1;
  std::string ms_sig_;
  measure::LonLat ms_phov_ll_{};
  std::future<ReachRes> rx_job_;
  std::future<std::vector<LimEdge>> rx_lim_job_;
  ReachRes rx_res_;
  std::vector<LimEdge> rx_lim_edges_;
  std::string rx_msg_, rx_lim_key_, rx_lim_want_;
  bool rx_on_ = false, rx_has_o_ = false, rx_busy_ = false, rx_lim_ = false;
  bool rx_tr_[4] = {true, true, true, true};
  int rx_mode_ = 0, rx_min_ = 30, rx_tod_ = 1, rx_gen_ = 0, rx_lim_hover_ = -1;
  double rx_lon_ = 0, rx_lat_ = 0, rx_lim_moved_ = 0;
  float rx_card_h_ = 0;
  void rx_toggle(bool on);
  void rx_run();
  void rx_poll();
  void rx_click(double lon, double lat);
  void rx_draw();
  void ui_reach();
  // website Version 102 part 60 (groups) and fb102 (selection, plot buildings, roll addresses): app_groups.cpp
  nlohmann::json groups_ = nlohmann::json::array();
  std::string grp_act_, grp_del_sure_;
  bool grp_loaded_ = false;
  bool cap_on_ = false;  // the open card's title and rows, recorded while it draws (+ Group reads last frame's)
  nlohmann::json cap_cur_ = nlohmann::json::object(), cap_last_ = nlohmann::json::object();
  std::vector<nlohmann::json> msel_;  // ctrl-click selection
  bool msel_list_ = false;
  std::map<int, JsonFuture> raddr_req_;
  std::map<int, nlohmann::json> raddr_;
  void grp_load();
  void grp_save();
  size_t grp_new(const std::string& name);
  int grp_active();
  size_t grp_add_items(const std::vector<nlohmann::json>& items, int g);
  void grp_add_card(const std::string& name);
  void group_command(const std::string& a);
  void ui_groups();
  void cap_title(const std::string& title, const std::string& kind);
  void cap_row(const std::string& k, const std::string& v);
  nlohmann::json card_json(const Card& c) const;
  void card_restore(const nlohmann::json& j);
  std::string card_label(const Card& c) const;
  nlohmann::json msel_item(const Card& c) const;
  void msel_click(const Card& before_back, size_t before_n);
  void msel_to_group(int g);
  void ui_msel_bar();
  void ui_sel_draw();
  void plot_buildings(Card& c);
  std::string roll_addr(const std::string& sg);
  void chrome_fade();  // after Render: scales the alpha of the panels' vertices while the map moves
  float chrome_t_ = 0;
  bool pick_ctrl_ = false;
  float split_h_ = 0;  // the On the map list's height when dragged (0: automatic)  // 0 still, 1 while the map moves: the panels fade (website fb102)
  bool ms_last_reach_ = false;  // website part 59: the Measure button reopens the last tab
  bool ms_tabs(float w);        // Path, Area, Circle, Along roads, Travel time; true when it switched tool
  // G-chords (website term_block.js)
  double chord_until_ = 0;
  bool chord_key();  // true while a chord is pending or just ran
  void ui_chord();
  std::pair<std::string, std::string> ana_wait_;
};

}  // namespace gsa
