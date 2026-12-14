#include "tac_optimizer.hpp"

#include <algorithm>
#include <cctype>
#include <limits>
#include <map>
#include <queue>
#include <set>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace {

// Helper to extract read and written variable operands of any TACInstruction
void get_rw_vars(const TACInstruction& in,
                 std::vector<std::string>& reads,
                 std::string& write,
                 bool& is_pure_write,
                 bool& has_side_effect) {
    reads.clear();
    write.clear();
    is_pure_write = false;
    has_side_effect = false;

    switch (in.op) {
        case TACOp::ASSIGN:
        case TACOp::UMINUS:
        case TACOp::UPLUS:
        case TACOp::NOT:
            reads.push_back(in.arg1);
            write = in.result;
            is_pure_write = true;
            break;

        case TACOp::ADD:
        case TACOp::SUB:
        case TACOp::MUL:
        case TACOp::EQ:
        case TACOp::NEQ:
        case TACOp::LT:
        case TACOp::LTE:
        case TACOp::GT:
        case TACOp::GTE:
        case TACOp::AND:
        case TACOp::OR:
            reads.push_back(in.arg1);
            reads.push_back(in.arg2);
            write = in.result;
            is_pure_write = true;
            break;

        case TACOp::DIV:
        case TACOp::MOD:
            reads.push_back(in.arg1);
            reads.push_back(in.arg2);
            write = in.result;
            // Pure only if divisor is a known non-zero constant; checked by caller when needed
            is_pure_write = false;
            break;

        case TACOp::LOAD_ARR:
            reads.push_back(in.arg1);
            reads.push_back(in.arg2);
            write = in.result;
            is_pure_write = true;
            break;

        case TACOp::STORE_ARR:
            reads.push_back(in.arg1);
            reads.push_back(in.arg2);
            reads.push_back(in.result);
            has_side_effect = true;
            break;

        case TACOp::JUMP_IF_FALSE:
        case TACOp::JUMP_IF_TRUE:
        case TACOp::PARAM:
        case TACOp::PRINT:
            reads.push_back(in.arg1);
            if (in.op == TACOp::PARAM || in.op == TACOp::PRINT) {
                has_side_effect = true;
            }
            break;

        case TACOp::RETURN:
            if (in.arg1 != "_") reads.push_back(in.arg1);
            has_side_effect = true;
            break;

        case TACOp::CALL:
            if (in.result != "_") write = in.result;
            has_side_effect = true;
            break;

        case TACOp::READ:
            write = in.result;
            has_side_effect = true;
            break;

        case TACOp::READ_ARR:
            reads.push_back(in.arg1);
            reads.push_back(in.arg2);
            has_side_effect = true;
            break;

        default:
            break;
    }
}

struct CFGBlock {
    int id = 0;
    std::string label;
    std::vector<TACInstruction> insts;
    std::vector<int> preds;
    std::vector<int> succs;
};

struct FunctionCFG {
    std::string name;
    TACInstruction func_begin{TACOp::FUNC_BEGIN};
    TACInstruction func_end{TACOp::FUNC_END};
    std::vector<TACInstruction> decls; // PARAM_DECL, ALLOC_VAR, ALLOC_ARR hoisted at function entry
    std::vector<CFGBlock> blocks;
    std::unordered_map<std::string, int> label_to_block;
};

FunctionCFG build_function_cfg(const std::vector<TACInstruction>& func_insts) {
    FunctionCFG cfg;
    cfg.func_begin = func_insts.front();
    cfg.name = cfg.func_begin.arg1;
    cfg.func_end = func_insts.back();

    // Collect body instructions (everything between FUNC_BEGIN and FUNC_END)
    // Keep PARAM_DECL at top as decls; keep ALLOC_VAR/ALLOC_ARR in decls so moving blocks/LICM never skips an allocation
    std::vector<TACInstruction> body;
    for (size_t i = 1; i + 1 < func_insts.size(); ++i) {
        const auto& in = func_insts[i];
        if (in.op == TACOp::PARAM_DECL || in.op == TACOp::ALLOC_VAR || in.op == TACOp::ALLOC_ARR) {
            cfg.decls.push_back(in);
        } else {
            body.push_back(in);
        }
    }

    if (body.empty()) {
        CFGBlock empty_b;
        empty_b.id = 0;
        cfg.blocks.push_back(std::move(empty_b));
        return cfg;
    }

    // Identify block leaders
    std::vector<bool> is_leader(body.size(), false);
    is_leader[0] = true;
    for (size_t i = 0; i < body.size(); ++i) {
        if (body[i].op == TACOp::LABEL) {
            is_leader[i] = true;
        } else if (body[i].op == TACOp::JUMP || body[i].op == TACOp::JUMP_IF_FALSE ||
                   body[i].op == TACOp::JUMP_IF_TRUE || body[i].op == TACOp::RETURN) {
            if (i + 1 < body.size()) is_leader[i + 1] = true;
        }
    }

    for (size_t i = 0; i < body.size(); ++i) {
        if (is_leader[i]) {
            CFGBlock blk;
            blk.id = static_cast<int>(cfg.blocks.size());
            if (body[i].op == TACOp::LABEL) {
                blk.label = body[i].result;
                cfg.label_to_block[blk.label] = blk.id;
            }
            cfg.blocks.push_back(std::move(blk));
        }
        cfg.blocks.back().insts.push_back(body[i]);
    }

    // Connect CFG edges
    auto add_edge = [&](int from, int to) {
        if (from < 0 || to < 0 || from >= static_cast<int>(cfg.blocks.size()) ||
            to >= static_cast<int>(cfg.blocks.size())) return;
        auto& s = cfg.blocks[from].succs;
        if (std::find(s.begin(), s.end(), to) == s.end()) s.push_back(to);
        auto& p = cfg.blocks[to].preds;
        if (std::find(p.begin(), p.end(), from) == p.end()) p.push_back(from);
    };

    for (size_t b = 0; b < cfg.blocks.size(); ++b) {
        const auto& insts = cfg.blocks[b].insts;
        if (insts.empty()) {
            if (b + 1 < cfg.blocks.size()) add_edge(static_cast<int>(b), static_cast<int>(b + 1));
            continue;
        }
        const auto& last = insts.back();
        if (last.op == TACOp::JUMP) {
            auto it = cfg.label_to_block.find(last.result);
            if (it != cfg.label_to_block.end()) add_edge(static_cast<int>(b), it->second);
        } else if (last.op == TACOp::JUMP_IF_FALSE || last.op == TACOp::JUMP_IF_TRUE) {
            auto it = cfg.label_to_block.find(last.result);
            if (it != cfg.label_to_block.end()) add_edge(static_cast<int>(b), it->second);
            if (b + 1 < cfg.blocks.size()) add_edge(static_cast<int>(b), static_cast<int>(b + 1));
        } else if (last.op == TACOp::RETURN) {
            // No outgoing CFG edges
        } else {
            if (b + 1 < cfg.blocks.size()) add_edge(static_cast<int>(b), static_cast<int>(b + 1));
        }
    }

    return cfg;
}

std::vector<TACInstruction> flatten_function_cfg(const FunctionCFG& cfg) {
    std::vector<TACInstruction> out;
    out.push_back(cfg.func_begin);
    for (const auto& d : cfg.decls) out.push_back(d);
    for (const auto& b : cfg.blocks) {
        for (const auto& in : b.insts) out.push_back(in);
    }
    out.push_back(cfg.func_end);
    return out;
}

} // namespace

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

// ============================================================================
// Optimizer 1 Passes (Local / Intra-Basic-Block & Peephole)
// ============================================================================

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
                } else if (r_int && ri == 2 && !is_literal(inst.arg1)) {
                    // Strength reduction: x * 2 -> x + x
                    inst = TACInstruction(TACOp::ADD, inst.arg1, inst.arg1, inst.result);
                    stats.algebraic_simplifications++;
                    changed = true;
                } else if (l_int && li == 2 && !is_literal(inst.arg2)) {
                    inst = TACInstruction(TACOp::ADD, inst.arg2, inst.arg2, inst.result);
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

bool TACOptimizer::pass_local_cse(TACProgram& prog) {
    bool changed = false;

    struct ExprKey {
        TACOp op;
        std::string a1;
        std::string a2;
        bool operator<(const ExprKey& o) const {
            if (op != o.op) return static_cast<int>(op) < static_cast<int>(o.op);
            if (a1 != o.a1) return a1 < o.a1;
            return a2 < o.a2;
        }
    };

    std::map<ExprKey, std::string> expr_table;

    auto invalidate_var = [&](const std::string& v) {
        for (auto it = expr_table.begin(); it != expr_table.end();) {
            if (it->first.a1 == v || it->first.a2 == v || it->second == v) {
                it = expr_table.erase(it);
            } else {
                ++it;
            }
        }
    };

    for (auto& inst : prog.instructions) {
        if (inst.op == TACOp::FUNC_BEGIN || inst.op == TACOp::FUNC_END ||
            inst.op == TACOp::LABEL || inst.op == TACOp::JUMP ||
            inst.op == TACOp::JUMP_IF_FALSE || inst.op == TACOp::JUMP_IF_TRUE ||
            inst.op == TACOp::CALL || inst.op == TACOp::RETURN ||
            inst.op == TACOp::READ || inst.op == TACOp::READ_ARR) {
            expr_table.clear();
            continue;
        }

        bool is_cse_bin = (inst.op == TACOp::ADD || inst.op == TACOp::SUB ||
                           inst.op == TACOp::MUL || inst.op == TACOp::DIV ||
                           inst.op == TACOp::MOD || inst.op == TACOp::EQ ||
                           inst.op == TACOp::NEQ || inst.op == TACOp::LT ||
                           inst.op == TACOp::LTE || inst.op == TACOp::GT ||
                           inst.op == TACOp::GTE || inst.op == TACOp::AND ||
                           inst.op == TACOp::OR);
        bool is_cse_un = (inst.op == TACOp::UMINUS || inst.op == TACOp::NOT);

        if (is_cse_bin || is_cse_un) {
            // Skip DIV/MOD with non-constant or zero divisor
            if (inst.op == TACOp::DIV || inst.op == TACOp::MOD) {
                int64_t ri = 0;
                double rf = 0.0;
                if (!(is_int_literal(inst.arg2, ri) && ri != 0) &&
                    !(is_float_literal(inst.arg2, rf) && rf != 0.0)) {
                    invalidate_var(inst.result);
                    continue;
                }
            }

            std::string a1 = inst.arg1;
            std::string a2 = is_cse_bin ? inst.arg2 : "_";
            bool commutative = (inst.op == TACOp::ADD || inst.op == TACOp::MUL ||
                                inst.op == TACOp::EQ || inst.op == TACOp::NEQ ||
                                inst.op == TACOp::AND || inst.op == TACOp::OR);
            if (commutative && a2 < a1) std::swap(a1, a2);

            ExprKey key{inst.op, a1, a2};
            auto found = expr_table.find(key);
            if (found != expr_table.end() && found->second != inst.result) {
                std::string prev_holder = found->second;
                inst = TACInstruction(TACOp::ASSIGN, prev_holder, "_", inst.result);
                invalidate_var(inst.result);
                stats.local_cse_eliminated++;
                changed = true;
            } else {
                invalidate_var(inst.result);
                // Only record if result doesn't alias one of the inputs (safe for subsequent reuse)
                if (inst.result != a1 && inst.result != a2) {
                    expr_table[key] = inst.result;
                }
            }
            continue;
        }

        if (inst.op == TACOp::ASSIGN || inst.op == TACOp::LOAD_ARR || inst.op == TACOp::UPLUS) {
            invalidate_var(inst.result);
        }
    }

    return changed;
}

bool TACOptimizer::pass_local_copy_const_prop(TACProgram& prog) {
    bool changed = false;

    std::unordered_map<std::string, std::string> env;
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
            env.clear();
            continue;
        }

        if (inst.op == TACOp::PRINT) {
            continue;
        }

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

        if (inst.op == TACOp::ASSIGN) {
            invalidate(inst.result);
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
            std::vector<std::string> reads;
            std::string write;
            bool pure_w = false, side_eff = false;
            get_rw_vars(insts[k], reads, write, pure_w, side_eff);
            for (const auto& r : reads) count_read(r);
            if (!write.empty()) count_write(write);
        }

        for (size_t k = fn_start + 1; k + 1 < fn_end; ++k) {
            auto& cur = insts[k];
            const auto& nxt = insts[k + 1];

            if (cur.op == TACOp::ASSIGN && cur.arg1 == cur.result) {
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
        for (size_t k = fn_start + 1; k < fn_end; ++k) {
            std::vector<std::string> reads;
            std::string write;
            bool pure_w = false, side_eff = false;
            get_rw_vars(insts[k], reads, write, pure_w, side_eff);
            for (const auto& r : reads) {
                if (is_compiler_temp(r)) used_temps.insert(r);
            }
        }

        for (size_t k = fn_start + 1; k < fn_end; ++k) {
            const auto& in = insts[k];
            std::vector<std::string> reads;
            std::string write;
            bool pure_w = false, side_eff = false;
            get_rw_vars(in, reads, write, pure_w, side_eff);

            bool safe_div_temp = false;
            if ((in.op == TACOp::DIV || in.op == TACOp::MOD) && is_compiler_temp(write)) {
                int64_t ri = 0;
                double rf = 0.0;
                if ((is_int_literal(in.arg2, ri) && ri != 0) ||
                    (is_float_literal(in.arg2, rf) && rf != 0.0)) {
                    safe_div_temp = true;
                }
            }

            if ((pure_w || safe_div_temp) && is_compiler_temp(write) &&
                used_temps.find(write) == used_temps.end()) {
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

// ============================================================================
// Optimizer 2 Passes (CFG Global Dataflow, Liveness DCE, LICM, Jump Threading)
// ============================================================================

bool TACOptimizer::pass_jump_threading(TACProgram& prog) {
    bool changed = false;
    auto& insts = prog.instructions;

    // Map each label L -> immediate unconditional JUMP target if L's first non-label instruction is JUMP L2
    std::unordered_map<std::string, std::string> forward_target;
    for (size_t i = 0; i + 1 < insts.size(); ++i) {
        if (insts[i].op == TACOp::LABEL && insts[i + 1].op == TACOp::JUMP) {
            if (insts[i].result != insts[i + 1].result) {
                forward_target[insts[i].result] = insts[i + 1].result;
            }
        }
    }

    for (auto& inst : insts) {
        if (inst.op == TACOp::JUMP || inst.op == TACOp::JUMP_IF_FALSE || inst.op == TACOp::JUMP_IF_TRUE) {
            std::string cur = inst.result;
            std::unordered_set<std::string> visited{cur};
            while (true) {
                auto it = forward_target.find(cur);
                if (it == forward_target.end() || visited.count(it->second)) break;
                cur = it->second;
                visited.insert(cur);
            }
            if (cur != inst.result) {
                inst.result = cur;
                stats.jumps_threaded++;
                changed = true;
            }
        }
    }

    return changed;
}

bool TACOptimizer::pass_global_const_prop(TACProgram& prog) {
    bool changed = false;
    std::vector<TACInstruction> rebuilt;
    rebuilt.reserve(prog.instructions.size());

    // Collect global variable names (never propagated across CALL/block boundaries conservatively)
    std::unordered_set<std::string> globals;
    for (const auto& in : prog.instructions) {
        if (in.op == TACOp::GLOBAL_VAR || in.op == TACOp::GLOBAL_ARR) {
            globals.insert(in.arg1);
        }
    }

    struct LatticeVal {
        enum Kind { UNDEF, CONST, NAC } kind = UNDEF;
        std::string lit;
        bool operator==(const LatticeVal& o) const {
            return kind == o.kind && (kind != CONST || lit == o.lit);
        }
        bool operator!=(const LatticeVal& o) const { return !(*this == o); }
    };

    auto meet = [](const LatticeVal& a, const LatticeVal& b) -> LatticeVal {
        if (a.kind == LatticeVal::UNDEF) return b;
        if (b.kind == LatticeVal::UNDEF) return a;
        if (a.kind == LatticeVal::CONST && b.kind == LatticeVal::CONST && a.lit == b.lit) return a;
        return LatticeVal{LatticeVal::NAC, ""};
    };

    size_t idx = 0;
    while (idx < prog.instructions.size()) {
        if (prog.instructions[idx].op != TACOp::FUNC_BEGIN) {
            rebuilt.push_back(prog.instructions[idx++]);
            continue;
        }
        size_t fn_end = idx + 1;
        while (fn_end < prog.instructions.size() && prog.instructions[fn_end].op != TACOp::FUNC_END) {
            fn_end++;
        }
        std::vector<TACInstruction> fn_slice(
            prog.instructions.begin() + static_cast<std::ptrdiff_t>(idx),
            prog.instructions.begin() + static_cast<std::ptrdiff_t>(fn_end + 1));
        FunctionCFG cfg = build_function_cfg(fn_slice);

        // Identify int32/real locals and compiler temps safe for global constant propagation
        std::unordered_set<std::string> prop_eligible;
        for (const auto& d : cfg.decls) {
            if (d.op == TACOp::ALLOC_VAR && (d.arg2 == "int32" || d.arg2 == "real")) {
                prop_eligible.insert(d.arg1);
            }
        }

        size_t nb = cfg.blocks.size();
        using StateMap = std::unordered_map<std::string, LatticeVal>;
        std::vector<StateMap> in_state(nb), out_state(nb);

        auto transfer_inst = [&](const TACInstruction& in, StateMap& st) {
            if (in.op == TACOp::CALL || in.op == TACOp::READ || in.op == TACOp::READ_ARR) {
                for (const auto& g : globals) st[g] = LatticeVal{LatticeVal::NAC, ""};
                if (in.op == TACOp::CALL && in.result != "_") st[in.result] = LatticeVal{LatticeVal::NAC, ""};
                if (in.op == TACOp::READ) st[in.result] = LatticeVal{LatticeVal::NAC, ""};
                return;
            }
            if (in.op == TACOp::ASSIGN) {
                if (is_literal(in.arg1)) {
                    if (is_compiler_temp(in.result) || prop_eligible.count(in.result)) {
                        st[in.result] = LatticeVal{LatticeVal::CONST, in.arg1};
                    } else {
                        st[in.result] = LatticeVal{LatticeVal::NAC, ""};
                    }
                } else {
                    auto it = st.find(in.arg1);
                    if (it != st.end() && it->second.kind == LatticeVal::CONST &&
                        (is_compiler_temp(in.result) || prop_eligible.count(in.result))) {
                        st[in.result] = it->second;
                    } else {
                        st[in.result] = LatticeVal{LatticeVal::NAC, ""};
                    }
                }
                return;
            }
            std::vector<std::string> reads;
            std::string write;
            bool pure_w = false, side_eff = false;
            get_rw_vars(in, reads, write, pure_w, side_eff);
            if (!write.empty()) {
                st[write] = LatticeVal{LatticeVal::NAC, ""};
            }
        };

        bool df_changed = true;
        while (df_changed) {
            df_changed = false;
            for (size_t b = 0; b < nb; ++b) {
                StateMap new_in;
                if (b == 0) {
                    // Entry block: params and globals start as NAC
                    for (const auto& d : cfg.decls) {
                        if (d.op == TACOp::PARAM_DECL) new_in[d.arg1] = LatticeVal{LatticeVal::NAC, ""};
                    }
                    for (const auto& g : globals) new_in[g] = LatticeVal{LatticeVal::NAC, ""};
                } else {
                    for (int p : cfg.blocks[b].preds) {
                        for (const auto& kv : out_state[static_cast<size_t>(p)]) {
                            new_in[kv.first] = meet(new_in[kv.first], kv.second);
                        }
                    }
                }
                in_state[b] = std::move(new_in);

                StateMap cur = in_state[b];
                for (const auto& in : cfg.blocks[b].insts) {
                    transfer_inst(in, cur);
                }
                if (cur != out_state[b]) {
                    out_state[b] = std::move(cur);
                    df_changed = true;
                }
            }
        }

        // Rewrite constant reads using converged dataflow state
        for (size_t b = 0; b < nb; ++b) {
            StateMap cur = in_state[b];
            for (auto& in : cfg.blocks[b].insts) {
                auto try_rep = [&](std::string& op) {
                    if (is_literal(op) || globals.count(op)) return;
                    if (!is_compiler_temp(op) && !prop_eligible.count(op)) return;
                    auto it = cur.find(op);
                    if (it != cur.end() && it->second.kind == LatticeVal::CONST && it->second.lit != op) {
                        op = it->second.lit;
                        stats.global_const_propagated++;
                        changed = true;
                    }
                };

                if (in.op != TACOp::PRINT) {
                    if (in.op == TACOp::ASSIGN || in.op == TACOp::UMINUS || in.op == TACOp::UPLUS ||
                        in.op == TACOp::NOT || in.op == TACOp::PARAM ||
                        in.op == TACOp::JUMP_IF_FALSE || in.op == TACOp::JUMP_IF_TRUE ||
                        (in.op == TACOp::RETURN && in.arg1 != "_")) {
                        try_rep(in.arg1);
                    } else if (in.op == TACOp::ADD || in.op == TACOp::SUB || in.op == TACOp::MUL ||
                               in.op == TACOp::DIV || in.op == TACOp::MOD || in.op == TACOp::EQ ||
                               in.op == TACOp::NEQ || in.op == TACOp::LT || in.op == TACOp::LTE ||
                               in.op == TACOp::GT || in.op == TACOp::GTE || in.op == TACOp::AND ||
                               in.op == TACOp::OR) {
                        try_rep(in.arg1);
                        try_rep(in.arg2);
                    } else if (in.op == TACOp::LOAD_ARR) {
                        try_rep(in.arg2);
                    } else if (in.op == TACOp::STORE_ARR) {
                        try_rep(in.arg1);
                        try_rep(in.result);
                    }
                }
                transfer_inst(in, cur);
            }
        }

        auto flat = flatten_function_cfg(cfg);
        rebuilt.insert(rebuilt.end(), flat.begin(), flat.end());
        idx = fn_end + 1;
    }

    prog.instructions = std::move(rebuilt);
    return changed;
}

bool TACOptimizer::pass_global_liveness_dce(TACProgram& prog) {
    bool changed = false;
    std::vector<TACInstruction> rebuilt;
    rebuilt.reserve(prog.instructions.size());

    std::unordered_set<std::string> globals;
    for (const auto& in : prog.instructions) {
        if (in.op == TACOp::GLOBAL_VAR || in.op == TACOp::GLOBAL_ARR) {
            globals.insert(in.arg1);
        }
    }

    size_t idx = 0;
    while (idx < prog.instructions.size()) {
        if (prog.instructions[idx].op != TACOp::FUNC_BEGIN) {
            rebuilt.push_back(prog.instructions[idx++]);
            continue;
        }
        size_t fn_end = idx + 1;
        while (fn_end < prog.instructions.size() && prog.instructions[fn_end].op != TACOp::FUNC_END) {
            fn_end++;
        }
        std::vector<TACInstruction> fn_slice(
            prog.instructions.begin() + static_cast<std::ptrdiff_t>(idx),
            prog.instructions.begin() + static_cast<std::ptrdiff_t>(fn_end + 1));
        FunctionCFG cfg = build_function_cfg(fn_slice);
        size_t nb = cfg.blocks.size();

        // Compute USE[B] and DEF[B]
        std::vector<std::set<std::string>> use_b(nb), def_b(nb), live_in(nb), live_out(nb);
        for (size_t b = 0; b < nb; ++b) {
            for (const auto& in : cfg.blocks[b].insts) {
                std::vector<std::string> reads;
                std::string write;
                bool pure_w = false, side_eff = false;
                get_rw_vars(in, reads, write, pure_w, side_eff);
                for (const auto& r : reads) {
                    if (!is_literal(r) && !def_b[b].count(r)) {
                        use_b[b].insert(r);
                    }
                }
                if (!write.empty()) {
                    def_b[b].insert(write);
                }
            }
        }

        // Backward liveness dataflow
        bool lv_changed = true;
        while (lv_changed) {
            lv_changed = false;
            for (int b = static_cast<int>(nb) - 1; b >= 0; --b) {
                std::set<std::string> out_s;
                for (int s : cfg.blocks[static_cast<size_t>(b)].succs) {
                    const auto& si = live_in[static_cast<size_t>(s)];
                    out_s.insert(si.begin(), si.end());
                }
                std::set<std::string> in_s = use_b[static_cast<size_t>(b)];
                for (const auto& v : out_s) {
                    if (!def_b[static_cast<size_t>(b)].count(v)) {
                        in_s.insert(v);
                    }
                }
                if (out_s != live_out[static_cast<size_t>(b)] || in_s != live_in[static_cast<size_t>(b)]) {
                    live_out[static_cast<size_t>(b)] = std::move(out_s);
                    live_in[static_cast<size_t>(b)] = std::move(in_s);
                    lv_changed = true;
                }
            }
        }

        // Eliminate dead local stores
        for (size_t b = 0; b < nb; ++b) {
            std::set<std::string> live = live_out[b];
            auto& binsts = cfg.blocks[b].insts;
            for (int k = static_cast<int>(binsts.size()) - 1; k >= 0; --k) {
                const auto& in = binsts[static_cast<size_t>(k)];
                std::vector<std::string> reads;
                std::string write;
                bool pure_w = false, side_eff = false;
                get_rw_vars(in, reads, write, pure_w, side_eff);

                bool safe_div = false;
                if (in.op == TACOp::DIV || in.op == TACOp::MOD) {
                    int64_t ri = 0;
                    double rf = 0.0;
                    if ((is_int_literal(in.arg2, ri) && ri != 0) ||
                        (is_float_literal(in.arg2, rf) && rf != 0.0)) {
                        safe_div = true;
                    }
                }

                // Never eliminate writes to globals (observable across calls)
                if ((pure_w || safe_div) && !write.empty() && !globals.count(write) &&
                    !live.count(write)) {
                    binsts.erase(binsts.begin() + k);
                    stats.global_dce_removed++;
                    changed = true;
                    continue;
                }

                if (!write.empty()) live.erase(write);
                for (const auto& r : reads) {
                    if (!is_literal(r)) live.insert(r);
                }
            }
        }

        auto flat = flatten_function_cfg(cfg);
        rebuilt.insert(rebuilt.end(), flat.begin(), flat.end());
        idx = fn_end + 1;
    }

    prog.instructions = std::move(rebuilt);
    return changed;
}

bool TACOptimizer::pass_licm(TACProgram& prog) {
    bool changed = false;
    std::vector<TACInstruction> rebuilt;
    rebuilt.reserve(prog.instructions.size());

    std::unordered_set<std::string> globals;
    for (const auto& in : prog.instructions) {
        if (in.op == TACOp::GLOBAL_VAR || in.op == TACOp::GLOBAL_ARR) {
            globals.insert(in.arg1);
        }
    }

    int licm_lbl_counter = 0;
    size_t idx = 0;
    while (idx < prog.instructions.size()) {
        if (prog.instructions[idx].op != TACOp::FUNC_BEGIN) {
            rebuilt.push_back(prog.instructions[idx++]);
            continue;
        }
        size_t fn_end = idx + 1;
        while (fn_end < prog.instructions.size() && prog.instructions[fn_end].op != TACOp::FUNC_END) {
            fn_end++;
        }
        std::vector<TACInstruction> fn_slice(
            prog.instructions.begin() + static_cast<std::ptrdiff_t>(idx),
            prog.instructions.begin() + static_cast<std::ptrdiff_t>(fn_end + 1));
        FunctionCFG cfg = build_function_cfg(fn_slice);
        int nb = static_cast<int>(cfg.blocks.size());

        // Compute dominators over reachable blocks from entry 0
        std::vector<bool> reachable(static_cast<size_t>(nb), false);
        std::queue<int> q;
        reachable[0] = true;
        q.push(0);
        while (!q.empty()) {
            int u = q.front();
            q.pop();
            for (int v : cfg.blocks[static_cast<size_t>(u)].succs) {
                if (!reachable[static_cast<size_t>(v)]) {
                    reachable[static_cast<size_t>(v)] = true;
                    q.push(v);
                }
            }
        }

        std::vector<std::set<int>> dom(static_cast<size_t>(nb));
        std::set<int> all_reach;
        for (int b = 0; b < nb; ++b) {
            if (reachable[static_cast<size_t>(b)]) all_reach.insert(b);
        }
        dom[0] = {0};
        for (int b = 1; b < nb; ++b) {
            if (reachable[static_cast<size_t>(b)]) dom[static_cast<size_t>(b)] = all_reach;
        }

        bool d_changed = true;
        while (d_changed) {
            d_changed = false;
            for (int b = 1; b < nb; ++b) {
                if (!reachable[static_cast<size_t>(b)]) continue;
                std::set<int> inter;
                bool first_pred = true;
                for (int p : cfg.blocks[static_cast<size_t>(b)].preds) {
                    if (!reachable[static_cast<size_t>(p)]) continue;
                    if (first_pred) {
                        inter = dom[static_cast<size_t>(p)];
                        first_pred = false;
                    } else {
                        std::set<int> next_inter;
                        std::set_intersection(inter.begin(), inter.end(),
                                              dom[static_cast<size_t>(p)].begin(),
                                              dom[static_cast<size_t>(p)].end(),
                                              std::inserter(next_inter, next_inter.begin()));
                        inter = std::move(next_inter);
                    }
                }
                inter.insert(b);
                if (inter != dom[static_cast<size_t>(b)]) {
                    dom[static_cast<size_t>(b)] = std::move(inter);
                    d_changed = true;
                }
            }
        }

        // Find natural loops via back-edges u -> h (where h dominates u)
        bool hoisted_in_func = false;
        for (int u = 0; u < nb && !hoisted_in_func; ++u) {
            if (!reachable[static_cast<size_t>(u)]) continue;
            for (int h : cfg.blocks[static_cast<size_t>(u)].succs) {
                if (!dom[static_cast<size_t>(u)].count(h)) continue;
                // Natural loop body = {h} U {nodes reaching u without passing h}
                std::set<int> loop_nodes{h};
                std::vector<int> stack{u};
                while (!stack.empty()) {
                    int cur = stack.back();
                    stack.pop_back();
                    if (loop_nodes.insert(cur).second) {
                        for (int p : cfg.blocks[static_cast<size_t>(cur)].preds) {
                            if (reachable[static_cast<size_t>(p)]) stack.push_back(p);
                        }
                    }
                }

                // Require at least one non-back-edge entry into header h (can insert preheader right before h)
                std::vector<int> pre_preds;
                for (int p : cfg.blocks[static_cast<size_t>(h)].preds) {
                    if (!loop_nodes.count(p)) pre_preds.push_back(p);
                }
                if (pre_preds.empty()) continue;

                // Collect all variables written or calls/arrays modified inside the loop
                std::unordered_map<std::string, int> def_counts;
                bool loop_has_call = false;
                for (int ln : loop_nodes) {
                    for (const auto& in : cfg.blocks[static_cast<size_t>(ln)].insts) {
                        if (in.op == TACOp::CALL) loop_has_call = true;
                        std::vector<std::string> reads;
                        std::string write;
                        bool pw = false, se = false;
                        get_rw_vars(in, reads, write, pw, se);
                        if (!write.empty()) def_counts[write]++;
                    }
                }
                if (loop_has_call) {
                    for (const auto& g : globals) def_counts[g] += 2;
                }

                // Find exit blocks (loop nodes with at least one successor outside the loop)
                std::vector<int> exit_nodes;
                for (int ln : loop_nodes) {
                    for (int s : cfg.blocks[static_cast<size_t>(ln)].succs) {
                        if (!loop_nodes.count(s)) {
                            exit_nodes.push_back(ln);
                            break;
                        }
                    }
                }

                // Conservatively collect variables read anywhere outside this loop
                std::unordered_set<std::string> used_outside_loop;
                for (int b_idx = 0; b_idx < nb; ++b_idx) {
                    if (loop_nodes.count(b_idx)) continue;
                    for (const auto& out_in : cfg.blocks[static_cast<size_t>(b_idx)].insts) {
                        std::vector<std::string> rds;
                        std::string wr;
                        bool pw = false, se = false;
                        get_rw_vars(out_in, rds, wr, pw, se);
                        for (const auto& r : rds) {
                            if (!is_literal(r)) used_outside_loop.insert(r);
                        }
                    }
                }

                std::vector<TACInstruction> hoisted;
                for (int ln : loop_nodes) {
                    // Must either dominate all loop exits, or write to a variable never read outside the loop
                    bool dom_all_exits = true;
                    for (int ex : exit_nodes) {
                        if (!dom[static_cast<size_t>(ex)].count(ln)) {
                            dom_all_exits = false;
                            break;
                        }
                    }

                    auto& binsts = cfg.blocks[static_cast<size_t>(ln)].insts;
                    for (size_t k = 0; k < binsts.size();) {
                        const auto& in = binsts[k];
                        std::vector<std::string> reads;
                        std::string write;
                        bool pw = false, se = false;
                        get_rw_vars(in, reads, write, pw, se);

                        // Only hoist pure scalar computations (never LOAD_ARR, CALL, PRINT, READ, STORE_ARR)
                        bool safe_pure = (in.op == TACOp::ADD || in.op == TACOp::SUB || in.op == TACOp::MUL ||
                                          in.op == TACOp::UMINUS || in.op == TACOp::UPLUS || in.op == TACOp::NOT ||
                                          in.op == TACOp::EQ || in.op == TACOp::NEQ || in.op == TACOp::LT ||
                                          in.op == TACOp::LTE || in.op == TACOp::GT || in.op == TACOp::GTE ||
                                          in.op == TACOp::AND || in.op == TACOp::OR || in.op == TACOp::ASSIGN);
                        if (!safe_pure && (in.op == TACOp::DIV || in.op == TACOp::MOD)) {
                            int64_t ri = 0;
                            double rf = 0.0;
                            if ((is_int_literal(in.arg2, ri) && ri != 0) ||
                                (is_float_literal(in.arg2, rf) && rf != 0.0)) {
                                safe_pure = true;
                            }
                        }

                        if (!safe_pure || write.empty() || globals.count(write) || def_counts[write] != 1) {
                            k++;
                            continue;
                        }
                        if (!dom_all_exits && used_outside_loop.count(write)) {
                            k++;
                            continue;
                        }

                        bool reads_invariant = true;
                        for (const auto& r : reads) {
                            if (is_literal(r)) continue;
                            if (def_counts.count(r) && def_counts[r] > 0) {
                                reads_invariant = false;
                                break;
                            }
                        }

                        // Ensure write does not collide with any read of an instruction before it in header (safe if write is temp or defined once & not read before definition in header)
                        if (reads_invariant) {
                            // Also verify write is not read BEFORE this instruction inside the loop
                            bool read_before_def = false;
                            for (size_t prev_k = 0; prev_k < k; ++prev_k) {
                                std::vector<std::string> pr;
                                std::string pw2;
                                bool p1 = false, p2 = false;
                                get_rw_vars(binsts[prev_k], pr, pw2, p1, p2);
                                if (std::find(pr.begin(), pr.end(), write) != pr.end()) {
                                    read_before_def = true;
                                    break;
                                }
                            }
                            if (read_before_def) {
                                k++;
                                continue;
                            }

                            hoisted.push_back(in);
                            binsts.erase(binsts.begin() + static_cast<std::ptrdiff_t>(k));
                            stats.licm_hoisted++;
                            changed = true;
                            hoisted_in_func = true;
                        } else {
                            k++;
                        }
                    }
                }

                if (!hoisted.empty()) {
                    // Insert preheader block immediately before header block h
                    // Redirect all non-loop predecessors of h to preheader label
                    std::string pre_lbl = "L_LICM_PRE_" + cfg.name + "_" + std::to_string(licm_lbl_counter++);
                    CFGBlock pre_blk;
                    pre_blk.id = -1;
                    pre_blk.label = pre_lbl;
                    pre_blk.insts.emplace_back(TACOp::LABEL, "_", "_", pre_lbl);
                    for (const auto& hi : hoisted) pre_blk.insts.push_back(hi);

                    std::string header_lbl = cfg.blocks[static_cast<size_t>(h)].label;
                    if (!header_lbl.empty()) {
                        for (int p : pre_preds) {
                            for (auto& pin : cfg.blocks[static_cast<size_t>(p)].insts) {
                                if ((pin.op == TACOp::JUMP || pin.op == TACOp::JUMP_IF_FALSE ||
                                     pin.op == TACOp::JUMP_IF_TRUE) && pin.result == header_lbl) {
                                    pin.result = pre_lbl;
                                }
                            }
                        }
                    }
                    cfg.blocks.insert(cfg.blocks.begin() + h, std::move(pre_blk));
                }
            }
        }

        auto flat = flatten_function_cfg(cfg);
        rebuilt.insert(rebuilt.end(), flat.begin(), flat.end());
        idx = fn_end + 1;
    }

    prog.instructions = std::move(rebuilt);
    return changed;
}

void TACOptimizer::run_o1_cycle(TACProgram& prog, bool& changed) {
    changed |= pass_constant_folding(prog);
    changed |= pass_algebraic_identities(prog);
    changed |= pass_local_cse(prog);
    changed |= pass_local_copy_const_prop(prog);
    changed |= pass_coalesce_temps(prog);
    changed |= pass_jump_peephole(prog);
    changed |= pass_dead_and_unreachable(prog);
}

void TACOptimizer::run_o2_cycle(TACProgram& prog, bool& changed) {
    changed |= pass_jump_threading(prog);
    changed |= pass_global_const_prop(prog);
    changed |= pass_global_liveness_dce(prog);
    changed |= pass_licm(prog);
}

TACProgram TACOptimizer::optimize(const TACProgram& input, OptLevel level) {
    stats = TACOptStats{};
    stats.level = level;
    stats.original_count = input.instructions.size();

    TACProgram out = input;
    const int max_iterations = 15;
    for (int iter = 0; iter < max_iterations; ++iter) {
        stats.iterations = iter + 1;
        bool changed = false;
        run_o1_cycle(out, changed);
        if (level == OptLevel::O2) {
            run_o2_cycle(out, changed);
        }
        if (!changed) break;
    }

    stats.optimized_count = out.instructions.size();
    return out;
}
