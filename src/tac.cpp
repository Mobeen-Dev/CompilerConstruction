#include "tac.hpp"
#include <sstream>

std::string tac_op_to_string(TACOp op) {
    switch (op) {
        case TACOp::FUNC_BEGIN:    return "FUNC_BEGIN";
        case TACOp::FUNC_END:      return "FUNC_END";
        case TACOp::PARAM_DECL:    return "PARAM_DECL";
        case TACOp::GLOBAL_VAR:    return "GLOBAL_VAR";
        case TACOp::GLOBAL_ARR:    return "GLOBAL_ARR";
        case TACOp::ALLOC_VAR:     return "ALLOC_VAR";
        case TACOp::ALLOC_ARR:     return "ALLOC_ARR";
        case TACOp::ASSIGN:        return "ASSIGN";
        case TACOp::ADD:           return "ADD";
        case TACOp::SUB:           return "SUB";
        case TACOp::MUL:           return "MUL";
        case TACOp::DIV:           return "DIV";
        case TACOp::MOD:           return "MOD";
        case TACOp::UMINUS:        return "UMINUS";
        case TACOp::UPLUS:         return "UPLUS";
        case TACOp::NOT:           return "NOT";
        case TACOp::EQ:            return "EQ";
        case TACOp::NEQ:           return "NEQ";
        case TACOp::LT:            return "LT";
        case TACOp::LTE:           return "LTE";
        case TACOp::GT:            return "GT";
        case TACOp::GTE:           return "GTE";
        case TACOp::AND:           return "AND";
        case TACOp::OR:            return "OR";
        case TACOp::LOAD_ARR:      return "LOAD_ARR";
        case TACOp::STORE_ARR:     return "STORE_ARR";
        case TACOp::LABEL:         return "LABEL";
        case TACOp::JUMP:          return "JUMP";
        case TACOp::JUMP_IF_FALSE: return "JUMP_IF_FALSE";
        case TACOp::JUMP_IF_TRUE:  return "JUMP_IF_TRUE";
        case TACOp::PARAM:         return "PARAM";
        case TACOp::CALL:          return "CALL";
        case TACOp::RETURN:        return "RETURN";
        case TACOp::PRINT:         return "PRINT";
        case TACOp::READ:          return "READ";
        case TACOp::READ_ARR:      return "READ_ARR";
    }
    return "UNKNOWN";
}

void TACProgram::emit(TACOp op, const std::string& arg1,
                      const std::string& arg2, const std::string& result) {
    instructions.emplace_back(op, arg1, arg2, result);
}

std::string TACProgram::dump(bool optimized) const {
    std::ostringstream out;
    out << "# =========================================================================================\n";
    if (optimized) {
        out << "#                    CITU OPTIMIZED THREE-ADDRESS CODE (.opt.tac)\n";
    } else {
        out << "#                         CITU THREE-ADDRESS CODE (TAC) IR\n";
    }
    out << "# =========================================================================================\n";

    bool in_func = false;
    for (const auto& inst : instructions) {
        if (inst.op == TACOp::FUNC_BEGIN) {
            if (!out.str().empty()) out << "\n";
            out << "FUNC_BEGIN " << inst.arg1 << "\n";
            in_func = true;
        } else if (inst.op == TACOp::FUNC_END) {
            out << "FUNC_END " << inst.arg1 << "\n";
            in_func = false;
        } else if (inst.op == TACOp::LABEL) {
            out << inst.result << ":\n";
        } else {
            if (in_func) out << "    ";
            out << tac_op_to_string(inst.op) << ", "
                << inst.arg1 << ", "
                << inst.arg2 << ", "
                << inst.result << "\n";
        }
    }

    return out.str();
}
