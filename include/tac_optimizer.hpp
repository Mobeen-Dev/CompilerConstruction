#ifndef CITU_TAC_OPTIMIZER_HPP
#define CITU_TAC_OPTIMIZER_HPP

#include <cstddef>
#include "tac.hpp"

struct TACOptStats {
    size_t original_count = 0;
    size_t optimized_count = 0;
    int iterations = 0;
    int constants_folded = 0;
    int algebraic_simplifications = 0;
    int copies_propagated = 0;
    int temps_coalesced = 0;
    int dead_instructions_removed = 0;
    int jumps_simplified = 0;
};

/**
 * Target-Independent, Semantics-Preserving TAC Optimizer (Code Gen 2).
 *
 * Applies conservative fixed-point passes:
 *   1. Constant Folding (with zero-divisor guards)
 *   2. Algebraic Identity & Strength Reduction
 *   3. Intra-Basic-Block Copy & Constant Propagation
 *   4. Single-Use Temp-to-Target Coalescing
 *   5. Dead Temporary & Unreachable Code Elimination
 *   6. Jump & Unreferenced Label Peephole Cleanup
 */
class TACOptimizer {
private:
    TACOptStats stats;

    static bool is_compiler_temp(const std::string& s);
    static bool is_int_literal(const std::string& s, int64_t& out);
    static bool is_float_literal(const std::string& s, double& out);
    static bool is_literal(const std::string& s);
    static std::string format_double(double v);

    bool pass_constant_folding(TACProgram& prog);
    bool pass_algebraic_identities(TACProgram& prog);
    bool pass_local_copy_const_prop(TACProgram& prog);
    bool pass_coalesce_temps(TACProgram& prog);
    bool pass_dead_and_unreachable(TACProgram& prog);
    bool pass_jump_peephole(TACProgram& prog);

public:
    TACProgram optimize(const TACProgram& input);
    const TACOptStats& get_stats() const { return stats; }
};

#endif // CITU_TAC_OPTIMIZER_HPP
