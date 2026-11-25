#ifndef CITU_SEMANTIC_ANALYZER_HPP
#define CITU_SEMANTIC_ANALYZER_HPP

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_set>
#include "ast.hpp"
#include "symbol_table.hpp"

/**
 * Semantic Analyzer for Citu ASTs.
 *
 * Performs two-pass function registration + full scoped symbol resolution,
 * type deduction & widening/narrowing enforcement, array & bounds checks,
 * loop break validation, control-flow return-path analysis, and entry-point
 * verification while populating the ScopedSymbolTable for .sym emission.
 */
class SemanticAnalyzer : public ASTVisitor {
private:
    ScopedSymbolTable symtab;
    std::unordered_set<const FuncDeclAST*> valid_functions;

    bool in_function = false;
    std::string current_func_name;
    DataType current_func_return_type = DataType::VOID;
    int loop_depth = 0;
    bool had_error = false;

    // Result populated when visiting an expression node
    TypeInfo last_expr_type;

    void report_error(const std::string& msg, const SourceLocation& loc);

    // Type helpers
    static bool is_integer_type(DataType dt);
    static bool is_numeric_type(DataType dt);
    static bool is_condition_type(const TypeInfo& ti);
    static bool can_widen(DataType from, DataType to);
    static bool literal_fits_target(int64_t val, DataType target);
    static std::optional<int64_t> eval_const_int(const ExprNode* expr);
    static std::optional<double> eval_const_float(const ExprNode* expr);
    static bool is_assign_compatible(DataType target,
                                     const TypeInfo& rhs_type,
                                     const ExprNode* rhs_expr,
                                     std::string& reason);
    static DataType common_numeric_type(DataType t1, const ExprNode* e1,
                                        DataType t2, const ExprNode* e2,
                                        std::string& err);

    // Control-flow return-path analysis
    static bool all_paths_return_stmt(const StmtNode* stmt);
    static bool all_paths_return_list(const std::vector<std::unique_ptr<StmtNode>>& stmts);

    // Helpers for expression/var validation
    TypeInfo analyze_expr(ExprNode* expr);
    TypeInfo validate_lvalue_var(VarRefAST* var_ref);

public:
    bool analyze(ProgramAST* program);
    bool has_errors() const { return had_error; }
    std::string dump_symbol_table() const { return symtab.dump_sym(); }
    const ScopedSymbolTable& symbol_table() const { return symtab; }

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

#endif // CITU_SEMANTIC_ANALYZER_HPP
