import Foundation
import LawnbreakKit

/// Local watering rules: load, save, and apply a fix from Programs.
extension ControllerStore {
    /// Anything in the programs that breaks the local watering rules (LawnbreakKit/Rules.swift).
    var ruleIssues: [RuleCheck.Issue] {
        guard let rules else { return [] }
        return RuleCheck.check(programs, rules: rules, order: order, ownDays: orderOwnDays)
    }
    func loadRules() async { if let r = try? await api?.rules() { take(rules: r) } }
    func setRules(_ r: WateringRules) async -> String? {
        guard let api else { return "Not connected" }
        do { take(rules: try await api.setRules(r)); return nil } catch { return error.localizedDescription }
    }
    /// Applies a rule fix: new days, or a start time moved out of the no-watering hours.
    func apply(_ fix: RuleCheck.Fix) async -> String? {
        switch fix {
        case .days(let letter, let mode, let days):
            guard var p = programs.first(where: { $0.program == letter })?.editable else { return "No such program" }
            p.mode = mode
            p.days = days
            return await save(p)
        case .starts(let letter, let starts):
            guard var p = programs.first(where: { $0.program == letter })?.editable else { return "No such program" }
            p.starts = starts
            return await save(p)
        }
    }
}
