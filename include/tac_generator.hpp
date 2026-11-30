#ifndef CITU_TAC_GENERATOR_HPP
#define CITU_TAC_GENERATOR_HPP

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "ast.hpp"
#include "tac.hpp"

/**
 * Direct 1-to-1 AST-to-TAC Intermediate Code Generator.
 *
 * Translates a semantically verified Citu AST into Three-Address Code
 * quadruples (Opcode, Arg1, Arg2, Result), preserving lexical scoping
 * via disambiguated variable names when inner blocks shadow outer names.
 */
class TACGenerator : public ASTVisitor {
private:
    TACProgram program;
    int temp_counter = 0;
    int label_counter = 0;

    std::string last_value;
    std::vector<std::string> loop_end_labels;

    // Lexical scope stack for resolving shadowed variable names to unique TAC identifiers
    std::vector<std::unordered_map<std::string, std::string>> scope_stack;
    std::unordered_set<std::string> used_names_in_func;
    std::unordered_map<std::string, int> name_disambig_counts;
    bool in_function = false;

    std::string new_temp();
    std::string new_label(const std::string& prefix);

    void push_scope();
    void pop_scope();
    std::string declare_scoped_name(const std::string& name);
    std::string resolve_scoped_name(const std::string& name) const;

    std::string gen_expr(ExprNode* expr);
    std::string format_literal(const LiteralAST* lit) const;

public:
    TACProgram generate(ProgramAST* ast);

    void visit(ProgramAST* node) override;
    void visit(VarDeclAST* node) override;
    void visit(FuncDeclAST* node) override;
    void visit(CompoundStmtAST* node) override;
    void visit(AssignStmtAST* node) override;
    void visit(IfStmtAST* node) override;
    void visit(WhileStmtAST* node) override;
    void visit(BreakStmtAST* node) override;
    void visit(ReturnStmtAST* node) override;
    void visit(IOStmtAST* node) override;
    void visit(ExprStmtAST* node) override;
    void visit(BinaryExprAST* node) override;
    void visit(UnaryExprAST* node) override;
    void visit(LiteralAST* node) override;
    void visit(VarRefAST* node) override;
    void visit(FuncCallAST* node) override;
};

#endif // CITU_TAC_GENERATOR_HPP
