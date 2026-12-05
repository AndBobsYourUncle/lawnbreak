import Foundation

/// A fleet program: one schedule (which days, when) shared by every program tagged with `tag` across the
/// fleet. What each program waters (zones, run times) stays with its own controller.
public struct FleetPlan: Codable, Identifiable, Equatable {
    public enum Timing: String, Codable, CaseIterable { case finishBy, startAt }

    public var tag: String
    public var mode = "custom"                                         // custom | odd | even | cyclic
    public var days = [false, true, false, true, false, true, false]   // Sunday first
    public var cycleDays = 2
    public var timing = Timing.finishBy
    public var minutes = 8 * 60                                        // finish-by or start time, minutes after midnight
    public var seasonal: Int?                                          // nil: each program keeps its own

    public var id: String { tag }

    public var daysSummary: String {
        switch mode {
        case "odd": return "Odd days"
        case "even": return "Even days"
        case "cyclic": return cycleDays == 1 ? "Every day" : "Every \(cycleDays) days"
        default:
            if days.allSatisfy({ $0 }) { return "Every day" }
            if !days.contains(true) { return "No days" }
            return zip(days, Program.dayNames).filter { $0.0 }.map { $0.1 }.joined(separator: " ")
        }
    }

    public var timingSummary: String { (timing == .finishBy ? "finish by " : "start ") + minutes.clockText }

    /// A starting plan copied from an existing program's schedule.
    public init(tag: String, from p: Program? = nil) {
        self.tag = tag
        guard let p else { return }
        mode = ["custom", "odd", "even", "cyclic"].contains(p.mode) ? p.mode : "custom"
        days = p.days.count == 7 ? p.days : days
        cycleDays = max(p.cycle_days, 1)
        if let s = p.startMinutes.min() {
            let finish = s + p.adjustedTotal / 60
            minutes = finish < 24 * 60 ? (finish + 14) / 15 * 15 % (24 * 60) : 8 * 60   // round up to a quarter hour
        }
    }
}

public extension Program {
    /// The schedule part of a program as one string, written to the module's `applied` when the fleet
    /// sets it. If the program's schedule no longer matches, someone changed it on that controller.
    public var scheduleKey: String {
        let bits = days.map { $0 ? "1" : "0" }.joined()
        return "\(mode)|\(bits)|\(cycle_days)|\(plannedStarts.sorted().joined(separator: ","))"   // pausing isn't a schedule change
    }

    /// Following its fleet schedule: tagged, and unchanged since the fleet wrote it.
    public var followsFleet: Bool { !(applied ?? "").isEmpty && applied == scheduleKey }

    public var fleetTag: String? { (tag ?? "").isEmpty ? nil : tag }
}

/// Works out start times for fleet programs on one controller. Finish-by programs are placed to end at
/// their target, back to back when they'd overlap (a controller waters one zone at a time), and around
/// any other programs on the same controller.
public enum FleetScheduler {
    public struct Slot: Equatable {
        public let program: String          // "A"-"D"
        public let start: Int?              // minutes after midnight
        public let duration: Int            // minutes, seasonal applied
        public let problem: String?
        public var finish: Int? { start.map { $0 + duration } }
    }

    /// Runs on a given day? Used only to decide whether two programs can collide, so unknowns say yes.
    private static func mayShareDay(_ a: (mode: String, days: [Bool]), _ b: (mode: String, days: [Bool])) -> Bool {
        switch (a.mode, b.mode) {
        case ("odd", "even"), ("even", "odd"): return false
        case ("custom", "custom"): return zip(a.days, b.days).contains { $0 && $1 }
        default: return true
        }
    }

    /// Minutes a program waters, with seasonal adjust applied (rounded up).
    public static func duration(_ p: Program, seasonal: Int? = nil) -> Int {
        let total = p.run_times.reduce(0) { $0 + $1.seconds }
        return (total * (seasonal ?? p.seasonal_pct) / 100 + 59) / 60
    }

    /// Slots for every program on this controller tagged `plan.tag`, as they would be if `plan` were applied.
    /// Other programs stay where they are and are worked around.
    public static func slots(for plan: FleetPlan, programs: [Program]) -> [Slot] {
        let members = programs.filter { $0.fleetTag == plan.tag }
        let planDays = (mode: plan.mode, days: plan.days)
        // everything else that waters on this controller is a fixed obstacle
        var busy: [(start: Int, end: Int)] = []
        for p in programs where p.fleetTag != plan.tag && p.isScheduled && mayShareDay(planDays, (p.mode, p.days)) {
            let d = duration(p)
            for s in p.startMinutes { busy.append((s, s + d)) }
        }
        var out: [Slot] = []
        // latest letter first, so A ends up running first in a chain (the order the controller stacks them)
        for p in members.sorted(by: { $0.program > $1.program }) {
            let d = duration(p, seasonal: plan.seasonal)
            if d == 0 { out.append(Slot(program: p.program, start: nil, duration: 0, problem: "No zones have run times")); continue }
            switch plan.timing {
            case .startAt:
                out.append(Slot(program: p.program, start: plan.minutes, duration: d, problem: nil))
                busy.append((plan.minutes, plan.minutes + d))
            case .finishBy:
                var end = plan.minutes
                // slide earlier until the window is clear
                var moved = true
                while moved {
                    moved = false
                    for b in busy where end - d < b.end && b.start < end {
                        end = b.start
                        moved = true
                    }
                }
                let start = end - d
                if start < 0 {
                    out.append(Slot(program: p.program, start: nil, duration: d,
                                    problem: "Needs \((d * 60).durationText) and can't finish by \(plan.minutes.clockText) without starting before midnight"))
                } else {
                    out.append(Slot(program: p.program, start: start, duration: d, problem: nil))
                    busy.append((start, end))
                }
            }
        }
        return out.sorted { $0.program < $1.program }
    }

    /// The program as it will be written: the plan's days and the computed start; zones and run times untouched.
    public static func applying(_ plan: FleetPlan, slot: Slot, to p: Program) -> Program? {
        guard let start = slot.start else { return nil }
        var q = p
        q.mode = plan.mode
        q.days = plan.days
        q.cycle_days = plan.mode == "cyclic" ? plan.cycleDays : p.cycle_days
        q.starts = [String(format: "%02d:%02d", start / 60, start % 60)]
        if let s = plan.seasonal { q.seasonal_pct = s }
        return q
    }
}
