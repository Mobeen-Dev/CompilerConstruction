#ifndef CITU_TAC_HPP
#define CITU_TAC_HPP

#include <string>
#include <vector>

enum class TACOp {
    FUNC_BEGIN,
    FUNC_END,
    PARAM_DECL,
    GLOBAL_VAR,
    GLOBAL_ARR,
    ALLOC_VAR,
    ALLOC_ARR,

    ASSIGN,
    ADD,
    SUB,
    MUL,
    DIV,
    MOD,
    UMINUS,
    UPLUS,
    NOT,

    EQ,
    NEQ,
    LT,
    LTE,
    GT,
    GTE,
    AND,
    OR,

    LOAD_ARR,
    STORE_ARR,

    LABEL,
    JUMP,
    JUMP_IF_FALSE,
    JUMP_IF_TRUE,

    PARAM,
    CALL,
    RETURN,

    PRINT,
    READ,
    READ_ARR
};

struct TACInstruction {
    TACOp op;
    std::string arg1;
    std::string arg2;
    std::string result;

    TACInstruction(TACOp o, std::string a1 = "_", std::string a2 = "_", std::string res = "_")
        : op(o), arg1(std::move(a1)), arg2(std::move(a2)), result(std::move(res)) {}
};

std::string tac_op_to_string(TACOp op);

class TACProgram {
public:
    std::vector<TACInstruction> instructions;

    void emit(TACOp op, const std::string& arg1 = "_",
              const std::string& arg2 = "_", const std::string& result = "_");

    std::string dump(bool optimized = false) const;
};

#endif // CITU_TAC_HPP
