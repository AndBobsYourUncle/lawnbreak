// Mowing (docs/mowing.md): how high to cut a lawn and about when it's next due, from its grass and its yard's year.
//
// The height is a table (university extension ranges). When: a cut should take no more than a third of the blade,
// so it's due when the grass reaches 1.5 x the height it's kept at. Growth a day = the grass's peak rate x the
// growth potential for the time of year (feeding.hpp) x what this lawn has shown. Nobody publishes growth rates
// for home lawns, so the peak rates are starting guesses, the answer is a window, and each "Mowed it" with how
// much came off corrects it.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "feeding.hpp"

namespace rb {

struct MowGrass {
  const char* plant;
  double low, target, top;   // inches
  double peak;               // inches a day at its best
};
const MowGrass* mow_grass(const std::string& plant);   // nullptr: not a lawn

struct MowSettings {
  double height = 0;   // the owner's own; 0 = as recommended
  double k = 1;        // learned: this lawn's growth against the table's (0.4-3)
};

struct Mowed {
  int64_t at = 0;
  std::string cut;       // how much came off: "tips", "third", "more" ("" = not said)
  double k_before = 1;   // what was learned before it, so it can be taken back
};

struct MowPlan {
  bool ok = false;
  std::string why;            // when not ok
  double recommended = 0;     // inches, for the time of year
  double height = 0;          // the owner's, or recommended
  double low = 0, top = 0;
  bool raised = false;        // recommended is up for the summer heat
  double mow_at = 0;          // 1.5 x height
  int days = 0;               // about how long between cuts at this time of year
  double now_in = 0;          // estimated height today (0: no mowing logged)
  int last = 0, from = 0, to = 0;   // yyyymmdd: last cut, and the window for the next (0: not known)
  std::string state;          // "resting", "unknown", "wait", "due", "late"
};

// `watered`: a smart program waters it, so summer heat slows it less and a higher summer cut is worth it.
MowPlan plan_mowing(const Climate& c, const std::string& plant, bool watered, const MowSettings& s,
                    const std::vector<Mowed>& log, int today);
double mow_growth(const Climate& c, const MowGrass& g, bool warm, bool watered, double k, int date);   // inches that day
// What a cut says about this lawn's growth since the one before (both yyyymmdd). Returns the new k.
double learn_mowing(const Climate& c, const std::string& plant, bool watered, const MowSettings& s, int before, int date,
                    const std::string& cut);

}  // namespace rb
