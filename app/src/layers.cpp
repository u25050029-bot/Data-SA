#include "layers.hpp"

#include <algorithm>
#include <cctype>

namespace gsa::layers {

const std::vector<Group>& groups() {
  static const std::vector<Group> g = {
      {"grid", "Power", "#ffb020"},     {"water", "Water", "#6baed6"},  {"land", "Farms", "#8bc34a"},
      {"nature", "Nature", "#3ddc84"},  {"places", "Places", "#35d0f0"}, {"move", "Travel", "#9fb3c8"},
      {"vote", "Votes", "#2e9e4f"},     {"prop", "Property", "#de4968"}, {"risk", "Hazards", "#ff7043"},
  };
  return g;
}

const std::vector<Def>& catalogue() {
  using S = Swatch;
  static const std::vector<Def> d = {
      // power
      {"plants", "Power stations", "grid", S::Circle, "#3e3e3e", "Power stations by fuel and size (OSM, Eskom)"},
      {"subs", "Substations", "grid", S::Square, "#e0302d", "Substations by voltage (OSM 24 Nov 2026)"},
      {"trafos", "Transformers", "grid", S::Square, "#2aa36b", "Transformers mapped in OSM"},
      {"lines", "Power lines", "grid", S::Line, "#b0207e", "Transmission and distribution lines by voltage"},
      {"flow", "Flow animation", "grid", S::Line, "#ffb020", "Animated direction of supply"},
      {"zones", "Service areas", "grid", S::Fill, "#ef7f1a", "Areas each substation serves (inferred)"},
      {"cct", "Cape Town network", "grid", S::Line, "#ef7f1a", "City of Cape Town electricity network"},
      {"x:supauth", "Eskom or City supply (Cape Town)", "grid", S::Fill, "#9fb3c8", "Who supplies each area"},
      {"gnet", "Mapping gaps", "grid", S::Line, "#7d8b97", "Inferred joins where OSM has gaps"},
      {"x:wind", "Wind farms", "grid", S::Circle, "#1f968a", "Wind farms and turbines"},
      {"x:splants", "Solar plants", "grid", S::Circle, "#e2a400", "Utility solar plants"},
      {"x:sembed", "Small solar arrays", "grid", S::Square, "#e2a400", "Rooftop and small arrays in OSM"},
      {"x:pvout", "Solar yield", "grid", S::Fill, "#e2a400", "Global Solar Atlas PV output"},
      {"x:ghi", "Sunshine (GHI)", "grid", S::Fill, "#f0c040", "Global horizontal irradiation"},
      {"x:roof", "Rooftop solar potential", "grid", S::Fill, "#f0c040", "Roof area and yield by suburb"},
      {"x:reea", "Renewable project applications", "grid", S::Fill, "#3ddc84", "DFFE REEA register"},
      {"x:redz", "REDZ and power corridors", "grid", S::Fill, "#ffb020", "Renewable development zones"},
      {"x:gcca", "Grid connection capacity", "grid", S::Circle, "#2aa36b", "NTCSA GCCA 2025 MW free"},
      {"x:lsev", "Loadshedding evidence points", "grid", S::Circle, "#faaa28", "Places a published schedule names in a block (from z8)"},
      // water
      {"rivers", "Rivers", "water", S::Line, "#2f78bf", "Rivers and streams"},
      {"bodies", "Dams and lakes", "water", S::Fill, "#4fa3e8", "Dams, lakes and reservoirs"},
      {"winfra", "Water works", "water", S::Square, "#6baed6", "Water and wastewater works"},
      {"x:rain12", "Rain, last 12 months vs normal", "water", S::Fill, "#4fa3e8", "NASA POWER rainfall anomaly"},
      {"x:rainn", "Average yearly rain", "water", S::Fill, "#4fa3e8", "Long-term mean rainfall"},
      {"x:rainm", "Rain by month, 1998 to now", "water", S::Fill, "#4fa3e8", "Monthly rainfall series"},
      {"x:tempn", "Temperature by month", "water", S::Fill, "#ff7043", "Monthly mean temperature"},
      {"x:damlvl", "Dam levels this week (DWS)", "water", S::Circle, "#1e78d2", "DWS weekly dam report"},
      {"x:wsvc", "Water and sewage works", "water", S::Square, "#6baed6", "Treatment works"},
      {"x:gdcrit", "Failing sewage works (Green Drop)", "water", S::Square, "#e0302d", "Green Drop critical works"},
      {"x:wstn", "Weather stations (NOAA)", "water", S::Circle, "#3caaff", "NOAA GHCN stations with yearly rain"},
      {"x:dwsx", "Other DWS dam stations", "water", S::Circle, "#96a0af", "DWS stations with no weekly level"},
      {"x:wsa", "Water report card by municipality (DWS)", "water", S::Fill, "#78c86e", "Green, Blue and No Drop 2025"},
      // hazards
      {"x:fire", "Fire history", "risk", S::Fill, "#ff7043", "NASA VIIRS fires 2012-2025, 136 m"},
      {"x:burn19", "Burn scars 2019 (Sentinel-2, 20 m)", "risk", S::Fill, "#f06e28", "ESA Fire_cci burn scars by month"},
      {"x:flood", "Flood-prone land (river flood model)", "risk", S::Fill, "#4fa3e8", "JRC river flood zones sharpened to 30 m"},
      {"x:dolo", "Dolomite (sinkholes)", "risk", S::Fill, "#bfa07a", "Dolomite land"},
      {"x:quakes", "Earthquakes and tremors", "risk", S::Circle, "#ff7043", "Recorded seismic events"},
      {"x:wcfire", "Fires on record (Western Cape)", "risk", S::Fill, "#f57828", "CapeNature fire history"},
      {"x:doloinv", "Dolomite investigations done", "risk", S::Fill, "#c878e6", "CGS dolomite report areas"},
      {"x:faults", "Major faults (Western Cape)", "risk", S::Line, "#e63c5a", "Western Cape major faults"},
      // nature
      {"x:pa", "Protected areas", "nature", S::Fill, "#3ddc84", "SAPAD protected areas"},
      {"x:cba", "Critical Biodiversity Areas", "nature", S::Fill, "#2e9e4f", "Provincial CBA maps"},
      {"x:cbaq", "Aquatic biodiversity areas", "nature", S::Fill, "#2f78bf", "Aquatic CBAs"},
      {"x:threat", "Threatened ecosystems", "nature", S::Fill, "#e0302d", "Threatened ecosystem list"},
      {"x:wetl", "Wetlands", "nature", S::Fill, "#1f968a", "NWM5 wetlands"},
      {"x:forest", "Natural forests", "nature", S::Fill, "#2e7d32", "Natural forest patches"},
      {"x:fepa", "Freshwater priority areas", "nature", S::Fill, "#4fa3e8", "NFEPA"},
      {"x:swsa", "Strategic water source areas", "nature", S::Fill, "#6baed6", "SWSA"},
      {"x:paexp", "Protected area expansion", "nature", S::Fill, "#8bc34a", "NPAES focus areas"},
      {"x:gbif", "Wildlife sightings (GBIF)", "nature", S::Fill, "#f58c32", "GBIF records per 25 km cell"},
      // votes and people
      {"c:ward", "Ward winners", "vote", S::Fill, "#2e9e4f", "IEC 2026 ward winners"},
      {"c:muni", "Council control", "vote", S::Fill, "#2e9e4f", "Party that won most wards, per municipality"},
      {"c:pop", "Population density", "vote", S::Fill, "#a3195b", "People per km2, Census 2022"},
      {"c:soc", "Census 2011 indicator", "vote", S::Fill, "#9fb3c8", "Census 2011 indicators by ward"},
      {"wards", "Ward outlines", "vote", S::Line, "#3d5868", "2026 ward boundaries"},
      {"munis", "Municipal borders", "vote", S::Line, "#6f8a9c", "Municipal boundaries (MDB)"},
      {"x:wvt", "Plot values x turnout", "vote", S::Fill, "#de4968", "Roll values against turnout"},
      {"x:npe", "2024 national vote by ward", "vote", S::Fill, "#2e9e4f", "IEC 2024 national ballot on 2026 wards"},
      {"x:mainp", "Big areas by people (main places)", "vote", S::Circle, "#ff78a0", "Stats SA main places, 2022 estimates"},
      // property
      {"parcels", "Property plots", "prop", S::Fill, "#de4968", "Cadastral plots with roll values"},
      {"c:val", "Values by municipality", "prop", S::Fill, "#de4968", "Median market value per municipality"},
      {"x:sdf", "Development plans (SDFs)", "prop", S::Fill, "#9d6ad6", "Municipal spatial development frameworks"},
      {"x:sub", "Suburbs: people and values", "prop", S::Fill, "#fe9f6d", "Suburb population and values"},
      {"x:near", "Plots and farms near big power lines", "prop", S::Fill, "#ffb020", "Within 500 m of 132 kV+"},
      {"x:own", "State, municipal and private (roll categories)", "prop", S::Fill, "#9fb3c8", "Roll categories"},
      // farms
      {"x:farms", "Farm use", "land", S::Fill, "#8bc34a", "Crop and farm type"},
      {"x:mining", "Mining and prospecting rights", "land", S::Fill, "#bfa07a", "DMRE rights"},
      {"x:lu", "Cropland vs grazing by municipality", "land", S::Fill, "#8bc34a", "Land cover 2021 summary"},
      {"x:seac", "Offshore mining concessions", "land", S::Fill, "#c88c3c", "DMPR sea concessions"},
      {"x:tl", "Through the years (year slider)", "land", S::Circle, "#aa7850", "Power stations, solar and wind, old borders, 1950 to 2030"},
      // places
      {"x:crime", "Crime by police precinct", "places", S::Fill, "#e0302d", "SAPS crime stats"},
      {"x:mastx", "Cell masts (exact positions)", "places", S::Diamond, "#35d0f0", "Mast positions"},
      {"x:cells", "Networks seen (OpenCelliD, estimated)", "places", S::Circle, "#35d0f0", "OpenCelliD cells"},
      {"x:masts", "OSM masts, data centres, exchanges", "places", S::Diamond, "#9fb3c8", "Telecom sites in OSM"},
      {"x:fibre", "Fibre routes (Cape Town, Limpopo)", "places", S::Line, "#35d0f0", "Fibre routes"},
      {"x:fibre2", "Home fibre by suburb", "places", S::Fill, "#35d0f0", "Fibre coverage by suburb"},
      {"x:wifi", "Free public Wi-Fi (Western Cape)", "places", S::Circle, "#35d0f0", "Public Wi-Fi sites"},
      {"x:schools", "Schools: matric results and learners", "places", S::Circle, "#2369d7", "DBE masterlist 2025, NSC 2019 to 2025"},
      {"x:news", "Government news by place", "places", S::Circle, "#b45ac8", "gov.za statements pinned to places"},
      {"x:rec", "Records: wettest, hottest, biggest", "places", S::Circle, "#f5be28", "South African records from the map's data"},
      {"x:wiki", "Wikidata places and landmarks", "places", S::Circle, "#5aaa78", "Wikidata places (CC0)"},
      {"x:poia", "Place outlines (schools, mines, parks...)", "places", S::Fill, "#ffb43c", "OSM outlines from z11"},
      // travel
      {"x:live", "Live planes", "move", S::Plane, "#e3eef3", "ADS-B positions"},
      {"x:ev", "EV chargers", "move", S::Square, "#3ddc84", "Open Charge Map"},
      {"x:liveships", "Live ships", "move", S::Diamond, "#4fa3e8", "AIS positions"},
      {"x:traffic", "Road traffic", "move", S::Line, "#ffb020", "Traffic counts"},
      {"x:air", "Airports", "move", S::Plane, "#9fb3c8", "OurAirports"},
      {"x:flights", "Flight routes", "move", S::Line, "#9fb3c8", "OpenSky routes 2019-21"},
      {"x:ships", "Ships and ports", "move", S::Fill, "#4fa3e8", "World Bank ship density and ports"},
      {"x:aviat", "Runways and radio beacons", "move", S::Plane, "#a078ff", "OurAirports runways and navaids"},
      {"x:marine", "Shipping lanes and harbour works", "move", S::Line, "#2896e6", "Main lanes, piers and breakwaters"},
      {"x:tsite", "Traffic count sites", "move", S::Circle, "#3cc8a0", "SANRAL, Cape Town and freight count sites"},
      {"x:rail", "Railways", "move", S::Line, "#e66e2d", "Main and branch lines (OSM)"},
      {"x:fcor", "Freight corridors and truck stops", "move", S::Line, "#ff468c", "Corridors, coal haul roads, truck stops"},
      {"x:hubs", "Logistics hubs (ports, borders, depots, silos)", "move", S::Circle, "#288cf0", "Ports, border posts, depots and silos"},
      {"x:pipe", "Fuel and gas pipelines", "move", S::Line, "#b95ff0", "Pipelines and the gas corridor"},
      {"x:trule", "Truck limits (no trucks, weight, height)", "move", S::Line, "#eb3232", "Road truck rules from z10"},
      // round 4 (website r4_block.js, 29 Nov 2026)
      {"x:ctcap", "Cape Town substation capacity", "grid", S::Fill, "#46b464", "Firm and installed MVA per City substation zone (2024)"},
      {"x:nogo", "Siting no-go zones (SKA, radar, airfields, farmland)", "grid", S::Circle, "#965af0", "DFFE screening tool constraints"},
      {"x:geol", "Geology and faults", "land", S::Fill, "#b48c64", "Council for Geoscience 1:1M geology, dykes, faults"},
      {"x:minr", "Mineral deposits and gold leases", "land", S::Circle, "#e6be28", "CGS deposits, mineral fields, gold leases"},
      {"x:herit", "Heritage sites", "places", S::Circle, "#c8283c", "SAHRIS sites by grade"},
      {"x:courts", "Courts", "places", S::Circle, "#5a3c96", "Department of Justice courts (April 2024)"},
      {"x:imd", "Deprivation index 2022", "places", S::Fill, "#dc462d", "CSIR SAIMD 2022 by municipality"},
      {"x:gbpop", "Tshwane population growth to 2050", "places", S::Fill, "#f58c3c", "CSIR Green Book projection"},
      {"x:econ", "Jobs and GDP by area (2021)", "places", S::Fill, "#f58c3c", "CSIR mesozones, jobs and GVA by sector"},
      {"x:biz", "Businesses and chain stores", "places", S::Circle, "#f58c3c", "Overture places, 2 km cells and chain outlets"},
      {"x:ctdev", "Cape Town building applications", "prop", S::Circle, "#f08c28", "Building plan and land-use applications"},
      {"x:mfin", "Municipal finances (audit outcome)", "prop", S::Fill, "#28a05a", "Treasury Municipal Money"},
      {"x:gbrisk", "Tshwane climate risk: heat, flood, fire, drought", "risk", S::Fill, "#dc462d", "CSIR Green Book 2.0 (City of Tshwane)"},
      {"x:avian", "Wind farm bird and bat zones", "nature", S::Fill, "#e68c28", "DFFE screening: nest and roost buffers"},
      // round 5 (website r5_block.js, Version 100, 29 Nov 2026)
      {"x:eskdebt", "Municipal debt to Eskom and water boards", "grid", S::Fill, "#dc462d", "Treasury aged creditors, monthly to March 2026"},
      {"x:gh2", "Green hydrogen export suitability", "grid", S::Fill, "#14825a", "CSIR Green Hydrogen Export Atlas, 2.5 km"},
      {"x:debtors", "Unpaid municipal bills per household", "prop", S::Fill, "#f5913c", "Treasury aged debtors by service and customer"},
      {"x:census", "Census 2022: population change since 2011", "places", S::Fill, "#4678c8", "Stats SA via CSIR, population change by municipality"},
      {"x:towns", "Towns and settlements: growth 1996-2021", "places", S::Fill, "#965ac8", "CSIR settlements with population and GVA"},
      // base map
      {"streets", "Roads", "base", S::Line, "#5b4630", "Roads"},
      {"relief", "Terrain", "base", S::Fill, "#6f8a9c", "Hillshade"},
      {"labels", "Names", "base", S::Fill, "#c9d6de", "Place and area names"},
      {"buildings", "Buildings", "base", S::Fill, "#22303b", "Building footprints"},
      {"pois", "Landmarks", "base", S::Circle, "#c9d6de", "Landmarks"},
  };
  return d;
}

const std::vector<Topic>& topics() {
  static const std::vector<Topic> t = {
      {"start", "START", "Overview", "1", {"munis", "parcels"}, "The country with nothing coloured. Pick a topic, search, or add layers."},
      {"grid", "GRID", "Power and grid", "2", {"plants", "subs", "trafos", "lines", "zones"},
       "Power lines by voltage, substations and power stations."},
      {"vote", "VOTE", "Votes and people", "3", {"c:ward", "c:muni", "wards", "munis"},
       "2026 ward winners and council control."},
      {"water", "WATER", "Water", "4", {"rivers", "bodies", "winfra", "x:damlvl"}, "Rivers, dams and water works."},
      {"prop", "PLOTS", "Property", "5", {"parcels", "c:val", "munis"}, "Plots and values from the valuation rolls."},
      {"land", "", "Farms and land", "6", {"x:farms", "x:mining", "munis"}, "Farm use, mining rights and land cover."},
      {"places", "", "Places", "7", {"x:crime", "x:masts", "munis"}, "Crime, masts and fibre."},
      {"move", "", "Travel", "8", {"x:air", "x:flights", "x:ships", "x:ev"}, "Airports, routes, ports and chargers."},
      {"nature", "", "Nature", "9", {"x:pa", "x:cba", "x:wetl"}, "Protected and sensitive areas."},
      {"risk", "", "Hazards", "0", {"x:flood", "x:fire", "x:burn19", "x:dolo", "x:quakes"}, "Floods, fires, sinkholes and quakes."},
  };
  return t;
}

const std::vector<LayerOption>& layer_options() {
  using K = LayerOption::Kind;
  static const std::vector<LayerOption> o = {
      {K::Filter, "x:wstn", "Weather stations", {{"act", "Reporting since 2020"}, {"all", "All, incl. historic"}}, "act"},
      {K::Filter, "x:wcfire", "Western Cape fires", {{"all", "All years"}, {"2000", "2000 on"}, {"2015", "2015 on"}}, "all"},
      {K::Filter, "x:schools", "Schools", {{"all", "All"}, {"nsc", "With matric"}, {"nofee", "No-fee"}, {"indep", "Independent"}}, "all"},
      {K::Filter, "x:wiki", "Wikidata places",
       {{"all", "All"}, {"settle", "Towns and suburbs"}, {"history", "History and heritage"}, {"leisure", "Leisure and stay"},
        {"service", "Schools, clinics, works"}, {"nature", "Hills, rivers, nature"}},
       "all"},
      {K::Colour, "x:gbif", "Wildlife sightings", {{"rec", "All records"}, {"thr", "Threatened species"}}, "rec"},
      {K::Colour, "x:npe", "2024 national vote", {{"win", "Winner"}, {"chg", "Changed by 2026"}, {"turn", "Turnout"}}, "win"},
      {K::Colour, "x:wvt", "Values \xc3\x97 turnout", {{"all", "All wards"}, {"lh", "Lowest values, highest turnout"}}, "all"},
      {K::Set, "x:tl", "Through the years \xc2\xb7 show", {{"b", "Built-up"}, {"p", "Power stations"}, {"r", "Solar and wind"}, {"x", "Old borders"}}, "bpx"},
      // the year slider's image layers (website tla / tlw): picked like a colour option, shown under x:tl
      {K::Colour, "x:tl:air", "Air from space", {{"off", "Off"}, {"no2", "NO\xe2\x82\x82"}, {"ch4", "Methane"}}, "off"},
      {K::Colour, "x:gbrisk", "Tshwane climate risk",
       {{"heat", "Heat stress"}, {"vuln", "Social vulnerability"}, {"flood", "Flood hazard"}, {"fire", "Fire hazard"}, {"drought", "Future drought"}},
       "heat"},
      {K::Colour, "x:tl:water", "Surface water", {{"off", "Off"}, {"occ", "How often wet"}, {"chg", "Change since 1984"}}, "off"},
  };
  return o;
}

const LayerOption* option_for(const std::string& id) {
  for (const auto& o : layer_options())
    if (id == o.layer) return &o;
  return nullptr;
}

std::string State::opt(const std::string& id) const {
  if (auto it = opts.find(id); it != opts.end()) return it->second;
  const auto* o = option_for(id);
  return o ? o->def : "";
}

const Def* find(const std::string& id) {
  for (const auto& d : catalogue())
    if (id == d.id) return &d;
  return nullptr;
}

const Group* group(const std::string& id) {
  for (const auto& g : groups())
    if (id == g.id) return &g;
  return nullptr;
}

namespace {
std::string lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
  return s;
}
}  // namespace

const Def* match(const std::string& text) {
  const std::string t = lower(text);
  if (t.empty()) return nullptr;
  if (const auto* d = find(t)) return d;
  if (const auto* d = find("x:" + t)) return d;
  if (const auto* d = find("c:" + t)) return d;
  for (const auto& d : catalogue())
    if (lower(d.name) == t) return &d;
  for (const auto& d : catalogue())
    if (lower(d.name).rfind(t, 0) == 0) return &d;
  for (const auto& d : catalogue())
    if (lower(d.name).find(t) != std::string::npos) return &d;
  return nullptr;
}

bool is_choropleth(const std::string& id) { return id.rfind("c:", 0) == 0; }

bool State::shows(const std::string& id) const {
  return std::find(on.begin(), on.end(), id) != on.end() && !hidden.count(id);
}

void State::add(const std::string& id) {
  if (is_choropleth(id)) on.erase(std::remove_if(on.begin(), on.end(), [](const auto& x) { return is_choropleth(x); }), on.end());
  on.erase(std::remove(on.begin(), on.end(), id), on.end());
  on.insert(on.begin(), id);
  hidden.erase(id);
  if (is_choropleth(id) || focus.empty()) focus = id;
}

void State::remove(const std::string& id) {
  on.erase(std::remove(on.begin(), on.end(), id), on.end());
  hidden.erase(id);
  if (focus == id) focus = on.empty() ? "" : on.front();
}

void State::toggle_hidden(const std::string& id) {
  if (!hidden.erase(id)) hidden.insert(id);
}

void State::clear() {
  on.clear();
  hidden.clear();
  focus.clear();
}

void State::set_topic(const std::string& topic_id, const std::set<std::string>& avail) {
  topic = topic_id;
  clear();
  for (const auto& t : topics()) {
    if (topic_id != t.id) continue;
    bool fill = false;
    for (const char* id : t.layers) {
      // the first choropleth the packs can draw wins
      if (is_choropleth(id)) {
        if (fill || !avail.count(id)) continue;
        fill = true;
      }
      on.emplace_back(id);
    }
  }
  focus = on.empty() ? "" : on.front();
  for (const auto& id : on)
    if (is_choropleth(id)) focus = id;
}

int State::count_in(const std::string& g) const {
  int n = 0;
  for (const auto& id : on)
    if (const auto* d = find(id); d && g == d->group) ++n;
  return n;
}

std::string mvt_name(const std::string& id) {
  std::string n = id;
  std::replace(n.begin(), n.end(), ':', '_');
  return n;
}

const char* const kVoltBins[6] = {"400 kV and up", "220 to 399", "100 to 219", "50 to 99", "under 50", "untagged"};
const char* const kTurnBins[5] = {"under 30%", "30 to 40%", "40 to 50%", "50 to 60%", "60%+"};
const char* const kProvinces[9] = {"KZN", "EC", "LIM", "GT", "WC", "NW", "MP", "FS", "NC"};

const std::vector<std::pair<std::string, std::string>>& fuels() {
  static const std::vector<std::pair<std::string, std::string>> f = {
      {"coal", "coal"},   {"gas", "gas"},         {"nuclear", "nuclear"}, {"hydro", "hydro"},
      {"solar", "solar"}, {"wind", "wind"},       {"biomass", "biomass and biogas"},
      {"battery", "battery"}, {"diesel", "diesel and oil"}, {"other", "other"}};
  return f;
}

const std::vector<std::string>& top_parties() {
  static const std::vector<std::string> p = {"ANC", "DA", "MK", "IFP", "EFF", "ActionSA", "PA", "other"};
  return p;
}

int volt_bin(double kv) { return kv <= 0 ? 5 : kv >= 400 ? 0 : kv >= 220 ? 1 : kv >= 100 ? 2 : kv >= 50 ? 3 : 4; }

int turn_bin(double pct) { return pct < 30 ? 0 : pct < 40 ? 1 : pct < 50 ? 2 : pct < 60 ? 3 : 4; }

std::string fuel_key(const std::string& fuel) {
  std::string s = fuel;
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
  if (s == "oil") return "diesel";
  if (s == "biogas") return "biomass";
  for (const auto& [k, l] : fuels())
    if (k == s) return s;
  return "other";
}

bool pass_volt(const Filters& f, double kv) { return f.volt.empty() || f.volt.count(volt_bin(kv)); }

bool pass_fuel(const Filters& f, const std::string& fuel) { return f.fuel.empty() || f.fuel.count(fuel_key(fuel)); }

bool pass_ward(const Filters& f, const std::string& party, double turnout, const std::string& muni) {
  if (!f.party.empty()) {
    const auto& top = top_parties();
    const bool known = std::find(top.begin(), top.end(), party) != top.end() && party != "other";
    if (!f.party.count(known ? party : "other")) return false;
  }
  if (!f.turn.empty() && (turnout < 0 || !f.turn.count(turn_bin(turnout)))) return false;
  if (!f.prov.empty() && !f.prov_munis.count(muni)) return false;
  return true;
}

bool is_plot_pack(const std::string& id) { return id == "parcels" || id.rfind("parcels-", 0) == 0; }

// the year slider's image packs for the state, bottom first: surface water, built-up area for the latest year
// at or before the slider, then the air image for that year (website tlLow)
std::vector<std::string> tl_rasters(const State& s) {
  std::vector<std::string> r;
  if (!s.shows("x:tl")) return r;
  const std::string w = s.opt("x:tl:water"), a = s.opt("x:tl:air"), parts = s.opt("x:tl");
  if (w == "occ") r.push_back("raster-tlwocc");
  if (w == "chg") r.push_back("raster-tlwchg");
  if (parts.find('b') != std::string::npos) {
    int by = 0;
    for (int y = 1975; y <= 2030; y += 5)
      if (y <= s.year) by = y;
    if (by) r.push_back("raster-tlb" + std::to_string(by));
  }
  if (a == "no2" && s.year >= 2018 && s.year <= 2026) r.push_back("raster-tln" + std::to_string(s.year));
  if (a == "ch4" && s.year >= 2024 && s.year <= 2026) r.push_back("raster-tlc" + std::to_string(s.year));
  return r;
}

std::string raster_pack(const std::string& id) {
  static const std::set<std::string> raster = {"relief", "x:fire", "x:flood", "x:ships", "x:farms", "x:rain12", "x:rainn",
                                             "x:pvout", "x:ghi", "x:roof", "x:burn19"};
  if (!raster.count(id)) return {};
  if (id == "x:burn19") return "raster-b19";
  return "raster-" + (id.rfind("x:", 0) == 0 ? id.substr(2) : id);
}

float raster_opacity(const std::string& pack, double z) {
  // the website's BitmapLayer opacities (dark theme)
  if (pack == "raster-relief") return z < 7.6 ? 0.9f : float(std::max(0.0, 0.9 - (z - 7.6) * 0.5));
  // the website fades the farm image out past z8 where its field outlines take over; the desktop keeps it
  // until a field pack ships
  if (pack == "raster-farms") return 0.9f;
  if (pack == "raster-ships") return 0.7f;
  if (pack.rfind("raster-tln", 0) == 0 || pack.rfind("raster-tlc", 0) == 0) return 0.75f;  // year slider: air
  if (pack.rfind("raster-tl", 0) == 0) return 0.9f;                                         // built-up, surface water
  // sharper hazards (website hzx)
  if (pack == "raster-fire") return z > 11 ? 0.6f : 0.82f;
  if (pack == "raster-b19") return z > 12 ? 0.65f : 0.85f;
  if (pack == "raster-flood") return z > 13 ? 0.7f : 0.85f;
  if (pack == "raster-rain12" || pack == "raster-rainn") return z > 10 ? 0.45f : z > 8 ? 0.65f : 0.85f;
  if (pack == "raster-pvout" || pack == "raster-ghi" || pack == "raster-roof") return z > 10 ? 0.5f : 0.8f;
  return 1.0f;
}

namespace {
// layers drawn by the built-in admin and grid code, not as website extras
bool builtin(const std::string& id) {
  return id == "munis" || id == "labels" || id == "lines" || id == "subs" || id == "plants" || is_choropleth(id);
}
}  // namespace

std::set<std::string> available(const std::vector<std::string>& packs, const std::map<std::string, std::vector<std::string>>& pack_layers) {
  std::set<std::string> a = {"labels"};
  for (const auto& p : packs) {
    if (p == "admin") a.insert({"munis", "c:pop", "c:val", "c:muni"});
    if (p == "grid") a.insert({"lines", "subs", "plants"});
    if (p == "base") a.insert({"streets", "pois"});
    if (p == "buildings") a.insert("buildings");
    if (is_plot_pack(p)) a.insert("parcels");
  }
  std::set<std::string> names;
  for (const auto& [pack, ls] : pack_layers)
    if (pack.rfind("web-", 0) == 0) names.insert(ls.begin(), ls.end());
  const std::set<std::string> ids(packs.begin(), packs.end());
  for (const auto& d : catalogue())
    if (names.count(mvt_name(d.id)) || ids.count(raster_pack(d.id))) a.insert(d.id);
  if (names.count("wards")) a.insert("c:ward");
  return a;
}

std::set<std::string> packs_needed(const State& s, const std::map<std::string, std::vector<std::string>>& pack_layers) {
  std::set<std::string> want;
  for (const auto& id : s.on) {
    if (!s.shows(id)) continue;
    const std::string n = id == "c:ward" ? "wards" : mvt_name(id);
    for (const auto& [pack, ls] : pack_layers)
      if (pack.rfind("web-", 0) == 0 && std::find(ls.begin(), ls.end(), n) != ls.end()) want.insert(pack);
    if (pack_layers.count(raster_pack(id))) want.insert(raster_pack(id));
    if (id == "parcels") {
      const bool national = pack_layers.count("parcels") != 0;
      for (const auto& [pack, ls] : pack_layers)
        if (national ? pack == "parcels" : is_plot_pack(pack)) want.insert(pack);
    }
  }
  if (s.terrain && pack_layers.count("raster-relief")) want.insert("raster-relief");
  if (s.suburbs)
    for (const auto& [pack, ls] : pack_layers)
      if (pack.rfind("web-", 0) == 0 && std::find(ls.begin(), ls.end(), "x_sub") != ls.end()) want.insert(pack);
  for (const auto& rp : tl_rasters(s))
    if (pack_layers.count(rp)) want.insert(rp);
  return want;
}

MapStyle map_style(const State& s) {
  MapStyle m;
  if (s.shows("c:pop")) m.fill = style::Topic::People;
  else if (s.shows("c:val")) m.fill = style::Topic::Property;
  else if (s.shows("c:muni") || s.shows("c:ward")) m.fill = style::Topic::Elections;
  m.muni_borders = s.munis;  // municipal borders stay as orientation unless switched off (website fb102)
  m.lines = s.shows("lines");
  m.subs = s.shows("subs");
  m.plants = s.shows("plants");
  m.names = s.names;
  m.provinces = s.provinces;
  m.street_names = s.street_names;
  m.roads = s.roads;
  m.pois = s.landmarks;
  m.buildings = s.buildings;
  if (s.terrain) m.rasters.push_back("raster-relief");
  // website layers, bottom of the list first so the top of the list draws last
  for (auto it = s.on.rbegin(); it != s.on.rend(); ++it) {
    const std::string& id = *it;
    if (!s.shows(id)) continue;
    if (const auto rp = raster_pack(id); !rp.empty()) m.rasters.push_back(rp);
    if (id == "x:tl")
      for (const auto& rp : tl_rasters(s)) m.rasters.push_back(rp);
    if (id == "c:ward") {
      m.extra.push_back({Extra::Party, "wards", Swatch::Fill, 0});
      continue;
    }
    if (id == "parcels") {  // the plots pack: coloured by roll value
      m.extra.push_back({Extra::Plots, "parcel", Swatch::Fill, 0});
      continue;
    }
    if (builtin(id)) continue;
    const Def* d = find(id);
    if (!d) continue;
    Extra e;
    e.layer = mvt_name(id);
    e.swatch = d->swatch;
    e.rgba = style::hex(d->colour).packed();
    if (id == "wards") e.mode = Extra::Outline;
    e.option = option_for(id);
    if (e.option) e.opt = s.opt(id);
    if (id == "x:tl") e.year = s.year;
    m.extra.push_back(e);
  }
  // suburb borders (website fb102): outlines of the suburb set, dashed, from zoom 9, over the layers
  if (s.suburbs) m.extra.push_back({Extra::Border, "x_sub", Swatch::Line, style::hex("#c9d6de", 0.5f).packed()});
  return m;
}

}  // namespace gsa::layers
