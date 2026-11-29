#include "commands.hpp"

#include <algorithm>
#include <cctype>

namespace gsa::commands {

const std::vector<Spec>& all() {
  static const std::vector<Spec> s = {
      {"GO", "place", "Fly to a place, area or facility", true},
      {"Z", "zoom", "Set the zoom level, 3 to 16", true},
      {"FIT", "", "The whole country", true},
      {"ADD", "layer", "Put a layer on the map", true},
      {"RM", "layer", "Take a layer off the map", true},
      {"HIDE", "layer", "Hide a layer for now", true},
      {"SHOW", "layer", "Show a hidden layer", true},
      {"CLR", "", "Clear every layer", true},
      {"START", "", "Topic: overview", true},
      {"GRID", "", "Topic: power and grid", true},
      {"VOTE", "", "Topic: votes and people", true},
      {"WATER", "", "Topic: water", true},
      {"PLOTS", "", "Topic: property", true},
      {"FIND", "preset", "Find places where... (conditions across layers)", true},
      {"RANK", "", "Rank what is in view", true},
      {"FILTER", "", "Filters: line voltage, fuel, ward party, turnout, province", true},
      {"LIST", "", "List what is in view for the colour layer", true},
      {"AREAS", "", "Provinces and municipalities", true},
      {"DES", "", "Describe the open subject (the full card)", true},
      {"HERE", "", "What is here, at the centre of the map", true},
      {"NEAR", "km", "Towns, dams, airports, stations and services nearby (10, 25, 50 or 100 km)", true},
      {"CHK", "", "Check this place: people, property, jobs, services, water and power", true},
      {"MEAS", "", "Measure distances on the map", true},
      {"WATCH", "", "Add the open facility to the watchlist", true},
      {"WL", "", "The watchlist", true},
      {"KEEP", "", "Keep the open card in view while you open another (2 at most)", true},
      {"CMP", "", "Compare municipalities side by side (adds the open one)", true},
      {"REPORT", "", "Save a one-page report of the open card, with a map", true},
      {"DATA", "word", "Every layer we hold, by topic: turn any of them on", true},
      {"GROUP", "ADD [group] \xc2\xb7 NEW name \xc2\xb7 DEL name", "Your own groups of places, compared side by side", true},
      {"HIST", "", "History of changes; Ctrl Z undoes, Ctrl Shift Z redoes", true},
      {"SAVE", "name", "Save this view", true},
      {"VIEW", "name", "Open a saved view", true},
      {"COPY", "", "Copy the coordinates of the open subject", true},
      {"PNG", "", "Save the map as an image", true},
      {"X", "", "Close the card or panel", true},
      {"BACK", "", "Go back to the previous map view", true},
      {"DEF", "measure", "What a number means, where it comes from and its year (DEF unemployment)", true},
      {"HELP", "code", "Keys and commands; HELP CODE explains one function", true},
      {"TR", "hops 1 to 3", "Trace the network from the selection", true},
      {"FAIL", "[name]", "Outage: what if it fails", true},
      {"FEED", "", "Which stations feed the selection", true},
      {"PATH", "name", "Shortest path from the selection to\xe2\x80\xa6", true},
      {"WI", "km", "Everything within a radius of the selection", true},
      {"REACH", "", "Travel-time reach from here", true},
      {"ANA", "[CRIT|ISL|VIEW|NEAR|CB|PRES]", "Analyse: grid analysis and map tools", true},
      {"LIVE", "planes|ships", "Live planes and ships, with trails and a watch list", true},
      {"DOCK", "[rail|panel] [left|right|top|bottom|float] \xc2\xb7 RESET", "Move the bar and panel: dock to an edge or float", true},
      {"FLOAT", "SEARCH|LAYERS|FIND|ALL|OFF", "Float Search, On the map or Find as their own windows, or dock them back", true},
      {"POP", "", "Pop the open card out into its own window (several at once)", true},
      {"TILE", "", "Lay out the card windows side by side over the map", true},
      {"PAGE", "name \xc2\xb7 SAVE name \xc2\xb7 DEL name", "Saved layouts: where the bar and panel sit, plus card windows", true},
      {"FACT", "", "Fact of the day (FACT NEXT for another)", true},
      {"PICK", "lon,lat", "Open what the map draws at a point (for scripts)", true},
      {"YEAR", "year", "Through the years: the map in any year, 1950 to 2030", true},
      {"PEER", "[municipality]", "Compare a municipality with its 3 most similar peers", true},
      {"MUNI", "name", "Open a municipality by name", true},
      {"COL", "un | inc | net | pv | med | off", "Colour municipalities by a measure", true},
      {"3D", "", "Terrain and tilt", false},
  };
  return s;
}

const Spec* find(const std::string& code) {
  for (const auto& s : all())
    if (code == s.code) return &s;
  return nullptr;
}

namespace {
std::string trim(const std::string& s) {
  const auto a = s.find_first_not_of(" \t");
  if (a == std::string::npos) return {};
  const auto b = s.find_last_not_of(" \t");
  return s.substr(a, b - a + 1);
}
bool is_code(const std::string& w) {
  if (w.empty() || w.size() > 6) return false;
  bool letter = false;
  for (unsigned char c : w) {
    if (std::isupper(c)) letter = true;
    else if (!std::isdigit(c)) return false;
  }
  return letter || w == "3D";
}
std::string upper(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::toupper(c)); });
  return s;
}
}  // namespace

std::vector<const Spec*> suggest(const std::string& typed, size_t max) {
  std::vector<const Spec*> out;
  std::string t = trim(typed);
  if (!t.empty() && t[0] == ':') t = trim(t.substr(1));
  const std::string word = upper(t.substr(0, t.find(' ')));
  for (const auto& s : all()) {
    if (out.size() >= max) break;
    if (word.empty() || std::string(s.code).rfind(word, 0) == 0) out.push_back(&s);
  }
  return out;
}

Parsed parse(const std::string& line) {
  Parsed p;
  std::string t = trim(line);
  bool forced = false;
  if (!t.empty() && t[0] == ':') {
    forced = true;
    t = trim(t.substr(1));
  }
  const auto sp = t.find(' ');
  const std::string first = t.substr(0, sp);
  if ((forced && !first.empty()) || (is_code(first) && find(first))) {
    p.kind = Parsed::Command;
    p.code = upper(first);
    p.arg = sp == std::string::npos ? "" : trim(t.substr(sp + 1));
    return p;
  }
  // "name CODE": a name with a lowercase letter, then a known code at the end
  const auto ls = t.find_last_of(' ');
  if (ls != std::string::npos) {
    const std::string last = t.substr(ls + 1), name = trim(t.substr(0, ls));
    const bool has_lower = std::any_of(name.begin(), name.end(), [](unsigned char c) { return std::islower(c); });
    if (is_code(last) && find(last) && has_lower) {
      p.kind = Parsed::SubjectFunction;
      p.code = last;
      p.arg = name;
      return p;
    }
  }
  p.text = t;
  return p;
}

}  // namespace gsa::commands
