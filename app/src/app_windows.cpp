// The website's v71 to v93 interface on the desktop:
// - docking (ui40): the rail on any edge, the panel left, right or floating; DOCK menu and command
// - floating windows: cards popped out (ui41, POP, TILE), Search and On the map split off (ui49),
//   Find / Rank / Compare floated (ui47, FLOAT), snapping to edges and each other (ui42, ui50),
//   saved layouts (ui43, PAGE) and Ctrl+` to move between them (ui46)
// - the quick map toggles beside the map buttons (fix93)
// - fact of the day, SA as 100 people and the records list (round 2)
// - the year slider, "Through the years" (v87)
// - each website layer's own filter chips and legend (the group filters under the layer list)
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <sstream>

#include <GLFW/glfw3.h>
#include <imgui.h>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#else
#include <spawn.h>
#include <sys/wait.h>
extern char** environ;
#endif

#include "app.hpp"
#include "icons.hpp"
#include "ui_theme.hpp"

namespace gsa {

using nlohmann::json;
using namespace ui;

namespace {

constexpr ImGuiWindowFlags kFrame = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                    ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoCollapse;
constexpr float kTitleH = 26, kRailBarH = 52, kSnap = 14;

std::string fmt_int(double v) {
  char b[32];
  std::snprintf(b, sizeof b, "%.0f", v);
  std::string s = b, out;
  const size_t neg = s[0] == '-' ? 1 : 0;
  for (size_t i = 0; i < s.size(); ++i) {
    if (i > neg && (s.size() - i) % 3 == 0) out += ' ';
    out += s[i];
  }
  return out;
}

ImU32 rgb(int r, int g, int b, float a = 1.0f) { return IM_COL32(r, g, b, int(a * 255)); }

struct LegendItem {
  ImU32 c;
  const char* label;
};

// The website's legend for each of its newer layers (allLegend, schLegend, r2Legend, frtLegend, tlLegend).
std::vector<LegendItem> web_legend(const std::string& id, const std::string& opt) {
  // the older topic layers (website #xleg)
  if (id == "x:farms")
    return {{rgb(214, 70, 40), "Livestock, poultry, fish"}, {rgb(156, 64, 148), "Vineyards"},      {rgb(232, 84, 84), "Orchards"},
            {rgb(240, 130, 50), "Horticulture"},           {rgb(120, 214, 190), "Sugarcane"},     {rgb(46, 125, 72), "Timber plantations"},
            {rgb(80, 170, 235), "Greenhouses"},            {rgb(40, 170, 140), "Centre pivots"}, {rgb(110, 196, 90), "Irrigated crops"},
            {rgb(226, 190, 64), "Field crops"},            {rgb(170, 210, 110), "Pasture and fodder"}, {rgb(180, 160, 125), "Old fields"},
            {rgb(205, 140, 95), "Subsistence farming"},    {rgb(190, 150, 210), "Smallholdings"}, {rgb(128, 128, 140), "Mining on farm land"},
            {rgb(150, 140, 110, 0.35f), "No cultivation mapped"}};
  if (id == "x:traffic")
    return {{rgb(70, 190, 120), "300"}, {rgb(198, 212, 76), "1 500"}, {rgb(235, 172, 50), "6 000"}, {rgb(235, 102, 50), "25 000+"}};
  if (id == "x:flights") return {{rgb(90, 170, 255), "Domestic"}, {rgb(255, 160, 80), "International"}};
  if (id == "x:ships") return {{rgb(247, 220, 130, 0.3f), "Low"}, {rgb(247, 220, 130), "High"}, {rgb(0, 190, 200), "Port"}};
  if (id == "x:pa")
    return {{rgb(40, 170, 90), "National park or heritage site"}, {rgb(70, 190, 120), "Nature reserve"},
            {rgb(140, 190, 90), "Protected environment or catchment"}, {rgb(40, 150, 220), "Marine"}, {rgb(200, 170, 255), "Ramsar or biosphere"}};
  if (id == "x:cba")
    return {{rgb(20, 140, 70), "CBA 1"}, {rgb(90, 190, 90), "CBA 2"}, {rgb(190, 200, 80), "ESA 1"}, {rgb(220, 220, 140), "ESA 2 and other"}};
  if (id == "x:threat") return {{rgb(220, 50, 50), "Critically endangered"}, {rgb(245, 140, 40), "Endangered"}, {rgb(245, 210, 70), "Vulnerable"}};
  if (id == "x:fire")
    return {{rgb(255, 236, 140), "1 year"}, {rgb(240, 110, 40), "4"}, {rgb(180, 30, 80), "8"}, {rgb(100, 20, 125), "11"}, {rgb(50, 20, 125), "14 years"}};
  if (id == "x:burn19")
    return {{rgb(250, 230, 90), "Jan"}, {rgb(240, 120, 40), "May"}, {rgb(195, 40, 60), "Aug"}, {rgb(85, 25, 125), "Dec"}};
  if (id == "x:flood")
    return {{rgb(10, 50, 200), "River flood: every 10 years"}, {rgb(25, 80, 215), "20"}, {rgb(45, 110, 230), "50"}, {rgb(70, 140, 240), "100"},
            {rgb(110, 170, 248), "200"}, {rgb(150, 200, 252), "500 years"}, {rgb(40, 175, 200), "Low ground near smaller streams: under 2 m above"},
            {rgb(120, 210, 225), "2\xe2\x80\x93" "5 m above"}};
  if (id == "x:dolo") return {{rgb(230, 110, 60), "Probable"}, {rgb(240, 200, 90), "Possible"}};
  if (id == "x:quakes")
    return {{rgb(200, 200, 210), "under 3"}, {rgb(250, 200, 60), "3\xe2\x80\x93" "4"}, {rgb(245, 120, 40), "4\xe2\x80\x93" "5"}, {rgb(220, 40, 60), "5+"}};
  if (id == "x:wstn") return {{rgb(60, 170, 255), "Reporting since 2020"}, {rgb(150, 160, 180), "Older records only"}};
  if (id == "x:dwsx") return {{rgb(150, 160, 175), "No weekly level published"}};
  if (id == "x:wsa")
    return {{rgb(215, 50, 50), "under 31% (critical)"}, {rgb(240, 130, 50), "31\xe2\x80\x93" "50%"}, {rgb(240, 210, 80), "50\xe2\x80\x93" "80%"},
            {rgb(120, 200, 110), "80\xe2\x80\x93" "90%"}, {rgb(40, 160, 90), "90%+"}};
  if (id == "x:lsev") return {{rgb(250, 170, 40), "Eskom schedule"}, {rgb(80, 170, 255), "Municipal schedule"}, {rgb(150, 150, 150, 0.5f), "faint: sources disagree"}};
  if (id == "x:tsite") return {{rgb(255, 170, 60), "Cape Town"}, {rgb(220, 80, 200), "Freight"}, {rgb(60, 200, 160), "SANRAL continuous"}};
  if (id == "x:aviat") return {{rgb(90, 170, 255), "Runway (from z9)"}, {rgb(160, 120, 255), "Radio beacon"}};
  if (id == "x:marine") return {{rgb(40, 150, 230), "Main shipping lane"}, {rgb(120, 170, 220), "Piers, breakwaters, slipways (from z11)"}};
  if (id == "x:mainp") return {{rgb(255, 120, 160), "Bigger circle: more people"}};
  if (id == "x:wcfire")
    return {{rgb(220, 40, 40), "2015 on"}, {rgb(245, 120, 40), "2000\xe2\x80\x93" "14"}, {rgb(245, 190, 70), "1980\xe2\x80\x93" "99"}, {rgb(200, 170, 140), "before 1980"}};
  if (id == "x:doloinv") return {{rgb(200, 120, 230), "Area covered by a report"}};
  if (id == "x:faults") return {{rgb(230, 60, 90), "Fault line"}};
  if (id == "x:seac") return {{rgb(200, 140, 60), "Current holder"}, {rgb(150, 150, 170), "Previous, vacant or unallocated"}};
  if (id == "x:poia")
    return {{rgb(255, 180, 60), "education"}, {rgb(230, 70, 90), "health"}, {rgb(90, 190, 90), "leisure"},
            {rgb(150, 120, 100), "industry"}, {rgb(160, 110, 60), "mining"}, {rgb(220, 120, 200), "retail"}};
  if (id == "x:schools")
    return {{rgb(214, 55, 45), "under 60%"}, {rgb(240, 140, 45), "60\xe2\x80\x93" "80%"}, {rgb(236, 200, 70), "80\xe2\x80\x93" "90%"},
            {rgb(110, 185, 235), "90\xe2\x80\x93" "99%"}, {rgb(35, 105, 215), "100%"}, {rgb(150, 150, 150), "no matric class"}};
  if (id == "x:news") return {{rgb(180, 90, 200), "one pin per statement, at the place it names"}};
  if (id == "x:rec") return {{rgb(245, 190, 40), "one pin per record"}};
  if (id == "x:wiki")
    return {{rgb(90, 170, 120), "Towns and suburbs"}, {rgb(230, 120, 60), "History and heritage"}, {rgb(200, 90, 200), "Leisure and stay"},
            {rgb(60, 150, 230), "Schools, clinics, works"}, {rgb(120, 190, 90), "Hills, rivers, nature"}, {rgb(150, 150, 160), "Other"}};
  if (id == "x:gbif") {
    static const ImU32 r5[5] = {rgb(255, 247, 214), rgb(254, 206, 120), rgb(245, 140, 50), rgb(200, 70, 40), rgb(120, 30, 50)};
    if (opt == "thr") return {{r5[0], "under 5"}, {r5[1], "5\xe2\x80\x93" "15"}, {r5[2], "15\xe2\x80\x93" "30"}, {r5[3], "30\xe2\x80\x93" "60"}, {r5[4], "60+ species"}};
    return {{r5[0], "under 1k"}, {r5[1], "1k\xe2\x80\x93" "3k"}, {r5[2], "3k\xe2\x80\x93" "10k"}, {r5[3], "10k\xe2\x80\x93" "30k"}, {r5[4], "30k+ records"}};
  }
  if (id == "x:npe") {
    static const ImU32 r5[5] = {rgb(255, 247, 214), rgb(254, 206, 120), rgb(245, 140, 50), rgb(200, 70, 40), rgb(120, 30, 50)};
    if (opt == "turn") return {{r5[0], "under 45%"}, {r5[1], "45\xe2\x80\x93" "55%"}, {r5[2], "55\xe2\x80\x93" "62%"}, {r5[3], "62\xe2\x80\x93" "70%"}, {r5[4], "70%+"}};
    if (opt == "chg") return {{rgb(120, 130, 140), "same winner as 2026"}, {rgb(46, 158, 79), "coloured: 2026 council winner differs"}};
    return {{rgb(46, 158, 79), "ANC"}, {rgb(47, 120, 214), "DA"}, {rgb(201, 162, 39), "MK"}, {rgb(155, 42, 82), "EFF"},
            {rgb(217, 72, 59), "IFP"}, {rgb(125, 139, 151), "other \xc2\xb7 stronger colour: bigger share"}};
  }
  if (id == "x:wvt") {
    if (opt == "lh") return {{rgb(190, 100, 172), "lowest third for value, highest for turnout"}, {rgb(120, 130, 140), "other wards"}};
    return {{rgb(233, 233, 233), "low value, low turnout"}, {rgb(92, 200, 200), "low value, high turnout"}, {rgb(190, 100, 172), "high value, low turnout"},
            {rgb(59, 73, 148), "high value, high turnout"}, {rgb(165, 173, 211), "middle thirds"}};
  }
  if (id == "x:rail")
    return {{rgb(230, 110, 45), "Main line"}, {rgb(215, 140, 80), "Branch line"}, {rgb(175, 140, 115), "Siding or industrial"},
            {rgb(150, 150, 155), "Disused"}, {rgb(250, 200, 80), "Being built"}, {rgb(170, 150, 200), "Heritage"}};
  if (id == "x:fcor")
    return {{rgb(255, 70, 140), "Freight corridor"}, {rgb(120, 80, 50), "Coal haul road"}, {rgb(255, 196, 40), "Truck stop"},
            {rgb(240, 160, 60), "Truck parking"}, {rgb(160, 200, 90), "Rest area"}, {rgb(235, 70, 70), "Weighbridge"}, {rgb(220, 80, 200), "Count site"}};
  if (id == "x:hubs")
    return {{rgb(40, 200, 215), "Border post"}, {rgb(40, 140, 240), "Port"}, {rgb(110, 110, 110), "Coal terminal"}, {rgb(225, 190, 90), "Grain silo"},
            {rgb(120, 200, 255), "Logistics yard"}, {rgb(160, 150, 225), "Depot"}, {rgb(230, 120, 50), "Rail yard"}};
  if (id == "x:pipe")
    return {{rgb(185, 95, 240), "Gas"}, {rgb(140, 70, 200), "Fuel or oil"}, {rgb(150, 120, 90), "Slurry"}, {rgb(170, 150, 140), "Other"},
            {rgb(160, 80, 220), "Pipeline depot"}};
  if (id == "x:trule")
    return {{rgb(235, 50, 50), "No trucks"}, {rgb(245, 150, 40), "Trucks limited"}, {rgb(60, 190, 90), "Truck route"}, {rgb(250, 210, 60), "Height, weight or length limit"}};
  // round 4 (r4Legend)
  {
    static const ImU32 r5[5] = {rgb(255, 245, 200), rgb(253, 200, 110), rgb(245, 140, 60), rgb(220, 70, 45), rgb(150, 25, 50)};
    if (id == "x:ctcap")
      return {{rgb(215, 50, 45), "No firm capacity listed"}, {rgb(240, 150, 45), "Firm under 30 MVA"}, {rgb(235, 210, 70), "Firm 30\xe2\x80\x93" "49 MVA"},
              {rgb(70, 180, 100), "Firm 50 MVA or more"}, {rgb(120, 40, 160), "Transmission substation zone (dashed)"}};
    if (id == "x:nogo")
      return {{rgb(150, 90, 240), "SKA radio telescope receptor"}, {rgb(40, 160, 230), "Weather radar"}, {rgb(230, 90, 40), "Sentech high-power broadcast mast"},
              {rgb(170, 150, 140), "Other telecom facility (from z9)"}, {rgb(60, 70, 90), "Major airport"}, {rgb(110, 120, 140), "Airfield"},
              {rgb(150, 90, 240, 0.4f), "Radio astronomy advantage area"}, {rgb(120, 190, 70), "Protected agricultural area"}};
    if (id == "x:herit")
      return {{rgb(200, 40, 60), "Grade I (national)"}, {rgb(235, 120, 40), "Grade II (provincial)"}, {rgb(230, 180, 50), "Grade IIIa (local, high)"},
              {rgb(160, 170, 80), "Grade IIIb (local)"}, {rgb(120, 160, 140), "Grade IIIc (local, low)"}, {rgb(150, 150, 160), "Ungraded"}};
    if (id == "x:geol") return {{rgb(90, 40, 40), "Dolerite dykes (from z6)"}, {rgb(30, 30, 30), "Faults and folds"}};
    if (id == "x:minr")
      return {{rgb(230, 190, 40), "Gold"}, {rgb(170, 180, 200), "Platinum group"}, {rgb(70, 70, 70), "Coal"}, {rgb(180, 90, 60), "Iron, manganese, chrome"},
              {rgb(60, 150, 170), "Base metals"}, {rgb(120, 200, 240), "Diamonds"}, {rgb(120, 200, 60), "Uranium"}, {rgb(160, 130, 190), "Industrial and other"},
              {rgb(235, 190, 40, 0.5f), "Gold mine lease area"}, {rgb(200, 160, 60, 0.4f), "Mineral field"}};
    if (id == "x:ctdev")
      return {{rgb(245, 200, 70), "Building plan under 500 m\xc2\xb2"}, {rgb(240, 140, 40), "Building plan over 500 m\xc2\xb2"},
              {rgb(220, 40, 40), "Building plan over 10,000 m\xc2\xb2"}, {rgb(200, 90, 220), "Land-use application"},
              {rgb(90, 140, 240), "New development area (City plan)"}, {rgb(230, 60, 60), "Koeberg emergency zones"}};
    if (id == "x:mfin")
      return {{rgb(40, 160, 90), "Clean audit (no findings)"}, {rgb(150, 200, 90), "Unqualified, with findings"}, {rgb(240, 170, 50), "Qualified"},
              {rgb(215, 50, 45), "Adverse or disclaimer"}, {rgb(120, 60, 150), "Not submitted (outstanding)"}};
    if (id == "x:imd") return {{r5[0], "Least deprived"}, {r5[1], ""}, {r5[2], ""}, {r5[3], ""}, {r5[4], "Most deprived"}};
    if (id == "x:courts") return {{rgb(150, 40, 60), "High Court"}, {rgb(90, 60, 150), "Magistrate's court"}, {rgb(160, 140, 190), "Periodical court"}};
    if (id == "x:gbrisk") return {{r5[0], "Low"}, {r5[1], ""}, {r5[2], ""}, {r5[3], ""}, {r5[4], "High"}};
    if (id == "x:gbpop")
      return {{rgb(90, 140, 220), "Shrinking"}, {r5[0], "Little growth"}, {r5[2], "Grows by about 75%"}, {r5[4], "Grows by 150% or more"}};
    if (id == "x:econ") return {{r5[0], "1"}, {r5[1], ""}, {r5[2], ""}, {r5[3], ""}, {r5[4], "300+"}};
    if (id == "x:biz") return {{r5[0], "1 place"}, {r5[1], ""}, {r5[2], ""}, {r5[3], ""}, {r5[4], "500+"}};
    {
      // round 5 (r5_block.js): its own ramp and the diverging change scale
      static const ImU32 q[5] = {rgb(255, 245, 210), rgb(253, 205, 120), rgb(245, 145, 60), rgb(220, 70, 45), rgb(140, 20, 45)};
      if (id == "x:eskdebt")
        return {{rgb(120, 170, 120), "Nothing owed or under R1 m"}, {q[1], "About R10 m"}, {q[2], "About R100 m"}, {q[3], "About R1 bn"}, {q[4], "R10 bn"}};
      if (id == "x:debtors") return {{q[0], "R1,000 or less"}, {rgb(251, 197, 109), "About R5,000"}, {rgb(228, 99, 51), "About R30,000"}, {q[4], "R150,000+"}};
      if (id == "x:census") return {{rgb(70, 120, 200), "Fell"}, {q[0], "About the same"}, {rgb(253, 200, 114), "+30%"}, {q[4], "+80% or more"}};
      if (id == "x:towns") return {{rgb(70, 120, 200), "Shrank"}, {rgb(254, 225, 165), "+20%"}, {q[4], "+80% or more"}, {rgb(150, 90, 200), "New since 2011"}};
      if (id == "x:gh2")
        return {{rgb(20, 130, 90), "Most suitable"}, {rgb(100, 190, 110), "Suitable"}, {rgb(200, 225, 150), "Acceptable"}, {rgb(230, 220, 200), "Less suitable"}};
    }
    if (id == "x:avian")
      return {{rgb(230, 140, 40), "Raptor nests, larks, cranes, bird areas"}, {rgb(200, 60, 60), "Cape vulture colonies, roosts, feeding sites"},
              {rgb(110, 80, 60), "Bat roosts"}};
  }
  if (id == "x:tl")
    return {{rgb(170, 120, 90), "coal"}, {rgb(240, 160, 60), "gas"}, {rgb(60, 140, 230), "hydro"}, {rgb(210, 80, 80), "oil"},
            {rgb(250, 210, 60), "solar"}, {rgb(80, 200, 190), "wind"}, {rgb(230, 200, 120), "borders of the time"}, {rgb(230, 120, 60), "TBVC states"}};
  return {};
}

// the website's key headings where they differ from the layer's name
const char* web_legend_title(const std::string& id) {
  if (id == "x:farms") return "Farm use \xc2\xb7 zoom in to click a farm";
  if (id == "x:traffic") return "Road traffic \xc2\xb7 vehicles per day (AADT)";
  if (id == "x:flights") return "Flight routes \xc2\xb7 observed flights 2019\xe2\x80\x93" "21";
  if (id == "x:ships") return "Ship traffic \xc2\xb7 AIS reports 2015\xe2\x80\x93" "21";
  if (id == "x:fire") return "Years with a fire, 2012\xe2\x80\x93" "2025 (VIIRS 375 m)";
  if (id == "x:burn19") return "Burn scars 2019 (Sentinel-2, 20 m), by month";
  if (id == "x:flood") return "River flood zone (JRC model, 30 m)";
  if (id == "x:dolo") return "Dolomite (sinkhole risk)";
  if (id == "x:quakes") return "Earthquakes and mine tremors";
  if (id == "x:ctcap") return "Cape Town substation capacity (City data, 2024)";
  if (id == "x:herit") return "Heritage sites (grade I and II nationally, all grades from z8)";
  if (id == "x:geol") return "Geology, 1:1 million (one colour per rock unit)";
  if (id == "x:minr") return "Mineral deposits and fields";
  if (id == "x:ctdev") return "Cape Town building and land-use applications";
  if (id == "x:mfin") return "Latest audit outcome (Auditor-General via Treasury)";
  if (id == "x:imd") return "Deprivation index 2022 (SAIMD, by municipality)";
  if (id == "x:courts") return "Courts (Department of Justice, April 2024)";
  if (id == "x:gbrisk") return "Tshwane climate risk, Green Book (CSIR pilot, City of Tshwane only)";
  if (id == "x:gbpop") return "Tshwane population change 2018 to 2050 (Green Book projection)";
  if (id == "x:econ") return "Formal and informal jobs per km\xc2\xb2, 2021 (CSIR mesozones)";
  if (id == "x:biz") return "Businesses and places (Overture, 2 km cells; chain outlets from z10)";
  if (id == "x:avian") return "Wind farm sensitivity: birds and bats (DFFE screening)";
  if (id == "x:eskdebt") return "Overdue to Eskom, unpaid over 90 days (latest month)";
  if (id == "x:debtors") return "Owed to the council by customers, per household";
  if (id == "x:census") return "Population change, Census 2011 to 2022";
  if (id == "x:towns") return "Towns and settlements, population change 2011 to 2021";
  if (id == "x:gh2") return "Green hydrogen export suitability (CSIR)";
  return "";
}

const char* web_legend_note(const std::string& id) {
  if (id == "x:schools") return "2025 matric pass rate (DBE) \xc2\xb7 size: learners";
  if (id == "x:eskdebt") return "Self-reported by each municipality to Treasury. Metros pay Eskom on time, so they show nothing overdue.";
  if (id == "x:debtors") return "Unpaid rates and service bills from homes, businesses and the state, divided by 2022 households.";
  if (id == "x:gh2") return "Combines solar and wind resource, water, land, ports and pipelines. Unsuitable or restricted land is left clear.";
  if (id == "x:tl") return "circle size: MW running that year";
  if (id == "x:wiki") return "from z6; bigger dot: has a Wikipedia article";
  if (id == "x:wvt") return "median roll value and 2026 turnout, each split into thirds";
  if (id == "x:gbif") return "per 25 km cell \xc2\xb7 GBIF";
  if (id == "x:poia") return "from z11";
  if (id == "x:lsev") return "from z8";
  if (id == "x:trule") return "from z10";
  if (id == "x:rail") return "dashed: not in use \xc2\xb7 detail from z9";
  return "";
}

// "year,a,b\n1950,1,2" -> rows of numbers
std::vector<std::vector<double>> csv_rows(const std::string& t, std::vector<std::string>* head = nullptr) {
  std::vector<std::vector<double>> out;
  std::istringstream in(t);
  std::string line;
  bool first = true;
  while (std::getline(in, line)) {
    std::vector<double> r;
    std::string cell;
    std::istringstream ls(line);
    while (std::getline(ls, cell, ',')) {
      if (first) {
        if (head) head->push_back(cell);
      } else {
        try {
          r.push_back(std::stod(cell));
        } catch (...) {
          r.push_back(0);
        }
      }
    }
    if (!first && !r.empty()) out.push_back(r);
    first = false;
  }
  return out;
}

}  // namespace

// ------------------------------------------------------------------ links

void App::open_url(const std::string& url) {
  if (url.rfind("https://", 0) != 0 || url.find_first_of("\"'`$\\\n\r") != std::string::npos) return;
#ifdef _WIN32
  ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#else
#ifdef __APPLE__
  const char* tool = "open";
#else
  const char* tool = "xdg-open";
#endif
  char* argv[] = {const_cast<char*>(tool), const_cast<char*>(url.c_str()), nullptr};
  pid_t pid = 0;
  if (posix_spawnp(&pid, tool, nullptr, nullptr, argv, environ) == 0) {
    int st = 0;
    waitpid(pid, &st, WNOHANG);
  }
#endif
}

// ------------------------------------------------------------------ the free map area

float App::rail_h() const { return layout_.rail == "top" || layout_.rail == "bottom" ? kRailBarH : 0.0f; }

float App::free_left() const {
  if (present_) return 0.0f;
  float x = layout_.rail == "left" ? kRailW : 0.0f;
  if (side_open_ && layout_.side == "left") x += side_w();
  return x;
}

float App::free_right() const {
  if (present_) return float(cam_.w);
  float x = float(cam_.w) - (layout_.rail == "right" ? kRailW : 0.0f);
  if (side_open_ && layout_.side == "right") x -= side_w();
  return x;
}

float App::free_top() const { return layout_.rail == "top" ? kRailBarH : 0.0f; }

float App::free_bottom() const { return float(cam_.h) - kStatusH - (layout_.rail == "bottom" ? kRailBarH : 0.0f); }

// ------------------------------------------------------------------ extras data pack

void App::poll_extras() {
  if (!extras_req_.valid() || extras_req_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
  if (auto j = extras_req_.get(); j && j->is_object()) {
    extras_ = *j;
    // the website's fact of the day: day number in South African time, modulo the list
    if (fact_i_ < 0 && extras_.contains("facts") && !extras_["facts"].empty()) {
      const long day = long((std::time(nullptr) + 2 * 3600) / 86400);
      fact_i_ = int(day % long(extras_["facts"].size()));
    }
  }
}

// ------------------------------------------------------------------ fact of the day (top of the sidebar)

void App::ui_fact() {
  if (fact_hidden_ || !extras_.contains("facts") || extras_["facts"].empty() || fact_i_ < 0) return;
  const auto& facts = extras_["facts"];
  const float w = ImGui::GetContentRegionAvail().x;
  const ImVec2 p = ImGui::GetCursorScreenPos();
  auto* dl = ImGui::GetWindowDrawList();
  ImGui::PushID("fact");
  dl->AddText(font_mono_, 10.5f, ImVec2(p.x + 10, p.y + 7), u32(kMuted), "FACT OF THE DAY");
  ImGui::SetCursorScreenPos(ImVec2(p.x + w - 26, p.y + 3));
  if (ImGui::InvisibleButton("##x", ImVec2(22, 20))) {
    fact_hidden_ = true;
    settings_->data()["fact_off"] = long((std::time(nullptr) + 2 * 3600) / 86400);
    settings_->save();
  }
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("Hide until tomorrow");
  icons::draw(dl, icons::Id::Close, ImVec2(p.x + w - 15, p.y + 13), 10, ImGui::IsItemHovered() ? u32(kInk) : u32(kMuted), 1.3f);
  ImGui::SetCursorScreenPos(ImVec2(p.x + 10, p.y + 26));
  ImGui::PushTextWrapPos(p.x + w - 10 - ImGui::GetWindowPos().x);
  ImGui::TextUnformatted(facts[size_t(fact_i_) % facts.size()].get<std::string>().c_str());
  ImGui::PopTextWrapPos();
  ImGui::SetCursorScreenPos(ImVec2(p.x + 10, ImGui::GetCursorScreenPos().y + 4));
  ImGui::PushFont(font_mono_);
  if (chip("Another", false, ImVec2(70, 22))) fact_i_ = (fact_i_ + 1) % int(facts.size());
  ImGui::SameLine(0, 4);
  if (chip("SA as 100 people", false, ImVec2(128, 22))) p100_open_ = !p100_open_;
  ImGui::SameLine(0, 4);
  if (chip("Records", false, ImVec2(64, 22))) {
    records_open_ = !records_open_;
    if (records_open_ && !lstate_.shows("x:rec") && avail_.count("x:rec")) {
      lstate_.add("x:rec");
      apply_layers();
    }
  }
  ImGui::PopFont();
  const float bottom = ImGui::GetCursorScreenPos().y + 4;
  dl->AddRect(p, ImVec2(p.x + w, bottom), u32(kLine), 7);
  ImGui::SetCursorScreenPos(ImVec2(p.x, bottom + 8));
  ImGui::Dummy(ImVec2(w, 0));
  ImGui::PopID();
}

// ------------------------------------------------------------------ quick map toggles (bottom right)

void App::ui_quick(float bx, float by) {
  struct T {
    const char* label;
    bool on;
    std::function<void()> flip;
    bool ready;
  };
  const auto layer = [this](std::vector<std::string> ids) {
    const bool all = std::all_of(ids.begin(), ids.end(), [&](const std::string& i) { return lstate_.shows(i); });
    return std::pair{all, [this, ids, all] {
                       for (const auto& i : ids) {
                         if (all) lstate_.remove(i);
                         else if (!lstate_.shows(i)) {
                           if (lstate_.hidden.count(i)) lstate_.toggle_hidden(i);
                           else lstate_.add(i);
                         }
                       }
                       apply_layers();
                     }};
  };
  const auto [wards_on, wards_flip] = layer({"wards"});
  const auto [plots_on, plots_flip] = layer({"parcels"});
  const auto [water_on, water_flip] = layer({"rivers", "bodies"});
  std::vector<T> ts = {
      {"Terrain", lstate_.terrain, [this] { lstate_.terrain = !lstate_.terrain; apply_layers(); save_settings(); }, avail_.count("relief") != 0},
      {"Ward borders", wards_on, wards_flip, avail_.count("wards") != 0},
      {"Province borders", lstate_.provinces, [this] { lstate_.provinces = !lstate_.provinces; apply_layers(); save_settings(); }, true},
      {"Plots", plots_on, plots_flip, avail_.count("parcels") != 0},
      {"Rivers and dams", water_on, water_flip, avail_.count("rivers") != 0},
      {"Streets", lstate_.roads, [this] { lstate_.roads = !lstate_.roads; apply_layers(); save_settings(); }, avail_.count("streets") != 0},
      {"Buildings", lstate_.buildings, [this] { lstate_.buildings = !lstate_.buildings; apply_layers(); save_settings(); }, avail_.count("buildings") != 0},
      {"Landmarks", lstate_.landmarks, [this] { lstate_.landmarks = !lstate_.landmarks; apply_layers(); save_settings(); }, avail_.count("pois") != 0},
      {"Street names", lstate_.street_names, [this] { lstate_.street_names = !lstate_.street_names; apply_layers(); save_settings(); }, true},
  };
  // a row of chips to the left of the map buttons, as on the website; when it wraps the rows are balanced
  // (the narrowest strip with the same number of rows, so no lone last chip: website patch_mtfit99)
  std::vector<float> cws;
  for (const auto& t : ts) cws.push_back(ImGui::CalcTextSize(t.label).x + 16);
  const auto rows_for = [&](float width) {
    int r = 1;
    float x = 36;
    for (const float cw : cws) {
      if (x + cw > width - 8 && x > 36) {
        ++r;
        x = 36;
      }
      x += cw + 5;
    }
    return r;
  };
  float tw = 44;
  for (const float cw : cws) tw += cw + 5;
  const float maxw = std::max(240.0f, bx - free_left() - 24);
  const int rows = rows_for(std::min(tw, maxw));
  float w = std::min(tw, maxw);
  if (rows > 1) {
    float lo = 120, hi = w;
    for (int it = 0; it < 24; ++it) {
      const float mid = (lo + hi) / 2;
      if (rows_for(mid) <= rows) hi = mid;
      else lo = mid;
    }
    w = std::ceil(hi) + 1;
  }
  const float h = 10.0f + 30.0f * float(rows);
  ImGui::SetNextWindowPos(ImVec2(bx - w - 8, by + 18 - h));
  ImGui::SetNextWindowSize(ImVec2(w, h));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 7));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6);
  ImGui::PushStyleColor(ImGuiCol_WindowBg, col(kPanel, 0.97f));
  ImGui::PushStyleColor(ImGuiCol_Border, col(kLine));
  ImGui::Begin("##quick", nullptr, (kFrame & ~ImGuiWindowFlags_NoDecoration) | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize);
  ImGui::PushFont(font_mono_);
  ImGui::AlignTextToFramePadding();
  ImGui::TextColored(col(kMuted), "MAP");
  ImGui::PopFont();
  float x = 36;
  ImGui::SameLine(36);
  for (auto& t : ts) {
    const float cw = ImGui::CalcTextSize(t.label).x + 16;
    if (x + cw > w - 8 && x > 36) {
      ImGui::NewLine();
      ImGui::SetCursorPosX(36);
      x = 36;
    }
    ImGui::PushID(t.label);
    if (chip(t.label, t.on && t.ready, ImVec2(cw, 24), true)) {
      if (t.ready) t.flip();
      else toast(std::string(t.label) + " needs its data pack");
    }
    ImGui::PopID();
    ImGui::SameLine(0, 5);
    x += cw + 5;
  }
  block_window();
  ImGui::End();
  ImGui::PopStyleColor(2);
  ImGui::PopStyleVar(2);
}

// ------------------------------------------------------------------ a layer's own controls and legend (in the On the map list)

void App::ui_layer_extras(const layers::Def& d, float rw) {
  const std::string id = d.id;
  const std::string cur = lstate_.opt(id);
  auto* dl = ImGui::GetWindowDrawList();
  // a layer's option chips; the year slider has three groups, each under its heading as on the website
  std::vector<std::string> oids = {id};
  if (id == "x:tl") oids = {"x:tl", "x:tl:air", "x:tl:water"};
  for (const auto& oid : oids) {
    const auto* o = layers::option_for(oid);
    if (!o) continue;
    const std::string ocur = lstate_.opt(oid);
    ImGui::Indent(8);
    if (oids.size() > 1) {
      ImGui::PushFont(font_mono_);
      ImGui::TextColored(col(kMuted), "%s", o->title);
      ImGui::PopFont();
    }
    ImGui::PushFont(font_mono_);
    float lx = 0;
    for (const auto& [v, label] : o->values) {
      const bool on = o->kind == layers::LayerOption::Set ? ocur.find(v) != std::string::npos : ocur == v;
      const float cw = font_mono_->CalcTextSizeA(font_mono_->FontSize, FLT_MAX, 0, label).x + 14;
      if (lx > 0 && lx + cw < rw - 16) ImGui::SameLine(0, 4);
      else lx = 0;
      lx += cw + 4;
      ImGui::PushID(v);
      if (chip(label, on, ImVec2(cw, 22))) {
        std::string nv = v;
        if (o->kind == layers::LayerOption::Set) {
          nv = ocur;
          if (on) nv.erase(nv.find(v), std::string(v).size());
          else nv += v;
        }
        lstate_.opts[oid] = nv;
        apply_layers();
      }
      ImGui::PopID();
    }
    ImGui::PopFont();
    ImGui::Unindent(8);
  }
  const auto lg = map_key_on_ ? std::vector<LegendItem>{} : web_legend(id, cur);
  if (!lg.empty()) {
    ImGui::Indent(8);
    float lx = 0;
    for (const auto& it : lg) {
      const float iw = font_small_->CalcTextSizeA(11.5f, FLT_MAX, 0, it.label).x + 22;
      if (lx > 0 && lx + iw < rw - 16) ImGui::SameLine(0, 6);
      else lx = 0;
      lx += iw + 6;
      const ImVec2 q = ImGui::GetCursorScreenPos();
      dl->AddRectFilled(ImVec2(q.x, q.y + 4), ImVec2(q.x + 10, q.y + 14), it.c, 2);
      dl->AddText(font_small_, 11.5f, ImVec2(q.x + 14, q.y + 2), u32(kMuted), it.label);
      ImGui::Dummy(ImVec2(iw, 17));
    }
    if (const char* n = web_legend_note(id); *n) {
      ImGui::PushFont(font_small_);
      ImGui::PushTextWrapPos(rw - 8);
      ImGui::TextColored(col(kFaint), "%s", n);
      ImGui::PopTextWrapPos();
      ImGui::PopFont();
    }
    ImGui::Unindent(8);
  }
}

// ------------------------------------------------------------------ the map key (website #xleg, part 37)

// Bottom left of the map: the colours of every layer that has a key. It folds to one line per layer
// once three or more are on; the header folds and unfolds it and the choice is kept.
void App::ui_map_key() {
  struct Block {
    std::string title;
    std::vector<std::pair<ImU32, std::string>> items;
    std::string note;
  };
  std::vector<Block> bl;
  for (const auto& id : lstate_.on) {
    if (lstate_.hidden.count(id)) continue;
    const auto lg = web_legend(id, lstate_.opt(id));
    if (lg.empty()) continue;
    const auto* d = layers::find(id);
    const char* wt = web_legend_title(id);
    Block b{*wt ? std::string(wt) : d ? std::string(d->name) : id, {}, web_legend_note(id)};
    for (const auto& it : lg) b.items.emplace_back(it.c, it.label);
    bl.push_back(b);
  }
  map_key_on_ = !bl.empty();
  if (bl.empty()) return;
  const json pref = settings_->data().value("u37leg", json());
  const bool folded = pref.is_boolean() ? pref.get<bool>() : bl.size() >= 3;
  const float w = 322, x = free_left() + 12 + (col_key_.empty() || col_map_.empty() ? 0.0f : 262.0f);
  // height: measure the rows first
  float h = 30;
  for (const auto& b : bl) {
    h += 20;
    if (folded) continue;
    float lx = 0;
    h += 18;
    for (const auto& [c, l] : b.items) {
      const float iw = font_small_->CalcTextSizeA(11.5f, FLT_MAX, 0, l.c_str()).x + 22;
      if (lx > 0 && lx + iw > w - 20) {
        h += 18;
        lx = 0;
      }
      lx += iw + 6;
    }
    if (!b.note.empty()) h += font_small_->CalcTextSizeA(11.5f, w - 20, w - 20, b.note.c_str()).y + 4;
  }
  h = std::min(h + 6, free_bottom() - free_top() - 80);
  const float y = free_bottom() - h - 12;
  ImGui::SetNextWindowPos(ImVec2(x, y));
  ImGui::SetNextWindowSize(ImVec2(w, h));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10, 8));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6);
  ImGui::PushStyleColor(ImGuiCol_WindowBg, col(kPanel, 0.95f));
  ImGui::PushStyleColor(ImGuiCol_Border, col(kLine));
  ImGui::Begin("##mapkey", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                        ImGuiWindowFlags_NoFocusOnAppearing);
  auto* dl = ImGui::GetWindowDrawList();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const float cw = ImGui::GetContentRegionAvail().x;
  ImGui::InvisibleButton("##keyfold", ImVec2(cw, 18));
  const bool hov = ImGui::IsItemHovered();
  if (ImGui::IsItemClicked()) {
    settings_->data()["u37leg"] = !folded;
    if (opt_.screenshot.empty()) settings_->save();
  }
  const std::string head = "KEY \xc2\xb7 " + std::to_string(bl.size()) + (bl.size() == 1 ? " LAYER" : " LAYERS");
  dl->AddText(font_mono_, 10.5f, ImVec2(p.x, p.y + 3), u32(kMuted), head.c_str());
  const char* fl = folded ? "SHOW COLOURS" : "FOLD";
  const float fw = font_mono_->CalcTextSizeA(10.5f, FLT_MAX, 0, fl).x;
  const ImU32 fc = hov ? u32(kInk) : u32(kMuted);
  dl->AddText(font_mono_, 10.5f, ImVec2(p.x + cw - fw, p.y + 3), fc, fl);
  const float tx = p.x + cw - fw - 9, ty = p.y + 10;
  if (folded) dl->AddTriangleFilled(ImVec2(tx - 2, ty - 4), ImVec2(tx - 2, ty + 4), ImVec2(tx + 3, ty), fc);
  else dl->AddTriangleFilled(ImVec2(tx - 4, ty - 2), ImVec2(tx + 4, ty - 2), ImVec2(tx, ty + 3), fc);
  for (const auto& b : bl) {
    ImGui::PushFont(font_mono_);
    ImGui::PushStyleColor(ImGuiCol_Text, col(kInk));
    ImGui::TextUnformatted(b.title.c_str());
    ImGui::PopStyleColor();
    ImGui::PopFont();
    if (folded) {
      if (ImGui::IsItemClicked()) {
        settings_->data()["u37leg"] = false;
        if (opt_.screenshot.empty()) settings_->save();
      }
      continue;
    }
    float lx = 0;
    for (const auto& [c, l] : b.items) {
      const float iw = font_small_->CalcTextSizeA(11.5f, FLT_MAX, 0, l.c_str()).x + 22;
      if (lx > 0 && lx + iw < cw) ImGui::SameLine(0, 6);
      else lx = 0;
      lx += iw + 6;
      const ImVec2 q = ImGui::GetCursorScreenPos();
      dl->AddRectFilled(ImVec2(q.x, q.y + 4), ImVec2(q.x + 10, q.y + 13), c, 2);
      dl->AddText(font_small_, 11.5f, ImVec2(q.x + 14, q.y + 1), u32(kMuted), l.c_str());
      ImGui::Dummy(ImVec2(iw, 16));
    }
    if (!b.note.empty()) {
      ImGui::PushFont(font_small_);
      ImGui::PushTextWrapPos(0);
      ImGui::TextColored(col(kFaint), "%s", b.note.c_str());
      ImGui::PopTextWrapPos();
      ImGui::PopFont();
    }
  }
  block_window();
  ImGui::End();
  ImGui::PopStyleColor(2);
  ImGui::PopStyleVar(3);
}

// ------------------------------------------------------------------ the year slider (x:tl)

void App::ui_year_bar() {
  if (!lstate_.shows("x:tl")) {
    year_play_ = false;
    return;
  }
  const double now = glfwGetTime();
  if (year_play_ && now >= year_next_) {
    // the website steps a year every 0.7 s and stops at 2030
    lstate_.year = lstate_.year >= 2030 ? 1950 : lstate_.year + 1;
    if (lstate_.year >= 2030) year_play_ = false;
    year_next_ = now + 0.7;
    apply_layers();
  }
  const float l = free_left(), r = free_right();
  const float w = std::min(520.0f, r - l - 120), x = l + (r - l - w) / 2, y = free_top() + 52;
  ImGui::SetNextWindowPos(ImVec2(x, y));
  ImGui::SetNextWindowSize(ImVec2(w, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10, 7));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8);
  ImGui::PushStyleColor(ImGuiCol_WindowBg, col(kPanel, 0.96f));
  ImGui::PushStyleColor(ImGuiCol_Border, col(kLine));
  ImGui::Begin("##years", nullptr, (kFrame & ~ImGuiWindowFlags_NoDecoration) | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                        ImGuiWindowFlags_AlwaysAutoResize);
  ImGui::PushFont(font_mono_);
  if (chip(year_play_ ? "||" : ">", year_play_, ImVec2(28, 26))) {
    if (!year_play_ && lstate_.year >= 2030) lstate_.year = 1950;
    year_play_ = !year_play_;
    year_next_ = now + 0.7;
    apply_layers();
  }
  if (ImGui::IsItemHovered()) ImGui::SetTooltip(year_play_ ? "Pause" : "Play through the years");
  ImGui::PopFont();
  ImGui::SameLine(0, 8);
  ImGui::PushFont(font_head_);
  ImGui::AlignTextToFramePadding();
  ImGui::TextColored(col(kAccent), "%d", lstate_.year);
  ImGui::PopFont();
  ImGui::SameLine(0, 8);
  ImGui::SetNextItemWidth(w - 150);
  int y_now = lstate_.year;
  ImGui::PushStyleColor(ImGuiCol_SliderGrab, col(kAccent));
  ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, col(kAccent));
  ImGui::PushStyleColor(ImGuiCol_FrameBg, col(kGround));
  if (ImGui::SliderInt("##year", &y_now, 1950, 2030, "")) {
    lstate_.year = y_now;
    apply_layers();
  }
  ImGui::PopStyleColor(3);
  ImGui::SameLine(0, 6);
  ImGui::PushFont(font_mono_);
  if (chip("x", false, ImVec2(24, 26))) {
    lstate_.remove("x:tl");
    apply_layers();
  }
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("Close the year slider (takes Through the years off the map)");
  ImGui::PopFont();
  // the summary line: era, people and built-up area, power stations running
  std::string era = lstate_.year < 1910 ? "Before Union" : lstate_.year < 1976 ? "Four provinces" : lstate_.year < 1994 ? "Four provinces and the TBVC states" : "Nine provinces";
  std::string txt;
  const int Y = lstate_.year;
  if (extras_.contains("timeline")) {
    const auto& tl = extras_["timeline"];
    const auto natl = csv_rows(tl.value("natl", ""));
    if (!natl.empty() && Y >= natl.front()[0]) {
      auto a = natl.front(), b = natl.back();
      for (size_t i = 0; i + 1 < natl.size(); ++i)
        if (natl[i][0] <= Y && natl[i + 1][0] >= Y) {
          a = natl[i];
          b = natl[i + 1];
          break;
        }
      const double t = b[0] == a[0] ? 0 : (Y - a[0]) / (b[0] - a[0]);
      const double pop = a[1] + (b[1] - a[1]) * t, bu = a[2] + (b[2] - a[2]) * t;
      char s[96];
      std::snprintf(s, sizeof s, "%.1f M people \xc2\xb7 %s km\xc2\xb2 built up", pop / 1e6, fmt_int(bu).c_str());
      txt = s;
    }
    std::vector<std::string> head;
    const auto mw = csv_rows(tl.value("mwyr", ""), &head);
    const std::vector<double>* row = nullptr;
    for (const auto& mr : mw)
      if (int(mr[0]) == Y) row = &mr;
    if (!row && !mw.empty()) row = &mw.back();
    if (row) {
      double tot = 0, coal = 0;
      for (size_t i = 1; i < row->size() && i < head.size(); ++i) {
        tot += (*row)[i];
        if (head[i] == "coal") coal = (*row)[i];
      }
      if (tot > 0) {
        char s[96];
        std::snprintf(s, sizeof s, "%.1f GW of power stations (%d%% coal)", tot / 1000, int(std::lround(100 * coal / tot)));
        txt += (txt.empty() ? "" : " \xc2\xb7 ") + std::string(s);
      }
    }
  }
  const std::string parts = lstate_.opt("x:tl");
  std::string note;
  if (parts.find('r') != std::string::npos && Y < 2017) note = " \xc2\xb7 solar and wind detections start 2017";
  ImGui::PushFont(font_small_);
  ImGui::PushTextWrapPos(w - 10);
  ImGui::TextColored(col(kMuted), "%s%s%s%s", era.c_str(), txt.empty() ? "" : " \xc2\xb7 ", txt.c_str(), note.c_str());
  ImGui::PopTextWrapPos();
  ImGui::PopFont();
  block_window();
  ImGui::End();
  ImGui::PopStyleColor(2);
  ImGui::PopStyleVar(2);
}

// ------------------------------------------------------------------ floating windows

// One floating window: a title bar to drag (Dock and close buttons on it), a corner to resize, and
// snapping to the screen, the bar, the panel and the other windows when let go.
bool App::float_frame(const char* id, const char* title, WinRect& r, bool* dock, bool* close) {
  const float W = float(cam_.w), H = float(cam_.h) - kStatusH;
  // clamp into view, but remember the user's spot and go back to it once the screen has room again
  if (r.kw > 0 && r.x == r.lx && r.y == r.ly && r.w == r.lw && r.h == r.lh) r.x = r.kx, r.y = r.ky, r.w = r.kw, r.h = r.kh;
  const WinRect want = r;
  r.w = std::clamp(r.w, 220.0f, std::max(220.0f, W - 40));
  r.h = std::clamp(r.h, 120.0f, std::max(120.0f, H - 20));
  r.x = std::clamp(r.x, 0.0f, std::max(0.0f, W - r.w));
  r.y = std::clamp(r.y, 0.0f, std::max(0.0f, H - r.h));
  if (r.x != want.x || r.y != want.y || r.w != want.w || r.h != want.h) r.kx = want.x, r.ky = want.y, r.kw = want.w, r.kh = want.h;
  else r.kw = 0;
  const WinRect shown = r;
  ImGui::SetNextWindowPos(ImVec2(r.x, r.y));
  ImGui::SetNextWindowSize(ImVec2(r.w, r.h));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 7);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1);
  ImGui::PushStyleColor(ImGuiCol_WindowBg, col(kPanel, 0.98f));
  const bool ring = focus_win_ == id && glfwGetTime() < focus_until_;
  ImGui::PushStyleColor(ImGuiCol_Border, ring ? col(kAccent) : col(kLine));
  ImGui::Begin(id, nullptr, (kFrame & ~ImGuiWindowFlags_NoDecoration) | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                ImGuiWindowFlags_NoScrollbar);
  ImGui::PopStyleColor(2);
  ImGui::PopStyleVar(3);
  auto* dl = ImGui::GetWindowDrawList();
  const ImVec2 p = ImGui::GetWindowPos();
  dl->AddRectFilled(p, ImVec2(p.x + r.w, p.y + kTitleH), u32(kHover), 7, ImDrawFlags_RoundCornersTop);
  dl->AddText(font_mono_, 11, ImVec2(p.x + 10, p.y + 7), u32(kMuted), title);
  float bx = p.x + r.w - 6;
  bool dclick = false, cclick = false;
  if (close) {
    bx -= 22;
    ImGui::SetCursorScreenPos(ImVec2(bx, p.y + 2));
    cclick = ImGui::InvisibleButton("##fclose", ImVec2(22, 22));
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Close");
    icons::draw(dl, icons::Id::Close, ImVec2(bx + 11, p.y + 13), 11, ImGui::IsItemHovered() ? u32(kInk) : u32(kMuted), 1.3f);
  }
  if (dock) {
    const char* t = "Dock";
    const float tw = font_mono_->CalcTextSizeA(10.5f, FLT_MAX, 0, t).x + 12;
    bx -= tw + 4;
    ImGui::SetCursorScreenPos(ImVec2(bx, p.y + 3));
    dclick = ImGui::InvisibleButton("##fdock", ImVec2(tw, 20));
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Put it back in the panel");
    dl->AddRect(ImVec2(bx, p.y + 3), ImVec2(bx + tw, p.y + 23), ImGui::IsItemHovered() ? u32(kAccent) : u32(kLine), 3);
    dl->AddText(font_mono_, 10.5f, ImVec2(bx + 6, p.y + 7), ImGui::IsItemHovered() ? u32(kAccent) : u32(kMuted), t);
  }
  // drag by the title bar
  ImGui::SetCursorScreenPos(p);
  ImGui::InvisibleButton("##ftitle", ImVec2(std::max(10.0f, bx - p.x - 4), kTitleH));
  const auto snap = [&] {
    // edges of the screen, the free map area and every other window
    std::vector<float> xs = {0, W, free_left(), free_right()}, ys = {0, H, free_top(), free_bottom()};
    const auto add = [&](const WinRect& o) {
      if (!o.on || &o == &r) return;
      xs.insert(xs.end(), {o.x, o.x + o.w});
      ys.insert(ys.end(), {o.y, o.y + o.h});
    };
    add(layout_.search);
    add(layout_.layers);
    add(layout_.find);
    if (layout_.side == "float") add(layout_.side_f);
    for (const auto& pw : pops_) add(pw.r);
    const auto best = [](float v, const std::vector<float>& cands) {
      for (float c : cands)
        if (std::fabs(v - c) < kSnap) return c;
      return v;
    };
    float nx = best(r.x, xs);
    if (nx == r.x) nx = best(r.x + r.w, xs) - r.w;
    float ny = best(r.y, ys);
    if (ny == r.y) ny = best(r.y + r.h, ys) - r.h;
    r.x = nx;
    r.y = ny;
  };
  if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1)) {
    const ImVec2 d = ImGui::GetIO().MouseDelta;
    r.x += d.x;
    r.y += d.y;
  }
  if (ImGui::IsItemDeactivated()) snap();
  // resize from the bottom-right corner
  ImGui::SetCursorScreenPos(ImVec2(p.x + r.w - 16, p.y + r.h - 16));
  ImGui::InvisibleButton("##fsize", ImVec2(16, 16));
  if (ImGui::IsItemHovered() || ImGui::IsItemActive()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNWSE);
  if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1)) {
    const ImVec2 d = ImGui::GetIO().MouseDelta;
    r.w += d.x;
    r.h += d.y;
  }
  for (int i = 0; i < 3; ++i)
    dl->AddLine(ImVec2(p.x + r.w - 4 - 4.0f * float(i), p.y + r.h - 3), ImVec2(p.x + r.w - 3, p.y + r.h - 4 - 4.0f * float(i)), u32(kFaint));
  block_window();
  ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + kTitleH));
  if (r.x != shown.x || r.y != shown.y || r.w != shown.w || r.h != shown.h) r.kw = 0;  // moved or resized: this is the new spot
  r.lx = r.x, r.ly = r.y, r.lw = r.w, r.lh = r.h;
  if (dock) *dock = dclick;
  if (close) *close = cclick;
  return true;
}

// Floating windows keep clear of the bar and the sidebar (website part 50): when the bar docks to
// another edge or the sidebar comes back, a window that would sit on top of them moves to the
// nearest free spot.
void App::windows_step_aside() {
  // website parts 50 and 52: the bar or sidebar changing, a window floated, or a card or panel opening in the sidebar
  const std::string sig = layout_.rail + "|" + layout_.side + "|" + (side_open_ ? "1" : "0") + "|" + std::to_string(int(side_w())) + "|" +
                          (layout_.search.on ? "s" : "") + (layout_.layers.on ? "l" : "") + (layout_.find.on ? "f" : "") + "|" +
                          std::to_string(pops_.size()) + "|" + std::to_string(cards_.size()) + "|" + std::to_string(int(panel_));
  if (sig == aside_sig_) return;
  const bool first = aside_sig_.empty();
  aside_sig_ = sig;
  if (first) return;
  const float L = free_left(), R = free_right(), T = free_top(), B = free_bottom();
  const auto fix = [&](WinRect& r) {
    if (!r.on) return;
    if (r.x < L) r.x = L + 8;
    if (r.x + r.w > R) r.x = std::max(L + 8, R - r.w - 8);
    if (r.y < T) r.y = T + 8;
    if (r.y + r.h > B) r.y = std::max(T + 8, B - r.h - 8);
  };
  fix(layout_.search);
  fix(layout_.layers);
  fix(layout_.find);
  for (auto& p : pops_) fix(p.r);
}

void App::ui_windows() {
  windows_step_aside();
  // the Find panel floats on its own when FLOAT put it there
  if (layout_.find.on && panel_ == Panel::Find) {
    find_float_open_ = true;
    panel_ = Panel::None;
  }
  const float W = float(cam_.w);
  // Search and topics
  if (layout_.search.on) {
    bool dock = false;
    float_frame("##fsearch", "SEARCH \xc2\xb7 TOPICS", layout_.search, &dock, nullptr);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ui_search(p.x, p.y - 4, layout_.search.w, false);
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + 52));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14, 8));
    ImGui::BeginChild("##fsbody", ImVec2(layout_.search.w - 2, layout_.search.h - kTitleH - 56), ImGuiChildFlags_AlwaysUseWindowPadding);
    if (!ui_results()) {
      ui_topic_chips();
      ui_fact();
      ui_start_here();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::End();
    if (dock) layout_.search.on = false;
  }
  // On the map
  if (layout_.layers.on) {
    bool dock = false;
    float_frame("##flayers", "ON THE MAP", layout_.layers, &dock, nullptr);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ui_dock(p.x, p.y, layout_.layers.w, layout_.layers.h - kTitleH);
    ImGui::End();
    if (dock) layout_.layers.on = false;
  }
  // Find / Rank / Compare
  if (layout_.find.on && find_float_open_) {
    bool dock = false, close = false;
    float_frame("##ffind", "FIND \xc2\xb7 RANK \xc2\xb7 COMPARE", layout_.find, &dock, &close);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14, 10));
    ImGui::BeginChild("##ffbody", ImVec2(layout_.find.w - 2, layout_.find.h - kTitleH - 4), ImGuiChildFlags_AlwaysUseWindowPadding);
    in_kept_ = true;  // the window has its own close
    ui_panel_find();
    in_kept_ = false;
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::End();
    if (close) find_float_open_ = false;
    if (dock) {
      layout_.find.on = false;
      find_float_open_ = false;
      panel_ = Panel::Find;
      side_open_ = true;
    }
  }
  // cards popped out (POP)
  int close_i = -1, back_i = -1;
  for (size_t i = 0; i < pops_.size(); ++i) {
    auto& pw = pops_[i];
    const std::string id = "##pop" + std::to_string(pw.id);
    const std::string title = (pw.k.kind.empty() ? std::string("CARD") : pw.k.kind) + " \xc2\xb7 " + pw.k.title;
    bool dock = false, close = false;
    float_frame(id.c_str(), title.c_str(), pw.r, &dock, &close);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14, 10));
    ImGui::BeginChild("##pbody", ImVec2(pw.r.w - 2, pw.r.h - kTitleH - 4), ImGuiChildFlags_AlwaysUseWindowPadding);
    in_kept_ = true;
    switch (pw.k.card.kind) {
      case Card::Area: ui_area(pw.k.card.id); break;
      case Card::Facility: ui_facility(pw.k.card); break;
      case Card::Spot: ui_spot(pw.k.card); break;
      case Card::Near: ui_near(pw.k.card); break;
      case Card::Home: break;
    }
    in_kept_ = false;
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::End();
    if (close) close_i = int(i);
    if (dock) back_i = int(i);
  }
  if (back_i >= 0) {
    const Card c = pops_[size_t(back_i)].k.card;
    pops_.erase(pops_.begin() + back_i);
    if (c.kind == Card::Area) open_area(c.id, false);
    else {
      cards_.push_back(c);
      panel_ = Panel::None;
    }
    side_open_ = true;
  } else if (close_i >= 0) {
    pops_.erase(pops_.begin() + close_i);
  }
  // SA as 100 people
  if (p100_open_ && extras_.contains("p100")) {
    static WinRect r{true, 0, 0, 0, 0};
    if (r.w == 0) r = WinRect{true, free_left() + 24, free_top() + 70, 380, 520};
    bool close = false;
    float_frame("##p100", "SOUTH AFRICA AS 100 PEOPLE", r, nullptr, &close);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14, 10));
    ImGui::BeginChild("##p100b", ImVec2(r.w - 2, r.h - kTitleH - 4), ImGuiChildFlags_AlwaysUseWindowPadding);
    const auto& p = extras_["p100"];
    ImGui::PushFont(font_title_);
    ImGui::TextUnformatted("If South Africa were 100 people");
    ImGui::PopFont();
    ImGui::TextColored(col(kMuted), "%s people in 2022", fmt_int(p.value("total_people_2022", 0.0)).c_str());
    ImGui::Spacing();
    for (const auto& it : p.value("items", json::array())) {
      const int n = it.value("n", 0);
      ImGui::PushFont(font_mono_);
      ImGui::TextColored(col(kAccent), "%d", n);
      ImGui::PopFont();
      ImGui::SameLine();
      ImGui::PushTextWrapPos(0);
      ImGui::TextUnformatted(it.value("label", "").c_str());
      ImGui::PopTextWrapPos();
      // 100 dots, two rows of 50
      const float aw = ImGui::GetContentRegionAvail().x, d = aw / 50;
      const ImVec2 q = ImGui::GetCursorScreenPos();
      auto* dl = ImGui::GetWindowDrawList();
      for (int k = 0; k < 100; ++k)
        dl->AddCircleFilled(ImVec2(q.x + d * (float(k % 50) + 0.5f), q.y + d * (float(k / 50) + 0.5f) * 1.6f), d * 0.36f,
                            k < n ? u32(kAccent) : u32(kLine));
      ImGui::Dummy(ImVec2(aw, d * 3.4f));
    }
    ImGui::PushFont(font_small_);
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(col(kFaint), "%s", p.value("method", "").c_str());
    ImGui::TextColored(col(kFaint), "Stats SA 2022 ward estimates and Census 2011, with the map's grid, hospital, mast and election layers.");
    ImGui::PopTextWrapPos();
    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::End();
    if (close) p100_open_ = false;
  }
  // the records list (the record card's "All records")
  if (records_open_ && extras_.contains("records")) {
    static WinRect rr{true, 0, 0, 0, 0};
    if (rr.w == 0) rr = WinRect{true, W - 420 - 70, free_top() + 70, 400, 460};
    WinRect& r = rr;
    bool close = false;
    float_frame("##records", "SOUTH AFRICAN RECORDS", r, nullptr, &close);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12, 8));
    ImGui::BeginChild("##recb", ImVec2(r.w - 2, r.h - kTitleH - 4), ImGuiChildFlags_AlwaysUseWindowPadding);
    int i = 0;
    for (const auto& rc : extras_["records"]) {
      ImGui::PushID(i++);
      const ImVec2 q = ImGui::GetCursorScreenPos();
      if (ImGui::Selectable("##rec", false, 0, ImVec2(0, 36))) fly_to(rc.value("lon", 25.0), rc.value("lat", -29.0), std::max(cam_.zoom, 8.0));
      auto* dl = ImGui::GetWindowDrawList();
      dl->AddCircleFilled(ImVec2(q.x + 7, q.y + 11), 5, rgb(245, 190, 40));
      dl->AddText(font_ui_, 13, ImVec2(q.x + 18, q.y + 2), u32(kInk), rc.value("title", "").c_str());
      const std::string sub = rc.value("value", "") + " \xc2\xb7 " + rc.value("detail", "");
      dl->AddText(font_small_, 11.5f, ImVec2(q.x + 18, q.y + 19), u32(kMuted), sub.c_str());
      ImGui::PopID();
    }
    ImGui::PushFont(font_small_);
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(col(kFaint), "Worked out from the map's own data, so only as good as that data. Click one to fly there.");
    ImGui::PopTextWrapPos();
    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::End();
    if (close) records_open_ = false;
  }
  if (dock_menu_) ui_dock_menu();
}

// ------------------------------------------------------------------ DOCK menu, POP, TILE, PAGE, FLOAT

void App::ui_dock_menu() {
  const float x = layout_.rail == "right" ? float(cam_.w) - kRailW - 290 : layout_.rail == "left" ? kRailW + 6 : 80;
  const float y = layout_.rail == "bottom" ? free_bottom() - 430 : layout_.rail == "top" ? kRailBarH + 6 : free_bottom() - 440;
  ImGui::SetNextWindowPos(ImVec2(x, std::max(8.0f, y)));
  ImGui::SetNextWindowSize(ImVec2(284, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12, 10));
  ImGui::PushStyleColor(ImGuiCol_WindowBg, col(kPanel, 0.98f));
  ImGui::PushStyleColor(ImGuiCol_Border, col(kLine));
  ImGui::Begin("##dockmenu", nullptr, (kFrame & ~ImGuiWindowFlags_NoDecoration) | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                          ImGuiWindowFlags_AlwaysAutoResize);
  ImGui::PushFont(font_mono_);
  const auto row = [&](const char* head, const std::vector<std::pair<const char*, std::string>>& items, const std::string& cur,
                       const std::function<void(const std::string&)>& set) {
    ImGui::TextColored(col(kMuted), "%s", head);
    for (size_t i = 0; i < items.size(); ++i) {
      if (i) ImGui::SameLine(0, 4);
      ImGui::PushID(items[i].first);
      if (chip(items[i].first, cur == items[i].second, ImVec2(0, 24))) set(items[i].second);
      ImGui::PopID();
    }
    ImGui::Spacing();
  };
  ImGui::PushID("rail");
  row("BAR", {{"Left", "left"}, {"Right", "right"}, {"Top", "top"}, {"Bottom", "bottom"}, {"Float", "float"}}, layout_.rail,
      [this](const std::string& v) { layout_command("DOCK", "rail " + v); });
  ImGui::PopID();
  ImGui::PushID("panel");
  row("PANEL", {{"Left", "left"}, {"Right", "right"}, {"Float", "float"}}, layout_.side,
      [this](const std::string& v) { layout_command("DOCK", "panel " + v); });
  ImGui::PopID();
  ImGui::TextColored(col(kMuted), "WINDOWS");
  if (chip("Search", layout_.search.on, ImVec2(0, 24))) layout_command("FLOAT", layout_.search.on ? "search off" : "search");
  ImGui::SameLine(0, 4);
  if (chip("On the map", layout_.layers.on, ImVec2(0, 24))) layout_command("FLOAT", layout_.layers.on ? "layers off" : "layers");
  ImGui::SameLine(0, 4);
  if (chip("Find", layout_.find.on, ImVec2(0, 24))) layout_command("FLOAT", layout_.find.on ? "find off" : "find");
  if (chip("Float all", false, ImVec2(0, 24))) layout_command("FLOAT", "all");
  ImGui::SameLine(0, 4);
  if (chip("Dock all", false, ImVec2(0, 24))) layout_command("FLOAT", "off");
  ImGui::SameLine(0, 4);
  if (chip("Pop card", false, ImVec2(0, 24))) layout_command("POP", "");
  ImGui::SameLine(0, 4);
  if (chip("Tile", false, ImVec2(0, 24))) layout_command("TILE", "");
  ImGui::Spacing();
  ImGui::TextColored(col(kMuted), "PAGES");
  const auto& pages = settings_->data().value("pages", json::object());
  if (pages.empty()) ImGui::TextColored(col(kFaint), "None yet: PAGE SAVE name");
  for (const auto& [name, v] : pages.items()) {
    ImGui::PushID(name.c_str());
    if (chip(name.c_str(), false, ImVec2(0, 24))) layout_command("PAGE", name);
    ImGui::SameLine(0, 2);
    if (chip("x", false, ImVec2(22, 24))) {
      layout_command("PAGE", "del " + name);
      ImGui::PopID();
      break;
    }
    ImGui::SameLine(0, 8);
    ImGui::PopID();
  }
  ImGui::NewLine();
  static char page_name[48] = {};
  ImGui::SetNextItemWidth(150);
  ImGui::InputTextWithHint("##pn", "page name", page_name, sizeof page_name);
  ImGui::SameLine(0, 4);
  if (chip("Save page", false, ImVec2(0, 24)) && page_name[0]) {
    layout_command("PAGE", std::string("save ") + page_name);
    page_name[0] = 0;
  }
  ImGui::Spacing();
  if (chip("Reset", false, ImVec2(0, 24))) layout_command("DOCK", "reset");
  ImGui::SameLine(0, 4);
  if (chip("Close", false, ImVec2(0, 24))) dock_menu_ = false;
  ImGui::PopFont();
  block_window();
  ImGui::End();
  ImGui::PopStyleColor(2);
  ImGui::PopStyleVar();
}

void App::pop_current() {
  const Card& c = cards_.back();
  if (c.kind == Card::Home || panel_ != Panel::None) {
    toast("Open a card first, then POP it");
    return;
  }
  PopWin pw;
  pw.k.card = c;
  pw.k.title = subject_name();
  if (pw.k.title.empty()) pw.k.title = muni_name_at(geo::mx(c.lon), geo::my(c.lat));
  if (pw.k.title.empty()) pw.k.title = "This spot";
  pw.k.kind = c.kind == Card::Area ? "AREA" : c.kind == Card::Facility ? "PLACE" : c.kind == Card::Near ? "NEARBY" : "SPOT";
  pw.id = ++pop_seq_;
  const float n = float(pops_.size());
  pw.r = WinRect{true, free_left() + 30 + 28 * n, free_top() + 60 + 28 * n, 360, std::min(560.0f, free_bottom() - free_top() - 120)};
  pops_.push_back(pw);
  close_top();
  toast("Popped out \xc2\xb7 drag it by its title, TILE lays them side by side");
}

int App::tile_windows() {
  std::vector<WinRect*> ws;
  if (layout_.search.on) ws.push_back(&layout_.search);
  if (layout_.layers.on) ws.push_back(&layout_.layers);
  for (auto& p : pops_) ws.push_back(&p.r);
  if (layout_.find.on && find_float_open_) ws.push_back(&layout_.find);
  if (ws.empty()) return 0;
  const float l = free_left() + 8, r = free_right() - 56, t = free_top() + 8, b = free_bottom() - 8;
  const int n = int(ws.size()), cols = std::min(n, std::max(1, int((r - l) / 330))), rows_n = (n + cols - 1) / cols;
  const float cw = (r - l - 8 * float(cols - 1)) / float(cols), ch = (b - t - 8 * float(rows_n - 1)) / float(rows_n);
  for (int i = 0; i < n; ++i) {
    ws[size_t(i)]->x = l + float(i % cols) * (cw + 8);
    ws[size_t(i)]->y = t + float(i / cols) * (ch + 8);
    ws[size_t(i)]->w = cw;
    ws[size_t(i)]->h = ch;
  }
  return n;
}

json App::layout_json() const {
  // saved at the user's own spot, not where a small screen pushed the window
  const auto wr = [](const WinRect& r) {
    return r.kw > 0 ? json{{"on", r.on}, {"x", r.kx}, {"y", r.ky}, {"w", r.kw}, {"h", r.kh}}
                    : json{{"on", r.on}, {"x", r.x}, {"y", r.y}, {"w", r.w}, {"h", r.h}};
  };
  json pops = json::array();
  for (const auto& p : pops_)
    pops.push_back({{"kind", int(p.k.card.kind)}, {"id", p.k.card.id}, {"lon", p.k.card.lon}, {"lat", p.k.card.lat},
                    {"props", p.k.card.props}, {"title", p.k.title}, {"kd", p.k.kind}, {"r", wr(p.r)}});
  return json{{"rail", layout_.rail}, {"side", layout_.side}, {"side_f", wr(layout_.side_f)}, {"search", wr(layout_.search)},
              {"layers", wr(layout_.layers)}, {"find", wr(layout_.find)}, {"rail_f", wr(layout_.rail_f)}, {"pops", pops}};
}

void App::layout_from(const json& j) {
  if (!j.is_object()) return;
  const auto wr = [](const json& o, WinRect& r) {
    if (!o.is_object()) return;
    r.on = o.value("on", false);
    r.x = o.value("x", 0.0f);
    r.y = o.value("y", 0.0f);
    r.w = o.value("w", 0.0f);
    r.h = o.value("h", 0.0f);
  };
  const std::string rail = j.value("rail", "left"), side = j.value("side", "left");
  layout_.rail = rail == "right" || rail == "top" || rail == "bottom" || rail == "float" ? rail : "left";
  wr(j.value("rail_f", json()), layout_.rail_f);
  layout_.side = side == "right" || side == "float" ? side : "left";
  wr(j.value("side_f", json()), layout_.side_f);
  wr(j.value("search", json()), layout_.search);
  wr(j.value("layers", json()), layout_.layers);
  wr(j.value("find", json()), layout_.find);
  if (j.contains("pops") && j["pops"].is_array()) {
    pops_.clear();
    for (const auto& k : j["pops"]) {
      PopWin p;
      p.k.card.kind = Card::Kind(std::clamp(k.value("kind", 0), 0, int(Card::Near)));
      p.k.card.id = k.value("id", "");
      p.k.card.lon = k.value("lon", 0.0);
      p.k.card.lat = k.value("lat", 0.0);
      p.k.card.props = k.value("props", json::object());
      p.k.title = k.value("title", "");
      p.k.kind = k.value("kd", "");
      wr(k.value("r", json()), p.r);
      p.id = ++pop_seq_;
      if (p.k.card.kind == Card::Home) continue;
      if (p.k.card.kind == Card::Area) area_data(p.k.card.id);
      pops_.push_back(p);
    }
  }
  if (layout_.side == "float" && layout_.side_f.w <= 0) layout_.side_f = WinRect{true, 80, 60, side_w(), float(cam_.h) - kStatusH - 120};
}

bool App::layout_command(const std::string& code, const std::string& arg_in) {
  std::string a = arg_in;
  for (auto& ch : a) ch = char(std::tolower(static_cast<unsigned char>(ch)));
  const auto save = [this] {
    if (!opt_.screenshot.empty()) return;
    settings_->data()["layout"] = layout_json();
    settings_->save();
  };
  const float H = float(cam_.h) - kStatusH;
  if (code == "DOCK") {
    if (a.empty()) {
      dock_menu_ = !dock_menu_;
      return true;
    }
    if (a == "reset") {
      layout_ = Layout{};
      find_float_open_ = false;
      toast("Bar and panel back on the left, windows docked");
      save();
      return true;
    }
    std::istringstream in(a);
    std::string what, where;
    in >> what >> where;
    if (where.empty()) {  // "DOCK right": the panel
      where = what;
      what = "panel";
    }
    if (what == "rail" || what == "bar" || what == "nav") {
      if (where != "left" && where != "right" && where != "top" && where != "bottom" && where != "float") {
        toast("DOCK rail left, right, top, bottom or float");
        return true;
      }
      layout_.rail = where;
      if (where == "float" && layout_.rail_f.w <= 0) layout_.rail_f = WinRect{true, free_left() + 16, 60, kRailW, std::min(H - 80, 760.0f)};
    } else {
      if (where != "left" && where != "right" && where != "float") {
        toast("DOCK panel left, right or float");
        return true;
      }
      layout_.side = where;
      if (where == "float" && layout_.side_f.w <= 0)
        layout_.side_f = WinRect{true, free_left() + 40, free_top() + 40, side_w(), H - free_top() - 100};
      side_open_ = true;
    }
    save();
    return true;
  }
  if (code == "POP") {
    pop_current();
    save();
    return true;
  }
  if (code == "TILE") {
    const int n = tile_windows();
    toast(n ? std::to_string(n) + " windows side by side" : "No windows yet: FLOAT ALL or POP a card first");
    save();
    return true;
  }
  if (code == "FLOAT") {
    const auto place = [&](WinRect& r, float x, float y, float w, float h) {
      if (r.w <= 0) r = WinRect{true, x, y, w, h};
      r.on = true;
    };
    const float x0 = free_left() + 12, y0 = free_top() + 56;
    const bool off = a.find("off") != std::string::npos;
    const float hs = std::clamp((free_bottom() - y0 - 30) * 0.5f, 220.0f, 480.0f);
    const bool all = a.empty() || a.rfind("all", 0) == 0;
    if (a == "off") {
      layout_.search.on = layout_.layers.on = layout_.find.on = false;
      find_float_open_ = false;
      toast("Windows back in the panel");
    } else if (a.rfind("search", 0) == 0 || (all && !off)) {
      if (off) layout_.search.on = false;
      else place(layout_.search, x0, y0, 360, hs);
    }
    if (!off && (a.rfind("layers", 0) == 0 || a.rfind("map", 0) == 0 || all))
      place(layout_.layers, x0, y0 + hs + 10, 380, std::max(240.0f, free_bottom() - y0 - hs - 22));
    if (off && a.rfind("layers", 0) == 0) layout_.layers.on = false;
    if (a.rfind("find", 0) == 0 || (a.empty() && false)) {
      if (off) {
        layout_.find.on = false;
        find_float_open_ = false;
      } else {
        place(layout_.find, free_right() - 470, y0, 420, std::min(620.0f, H - 120));
        find_float_open_ = true;
      }
    }
    if (all && !off) {
      place(layout_.find, free_right() - 470, y0, 420, std::min(620.0f, H - 120));
      find_float_open_ = panel_ == Panel::Find || find_float_open_;
    }
    save();
    return true;
  }
  if (code == "PAGE") {
    auto& pages = settings_->data()["pages"];
    if (!pages.is_object()) pages = json::object();
    std::string name = arg_in;
    const auto lower_starts = [&](const char* w) { return a.rfind(w, 0) == 0; };
    if (lower_starts("save ")) {
      name = arg_in.substr(5);
      pages[name] = layout_json();
      settings_->save();
      toast("Page " + name + " saved: bar, panel and windows");
    } else if (lower_starts("del ") || lower_starts("delete ")) {
      name = arg_in.substr(arg_in.find(' ') + 1);
      pages.erase(name);
      settings_->save();
      toast("Page " + name + " deleted");
    } else if (name.empty()) {
      dock_menu_ = true;
    } else if (pages.contains(name)) {
      layout_from(pages[name]);
      find_float_open_ = layout_.find.on;
      save();
      toast("Page " + name);
    } else {
      toast("No page called " + name + " \xc2\xb7 PAGE SAVE " + name + " keeps this layout");
    }
    return true;
  }
  if (code == "FACT") {
    fact_hidden_ = false;
    if (a == "100" || a == "people") p100_open_ = true;
    if (a == "records" || a == "rec") {
      records_open_ = true;
      if (!lstate_.shows("x:rec") && avail_.count("x:rec")) {
        lstate_.add("x:rec");
        apply_layers();
      }
    }
    if (extras_.contains("facts") && !extras_["facts"].empty()) fact_i_ = (std::max(fact_i_, 0) + (a == "next" ? 1 : 0)) % int(extras_["facts"].size());
    side_open_ = true;
    return true;
  }
  if (code == "PICK") {
    double lon = 0, lat = 0;
    if (std::sscanf(arg_in.c_str(), "%lf,%lf", &lon, &lat) == 2 || std::sscanf(arg_in.c_str(), "%lf %lf", &lon, &lat) == 2) pick_at_ = {lon, lat};
    else toast("PICK lon,lat");
    return true;
  }
  if (code == "COL") {
    // COL measure: colour every municipality by it (website part 5); COL or COL OFF stops
    std::string k = a;
    if (!k.empty() && !col_label(k)) {
      for (const char* c : {"un", "inc", "mat", "net", "inf", "elec", "pv", "wsa", "med", "dens"}) {
        std::string l = col_label(c);
        for (auto& ch : l) ch = char(std::tolower(static_cast<unsigned char>(ch)));
        if (l.find(k) != std::string::npos) {
          k = c;
          break;
        }
      }
    }
    if (k.empty() || k == "off") {
      set_col("");
      toast("Colour off");
    } else if (col_label(k)) {
      set_col(k);
      toast(std::string("Map coloured by ") + col_label(k));
    } else {
      toast("COL un | inc | mat | net | inf | elec | pv | wsa | med | dens | off");
    }
    return true;
  }
  if (code == "YEAR") {
    if (!lstate_.shows("x:tl")) lstate_.add("x:tl");
    try {
      if (!a.empty()) lstate_.year = std::clamp(std::stoi(a), 1950, 2030);
    } catch (...) {
      toast("YEAR needs a year, 1950 to 2030");
    }
    apply_layers();
    return true;
  }
  return false;
}

// Ctrl+`: the panel, then each window, then the map (the website's PANEL key)
void App::cycle_focus(int dir) {
  std::vector<std::string> ids;
  if (side_open_) ids.push_back("##side");
  if (layout_.search.on) ids.push_back("##fsearch");
  if (layout_.layers.on) ids.push_back("##flayers");
  if (layout_.find.on && find_float_open_) ids.push_back("##ffind");
  for (const auto& p : pops_) ids.push_back("##pop" + std::to_string(p.id));
  ids.push_back("map");
  size_t i = dir < 0 ? ids.size() - 1 : 0;
  for (size_t k = 0; k < ids.size(); ++k)
    if (ids[k] == focus_win_) i = (k + ids.size() + size_t(dir < 0 ? -1 : 1)) % ids.size();
  focus_win_ = ids[i];
  focus_until_ = glfwGetTime() + 1.4;
  if (focus_win_ == "map") ImGui::SetWindowFocus(nullptr);
  else ImGui::SetWindowFocus(focus_win_.c_str());
}

}  // namespace gsa
