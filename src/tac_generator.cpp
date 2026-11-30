#include "tac_generator.hpp"
#include <sstream>

std::string TACGenerator::new_temp() {
    return "t" + std::to_string(temp_counter++);
}

std::string TACGenerator::new_label(const std::string& prefix) {
    return "L_" + prefix + "_" + std::to_string(label_counter++);
}

void TACGenerator::push_scope() {
    scope_stack.emplace_back();
}

void TACGenerator::pop_scope() {
    if (scope_stack.size() > 1) {
        scope_stack.pop_back();
    }
}

std::string TACGenerator::declare_scoped_name(const std::string& name) {
    std::string tac_name = name;
    if (in_function) {
        if (used_names_in_func.count(name)) {
            int idx = ++name_disambig_counts[name];
            tac_name = name + "#" + std::to_string(idx);
        }
        used_names_in_func.insert(tac_name);
    }
    if (!scope_stack.empty()) {
        scope_stack.back()[name] = tac_name;
    }
    return tac_name;
}

std::string TACGenerator::resolve_scoped_name(const std::string& name) const {
    for (auto it = scope_stack.rbegin(); it != scope_stack.rend(); ++it) {
        auto found = it->find(name);
        if (found != it->end()) {
            return found->second;
        }
    }
    return name;
}

std::string TACGenerator::gen_expr(ExprNode* expr) {
    if (!expr) return "_";
    expr->accept(this);
    return last_value;
}

std::string TACGenerator::format_literal(const LiteralAST* lit) const {
    if (lit->literal_type == "string") {
        return "\"" + lit->value + "\"";
    }
    if (lit->literal_type == "char") {
        char c = lit->value.empty() ? '\0' : lit->value[0];
        if (c == '\n') return "'\\n'";
        if (c == '\t') return "'\\t'";
        if (c == '\r') return "'\\r'";
        if (c == '\\') return "'\\\\'";
        if (c == '\'') return "'\\''";
        return "'" + std::string(1, c) + "'";
    }
    if (lit->literal_type == "float" && lit->has_numeric_float) {
        std::ostringstream oss;
        oss << lit->numeric_float;
        std::string s = oss.str();
        if (s.find('.') == std::string::npos && s.find('e') == std::string::npos &&
            s.find('E') == std::string::npos) {
            s += ".0";
        }
        return s;
    }
    return lit->value;
}

TACProgram TACGenerator::generate(ProgramAST* ast) {
    program = TACProgram{};
    temp_counter = 0;
    label_counter = 0;
    loop_end_labels.clear();
    scope_stack.clear();
    used_names_in_func.clear();
    name_disambig_counts.clear();
    in_function = false;

    if (ast) {
        ast->accept(this);
    }
    return program;
}

void TACGenerator::visit(ProgramAST* node) {
    push_scope(); // Global scope

    // Emit global variables/arrays first, then functions
    for (const auto& decl : node->declarations) {
        if (auto* var = dynamic_cast<VarDeclAST*>(decl.get())) {
            var->accept(this);
        }
    }
    for (const auto& decl : node->declarations) {
        if (auto* fn = dynamic_cast<FuncDeclAST*>(decl.get())) {
            fn->accept(this);
        }
    }

    scope_stack.pop_back();
}

void TACGenerator::visit(VarDeclAST* node) {
    std::string tac_name = declare_scoped_name(node->name);

    if (!in_function) {
        if (node->is_array) {
            program.emit(TACOp::GLOBAL_ARR, tac_name, node->type, std::to_string(node->array_size));
        } else {
            std::string init_val = "_";
            if (node->initializer) {
                init_val = gen_expr(node->initializer.get());
            }
            program.emit(TACOp::GLOBAL_VAR, tac_name, node->type, init_val);
        }
        return;
    }

    if (node->is_array) {
        program.emit(TACOp::ALLOC_ARR, tac_name, node->type, std::to_string(node->array_size));
    } else {
        program.emit(TACOp::ALLOC_VAR, tac_name, node->type, "_");
        if (node->initializer) {
            std::string val = gen_expr(node->initializer.get());
            program.emit(TACOp::ASSIGN, val, "_", tac_name);
        }
    }
}

void TACGenerator::visit(FuncDeclAST* node) {
    in_function = true;
    used_names_in_func.clear();
    name_disambig_counts.clear();

    program.emit(TACOp::FUNC_BEGIN, node->name, node->return_type, "_");
    push_scope();

    for (const auto& p : node->parameters) {
        std::string p_name = declare_scoped_name(p.name);
        std::string p_type = p.is_array ? (p.type + "[]") : p.type;
        program.emit(TACOp::PARAM_DECL, p_name, p_type, "_");
    }

    if (node->body) {
        for (const auto& stmt : node->body->statements) {
            if (stmt) {
                stmt->accept(this);
            }
        }
    }

    pop_scope();
    program.emit(TACOp::FUNC_END, node->name, "_", "_");
    in_function = false;
}

void TACGenerator::visit(CompoundStmtAST* node) {
    push_scope();
    for (const auto& stmt : node->statements) {
        if (stmt) {
            stmt->accept(this);
        }
    }
    pop_scope();
}

void TACGenerator::visit(AssignStmtAST* node) {
    std::string rhs_val = gen_expr(node->expression.get());
    std::string target_name = resolve_scoped_name(node->target->name);

    if (node->target->index) {
        std::string idx_val = gen_expr(node->target->index.get());
        program.emit(TACOp::STORE_ARR, rhs_val, target_name, idx_val);
    } else {
        program.emit(TACOp::ASSIGN, rhs_val, "_", target_name);
    }
}

void TACGenerator::visit(IfStmtAST* node) {
    std::string cond_val = gen_expr(node->condition.get());

    if (node->else_branch.empty()) {
        std::string end_lbl = new_label("IF_END");
        program.emit(TACOp::JUMP_IF_FALSE, cond_val, "_", end_lbl);

        push_scope();
        for (const auto& s : node->then_branch) {
            if (s) s->accept(this);
        }
        pop_scope();

        program.emit(TACOp::LABEL, "_", "_", end_lbl);
    } else {
        std::string else_lbl = new_label("ELSE");
        std::string end_lbl = new_label("IF_END");

        program.emit(TACOp::JUMP_IF_FALSE, cond_val, "_", else_lbl);

        push_scope();
        for (const auto& s : node->then_branch) {
            if (s) s->accept(this);
        }
        pop_scope();

        program.emit(TACOp::JUMP, "_", "_", end_lbl);
        program.emit(TACOp::LABEL, "_", "_", else_lbl);

        push_scope();
        for (const auto& s : node->else_branch) {
            if (s) s->accept(this);
        }
        pop_scope();

        program.emit(TACOp::LABEL, "_", "_", end_lbl);
    }
}

void TACGenerator::visit(WhileStmtAST* node) {
    std::string start_lbl = new_label("LOOP_START");
    std::string end_lbl = new_label("LOOP_END");

    program.emit(TACOp::LABEL, "_", "_", start_lbl);
    std::string cond_val = gen_expr(node->condition.get());
    program.emit(TACOp::JUMP_IF_FALSE, cond_val, "_", end_lbl);

    loop_end_labels.push_back(end_lbl);
    push_scope();
    for (const auto& s : node->body) {
        if (s) s->accept(this);
    }
    pop_scope();
    loop_end_labels.pop_back();

    program.emit(TACOp::JUMP, "_", "_", start_lbl);
    program.emit(TACOp::LABEL, "_", "_", end_lbl);
}

void TACGenerator::visit(BreakStmtAST* /*node*/) {
    if (!loop_end_labels.empty()) {
        program.emit(TACOp::JUMP, "_", "_", loop_end_labels.back());
    }
}

void TACGenerator::visit(ReturnStmtAST* node) {
    if (node->value) {
        std::string val = gen_expr(node->value.get());
        program.emit(TACOp::RETURN, val, "_", "_");
    } else {
        program.emit(TACOp::RETURN, "_", "_", "_");
    }
}

void TACGenerator::visit(IOStmtAST* node) {
    if (node->is_output) {
        std::string val = gen_expr(node->expression.get());
        program.emit(TACOp::PRINT, val, "_", "_");
    } else if (node->variable) {
        std::string var_name = resolve_scoped_name(node->variable->name);
        if (node->variable->index) {
            std::string idx_val = gen_expr(node->variable->index.get());
            program.emit(TACOp::READ_ARR, var_name, idx_val, "_");
        } else {
            program.emit(TACOp::READ, "_", "_", var_name);
        }
    }
}

void TACGenerator::visit(ExprStmtAST* node) {
    if (node->expression) {
        gen_expr(node->expression.get());
    }
}

void TACGenerator::visit(BinaryExprAST* node) {
    std::string lhs = gen_expr(node->left.get());
    std::string rhs = gen_expr(node->right.get());
    std::string dst = new_temp();

    TACOp op = TACOp::ADD;
    if (node->op == "+")       op = TACOp::ADD;
    else if (node->op == "-")  op = TACOp::SUB;
    else if (node->op == "*")  op = TACOp::MUL;
    else if (node->op == "/")  op = TACOp::DIV;
    else if (node->op == "%")  op = TACOp::MOD;
    else if (node->op == "==") op = TACOp::EQ;
    else if (node->op == "!=") op = TACOp::NEQ;
    else if (node->op == "<")  op = TACOp::LT;
    else if (node->op == "<=") op = TACOp::LTE;
    else if (node->op == ">")  op = TACOp::GT;
    else if (node->op == ">=") op = TACOp::GTE;
    else if (node->op == "&&") op = TACOp::AND;
    else if (node->op == "||") op = TACOp::OR;

    program.emit(op, lhs, rhs, dst);
    last_value = dst;
}

void TACGenerator::visit(UnaryExprAST* node) {
    std::string opnd = gen_expr(node->operand.get());
    if (node->op == "+") {
        last_value = opnd;
        return;
    }
    std::string dst = new_temp();
    TACOp op = (node->op == "-") ? TACOp::UMINUS : TACOp::NOT;
    program.emit(op, opnd, "_", dst);
    last_value = dst;
}

void TACGenerator::visit(LiteralAST* node) {
    last_value = format_literal(node);
}

void TACGenerator::visit(VarRefAST* node) {
    std::string name = resolve_scoped_name(node->name);
    if (node->index) {
        std::string idx = gen_expr(node->index.get());
        std::string dst = new_temp();
        program.emit(TACOp::LOAD_ARR, name, idx, dst);
        last_value = dst;
    } else {
        last_value = name;
    }
}

void TACGenerator::visit(FuncCallAST* node) {
    std::vector<std::string> arg_vals;
    arg_vals.reserve(node->arguments.size());
    for (const auto& arg : node->arguments) {
        arg_vals.push_back(gen_expr(arg.get()));
    }
    for (const auto& val : arg_vals) {
        program.emit(TACOp::PARAM, val, "_", "_");
    }

    if (node->deduced_type == "void") {
        program.emit(TACOp::CALL, node->name, std::to_string(arg_vals.size()), "_");
        last_value = "_";
    } else {
        std::string dst = new_temp();
        program.emit(TACOp::CALL, node->name, std::to_string(arg_vals.size()), dst);
        last_value = dst;
    }
}
