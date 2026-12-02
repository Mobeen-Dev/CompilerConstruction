#include "tac_optimizer.hpp"

#include <algorithm>
#include <cctype>
#include <limits>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

bool TACOptimizer::is_compiler_temp(const std::string& s) {
    if (s.size() < 2 || s[0] != 't') return false;
    return std::all_of(s.begin() + 1, s.end(), [](unsigned char c) { return std::isdigit(c); });
}

bool TACOptimizer::is_int_literal(const std::string& s, int64_t& out) {
    if (s.empty() || s == "_") return false;
    bool looks_num = std::isdigit(static_cast<unsigned char>(s[0])) ||
                     ((s[0] == '-' || s[0] == '+') && s.size() > 1 &&
                      std::isdigit(static_cast<unsigned char>(s[1])));
    if (!looks_num) return false;
    bool is_hex = (s.rfind("0x", 0) == 0 || s.rfind("0X", 0) == 0 ||
                   s.rfind("-0x", 0) == 0 || s.rfind("-0X", 0) == 0);
    if (!is_hex && (s.find('.') != std::string::npos ||
                    s.find('e') != std::string::npos ||
                    s.find('E') != std::string::npos)) {
        return false;
    }
    try {
        size_t idx = 0;
        out = std::stoll(s, &idx, 0);
        return idx == s.size();
    } catch (...) {
        return false;
    }
}

bool TACOptimizer::is_float_literal(const std::string& s, double& out) {
    if (s.empty() || s == "_") return false;
    bool looks_num = std::isdigit(static_cast<unsigned char>(s[0])) ||
                     ((s[0] == '-' || s[0] == '+') && s.size() > 1 &&
                      std::isdigit(static_cast<unsigned char>(s[1])));
    if (!looks_num) return false;
    bool is_hex = (s.rfind("0x", 0) == 0 || s.rfind("0X", 0) == 0 ||
                   s.rfind("-0x", 0) == 0 || s.rfind("-0X", 0) == 0);
    if (is_hex) return false;
    if (s.find('.') == std::string::npos &&
        s.find('e') == std::string::npos &&
        s.find('E') == std::string::npos) {
        return false;
    }
    try {
        size_t idx = 0;
        out = std::stod(s, &idx);
        return idx == s.size();
    } catch (...) {
        return false;
    }
}

bool TACOptimizer::is_literal(const std::string& s) {
    int64_t iv = 0;
    double dv = 0.0;
    if (is_int_literal(s, iv) || is_float_literal(s, dv)) return true;
    if (s.size() >= 2 && s.front() == '"' && s.back() == '"') return true;
    if (s.size() >= 3 && s.front() == '\'' && s.back() == '\'') return true;
    return false;
}

std::string TACOptimizer::format_double(double v) {
    std::ostringstream oss;
    oss << v;
    std::string s = oss.str();
    if (s.find('.') == std::string::npos &&
        s.find('e') == std::string::npos &&
        s.find('E') == std::string::npos) {
        s += ".0";
    }
    return s;
}

bool TACOptimizer::pass_constant_folding(TACProgram& prog) {
    bool changed = false;
    for (auto& inst : prog.instructions) {
        if (inst.op == TACOp::UMINUS || inst.op == TACOp::UPLUS || inst.op == TACOp::NOT) {
            int64_t iv = 0;
            double dv = 0.0;
            if (is_int_literal(inst.arg1, iv)) {
                int64_t res = 0;
                if (inst.op == TACOp::UMINUS) {
                    if (iv == std::numeric_limits<int64_t>::min()) continue;
                    res = -iv;
                } else if (inst.op == TACOp::UPLUS) {
                    res = iv;
                } else {
                    res = (iv == 0) ? 1 : 0;
                }
                inst = TACInstruction(TACOp::ASSIGN, std::to_string(res), "_", inst.result);
                stats.constants_folded++;
                changed = true;
            } else if (is_float_literal(inst.arg1, dv)) {
                if (inst.op == TACOp::NOT) {
                    int64_t res = (dv == 0.0) ? 1 : 0;
                    inst = TACInstruction(TACOp::ASSIGN, std::to_string(res), "_", inst.result);
                } else {
                    double res = (inst.op == TACOp::UMINUS) ? -dv : dv;
                    inst = TACInstruction(TACOp::ASSIGN, format_double(res), "_", inst.result);
                }
                stats.constants_folded++;
                changed = true;
            }
            continue;
        }

        bool is_bin = (inst.op == TACOp::ADD || inst.op == TACOp::SUB ||
                       inst.op == TACOp::MUL || inst.op == TACOp::DIV ||
                       inst.op == TACOp::MOD || inst.op == TACOp::EQ ||
                       inst.op == TACOp::NEQ || inst.op == TACOp::LT ||
                       inst.op == TACOp::LTE || inst.op == TACOp::GT ||
                       inst.op == TACOp::GTE || inst.op == TACOp::AND ||
                       inst.op == TACOp::OR);
        if (!is_bin) continue;

        int64_t li = 0, ri = 0;
        double lf = 0.0, rf = 0.0;
        bool l_is_i = is_int_literal(inst.arg1, li);
        bool r_is_i = is_int_literal(inst.arg2, ri);
        bool l_is_f = is_float_literal(inst.arg1, lf);
        bool r_is_f = is_float_literal(inst.arg2, rf);

        if (l_is_i && r_is_i) {
            if ((inst.op == TACOp::DIV || inst.op == TACOp::MOD) && ri == 0) continue;
            if ((inst.op == TACOp::DIV || inst.op == TACOp::MOD) &&
                li == std::numeric_limits<int64_t>::min() && ri == -1) continue;

            int64_t res = 0;
            switch (inst.op) {
                case TACOp::ADD: res = li + ri; break;
                case TACOp::SUB: res = li - ri; break;
                case TACOp::MUL: res = li * ri; break;
                case TACOp::DIV: res = li / ri; break;
                case TACOp::MOD: res = li % ri; break;
                case TACOp::EQ:  res = (li == ri) ? 1 : 0; break;
                case TACOp::NEQ: res = (li != ri) ? 1 : 0; break;
                case TACOp::LT:  res = (li < ri) ? 1 : 0; break;
                case TACOp::LTE: res = (li <= ri) ? 1 : 0; break;
                case TACOp::GT:  res = (li > ri) ? 1 : 0; break;
                case TACOp::GTE: res = (li >= ri) ? 1 : 0; break;
                case TACOp::AND: res = (li != 0 && ri != 0) ? 1 : 0; break;
                case TACOp::OR:  res = (li != 0 || ri != 0) ? 1 : 0; break;
                default: continue;
            }
            inst = TACInstruction(TACOp::ASSIGN, std::to_string(res), "_", inst.result);
            stats.constants_folded++;
            changed = true;
        } else if ((l_is_f || l_is_i) && (r_is_f || r_is_i) && (l_is_f || r_is_f)) {
            double ld = l_is_f ? lf : static_cast<double>(li);
            double rd = r_is_f ? rf : static_cast<double>(ri);
            if (inst.op == TACOp::DIV && rd == 0.0) continue;
            if (inst.op == TACOp::MOD) continue;

            if (inst.op == TACOp::AND || inst.op == TACOp::OR ||
                inst.op == TACOp::EQ || inst.op == TACOp::NEQ ||
                inst.op == TACOp::LT || inst.op == TACOp::LTE ||
                inst.op == TACOp::GT || inst.op == TACOp::GTE) {
                int64_t res = 0;
                switch (inst.op) {
                    case TACOp::EQ:  res = (ld == rd) ? 1 : 0; break;
                    case TACOp::NEQ: res = (ld != rd) ? 1 : 0; break;
                    case TACOp::LT:  res = (ld < rd) ? 1 : 0; break;
                    case TACOp::LTE: res = (ld <= rd) ? 1 : 0; break;
                    case TACOp::GT:  res = (ld > rd) ? 1 : 0; break;
                    case TACOp::GTE: res = (ld >= rd) ? 1 : 0; break;
                    case TACOp::AND: res = (ld != 0.0 && rd != 0.0) ? 1 : 0; break;
                    case TACOp::OR:  res = (ld != 0.0 || rd != 0.0) ? 1 : 0; break;
                    default: continue;
                }
                inst = TACInstruction(TACOp::ASSIGN, std::to_string(res), "_", inst.result);
            } else {
                double res = 0.0;
                switch (inst.op) {
                    case TACOp::ADD: res = ld + rd; break;
                    case TACOp::SUB: res = ld - rd; break;
                    case TACOp::MUL: res = ld * rd; break;
                    case TACOp::DIV: res = ld / rd; break;
                    default: continue;
                }
                inst = TACInstruction(TACOp::ASSIGN, format_double(res), "_", inst.result);
            }
            stats.constants_folded++;
            changed = true;
        }
    }
    return changed;
}

bool TACOptimizer::pass_algebraic_identities(TACProgram& prog) {
    bool changed = false;
    for (auto& inst : prog.instructions) {
        int64_t li = 0, ri = 0;
        bool l_int = is_int_literal(inst.arg1, li);
        bool r_int = is_int_literal(inst.arg2, ri);

        switch (inst.op) {
            case TACOp::UPLUS:
                inst = TACInstruction(TACOp::ASSIGN, inst.arg1, "_", inst.result);
                stats.algebraic_simplifications++;
                changed = true;
                break;

            case TACOp::ADD:
                if (r_int && ri == 0) {
                    inst = TACInstruction(TACOp::ASSIGN, inst.arg1, "_", inst.result);
                    stats.algebraic_simplifications++;
                    changed = true;
                } else if (l_int && li == 0) {
                    inst = TACInstruction(TACOp::ASSIGN, inst.arg2, "_", inst.result);
                    stats.algebraic_simplifications++;
                    changed = true;
                }
                break;

            case TACOp::SUB:
                if (r_int && ri == 0) {
                    inst = TACInstruction(TACOp::ASSIGN, inst.arg1, "_", inst.result);
                    stats.algebraic_simplifications++;
                    changed = true;
                } else if (inst.arg1 == inst.arg2) {
                    double tmp_f = 0.0;
                    if (!is_float_literal(inst.arg1, tmp_f) && !is_literal(inst.arg1)) {
                        inst = TACInstruction(TACOp::ASSIGN, "0", "_", inst.result);
                        stats.algebraic_simplifications++;
                        changed = true;
                    }
                }
                break;

            case TACOp::MUL:
                if (r_int && ri == 1) {
                    inst = TACInstruction(TACOp::ASSIGN, inst.arg1, "_", inst.result);
                    stats.algebraic_simplifications++;
                    changed = true;
                } else if (l_int && li == 1) {
                    inst = TACInstruction(TACOp::ASSIGN, inst.arg2, "_", inst.result);
                    stats.algebraic_simplifications++;
                    changed = true;
                } else if ((r_int && ri == 0) || (l_int && li == 0)) {
                    inst = TACInstruction(TACOp::ASSIGN, "0", "_", inst.result);
                    stats.algebraic_simplifications++;
                    changed = true;
                }
                break;

            case TACOp::DIV:
                if (r_int && ri == 1) {
                    inst = TACInstruction(TACOp::ASSIGN, inst.arg1, "_", inst.result);
                    stats.algebraic_simplifications++;
                    changed = true;
                }
                break;

            case TACOp::MOD:
                if (r_int && ri == 1) {
                    inst = TACInstruction(TACOp::ASSIGN, "0", "_", inst.result);
                    stats.algebraic_simplifications++;
                    changed = true;
                }
                break;

            case TACOp::AND:
                if ((r_int && ri == 0) || (l_int && li == 0)) {
                    inst = TACInstruction(TACOp::ASSIGN, "0", "_", inst.result);
                    stats.algebraic_simplifications++;
                    changed = true;
                }
                break;

            case TACOp::OR:
                if ((r_int && ri != 0) || (l_int && li != 0)) {
                    inst = TACInstruction(TACOp::ASSIGN, "1", "_", inst.result);
                    stats.algebraic_simplifications++;
                    changed = true;
                }
                break;

            default:
                break;
        }
    }
    return changed;
}

bool TACOptimizer::pass_local_copy_const_prop(TACProgram& prog) {
    bool changed = false;

    // Intra-basic-block copy/constant map: var -> replacement (literal or var)
    std::unordered_map<std::string, std::string> env;
    // Track declared variable types in current function to avoid propagating across incompatible type widths
    std::unordered_map<std::string, std::string> var_types;

    auto invalidate = [&](const std::string& target) {
        env.erase(target);
        for (auto it = env.begin(); it != env.end();) {
            if (it->second == target) {
                it = env.erase(it);
            } else {
                ++it;
            }
        }
    };

    auto lookup_rep = [&](const std::string& op) -> std::string {
        auto it = env.find(op);
        if (it != env.end()) return it->second;
        return op;
    };

    for (auto& inst : prog.instructions) {
        if (inst.op == TACOp::FUNC_BEGIN) {
            env.clear();
            var_types.clear();
            continue;
        }
        if (inst.op == TACOp::PARAM_DECL || inst.op == TACOp::ALLOC_VAR) {
            var_types[inst.arg1] = inst.arg2;
            continue;
        }

        // Basic block boundaries & side-effect barriers
        if (inst.op == TACOp::FUNC_END || inst.op == TACOp::LABEL ||
            inst.op == TACOp::JUMP || inst.op == TACOp::JUMP_IF_FALSE ||
            inst.op == TACOp::JUMP_IF_TRUE || inst.op == TACOp::RETURN) {
            if (inst.op == TACOp::JUMP_IF_FALSE || inst.op == TACOp::JUMP_IF_TRUE ||
                (inst.op == TACOp::RETURN && inst.arg1 != "_")) {
                std::string rep = lookup_rep(inst.arg1);
                if (rep != inst.arg1) {
                    inst.arg1 = rep;
                    stats.copies_propagated++;
                    changed = true;
                }
            }
            env.clear();
            continue;
        }

        if (inst.op == TACOp::CALL || inst.op == TACOp::READ || inst.op == TACOp::READ_ARR) {
            // Calls and reads can mutate globals/arrays; clear block map safely
            env.clear();
            continue;
        }

        if (inst.op == TACOp::PRINT) {
            // Skip replacing variable operands with integer literals in PRINT to preserve char formatting
            continue;
        }

        // Propagate into read operands
        if (inst.op == TACOp::ASSIGN || inst.op == TACOp::UMINUS ||
            inst.op == TACOp::UPLUS || inst.op == TACOp::NOT ||
            inst.op == TACOp::PARAM) {
            std::string rep = lookup_rep(inst.arg1);
            if (rep != inst.arg1) {
                inst.arg1 = rep;
                stats.copies_propagated++;
                changed = true;
            }
        } else if (inst.op == TACOp::ADD || inst.op == TACOp::SUB ||
                   inst.op == TACOp::MUL || inst.op == TACOp::DIV ||
                   inst.op == TACOp::MOD || inst.op == TACOp::EQ ||
                   inst.op == TACOp::NEQ || inst.op == TACOp::LT ||
                   inst.op == TACOp::LTE || inst.op == TACOp::GT ||
                   inst.op == TACOp::GTE || inst.op == TACOp::AND ||
                   inst.op == TACOp::OR) {
            std::string r1 = lookup_rep(inst.arg1);
            std::string r2 = lookup_rep(inst.arg2);
            if (r1 != inst.arg1) { inst.arg1 = r1; stats.copies_propagated++; changed = true; }
            if (r2 != inst.arg2) { inst.arg2 = r2; stats.copies_propagated++; changed = true; }
        } else if (inst.op == TACOp::LOAD_ARR) {
            std::string r2 = lookup_rep(inst.arg2);
            if (r2 != inst.arg2) { inst.arg2 = r2; stats.copies_propagated++; changed = true; }
        } else if (inst.op == TACOp::STORE_ARR) {
            std::string r1 = lookup_rep(inst.arg1);
            std::string r3 = lookup_rep(inst.result);
            if (r1 != inst.arg1) { inst.arg1 = r1; stats.copies_propagated++; changed = true; }
            if (r3 != inst.result) { inst.result = r3; stats.copies_propagated++; changed = true; }
        }

        // Update environment for writes
        if (inst.op == TACOp::ASSIGN) {
            invalidate(inst.result);
            // Only record copy/constant if dst is a compiler temp (untyped) or same/compatible type
            bool dst_is_temp = is_compiler_temp(inst.result);
            if (dst_is_temp && inst.arg1 != inst.result) {
                env[inst.result] = inst.arg1;
            } else if (!dst_is_temp && is_literal(inst.arg1)) {
                auto vt = var_types.find(inst.result);
                if (vt != var_types.end() && (vt->second == "int32" || vt->second == "real")) {
                    env[inst.result] = inst.arg1;
                }
            }
        } else if (inst.op == TACOp::ADD || inst.op == TACOp::SUB ||
                   inst.op == TACOp::MUL || inst.op == TACOp::DIV ||
                   inst.op == TACOp::MOD || inst.op == TACOp::UMINUS ||
                   inst.op == TACOp::UPLUS || inst.op == TACOp::NOT ||
                   inst.op == TACOp::EQ || inst.op == TACOp::NEQ ||
                   inst.op == TACOp::LT || inst.op == TACOp::LTE ||
                   inst.op == TACOp::GT || inst.op == TACOp::GTE ||
                   inst.op == TACOp::AND || inst.op == TACOp::OR ||
                   inst.op == TACOp::LOAD_ARR) {
            invalidate(inst.result);
        }
    }

    return changed;
}

bool TACOptimizer::pass_coalesce_temps(TACProgram& prog) {
    bool changed = false;
    auto& insts = prog.instructions;

    // Process per function so temp read counts are scoped to the enclosing function
    size_t i = 0;
    while (i < insts.size()) {
        if (insts[i].op != TACOp::FUNC_BEGIN) {
            i++;
            continue;
        }
        size_t fn_start = i;
        size_t fn_end = fn_start + 1;
        while (fn_end < insts.size() && insts[fn_end].op != TACOp::FUNC_END) {
            fn_end++;
        }

        std::unordered_map<std::string, int> read_counts;
        std::unordered_map<std::string, int> write_counts;
        auto count_read = [&](const std::string& s) {
            if (is_compiler_temp(s)) read_counts[s]++;
        };
        auto count_write = [&](const std::string& s) {
            if (is_compiler_temp(s)) write_counts[s]++;
        };

        for (size_t k = fn_start + 1; k < fn_end; ++k) {
            const auto& in = insts[k];
            switch (in.op) {
                case TACOp::ASSIGN:
                case TACOp::UMINUS:
                case TACOp::UPLUS:
                case TACOp::NOT:
                    count_read(in.arg1);
                    count_write(in.result);
                    break;
                case TACOp::ADD: case TACOp::SUB: case TACOp::MUL: case TACOp::DIV: case TACOp::MOD:
                case TACOp::EQ:  case TACOp::NEQ: case TACOp::LT:  case TACOp::LTE: case TACOp::GT:
                case TACOp::GTE: case TACOp::AND: case TACOp::OR:
                    count_read(in.arg1);
                    count_read(in.arg2);
                    count_write(in.result);
                    break;
                case TACOp::LOAD_ARR:
                    count_read(in.arg2);
                    count_write(in.result);
                    break;
                case TACOp::STORE_ARR:
                    count_read(in.arg1);
                    count_read(in.result);
                    break;
                case TACOp::JUMP_IF_FALSE:
                case TACOp::JUMP_IF_TRUE:
                case TACOp::PARAM:
                case TACOp::PRINT:
                case TACOp::RETURN:
                    count_read(in.arg1);
                    break;
                case TACOp::CALL:
                    count_write(in.result);
                    break;
                case TACOp::READ_ARR:
                    count_read(in.arg2);
                    break;
                default:
                    break;
            }
        }

        for (size_t k = fn_start + 1; k + 1 < fn_end; ++k) {
            auto& cur = insts[k];
            const auto& nxt = insts[k + 1];

            // Remove self-assignment x = x
            if (cur.op == TACOp::ASSIGN && cur.arg1 == cur.result) {
                cur.op = TACOp::UPLUS; // mark for removal via dummy or erase
                insts.erase(insts.begin() + static_cast<std::ptrdiff_t>(k));
                fn_end--;
                stats.dead_instructions_removed++;
                changed = true;
                break;
            }

            bool produces_to_temp =
                (cur.op == TACOp::ASSIGN || cur.op == TACOp::ADD || cur.op == TACOp::SUB ||
                 cur.op == TACOp::MUL || cur.op == TACOp::DIV || cur.op == TACOp::MOD ||
                 cur.op == TACOp::UMINUS || cur.op == TACOp::UPLUS || cur.op == TACOp::NOT ||
                 cur.op == TACOp::EQ || cur.op == TACOp::NEQ || cur.op == TACOp::LT ||
                 cur.op == TACOp::LTE || cur.op == TACOp::GT || cur.op == TACOp::GTE ||
                 cur.op == TACOp::AND || cur.op == TACOp::OR ||
                 cur.op == TACOp::LOAD_ARR || cur.op == TACOp::CALL) &&
                is_compiler_temp(cur.result);

            if (produces_to_temp &&
                nxt.op == TACOp::ASSIGN &&
                nxt.arg1 == cur.result &&
                read_counts[cur.result] == 1 &&
                write_counts[cur.result] == 1) {
                cur.result = nxt.result;
                insts.erase(insts.begin() + static_cast<std::ptrdiff_t>(k + 1));
                fn_end--;
                stats.temps_coalesced++;
                changed = true;
                break;
            }
        }

        i = fn_end + 1;
    }

    return changed;
}

bool TACOptimizer::pass_dead_and_unreachable(TACProgram& prog) {
    bool changed = false;
    auto& insts = prog.instructions;

    // 1. Remove unreachable instructions immediately after JUMP or RETURN (until LABEL or FUNC_END)
    std::vector<TACInstruction> reachable;
    reachable.reserve(insts.size());
    bool unreachable = false;
    for (const auto& inst : insts) {
        if (inst.op == TACOp::LABEL || inst.op == TACOp::FUNC_END || inst.op == TACOp::FUNC_BEGIN) {
            unreachable = false;
            reachable.push_back(inst);
            continue;
        }
        if (unreachable && inst.op != TACOp::ALLOC_VAR && inst.op != TACOp::ALLOC_ARR &&
            inst.op != TACOp::PARAM_DECL) {
            stats.dead_instructions_removed++;
            changed = true;
            continue;
        }
        reachable.push_back(inst);
        if (inst.op == TACOp::JUMP || inst.op == TACOp::RETURN) {
            unreachable = true;
        }
    }
    insts = std::move(reachable);

    // 2. Remove pure instructions writing to unread compiler temporaries within each function
    size_t i = 0;
    while (i < insts.size()) {
        if (insts[i].op != TACOp::FUNC_BEGIN) {
            i++;
            continue;
        }
        size_t fn_start = i;
        size_t fn_end = fn_start + 1;
        while (fn_end < insts.size() && insts[fn_end].op != TACOp::FUNC_END) {
            fn_end++;
        }

        std::unordered_set<std::string> used_temps;
        auto mark = [&](const std::string& s) {
            if (is_compiler_temp(s)) used_temps.insert(s);
        };
        for (size_t k = fn_start + 1; k < fn_end; ++k) {
            const auto& in = insts[k];
            switch (in.op) {
                case TACOp::ASSIGN:
                case TACOp::UMINUS:
                case TACOp::UPLUS:
                case TACOp::NOT:
                    mark(in.arg1);
                    break;
                case TACOp::ADD: case TACOp::SUB: case TACOp::MUL: case TACOp::DIV: case TACOp::MOD:
                case TACOp::EQ:  case TACOp::NEQ: case TACOp::LT:  case TACOp::LTE: case TACOp::GT:
                case TACOp::GTE: case TACOp::AND: case TACOp::OR:
                    mark(in.arg1);
                    mark(in.arg2);
                    break;
                case TACOp::LOAD_ARR:
                    mark(in.arg2);
                    break;
                case TACOp::STORE_ARR:
                    mark(in.arg1);
                    mark(in.result);
                    break;
                case TACOp::JUMP_IF_FALSE:
                case TACOp::JUMP_IF_TRUE:
                case TACOp::PARAM:
                case TACOp::PRINT:
                case TACOp::RETURN:
                    mark(in.arg1);
                    break;
                case TACOp::READ_ARR:
                    mark(in.arg2);
                    break;
                default:
                    break;
            }
        }

        for (size_t k = fn_start + 1; k < fn_end; ++k) {
            const auto& in = insts[k];
            bool pure_temp_def =
                (in.op == TACOp::ASSIGN || in.op == TACOp::ADD || in.op == TACOp::SUB ||
                 in.op == TACOp::MUL || in.op == TACOp::UMINUS || in.op == TACOp::UPLUS ||
                 in.op == TACOp::NOT || in.op == TACOp::EQ || in.op == TACOp::NEQ ||
                 in.op == TACOp::LT || in.op == TACOp::LTE || in.op == TACOp::GT ||
                 in.op == TACOp::GTE || in.op == TACOp::AND || in.op == TACOp::OR ||
                 in.op == TACOp::LOAD_ARR) &&
                is_compiler_temp(in.result) &&
                used_temps.find(in.result) == used_temps.end();

            // Also safe to eliminate DIV/MOD to dead temp if divisor is a known non-zero constant
            if (!pure_temp_def && (in.op == TACOp::DIV || in.op == TACOp::MOD) &&
                is_compiler_temp(in.result) && used_temps.find(in.result) == used_temps.end()) {
                int64_t ri = 0;
                double rf = 0.0;
                if ((is_int_literal(in.arg2, ri) && ri != 0) ||
                    (is_float_literal(in.arg2, rf) && rf != 0.0)) {
                    pure_temp_def = true;
                }
            }

            if (pure_temp_def) {
                insts.erase(insts.begin() + static_cast<std::ptrdiff_t>(k));
                fn_end--;
                stats.dead_instructions_removed++;
                changed = true;
                break;
            }
        }

        i = fn_end + 1;
    }

    return changed;
}

bool TACOptimizer::pass_jump_peephole(TACProgram& prog) {
    bool changed = false;
    auto& insts = prog.instructions;

    // 1. Fold constant conditional jumps & remove jump-to-next-label
    for (size_t i = 0; i < insts.size(); ++i) {
        if (insts[i].op == TACOp::JUMP && i + 1 < insts.size() &&
            insts[i + 1].op == TACOp::LABEL && insts[i].result == insts[i + 1].result) {
            insts.erase(insts.begin() + static_cast<std::ptrdiff_t>(i));
            stats.jumps_simplified++;
            changed = true;
            break;
        }

        if (insts[i].op == TACOp::JUMP_IF_FALSE || insts[i].op == TACOp::JUMP_IF_TRUE) {
            int64_t iv = 0;
            double dv = 0.0;
            bool known = false;
            bool truthy = false;
            if (is_int_literal(insts[i].arg1, iv)) {
                known = true;
                truthy = (iv != 0);
            } else if (is_float_literal(insts[i].arg1, dv)) {
                known = true;
                truthy = (dv != 0.0);
            }
            if (known) {
                bool takes_jump = (insts[i].op == TACOp::JUMP_IF_TRUE) ? truthy : !truthy;
                if (takes_jump) {
                    insts[i] = TACInstruction(TACOp::JUMP, "_", "_", insts[i].result);
                } else {
                    insts.erase(insts.begin() + static_cast<std::ptrdiff_t>(i));
                }
                stats.jumps_simplified++;
                changed = true;
                break;
            }
        }
    }

    // 2. Remove unreferenced labels
    std::unordered_set<std::string> target_labels;
    for (const auto& inst : insts) {
        if (inst.op == TACOp::JUMP || inst.op == TACOp::JUMP_IF_FALSE || inst.op == TACOp::JUMP_IF_TRUE) {
            target_labels.insert(inst.result);
        }
    }
    for (size_t i = 0; i < insts.size(); ++i) {
        if (insts[i].op == TACOp::LABEL && target_labels.find(insts[i].result) == target_labels.end()) {
            insts.erase(insts.begin() + static_cast<std::ptrdiff_t>(i));
            stats.jumps_simplified++;
            changed = true;
            break;
        }
    }

    return changed;
}

TACProgram TACOptimizer::optimize(const TACProgram& input) {
    stats = TACOptStats{};
    stats.original_count = input.instructions.size();

    TACProgram out = input;
    const int max_iterations = 15;
    for (int iter = 0; iter < max_iterations; ++iter) {
        stats.iterations = iter + 1;
        bool changed = false;
        changed |= pass_constant_folding(out);
        changed |= pass_algebraic_identities(out);
        changed |= pass_local_copy_const_prop(out);
        changed |= pass_coalesce_temps(out);
        changed |= pass_jump_peephole(out);
        changed |= pass_dead_and_unreachable(out);
        if (!changed) break;
    }

    stats.optimized_count = out.instructions.size();
    return out;
}
