#ifndef CITU_TAC_VM_HPP
#define CITU_TAC_VM_HPP

#include <cstdint>
#include <iostream>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
#include "tac.hpp"

struct RuntimeValue {
    enum class Kind { INT, FLOAT, STRING, ARRAY };
    Kind kind = Kind::INT;
    int64_t i_val = 0;
    double f_val = 0.0;
    std::string s_val;
    std::shared_ptr<std::vector<RuntimeValue>> arr_ptr;
    std::string elem_type;
};

struct TACRunResult {
    bool success = false;
    int64_t exit_code = 0;
    std::string error_message;
};

/**
 * Stack-frame interpreter for Citu Three-Address Code (TAC) quadruples.
 *
 * Executes .tac programs directly for end-to-end runtime verification of
 * arithmetic, control flow, recursion, array mutations, and dikhao/parho I/O.
 */
class TACVM {
private:
    struct VarSlot {
        std::string declared_type;
        RuntimeValue val;
    };

    struct CallFrame {
        std::unordered_map<std::string, VarSlot> locals;
        std::vector<RuntimeValue> incoming_args;
        size_t next_arg_idx = 0;
        size_t return_pc = 0;
        std::string return_dest = "_";
    };

    std::unordered_map<std::string, VarSlot> globals;
    std::vector<CallFrame> frames;
    std::vector<RuntimeValue> pending_params;

    static RuntimeValue cast_to_type(const RuntimeValue& v, const std::string& type_name);
    static double as_double(const RuntimeValue& v);
    static int64_t as_int(const RuntimeValue& v);
    static bool is_truthy(const RuntimeValue& v);
    static std::string unescape_string(const std::string& raw);
    static char parse_char_literal(const std::string& raw);

    bool resolve_var_slot(const std::string& name, VarSlot*& out_slot);
    RuntimeValue eval_operand(const std::string& operand, std::string* out_declared_type = nullptr);
    void assign_var(const std::string& name, const RuntimeValue& val);

public:
    TACRunResult execute(const TACProgram& prog,
                         std::istream& in = std::cin,
                         std::ostream& out = std::cout,
                         size_t max_steps = 2000000);
};

#endif // CITU_TAC_VM_HPP
