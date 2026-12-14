#ifndef CITU_TAC_OPTIMIZER_HPP
#define CITU_TAC_OPTIMIZER_HPP

#include <cstddef>
#include <string>
#include <unordered_set>
#include <vector>
#include "tac.hpp"

enum class OptLevel {
    O1 = 1, // Optimizer 1: Local & Peephole (folding, algebraic, strength red, local CSE, copy prop, coalescing, jump peephole, local DCE)
    O2 = 2  // Optimizer 2: Optimizer 1 + CFG Global Dataflow (global const prop, liveness-based global DCE, LICM, jump threading)
};

struct TACOptStats {
    OptLevel level = OptLevel::O2;
    size_t original_count = 0;
    size_t optimized_count = 0;
    int iterations = 0;

    // Optimizer 1 (Local & Peephole)
    int constants_folded = 0;
    int algebraic_simplifications = 0;
    int local_cse_eliminated = 0;
    int copies_propagated = 0;
    int temps_coalesced = 0;
    int dead_instructions_removed = 0;
    int jumps_simplified = 0;

    // Optimizer 2 (Global CFG & Loop)
    int global_const_propagated = 0;
    int global_dce_removed = 0;
    int licm_hoisted = 0;
    int jumps_threaded = 0;
};

/**
 * Two-Tier Semantics-Preserving TAC Optimizer (Phase 5: Optimizer 1 & 2).
 *
 * - Optimizer 1 (-O1): Intra-basic-block & peephole optimizations.
 * - Optimizer 2 (-O2): CFG-based global dataflow constant propagation,
 *   backward liveness-driven global dead store elimination, natural-loop
 *   invariant code motion (LICM), and jump threading.
 */
class TACOptimizer {
private:
    TACOptStats stats;

    static bool is_compiler_temp(const std::string& s);
    static bool is_int_literal(const std::string& s, int64_t& out);
    static bool is_float_literal(const std::string& s, double& out);
    static bool is_literal(const std::string& s);
    static std::string format_double(double v);

    // Optimizer 1 passes
    bool pass_constant_folding(TACProgram& prog);
    bool pass_algebraic_identities(TACProgram& prog);
    bool pass_local_cse(TACProgram& prog);
    bool pass_local_copy_const_prop(TACProgram& prog);
    bool pass_coalesce_temps(TACProgram& prog);
    bool pass_dead_and_unreachable(TACProgram& prog);
    bool pass_jump_peephole(TACProgram& prog);

    // Optimizer 2 passes (operate per-function using CFG)
    bool pass_jump_threading(TACProgram& prog);
    bool pass_global_const_prop(TACProgram& prog);
    bool pass_global_liveness_dce(TACProgram& prog);
    bool pass_licm(TACProgram& prog);

    void run_o1_cycle(TACProgram& prog, bool& changed);
    void run_o2_cycle(TACProgram& prog, bool& changed);

public:
    TACProgram optimize(const TACProgram& input, OptLevel level = OptLevel::O2);
    const TACOptStats& get_stats() const { return stats; }
};

#endif // CITU_TAC_OPTIMIZER_HPP
