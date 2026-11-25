#include "semantic_analyzer.hpp"
#include "error_reporter.hpp"

#include <limits>
#include <stdexcept>

void SemanticAnalyzer::report_error(const std::string& msg, const SourceLocation& loc) {
    ErrorReporter::instance().error(msg, loc);
    had_error = true;
}

bool SemanticAnalyzer::is_integer_type(DataType dt) {
    return dt == DataType::CHAR ||
           dt == DataType::INT16 ||
           dt == DataType::INT32 ||
           dt == DataType::UINT16 ||
           dt == DataType::UINT32;
}

bool SemanticAnalyzer::is_numeric_type(DataType dt) {
    return is_integer_type(dt) || dt == DataType::FLOAT || dt == DataType::REAL;
}

bool SemanticAnalyzer::is_condition_type(const TypeInfo& ti) {
    if (ti.base_type == DataType::UNKNOWN) return true; // Suppress cascade
    return !ti.is_array && !ti.is_function && is_numeric_type(ti.base_type);
}

bool SemanticAnalyzer::can_widen(DataType from, DataType to) {
    if (from == to) return true;
    switch (from) {
        case DataType::CHAR:
            return to == DataType::INT16 || to == DataType::INT32 ||
                   to == DataType::FLOAT || to == DataType::REAL;
        case DataType::INT16:
            return to == DataType::INT32 || to == DataType::FLOAT || to == DataType::REAL;
        case DataType::UINT16:
            return to == DataType::UINT32 || to == DataType::INT32 ||
                   to == DataType::FLOAT || to == DataType::REAL;
        case DataType::INT32:
            return to == DataType::FLOAT || to == DataType::REAL;
        case DataType::UINT32:
            return to == DataType::FLOAT || to == DataType::REAL;
        case DataType::FLOAT:
            return to == DataType::REAL;
        default:
            return false;
    }
}

bool SemanticAnalyzer::literal_fits_target(int64_t val, DataType target) {
    switch (target) {
        case DataType::INT16:  return val >= -32768 && val <= 32767;
        case DataType::UINT16: return val >= 0 && val <= 65535;
        case DataType::INT32:  return val >= -2147483648LL && val <= 2147483647LL;
        case DataType::UINT32: return val >= 0 && val <= 4294967295LL;
        case DataType::CHAR:   return val >= 0 && val <= 255;
        case DataType::FLOAT:
        case DataType::REAL:   return true;
        default:               return false;
    }
}

std::optional<int64_t> SemanticAnalyzer::eval_const_int(const ExprNode* expr) {
    if (!expr) return std::nullopt;

    if (const auto* lit = dynamic_cast<const LiteralAST*>(expr)) {
        if (lit->literal_type == "int") {
            try {
                return std::stoll(lit->value, nullptr, 0);
            } catch (const std::exception&) {
                return std::nullopt;
            }
        }
        if (lit->literal_type == "char" && !lit->value.empty()) {
            return static_cast<int64_t>(static_cast<unsigned char>(lit->value[0]));
        }
        return std::nullopt;
    }

    if (const auto* un = dynamic_cast<const UnaryExprAST*>(expr)) {
        auto v = eval_const_int(un->operand.get());
        if (!v.has_value()) return std::nullopt;
        if (un->op == "+") return *v;
        if (un->op == "-") return -(*v);
        if (un->op == "!") return (*v == 0) ? 1 : 0;
        return std::nullopt;
    }

    if (const auto* bin = dynamic_cast<const BinaryExprAST*>(expr)) {
        auto l = eval_const_int(bin->left.get());
        auto r = eval_const_int(bin->right.get());
        if (!l.has_value() || !r.has_value()) return std::nullopt;
        if (bin->op == "+")  return *l + *r;
        if (bin->op == "-")  return *l - *r;
        if (bin->op == "*")  return *l * *r;
        if (bin->op == "/")  return (*r != 0) ? std::optional<int64_t>(*l / *r) : std::nullopt;
        if (bin->op == "%")  return (*r != 0) ? std::optional<int64_t>(*l % *r) : std::nullopt;
        if (bin->op == "==") return (*l == *r) ? 1 : 0;
        if (bin->op == "!=") return (*l != *r) ? 1 : 0;
        if (bin->op == "<")  return (*l < *r) ? 1 : 0;
        if (bin->op == "<=") return (*l <= *r) ? 1 : 0;
        if (bin->op == ">")  return (*l > *r) ? 1 : 0;
        if (bin->op == ">=") return (*l >= *r) ? 1 : 0;
        if (bin->op == "&&") return (*l != 0 && *r != 0) ? 1 : 0;
        if (bin->op == "||") return (*l != 0 || *r != 0) ? 1 : 0;
    }

    return std::nullopt;
}

std::optional<double> SemanticAnalyzer::eval_const_float(const ExprNode* expr) {
    if (!expr) return std::nullopt;

    if (const auto* lit = dynamic_cast<const LiteralAST*>(expr)) {
        if (lit->literal_type == "float") {
            if (lit->has_numeric_float) {
                return lit->numeric_float;
            }
            try {
                return std::stod(lit->value);
            } catch (const std::exception&) {
                return std::nullopt;
            }
        }
        if (lit->literal_type == "int") {
            try {
                return std::stod(lit->value);
            } catch (const std::exception&) {
                return std::nullopt;
            }
        }
        return std::nullopt;
    }

    if (const auto* un = dynamic_cast<const UnaryExprAST*>(expr)) {
        auto v = eval_const_float(un->operand.get());
        if (!v.has_value()) return std::nullopt;
        if (un->op == "+") return *v;
        if (un->op == "-") return -(*v);
        return std::nullopt;
    }

    if (const auto* bin = dynamic_cast<const BinaryExprAST*>(expr)) {
        auto l = eval_const_float(bin->left.get());
        auto r = eval_const_float(bin->right.get());
        if (!l.has_value() || !r.has_value()) return std::nullopt;
        if (bin->op == "+") return *l + *r;
        if (bin->op == "-") return *l - *r;
        if (bin->op == "*") return *l * *r;
        if (bin->op == "/") return (*r != 0.0) ? std::optional<double>(*l / *r) : std::nullopt;
    }

    return std::nullopt;
}

bool SemanticAnalyzer::is_assign_compatible(DataType target,
                                            const TypeInfo& rhs_type,
                                            const ExprNode* rhs_expr,
                                            std::string& reason) {
    if (target == DataType::UNKNOWN || rhs_type.base_type == DataType::UNKNOWN) {
        return true;
    }
    if (rhs_type.is_array) {
        reason = "cannot assign whole array '" + rhs_type.to_string() + "' to scalar '" + data_type_to_string(target) + "'";
        return false;
    }
    if (rhs_type.is_function) {
        reason = "cannot assign function to '" + data_type_to_string(target) + "'";
        return false;
    }
    if (rhs_type.base_type == DataType::VOID) {
        reason = "cannot use 'void' expression where '" + data_type_to_string(target) + "' is expected";
        return false;
    }
    if (rhs_type.base_type == DataType::STRING) {
        reason = "incompatible type: cannot convert 'string' to '" + data_type_to_string(target) + "'";
        return false;
    }

    if (can_widen(rhs_type.base_type, target)) {
        return true;
    }

    // Constant integer literal adaptability for narrower/unsigned integer targets
    if (is_integer_type(rhs_type.base_type) && is_integer_type(target)) {
        auto cval = eval_const_int(rhs_expr);
        if (cval.has_value()) {
            if (literal_fits_target(*cval, target)) {
                return true;
            }
            if ((target == DataType::UINT16 || target == DataType::UINT32) && *cval < 0) {
                reason = "negative constant " + std::to_string(*cval) +
                         " cannot be assigned to unsigned type '" + data_type_to_string(target) + "'";
            } else {
                reason = "integer constant " + std::to_string(*cval) +
                         " is out of range for '" + data_type_to_string(target) + "'";
            }
            return false;
        }
    }

    reason = "narrowing or incompatible conversion from '" + data_type_to_string(rhs_type.base_type) +
             "' to '" + data_type_to_string(target) + "'";
    return false;
}

DataType SemanticAnalyzer::common_numeric_type(DataType t1, const ExprNode* e1,
                                               DataType t2, const ExprNode* e2,
                                               std::string& err) {
    if (t1 == DataType::UNKNOWN || t2 == DataType::UNKNOWN) {
        return DataType::UNKNOWN;
    }
    if (!is_numeric_type(t1) || !is_numeric_type(t2)) {
        err = "invalid non-numeric operand types '" + data_type_to_string(t1) +
              "' and '" + data_type_to_string(t2) + "'";
        return DataType::UNKNOWN;
    }

    if (t1 == t2) return t1;
    if (t1 == DataType::REAL || t2 == DataType::REAL) return DataType::REAL;
    if (t1 == DataType::FLOAT || t2 == DataType::FLOAT) return DataType::FLOAT;

    // Adapt pure integer constant literals to an integer variable's type when the literal fits
    if (is_integer_type(t1) && is_integer_type(t2)) {
        auto c2 = eval_const_int(e2);
        if (c2.has_value() && literal_fits_target(*c2, t1)) {
            return t1;
        }
        auto c1 = eval_const_int(e1);
        if (c1.has_value() && literal_fits_target(*c1, t2)) {
            return t2;
        }
    }

    if (can_widen(t1, t2)) return t2;
    if (can_widen(t2, t1)) return t1;

    // Signed/unsigned 16-bit mix fits cleanly inside int32
    if ((t1 == DataType::INT16 && t2 == DataType::UINT16) ||
        (t1 == DataType::UINT16 && t2 == DataType::INT16) ||
        (t1 == DataType::CHAR && t2 == DataType::UINT16) ||
        (t1 == DataType::UINT16 && t2 == DataType::CHAR)) {
        return DataType::INT32;
    }

    err = "incompatible signed/unsigned operands '" + data_type_to_string(t1) +
          "' and '" + data_type_to_string(t2) + "'";
    return DataType::UNKNOWN;
}

bool SemanticAnalyzer::all_paths_return_stmt(const StmtNode* stmt) {
    if (!stmt) return false;
    if (dynamic_cast<const ReturnStmtAST*>(stmt)) {
        return true;
    }
    if (const auto* comp = dynamic_cast<const CompoundStmtAST*>(stmt)) {
        return all_paths_return_list(comp->statements);
    }
    if (const auto* if_s = dynamic_cast<const IfStmtAST*>(stmt)) {
        if (if_s->else_branch.empty()) return false;
        return all_paths_return_list(if_s->then_branch) &&
               all_paths_return_list(if_s->else_branch);
    }
    // While loops may execute 0 times, so they do not guarantee return
    return false;
}

bool SemanticAnalyzer::all_paths_return_list(const std::vector<std::unique_ptr<StmtNode>>& stmts) {
    for (const auto& s : stmts) {
        if (all_paths_return_stmt(s.get())) {
            return true;
        }
    }
    return false;
}

TypeInfo SemanticAnalyzer::analyze_expr(ExprNode* expr) {
    if (!expr) return TypeInfo{DataType::UNKNOWN};
    expr->accept(this);
    return last_expr_type;
}

TypeInfo SemanticAnalyzer::validate_lvalue_var(VarRefAST* var_ref) {
    if (!var_ref) return TypeInfo{DataType::UNKNOWN};

    auto entry_opt = symtab.lookup(var_ref->name);
    if (!entry_opt.has_value()) {
        report_error("Undeclared variable '" + var_ref->name + "'", var_ref->location);
        var_ref->deduced_type = "unknown";
        return TypeInfo{DataType::UNKNOWN};
    }

    const SymbolEntry& entry = *entry_opt;
    if (entry.kind == SymbolKind::FUNCTION) {
        report_error("Cannot use function '" + var_ref->name + "' as an assignable variable", var_ref->location);
        var_ref->deduced_type = "unknown";
        return TypeInfo{DataType::UNKNOWN};
    }

    if (var_ref->index) {
        if (!entry.type.is_array) {
            report_error("Cannot index non-array variable '" + var_ref->name + "' of type '" +
                         entry.type.to_string() + "'", var_ref->location);
            analyze_expr(var_ref->index.get());
            var_ref->deduced_type = "unknown";
            return TypeInfo{DataType::UNKNOWN};
        }

        TypeInfo idx_type = analyze_expr(var_ref->index.get());
        if (idx_type.base_type != DataType::UNKNOWN) {
            if (idx_type.is_array || idx_type.is_function || !is_integer_type(idx_type.base_type)) {
                report_error("Array index for '" + var_ref->name + "' must be an integer type, got '" +
                             idx_type.to_string() + "'", var_ref->index->location);
            }
        }

        auto const_idx = eval_const_int(var_ref->index.get());
        if (const_idx.has_value()) {
            if (*const_idx < 0) {
                report_error("Array index " + std::to_string(*const_idx) + " is negative for '" +
                             var_ref->name + "'", var_ref->index->location);
            } else if (!entry.type.is_unsized_array && entry.type.array_size > 0 &&
                       *const_idx >= entry.type.array_size) {
                report_error("Array index " + std::to_string(*const_idx) + " out of bounds for '" +
                             var_ref->name + "' of size " + std::to_string(entry.type.array_size),
                             var_ref->index->location);
            }
        }

        TypeInfo elem_type{entry.type.base_type};
        var_ref->deduced_type = elem_type.to_string();
        return elem_type;
    }

    if (entry.type.is_array) {
        report_error("Array '" + var_ref->name + "' must be indexed when used as a target or value",
                     var_ref->location);
        var_ref->deduced_type = "unknown";
        return TypeInfo{DataType::UNKNOWN};
    }

    var_ref->deduced_type = entry.type.to_string();
    return entry.type;
}

bool SemanticAnalyzer::analyze(ProgramAST* program) {
    had_error = false;
    if (!program) return false;
    program->accept(this);
    return !had_error;
}

void SemanticAnalyzer::visit(ProgramAST* node) {
    valid_functions.clear();

    // Pass 1: Register all top-level function signatures so forward/mutual calls work cleanly
    for (const auto& decl : node->declarations) {
        auto* fn = dynamic_cast<FuncDeclAST*>(decl.get());
        if (!fn) continue;

        DataType ret_dt = data_type_from_string(fn->return_type);
        if (ret_dt == DataType::UNKNOWN) {
            report_error("Unknown return type '" + fn->return_type + "' for function '" + fn->name + "'",
                         fn->location);
            continue;
        }

        TypeInfo sig;
        sig.is_function = true;
        sig.base_type = ret_dt;
        sig.return_type = ret_dt;

        bool params_ok = true;
        std::unordered_set<std::string> seen_param_names;
        for (const auto& p : fn->parameters) {
            DataType p_dt = data_type_from_string(p.type);
            if (p_dt == DataType::VOID || p_dt == DataType::UNKNOWN) {
                report_error("Parameter '" + p.name + "' in function '" + fn->name +
                             "' cannot have type '" + p.type + "'", p.location);
                params_ok = false;
                continue;
            }
            if (!seen_param_names.insert(p.name).second) {
                report_error("Duplicate parameter name '" + p.name + "' in function '" + fn->name + "'",
                             p.location);
                params_ok = false;
            }
            if (p.is_array && !p.is_unsized && p.array_size <= 0) {
                report_error("Array parameter '" + p.name + "' must have a positive size", p.location);
                params_ok = false;
            }

            TypeInfo p_ti;
            p_ti.base_type = p_dt;
            p_ti.is_array = p.is_array;
            p_ti.array_size = p.array_size;
            p_ti.is_unsized_array = p.is_unsized || (p.is_array && p.array_size == 0);
            sig.param_types.push_back(p_ti);
        }

        if (!symtab.declare_function(fn->name, sig, fn->location)) {
            auto prev = symtab.lookup_local(fn->name);
            report_error("Redeclaration of function '" + fn->name + "'" +
                         (prev ? " (previously declared at line " + std::to_string(prev->line_declared) + ")" : ""),
                         fn->location);
            continue;
        }

        if (params_ok) {
            valid_functions.insert(fn);
        } else {
            // Still analyze body even if a param had an error, so remaining semantic checks run
            valid_functions.insert(fn);
        }
    }

    // Pass 2: Process global variable declarations in order and function bodies
    for (const auto& decl : node->declarations) {
        if (auto* var_decl = dynamic_cast<VarDeclAST*>(decl.get())) {
            var_decl->accept(this);
        } else if (auto* fn_decl = dynamic_cast<FuncDeclAST*>(decl.get())) {
            if (valid_functions.count(fn_decl)) {
                fn_decl->accept(this);
            }
        }
    }

    // Verify entry point 'main' exists with a valid signature
    auto main_sym = symtab.lookup("main");
    if (!main_sym.has_value() || main_sym->kind != SymbolKind::FUNCTION) {
        SourceLocation loc = node->declarations.empty()
                                 ? SourceLocation{"", 1, 1, 1, 1}
                                 : node->declarations.back()->location;
        report_error("Program must define a 'main' function", loc);
    } else {
        if (!main_sym->type.param_types.empty()) {
            report_error("'main' function must not accept parameters", main_sym->location);
        }
        if (main_sym->type.return_type != DataType::INT32 &&
            main_sym->type.return_type != DataType::VOID) {
            report_error("'main' function must return 'int32' or 'void', got '" +
                         data_type_to_string(main_sym->type.return_type) + "'",
                         main_sym->location);
        }
    }
}

void SemanticAnalyzer::visit(VarDeclAST* node) {
    DataType dt = data_type_from_string(node->type);
    if (dt == DataType::VOID || dt == DataType::UNKNOWN) {
        report_error("Variable '" + node->name + "' cannot have type '" + node->type + "'", node->location);
        return;
    }

    if (node->is_array && node->array_size <= 0) {
        report_error("Array '" + node->name + "' must have a positive size, got " +
                     std::to_string(node->array_size), node->location);
        return;
    }

    // Analyze initializer BEFORE inserting the variable so self-referential init like `int32 x medalo x;` is caught
    if (node->initializer) {
        TypeInfo init_type = analyze_expr(node->initializer.get());
        std::string reason;
        if (!is_assign_compatible(dt, init_type, node->initializer.get(), reason)) {
            report_error("Invalid initializer for '" + node->name + "': " + reason, node->initializer->location);
        }
    }

    TypeInfo ti;
    ti.base_type = dt;
    ti.is_array = node->is_array;
    ti.array_size = node->array_size;

    if (!symtab.declare_variable(node->name, ti, node->location)) {
        auto prev = symtab.lookup_local(node->name);
        report_error("Redeclaration of '" + node->name + "' in the same scope" +
                     (prev ? " (previously declared at line " + std::to_string(prev->line_declared) + ")" : ""),
                     node->location);
    }
}

void SemanticAnalyzer::visit(FuncDeclAST* node) {
    symtab.enter_scope("FUNCTION: " + node->name, true);

    in_function = true;
    current_func_name = node->name;
    current_func_return_type = data_type_from_string(node->return_type);
    int saved_loop_depth = loop_depth;
    loop_depth = 0;

    // Insert parameters into function scope (Scope Level 1)
    for (const auto& p : node->parameters) {
        DataType p_dt = data_type_from_string(p.type);
        if (p_dt == DataType::VOID || p_dt == DataType::UNKNOWN) {
            continue; // Already reported in Pass 1
        }
        TypeInfo p_ti;
        p_ti.base_type = p_dt;
        p_ti.is_array = p.is_array;
        p_ti.array_size = p.array_size;
        p_ti.is_unsized_array = p.is_unsized || (p.is_array && p.array_size == 0);
        // Duplicate param names already reported in Pass 1
        symtab.declare_parameter(p.name, p_ti, p.location);
    }

    // Visit body statements directly in the function scope (level 1) so locals share level 1 with parameters
    if (node->body) {
        for (const auto& stmt : node->body->statements) {
            if (stmt) {
                stmt->accept(this);
            }
        }
    }

    if (current_func_return_type != DataType::VOID && current_func_return_type != DataType::UNKNOWN) {
        if (!node->body || !all_paths_return_stmt(node->body.get())) {
            report_error("Non-void function '" + node->name + "' (returning '" + node->return_type +
                         "') does not return a value on all control paths", node->location);
        }
    }

    loop_depth = saved_loop_depth;
    in_function = false;
    current_func_name.clear();
    current_func_return_type = DataType::VOID;

    symtab.exit_scope();
}

void SemanticAnalyzer::visit(CompoundStmtAST* node) {
    symtab.enter_scope("BLOCK: shro...khatam", false);
    for (const auto& stmt : node->statements) {
        if (stmt) {
            stmt->accept(this);
        }
    }
    symtab.exit_scope();
}

void SemanticAnalyzer::visit(AssignStmtAST* node) {
    TypeInfo target_type = validate_lvalue_var(node->target.get());
    TypeInfo expr_type = analyze_expr(node->expression.get());

    if (target_type.base_type != DataType::UNKNOWN && expr_type.base_type != DataType::UNKNOWN) {
        std::string reason;
        if (!is_assign_compatible(target_type.base_type, expr_type, node->expression.get(), reason)) {
            report_error("Assignment error: " + reason, node->location);
        }
    }
}

void SemanticAnalyzer::visit(IfStmtAST* node) {
    TypeInfo cond_type = analyze_expr(node->condition.get());
    if (!is_condition_type(cond_type)) {
        report_error("Condition in 'agar' statement must be a scalar numeric expression, got '" +
                     cond_type.to_string() + "'", node->condition->location);
    }

    symtab.enter_scope("BLOCK: agar then", false);
    for (const auto& s : node->then_branch) {
        if (s) s->accept(this);
    }
    symtab.exit_scope();

    if (!node->else_branch.empty()) {
        symtab.enter_scope("BLOCK: magar else", false);
        for (const auto& s : node->else_branch) {
            if (s) s->accept(this);
        }
        symtab.exit_scope();
    }
}

void SemanticAnalyzer::visit(WhileStmtAST* node) {
    TypeInfo cond_type = analyze_expr(node->condition.get());
    if (!is_condition_type(cond_type)) {
        report_error("Condition in 'jabtak' loop must be a scalar numeric expression, got '" +
                     cond_type.to_string() + "'", node->condition->location);
    }

    loop_depth++;
    symtab.enter_scope("BLOCK: jabtak loop", false);
    for (const auto& s : node->body) {
        if (s) s->accept(this);
    }
    symtab.exit_scope();
    loop_depth--;
}

void SemanticAnalyzer::visit(BreakStmtAST* node) {
    if (loop_depth <= 0) {
        report_error("'nikal' (break) statement used outside of a 'jabtak' loop", node->location);
    }
}

void SemanticAnalyzer::visit(ReturnStmtAST* node) {
    if (!in_function) {
        report_error("'wapis' (return) statement used outside of a function", node->location);
        return;
    }

    if (current_func_return_type == DataType::VOID) {
        if (node->value) {
            analyze_expr(node->value.get());
            report_error("Void function '" + current_func_name + "' cannot return a value", node->location);
        }
        return;
    }

    if (!node->value) {
        report_error("Non-void function '" + current_func_name + "' must return a value of type '" +
                     data_type_to_string(current_func_return_type) + "'", node->location);
        return;
    }

    TypeInfo ret_type = analyze_expr(node->value.get());
    std::string reason;
    if (!is_assign_compatible(current_func_return_type, ret_type, node->value.get(), reason)) {
        report_error("Invalid return type in function '" + current_func_name + "': " + reason,
                     node->location);
    }
}

void SemanticAnalyzer::visit(IOStmtAST* node) {
    if (node->is_output) {
        if (!node->expression) return;
        TypeInfo out_type = analyze_expr(node->expression.get());
        if (out_type.base_type != DataType::UNKNOWN) {
            if (out_type.base_type == DataType::VOID || out_type.is_array || out_type.is_function) {
                report_error("Cannot output expression of type '" + out_type.to_string() +
                             "' with 'dikhao'", node->expression->location);
            }
        }
    } else {
        if (!node->variable) return;
        validate_lvalue_var(node->variable.get());
    }
}

void SemanticAnalyzer::visit(ExprStmtAST* node) {
    if (node->expression) {
        analyze_expr(node->expression.get());
    }
}

void SemanticAnalyzer::visit(BinaryExprAST* node) {
    TypeInfo lhs = analyze_expr(node->left.get());
    TypeInfo rhs = analyze_expr(node->right.get());

    if (lhs.base_type == DataType::UNKNOWN || rhs.base_type == DataType::UNKNOWN) {
        node->deduced_type = "unknown";
        last_expr_type = TypeInfo{DataType::UNKNOWN};
        return;
    }

    if (lhs.is_array || lhs.is_function || rhs.is_array || rhs.is_function) {
        report_error("Operator '" + node->op + "' cannot be applied to '" + lhs.to_string() +
                     "' and '" + rhs.to_string() + "'", node->location);
        node->deduced_type = "unknown";
        last_expr_type = TypeInfo{DataType::UNKNOWN};
        return;
    }

    if (node->op == "&&" || node->op == "||") {
        if (!is_condition_type(lhs) || !is_condition_type(rhs)) {
            report_error("Logical operator '" + node->op + "' requires scalar numeric operands, got '" +
                         lhs.to_string() + "' and '" + rhs.to_string() + "'", node->location);
            node->deduced_type = "unknown";
            last_expr_type = TypeInfo{DataType::UNKNOWN};
            return;
        }
        node->deduced_type = "int32";
        last_expr_type = TypeInfo{DataType::INT32};
        return;
    }

    if (node->op == "%") {
        if (!is_integer_type(lhs.base_type) || !is_integer_type(rhs.base_type)) {
            report_error("Modulo operator '%' requires integer operands, got '" +
                         lhs.to_string() + "' and '" + rhs.to_string() + "'", node->location);
            node->deduced_type = "unknown";
            last_expr_type = TypeInfo{DataType::UNKNOWN};
            return;
        }
        auto r_int = eval_const_int(node->right.get());
        if (r_int.has_value() && *r_int == 0) {
            report_error("Modulo by zero in constant expression", node->right->location);
        }
        std::string err;
        DataType res = common_numeric_type(lhs.base_type, node->left.get(),
                                           rhs.base_type, node->right.get(), err);
        if (res == DataType::UNKNOWN && !err.empty()) {
            report_error("In operator '%': " + err, node->location);
        }
        node->deduced_type = data_type_to_string(res);
        last_expr_type = TypeInfo{res};
        return;
    }

    if (node->op == "==" || node->op == "!=" ||
        node->op == "<" || node->op == "<=" || node->op == ">" || node->op == ">=") {
        std::string err;
        DataType common = common_numeric_type(lhs.base_type, node->left.get(),
                                              rhs.base_type, node->right.get(), err);
        if (common == DataType::UNKNOWN && !err.empty()) {
            report_error("In comparison '" + node->op + "': " + err, node->location);
            node->deduced_type = "unknown";
            last_expr_type = TypeInfo{DataType::UNKNOWN};
            return;
        }
        node->deduced_type = "int32";
        last_expr_type = TypeInfo{DataType::INT32};
        return;
    }

    // Arithmetic +, -, *, /
    if (node->op == "/") {
        auto r_int = eval_const_int(node->right.get());
        auto r_flt = eval_const_float(node->right.get());
        if ((r_int.has_value() && *r_int == 0) || (r_flt.has_value() && *r_flt == 0.0)) {
            report_error("Division by zero in constant expression", node->right->location);
        }
    }

    std::string err;
    DataType res = common_numeric_type(lhs.base_type, node->left.get(),
                                       rhs.base_type, node->right.get(), err);
    if (res == DataType::UNKNOWN && !err.empty()) {
        report_error("In arithmetic '" + node->op + "': " + err, node->location);
    }
    node->deduced_type = data_type_to_string(res);
    last_expr_type = TypeInfo{res};
}

void SemanticAnalyzer::visit(UnaryExprAST* node) {
    TypeInfo opnd = analyze_expr(node->operand.get());
    if (opnd.base_type == DataType::UNKNOWN) {
        node->deduced_type = "unknown";
        last_expr_type = TypeInfo{DataType::UNKNOWN};
        return;
    }

    if (node->op == "!") {
        if (!is_condition_type(opnd)) {
            report_error("Logical NOT '!' cannot be applied to '" + opnd.to_string() + "'", node->location);
            node->deduced_type = "unknown";
            last_expr_type = TypeInfo{DataType::UNKNOWN};
            return;
        }
        node->deduced_type = "int32";
        last_expr_type = TypeInfo{DataType::INT32};
        return;
    }

    // Unary + or -
    if (opnd.is_array || opnd.is_function || !is_numeric_type(opnd.base_type)) {
        report_error("Unary operator '" + node->op + "' requires numeric operand, got '" +
                     opnd.to_string() + "'", node->location);
        node->deduced_type = "unknown";
        last_expr_type = TypeInfo{DataType::UNKNOWN};
        return;
    }

    if (node->op == "-" && (opnd.base_type == DataType::UINT16 || opnd.base_type == DataType::UINT32)) {
        report_error("Cannot apply unary '-' to unsigned type '" + opnd.to_string() + "'", node->location);
        node->deduced_type = "unknown";
        last_expr_type = TypeInfo{DataType::UNKNOWN};
        return;
    }

    node->deduced_type = data_type_to_string(opnd.base_type);
    last_expr_type = TypeInfo{opnd.base_type};
}

void SemanticAnalyzer::visit(LiteralAST* node) {
    DataType dt = DataType::UNKNOWN;
    if (node->literal_type == "int") {
        dt = DataType::INT32;
        try {
            int64_t v = std::stoll(node->value, nullptr, 0);
            if (v > std::numeric_limits<int32_t>::max() && v <= 4294967295LL) {
                dt = DataType::UINT32;
            }
        } catch (const std::exception&) {
            report_error("Integer literal '" + node->value + "' is out of 64-bit range", node->location);
        }
    } else if (node->literal_type == "float") {
        dt = DataType::FLOAT;
    } else if (node->literal_type == "char") {
        dt = DataType::CHAR;
    } else if (node->literal_type == "string") {
        dt = DataType::STRING;
    }

    node->deduced_type = data_type_to_string(dt);
    last_expr_type = TypeInfo{dt};
}

void SemanticAnalyzer::visit(VarRefAST* node) {
    last_expr_type = validate_lvalue_var(node);
}

void SemanticAnalyzer::visit(FuncCallAST* node) {
    auto sym_opt = symtab.lookup(node->name);
    if (!sym_opt.has_value()) {
        report_error("Call to undeclared function '" + node->name + "'", node->location);
        for (const auto& arg : node->arguments) {
            analyze_expr(arg.get());
        }
        node->deduced_type = "unknown";
        last_expr_type = TypeInfo{DataType::UNKNOWN};
        return;
    }

    const SymbolEntry& fn = *sym_opt;
    if (fn.kind != SymbolKind::FUNCTION) {
        report_error("'" + node->name + "' is a variable, not a function", node->location);
        for (const auto& arg : node->arguments) {
            analyze_expr(arg.get());
        }
        node->deduced_type = "unknown";
        last_expr_type = TypeInfo{DataType::UNKNOWN};
        return;
    }

    const auto& params = fn.type.param_types;
    if (node->arguments.size() != params.size()) {
        report_error("Function '" + node->name + "' expects " + std::to_string(params.size()) +
                     " argument(s), but got " + std::to_string(node->arguments.size()),
                     node->location);
        for (const auto& arg : node->arguments) {
            analyze_expr(arg.get());
        }
    } else {
        for (size_t i = 0; i < params.size(); ++i) {
            const TypeInfo& expected = params[i];
            ExprNode* arg_expr = node->arguments[i].get();

            if (expected.is_array) {
                auto* arg_var = dynamic_cast<VarRefAST*>(arg_expr);
                if (!arg_var || arg_var->index != nullptr) {
                    TypeInfo got = analyze_expr(arg_expr);
                    report_error("Argument " + std::to_string(i + 1) + " of '" + node->name +
                                 "' expects array '" + expected.to_string() + "', got '" +
                                 got.to_string() + "'", arg_expr->location);
                    continue;
                }

                auto arg_sym = symtab.lookup(arg_var->name);
                if (!arg_sym.has_value()) {
                    report_error("Undeclared array argument '" + arg_var->name + "'", arg_var->location);
                    arg_var->deduced_type = "unknown";
                    continue;
                }
                if (!arg_sym->type.is_array) {
                    report_error("Argument " + std::to_string(i + 1) + " of '" + node->name +
                                 "' expects array '" + expected.to_string() + "', got scalar '" +
                                 arg_sym->type.to_string() + "'", arg_var->location);
                    arg_var->deduced_type = arg_sym->type.to_string();
                    continue;
                }
                if (arg_sym->type.base_type != expected.base_type) {
                    report_error("Array element type mismatch in argument " + std::to_string(i + 1) +
                                 " of '" + node->name + "': expected '" + expected.to_string() +
                                 "', got '" + arg_sym->type.to_string() + "'", arg_var->location);
                } else if (!expected.is_unsized_array && !arg_sym->type.is_unsized_array &&
                           expected.array_size > 0 && arg_sym->type.array_size > 0 &&
                           expected.array_size != arg_sym->type.array_size) {
                    report_error("Array size mismatch in argument " + std::to_string(i + 1) +
                                 " of '" + node->name + "': expected '" + expected.to_string() +
                                 "', got '" + arg_sym->type.to_string() + "'", arg_var->location);
                }
                arg_var->deduced_type = arg_sym->type.to_string();
            } else {
                TypeInfo arg_type = analyze_expr(arg_expr);
                std::string reason;
                if (!is_assign_compatible(expected.base_type, arg_type, arg_expr, reason)) {
                    report_error("Type mismatch for argument " + std::to_string(i + 1) +
                                 " of '" + node->name + "': " + reason, arg_expr->location);
                }
            }
        }
    }

    node->deduced_type = data_type_to_string(fn.type.return_type);
    last_expr_type = TypeInfo{fn.type.return_type};
}
