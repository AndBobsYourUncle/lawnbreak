// The last check before smart watering writes a program to the controller. It trusts none of the planner's math: it
// looks only at the program itself (days, starts, minutes), what earlier ones had scheduled, and the zone's settings.
// A zone over a limit is held back, and the rest of the program goes ahead.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "controller.hpp"
#include "smart.hpp"

namespace rb {
// Time limits don't depend on the sprinkler rate, so a mistyped one can't get past them. Spray heads put an inch down
// in 40 minutes; anything else may be slow (0.3 in/hr and up fits).
constexpr int kDayMinSpray = 90, kDayMinOther = 4 * 60;
constexpr int kWeekMinSpray = 6 * 60, kWeekMinOther = 14 * 60;
// Inches sent out in any 7 days, wind and evaporation included. Simulated desert Julys (ET0 0.33-0.42 in a day, windy)
// take 3.7-5.0 for tall fescue. The weekly limits grow with the owner's own fine-tune when it's above 1.
constexpr double kWeekIn = 5.5;

struct Held { int zone = 0; std::string why; };

int day_seconds(const Program& p, int zone);   // what a day of this program gives the zone, all its starts

// Checks p and fixes it: run times to 0 for zones over a limit (returned, with why), and the furthest days off when
// its days repeated every week would be too much (the controller repeats them if the module goes away).
// `wday`: the weekdays in order, from today's. `before`: each zone's seconds scheduled in the 6 days up to today.
std::vector<Held> limit_program(Program& p, const std::vector<SmartZone>& zones, const std::vector<int>& wday,
                                const std::map<int, int>& before);
}  // namespace rb
