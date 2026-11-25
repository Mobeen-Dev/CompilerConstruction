#include "slr_parser.hpp"
#include "error_reporter.hpp"
#include "citu_parser.hpp"

#include <algorithm>
#include <cassert>
#include <cerrno>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>

extern int yylex();
extern int line_num;
extern int col_num;
extern int yyleng;
extern char* yytext;
extern std::string g_current_filename;

namespace {

enum ProdId {
    P_ACCEPT = 0,
    P_PROGRAM,
    P_DECL_LIST_REC,
    P_DECL_LIST_EMPTY,
    P_DECL_VAR,
    P_DECL_FUNC,
    P_TYPE_INT16,
    P_TYPE_INT32,
    P_TYPE_UINT16,
    P_TYPE_UINT32,
    P_TYPE_REAL,
    P_TYPE_FLOAT,
    P_TYPE_CHAR,
    P_TYPE_VOID,
    P_VAR_DECL_SIMPLE,
    P_VAR_DECL_ARRAY,
    P_VAR_DECL_INIT,
    P_FUNC_DECL,
    P_PARAM_LIST_NE,
    P_PARAM_LIST_EMPTY,
    P_PARAM_LIST_REC,
    P_PARAM_LIST_SINGLE,
    P_PARAM_SCALAR,
    P_PARAM_ARRAY_SIZED,
    P_PARAM_ARRAY_UNSIZED,
    P_COMPOUND,
    P_STMT_LIST_REC,
    P_STMT_LIST_EMPTY,
    P_STMT_VAR,
    P_STMT_ASSIGN,
    P_STMT_SELECT,
    P_STMT_ITER,
    P_STMT_JUMP,
    P_STMT_RETURN,
    P_STMT_IO,
    P_STMT_EXPR,
    P_STMT_COMPOUND,
    P_ASSIGN,
    P_IF,
    P_IF_ELSE,
    P_WHILE,
    P_BREAK,
    P_RETURN_VAL,
    P_RETURN_VOID,
    P_IO_DIKHAO,
    P_IO_PARHO,
    P_EXPR_STMT,
    P_EMPTY_STMT,
    P_EXPR,
    P_OR,
    P_OR_PASS,
    P_AND,
    P_AND_PASS,
    P_EQ,
    P_NEQ,
    P_EQ_PASS,
    P_LT,
    P_LTE,
    P_GT,
    P_GTE,
    P_REL_PASS,
    P_ADD,
    P_SUB,
    P_ADD_PASS,
    P_MUL,
    P_DIV,
    P_MOD,
    P_MUL_PASS,
    P_UNARY_PLUS,
    P_UNARY_MINUS,
    P_UNARY_NOT,
    P_UNARY_PASS,
    P_PRIM_VAR,
    P_PRIM_CALL,
    P_PRIM_LIT,
    P_PRIM_PAREN,
    P_VAR_SCALAR,
    P_VAR_INDEX,
    P_CALL,
    P_ARG_LIST_NE,
    P_ARG_LIST_EMPTY,
    P_ARG_LIST_REC,
    P_ARG_LIST_SINGLE,
    P_LIT_INT,
    P_LIT_FLOAT,
    P_LIT_CHAR,
    P_LIT_STRING,
    P_COUNT
};

// Semantic value stored on the SLR(1) parser stack
struct SLRValue {
    SLRToken token;
    std::string type_name;
    std::unique_ptr<ProgramAST> program;
    std::unique_ptr<ASTNode> ast_node;
    std::unique_ptr<StmtNode> stmt;
    std::unique_ptr<ExprNode> expr;
    std::unique_ptr<VarRefAST> var_ref;
    std::vector<std::unique_ptr<ASTNode>> decl_list;
    std::vector<std::unique_ptr<StmtNode>> stmt_list;
    std::vector<std::unique_ptr<ExprNode>> expr_list;
    std::vector<Parameter> param_list;
    Parameter param;
    SourceLocation loc;
};

struct SLRStackEntry {
    int state = 0;
    SLRValue val;
};

} // namespace

SLR1Parser::SLR1Parser() {
    init_grammar();
    compute_first_sets();
    compute_follow_sets();
    build_lr0_automaton();
    build_slr1_tables();
}

void SLR1Parser::add_terminal(const std::string& name, int bison_token) {
    int id = static_cast<int>(symbols.size());
    symbols.push_back(GrammarSymbol{id, name, true, bison_token});
    bison_to_sym[bison_token] = id;
    name_to_sym[name] = id;
}

int SLR1Parser::add_nonterminal(const std::string& name) {
    auto it = name_to_sym.find(name);
    if (it != name_to_sym.end()) {
        return it->second;
    }
    int id = static_cast<int>(symbols.size());
    symbols.push_back(GrammarSymbol{id, name, false, -1});
    name_to_sym[name] = id;
    return id;
}

int SLR1Parser::add_production(int lhs, const std::vector<int>& rhs) {
    int id = static_cast<int>(productions.size());
    productions.push_back(Production{id, lhs, rhs});
    return id;
}

void SLR1Parser::init_grammar() {
    symbols.clear();
    productions.clear();
    bison_to_sym.clear();
    name_to_sym.clear();

    // Terminals (must register all terminals before non-terminals)
    add_terminal("$", 0);
    eof_sym = name_to_sym["$"];

    add_terminal("jabtak", TOKEN_JABTAK);
    add_terminal("shro", TOKEN_SHRO);
    add_terminal("khatam", TOKEN_KHATAM);
    add_terminal("agar", TOKEN_AGAR);
    add_terminal("magar", TOKEN_MAGAR);
    add_terminal("nikal", TOKEN_NIKAL);
    add_terminal("medalo", TOKEN_MEDALO);
    add_terminal("wapis", TOKEN_WAPIS);
    add_terminal("dikhao", TOKEN_DIKHAO);
    add_terminal("parho", TOKEN_PARHO);

    add_terminal("int16", TOKEN_INT16);
    add_terminal("int32", TOKEN_INT32);
    add_terminal("uint16", TOKEN_UINT16);
    add_terminal("uint32", TOKEN_UINT32);
    add_terminal("real", TOKEN_REAL);
    add_terminal("float", TOKEN_FLOAT);
    add_terminal("char", TOKEN_CHAR);
    add_terminal("void", TOKEN_VOID);

    add_terminal("+", TOKEN_PLUS);
    add_terminal("-", TOKEN_MINUS);
    add_terminal("*", TOKEN_STAR);
    add_terminal("/", TOKEN_SLASH);
    add_terminal("%", TOKEN_PERCENT);
    add_terminal("==", TOKEN_EQ);
    add_terminal("!=", TOKEN_NEQ);
    add_terminal("<", TOKEN_LT);
    add_terminal("<=", TOKEN_LTE);
    add_terminal(">", TOKEN_GT);
    add_terminal(">=", TOKEN_GTE);
    add_terminal("&&", TOKEN_AND);
    add_terminal("||", TOKEN_OR);
    add_terminal("!", TOKEN_NOT);

    add_terminal("(", TOKEN_LPAREN);
    add_terminal(")", TOKEN_RPAREN);
    add_terminal("[", TOKEN_LBRACKET);
    add_terminal("]", TOKEN_RBRACKET);
    add_terminal(";", TOKEN_SEMICOLON);
    add_terminal(",", TOKEN_COMMA);

    add_terminal("INT_LITERAL", TOKEN_INT_LITERAL);
    add_terminal("FLOAT_LITERAL", TOKEN_FLOAT_LITERAL);
    add_terminal("CHAR_LITERAL", TOKEN_CHAR_LITERAL);
    add_terminal("STRING_LITERAL", TOKEN_STRING_LITERAL);
    add_terminal("IDENTIFIER", TOKEN_IDENTIFIER);

    num_terminals = static_cast<int>(symbols.size());

    // Non-terminals
    accept_sym = add_nonterminal("$accept");
    int nt_program = add_nonterminal("program");
    int nt_decl_list = add_nonterminal("declaration_list");
    int nt_decl = add_nonterminal("declaration");
    int nt_type = add_nonterminal("type_specifier");
    int nt_var_decl = add_nonterminal("var_declaration");
    int nt_func_decl = add_nonterminal("func_declaration");
    int nt_param_list = add_nonterminal("parameter_list");
    int nt_param_list_ne = add_nonterminal("parameter_list_nonempty");
    int nt_param = add_nonterminal("parameter");
    int nt_compound = add_nonterminal("compound_statement");
    int nt_stmt_list = add_nonterminal("statement_list");
    int nt_stmt = add_nonterminal("statement");
    int nt_assign = add_nonterminal("assignment_statement");
    int nt_select = add_nonterminal("selection_statement");
    int nt_iter = add_nonterminal("iteration_statement");
    int nt_jump = add_nonterminal("jump_statement");
    int nt_return = add_nonterminal("return_statement");
    int nt_io = add_nonterminal("io_statement");
    int nt_expr_stmt = add_nonterminal("expr_statement");
    int nt_expr = add_nonterminal("expression");
    int nt_or = add_nonterminal("logical_or_expr");
    int nt_and = add_nonterminal("logical_and_expr");
    int nt_eq = add_nonterminal("equality_expr");
    int nt_rel = add_nonterminal("relational_expr");
    int nt_add = add_nonterminal("additive_expr");
    int nt_mul = add_nonterminal("multiplicative_expr");
    int nt_unary = add_nonterminal("unary_expr");
    int nt_prim = add_nonterminal("primary_expr");
    int nt_var = add_nonterminal("variable");
    int nt_call = add_nonterminal("func_call");
    int nt_arg_list = add_nonterminal("argument_list");
    int nt_arg_list_ne = add_nonterminal("argument_list_nonempty");
    int nt_lit = add_nonterminal("literal");

    auto T = [&](const std::string& name) -> int {
        auto it = name_to_sym.find(name);
        assert(it != name_to_sym.end());
        return it->second;
    };

    productions.resize(P_COUNT);
    auto def = [&](ProdId pid, int lhs, std::vector<int> rhs) {
        productions[pid] = Production{static_cast<int>(pid), lhs, std::move(rhs)};
    };

    def(P_ACCEPT, accept_sym, {nt_program});
    def(P_PROGRAM, nt_program, {nt_decl_list});
    def(P_DECL_LIST_REC, nt_decl_list, {nt_decl_list, nt_decl});
    def(P_DECL_LIST_EMPTY, nt_decl_list, {});
    def(P_DECL_VAR, nt_decl, {nt_var_decl});
    def(P_DECL_FUNC, nt_decl, {nt_func_decl});

    def(P_TYPE_INT16, nt_type, {T("int16")});
    def(P_TYPE_INT32, nt_type, {T("int32")});
    def(P_TYPE_UINT16, nt_type, {T("uint16")});
    def(P_TYPE_UINT32, nt_type, {T("uint32")});
    def(P_TYPE_REAL, nt_type, {T("real")});
    def(P_TYPE_FLOAT, nt_type, {T("float")});
    def(P_TYPE_CHAR, nt_type, {T("char")});
    def(P_TYPE_VOID, nt_type, {T("void")});

    def(P_VAR_DECL_SIMPLE, nt_var_decl, {nt_type, T("IDENTIFIER"), T(";")});
    def(P_VAR_DECL_ARRAY, nt_var_decl, {nt_type, T("IDENTIFIER"), T("["), T("INT_LITERAL"), T("]"), T(";")});
    def(P_VAR_DECL_INIT, nt_var_decl, {nt_type, T("IDENTIFIER"), T("medalo"), nt_expr, T(";")});

    def(P_FUNC_DECL, nt_func_decl, {nt_type, T("IDENTIFIER"), T("("), nt_param_list, T(")"), nt_compound});
    def(P_PARAM_LIST_NE, nt_param_list, {nt_param_list_ne});
    def(P_PARAM_LIST_EMPTY, nt_param_list, {});
    def(P_PARAM_LIST_REC, nt_param_list_ne, {nt_param_list_ne, T(","), nt_param});
    def(P_PARAM_LIST_SINGLE, nt_param_list_ne, {nt_param});
    def(P_PARAM_SCALAR, nt_param, {nt_type, T("IDENTIFIER")});
    def(P_PARAM_ARRAY_SIZED, nt_param, {nt_type, T("IDENTIFIER"), T("["), T("INT_LITERAL"), T("]")});
    def(P_PARAM_ARRAY_UNSIZED, nt_param, {nt_type, T("IDENTIFIER"), T("["), T("]")});

    def(P_COMPOUND, nt_compound, {T("shro"), nt_stmt_list, T("khatam")});
    def(P_STMT_LIST_REC, nt_stmt_list, {nt_stmt_list, nt_stmt});
    def(P_STMT_LIST_EMPTY, nt_stmt_list, {});

    def(P_STMT_VAR, nt_stmt, {nt_var_decl});
    def(P_STMT_ASSIGN, nt_stmt, {nt_assign});
    def(P_STMT_SELECT, nt_stmt, {nt_select});
    def(P_STMT_ITER, nt_stmt, {nt_iter});
    def(P_STMT_JUMP, nt_stmt, {nt_jump});
    def(P_STMT_RETURN, nt_stmt, {nt_return});
    def(P_STMT_IO, nt_stmt, {nt_io});
    def(P_STMT_EXPR, nt_stmt, {nt_expr_stmt});
    def(P_STMT_COMPOUND, nt_stmt, {nt_compound});

    def(P_ASSIGN, nt_assign, {nt_var, T("medalo"), nt_expr, T(";")});
    def(P_IF, nt_select, {T("agar"), T("("), nt_expr, T(")"), T("shro"), nt_stmt_list, T("khatam")});
    def(P_IF_ELSE, nt_select, {T("agar"), T("("), nt_expr, T(")"), T("shro"), nt_stmt_list, T("magar"), nt_stmt_list, T("khatam")});
    def(P_WHILE, nt_iter, {T("jabtak"), T("("), nt_expr, T(")"), T("shro"), nt_stmt_list, T("khatam")});
    def(P_BREAK, nt_jump, {T("nikal"), T(";")});
    def(P_RETURN_VAL, nt_return, {T("wapis"), nt_expr, T(";")});
    def(P_RETURN_VOID, nt_return, {T("wapis"), T(";")});
    def(P_IO_DIKHAO, nt_io, {T("dikhao"), T("("), nt_expr, T(")"), T(";")});
    def(P_IO_PARHO, nt_io, {T("parho"), T("("), nt_var, T(")"), T(";")});
    def(P_EXPR_STMT, nt_expr_stmt, {nt_expr, T(";")});
    def(P_EMPTY_STMT, nt_expr_stmt, {T(";")});

    // Stratified unambiguous expression grammar
    def(P_EXPR, nt_expr, {nt_or});
    def(P_OR, nt_or, {nt_or, T("||"), nt_and});
    def(P_OR_PASS, nt_or, {nt_and});
    def(P_AND, nt_and, {nt_and, T("&&"), nt_eq});
    def(P_AND_PASS, nt_and, {nt_eq});
    def(P_EQ, nt_eq, {nt_eq, T("=="), nt_rel});
    def(P_NEQ, nt_eq, {nt_eq, T("!="), nt_rel});
    def(P_EQ_PASS, nt_eq, {nt_rel});
    def(P_LT, nt_rel, {nt_rel, T("<"), nt_add});
    def(P_LTE, nt_rel, {nt_rel, T("<="), nt_add});
    def(P_GT, nt_rel, {nt_rel, T(">"), nt_add});
    def(P_GTE, nt_rel, {nt_rel, T(">="), nt_add});
    def(P_REL_PASS, nt_rel, {nt_add});
    def(P_ADD, nt_add, {nt_add, T("+"), nt_mul});
    def(P_SUB, nt_add, {nt_add, T("-"), nt_mul});
    def(P_ADD_PASS, nt_add, {nt_mul});
    def(P_MUL, nt_mul, {nt_mul, T("*"), nt_unary});
    def(P_DIV, nt_mul, {nt_mul, T("/"), nt_unary});
    def(P_MOD, nt_mul, {nt_mul, T("%"), nt_unary});
    def(P_MUL_PASS, nt_mul, {nt_unary});
    def(P_UNARY_PLUS, nt_unary, {T("+"), nt_unary});
    def(P_UNARY_MINUS, nt_unary, {T("-"), nt_unary});
    def(P_UNARY_NOT, nt_unary, {T("!"), nt_unary});
    def(P_UNARY_PASS, nt_unary, {nt_prim});

    def(P_PRIM_VAR, nt_prim, {nt_var});
    def(P_PRIM_CALL, nt_prim, {nt_call});
    def(P_PRIM_LIT, nt_prim, {nt_lit});
    def(P_PRIM_PAREN, nt_prim, {T("("), nt_expr, T(")")});

    def(P_VAR_SCALAR, nt_var, {T("IDENTIFIER")});
    def(P_VAR_INDEX, nt_var, {T("IDENTIFIER"), T("["), nt_expr, T("]")});

    def(P_CALL, nt_call, {T("IDENTIFIER"), T("("), nt_arg_list, T(")")});
    def(P_ARG_LIST_NE, nt_arg_list, {nt_arg_list_ne});
    def(P_ARG_LIST_EMPTY, nt_arg_list, {});
    def(P_ARG_LIST_REC, nt_arg_list_ne, {nt_arg_list_ne, T(","), nt_expr});
    def(P_ARG_LIST_SINGLE, nt_arg_list_ne, {nt_expr});

    def(P_LIT_INT, nt_lit, {T("INT_LITERAL")});
    def(P_LIT_FLOAT, nt_lit, {T("FLOAT_LITERAL")});
    def(P_LIT_CHAR, nt_lit, {T("CHAR_LITERAL")});
    def(P_LIT_STRING, nt_lit, {T("STRING_LITERAL")});
}

void SLR1Parser::compute_first_sets() {
    size_t n = symbols.size();
    nullable.assign(n, false);
    first_sets.assign(n, {});

    for (size_t i = 0; i < n; ++i) {
        if (symbols[i].is_terminal) {
            first_sets[i].insert(static_cast<int>(i));
        }
    }

    bool changed = true;
    while (changed) {
        changed = false;
        for (const auto& prod : productions) {
            bool rhs_all_nullable = true;
            for (int sym : prod.rhs) {
                for (int t : first_sets[sym]) {
                    if (first_sets[prod.lhs].insert(t).second) {
                        changed = true;
                    }
                }
                if (!nullable[sym]) {
                    rhs_all_nullable = false;
                    break;
                }
            }
            if (rhs_all_nullable && !nullable[prod.lhs]) {
                nullable[prod.lhs] = true;
                changed = true;
            }
        }
    }
}

void SLR1Parser::compute_follow_sets() {
    size_t n = symbols.size();
    follow_sets.assign(n, {});
    follow_sets[accept_sym].insert(eof_sym);

    bool changed = true;
    while (changed) {
        changed = false;
        for (const auto& prod : productions) {
            for (size_t i = 0; i < prod.rhs.size(); ++i) {
                int B = prod.rhs[i];
                if (symbols[B].is_terminal) continue;

                bool suffix_nullable = true;
                for (size_t j = i + 1; j < prod.rhs.size(); ++j) {
                    int beta = prod.rhs[j];
                    for (int t : first_sets[beta]) {
                        if (follow_sets[B].insert(t).second) {
                            changed = true;
                        }
                    }
                    if (!nullable[beta]) {
                        suffix_nullable = false;
                        break;
                    }
                }

                if (suffix_nullable) {
                    for (int t : follow_sets[prod.lhs]) {
                        if (follow_sets[B].insert(t).second) {
                            changed = true;
                        }
                    }
                }
            }
        }
    }
}

std::vector<LR0Item> SLR1Parser::closure(const std::vector<LR0Item>& kernel) const {
    std::set<LR0Item> item_set(kernel.begin(), kernel.end());
    std::vector<LR0Item> worklist(kernel.begin(), kernel.end());

    while (!worklist.empty()) {
        LR0Item item = worklist.back();
        worklist.pop_back();

        const auto& prod = productions[item.prod_id];
        if (item.dot >= static_cast<int>(prod.rhs.size())) continue;

        int next_sym = prod.rhs[item.dot];
        if (symbols[next_sym].is_terminal) continue;

        for (const auto& p : productions) {
            if (p.lhs == next_sym) {
                LR0Item candidate{p.id, 0};
                if (item_set.insert(candidate).second) {
                    worklist.push_back(candidate);
                }
            }
        }
    }

    return std::vector<LR0Item>(item_set.begin(), item_set.end());
}

std::vector<LR0Item> SLR1Parser::goto_state(const std::vector<LR0Item>& state_items, int sym) const {
    std::vector<LR0Item> kernel;
    for (const auto& item : state_items) {
        const auto& prod = productions[item.prod_id];
        if (item.dot < static_cast<int>(prod.rhs.size()) && prod.rhs[item.dot] == sym) {
            kernel.push_back(LR0Item{item.prod_id, item.dot + 1});
        }
    }
    if (kernel.empty()) return {};
    return closure(kernel);
}

void SLR1Parser::build_lr0_automaton() {
    states.clear();
    transitions.clear();

    std::map<std::vector<LR0Item>, int> state_map;
    std::vector<LR0Item> start_items = closure({LR0Item{P_ACCEPT, 0}});

    state_map[start_items] = 0;
    states.push_back(std::move(start_items));
    transitions.emplace_back();

    for (size_t i = 0; i < states.size(); ++i) {
        // Collect all outgoing symbols from items in state i
        std::set<int> outgoing;
        for (const auto& item : states[i]) {
            const auto& prod = productions[item.prod_id];
            if (item.dot < static_cast<int>(prod.rhs.size())) {
                outgoing.insert(prod.rhs[item.dot]);
            }
        }

        for (int sym : outgoing) {
            auto next_items = goto_state(states[i], sym);
            if (next_items.empty()) continue;

            auto it = state_map.find(next_items);
            int target_state = -1;
            if (it == state_map.end()) {
                target_state = static_cast<int>(states.size());
                state_map[next_items] = target_state;
                states.push_back(std::move(next_items));
                transitions.emplace_back();
            } else {
                target_state = it->second;
            }
            transitions[i][sym] = target_state;
        }
    }
}

void SLR1Parser::build_slr1_tables() {
    size_t num_states = states.size();
    action_table.assign(num_states, {});
    goto_table.assign(num_states, {});
    conflicts.clear();

    auto set_action = [&](int state, int term_id, SLRAction act) {
        auto it = action_table[state].find(term_id);
        if (it != action_table[state].end()) {
            if (it->second != act) {
                std::ostringstream oss;
                oss << "State " << state << " on terminal '" << symbols[term_id].name
                    << "': existing " << action_to_string(it->second)
                    << " vs incoming " << action_to_string(act);
                conflicts.push_back(SLRConflict{state, symbols[term_id].name, it->second, act, oss.str()});
            }
            return;
        }
        action_table[state][term_id] = act;
    };

    for (size_t i = 0; i < num_states; ++i) {
        int state = static_cast<int>(i);

        // Shifts and Gotos
        for (const auto& kv : transitions[i]) {
            int sym = kv.first;
            int target = kv.second;
            if (symbols[sym].is_terminal) {
                set_action(state, sym, SLRAction{SLRAction::Kind::SHIFT, target});
            } else {
                goto_table[state][sym] = target;
            }
        }

        // Reductions and Accept
        for (const auto& item : states[i]) {
            const auto& prod = productions[item.prod_id];
            if (item.dot == static_cast<int>(prod.rhs.size())) {
                if (prod.lhs == accept_sym) {
                    set_action(state, eof_sym, SLRAction{SLRAction::Kind::ACCEPT, 0});
                } else {
                    for (int term_id : follow_sets[prod.lhs]) {
                        set_action(state, term_id, SLRAction{SLRAction::Kind::REDUCE, prod.id});
                    }
                }
            }
        }
    }
}

std::string SLR1Parser::format_production(int prod_id) const {
    const auto& prod = productions[prod_id];
    std::ostringstream oss;
    oss << symbols[prod.lhs].name << " ->";
    if (prod.rhs.empty()) {
        oss << " ε";
    } else {
        for (int s : prod.rhs) {
            oss << " " << symbols[s].name;
        }
    }
    return oss.str();
}

std::string SLR1Parser::format_item(const LR0Item& item) const {
    const auto& prod = productions[item.prod_id];
    std::ostringstream oss;
    oss << symbols[prod.lhs].name << " ->";
    for (size_t i = 0; i <= prod.rhs.size(); ++i) {
        if (static_cast<int>(i) == item.dot) oss << " .";
        if (i < prod.rhs.size()) oss << " " << symbols[prod.rhs[i]].name;
    }
    return oss.str();
}

std::string SLR1Parser::action_to_string(const SLRAction& act) const {
    switch (act.kind) {
        case SLRAction::Kind::SHIFT:  return "s" + std::to_string(act.value);
        case SLRAction::Kind::REDUCE: return "r" + std::to_string(act.value);
        case SLRAction::Kind::ACCEPT: return "acc";
        case SLRAction::Kind::ERROR:  return "err";
    }
    return "err";
}

std::vector<std::string> SLR1Parser::expected_terminals_in_state(int state) const {
    std::vector<std::string> res;
    if (state < 0 || state >= static_cast<int>(action_table.size())) return res;
    for (const auto& kv : action_table[state]) {
        if (kv.second.kind != SLRAction::Kind::ERROR) {
            const std::string& name = symbols[kv.first].name;
            if (name == "$") res.push_back("end of file");
            else if (name == "IDENTIFIER" || name == "INT_LITERAL" || name == "FLOAT_LITERAL" ||
                     name == "CHAR_LITERAL" || name == "STRING_LITERAL") {
                res.push_back(name);
            } else {
                res.push_back("'" + name + "'");
            }
        }
    }
    return res;
}

std::vector<SLRToken> SLR1Parser::lex_tokens_from_yyin() {
    std::vector<SLRToken> tokens;
    int tok = 0;
    while ((tok = yylex()) != 0) {
        SLRToken t;
        t.token_id = tok;
        t.lexeme = yytext ? std::string(yytext) : "";
        t.location.filename = g_current_filename;
        t.location.first_line = line_num;
        t.location.first_column = std::max(1, col_num - yyleng);
        t.location.last_line = line_num;
        t.location.last_column = std::max(1, col_num - 1);

        if (tok == TOKEN_INT_LITERAL) {
            try {
                t.int_val = std::stoll(t.lexeme, nullptr, 0);
            } catch (const std::exception&) {
                ErrorReporter::instance().error("Integer literal '" + t.lexeme + "' out of range", t.location);
                t.int_val = yylval.int_val;
            }
        } else if (tok == TOKEN_FLOAT_LITERAL) {
            t.float_val = yylval.float_val;
        } else if (tok == TOKEN_CHAR_LITERAL) {
            t.char_val = yylval.char_val;
        } else if (tok == TOKEN_STRING_LITERAL || tok == TOKEN_IDENTIFIER) {
            if (yylval.str_val) {
                t.str_val = yylval.str_val;
                std::free(yylval.str_val);
                yylval.str_val = nullptr;
            }
        }

        tokens.push_back(std::move(t));
    }

    SLRToken eof;
    eof.token_id = 0;
    eof.lexeme = "";
    eof.location = {g_current_filename, line_num, col_num, line_num, col_num};
    tokens.push_back(std::move(eof));
    return tokens;
}

std::unique_ptr<ProgramAST> SLR1Parser::parse(const std::vector<SLRToken>& tokens,
                                              bool trace,
                                              std::ostream* trace_out) const {
    if (tokens.empty()) return nullptr;
    if (has_conflicts()) {
        ErrorReporter::instance().error("Internal SLR(1) table contains grammar conflicts", tokens[0].location);
        return nullptr;
    }

    std::vector<SLRStackEntry> stack;
    stack.push_back(SLRStackEntry{0, SLRValue{}});

    size_t cursor = 0;
    int step = 0;

    if (trace && trace_out) {
        *trace_out << "=== SLR(1) Shift-Reduce Parse Trace ===\n";
    }

    while (cursor < tokens.size()) {
        const SLRToken& lookahead = tokens[cursor];
        auto sym_it = bison_to_sym.find(lookahead.token_id);
        if (sym_it == bison_to_sym.end()) {
            ErrorReporter::instance().error("Unexpected internal token id " + std::to_string(lookahead.token_id),
                                            lookahead.location);
            return nullptr;
        }
        int term_id = sym_it->second;
        int state = stack.back().state;

        auto act_it = action_table[state].find(term_id);
        SLRAction action = (act_it != action_table[state].end()) ? act_it->second : SLRAction{};

        if (trace && trace_out) {
            *trace_out << "[" << std::setw(4) << step++ << "] State=" << std::setw(3) << state
                       << " Lookahead=" << std::setw(14) << symbols[term_id].name
                       << " ('" << lookahead.lexeme << "') -> " << action_to_string(action);
            if (action.kind == SLRAction::Kind::REDUCE) {
                *trace_out << "  (" << format_production(action.value) << ")";
            }
            *trace_out << "\n";
        }

        if (action.kind == SLRAction::Kind::SHIFT) {
            SLRValue val;
            val.token = lookahead;
            val.loc = lookahead.location;
            stack.push_back(SLRStackEntry{action.value, std::move(val)});
            cursor++;
        } else if (action.kind == SLRAction::Kind::REDUCE) {
            const auto& prod = productions[action.value];
            size_t k = prod.rhs.size();
            assert(stack.size() > k);

            std::vector<SLRValue> rhs(k);
            for (size_t i = 0; i < k; ++i) {
                rhs[i] = std::move(stack[stack.size() - k + i].val);
            }
            stack.resize(stack.size() - k);

            SLRValue lhs_val;
            if (k > 0) {
                lhs_val.loc = rhs[0].loc;
                lhs_val.loc.last_line = rhs[k - 1].loc.last_line;
                lhs_val.loc.last_column = rhs[k - 1].loc.last_column;
            } else {
                lhs_val.loc = lookahead.location;
            }

            // Execute semantic action for reduced production
            switch (static_cast<ProdId>(prod.id)) {
                case P_PROGRAM: {
                    auto prog = std::make_unique<ProgramAST>();
                    prog->declarations = std::move(rhs[0].decl_list);
                    prog->location = lhs_val.loc;
                    lhs_val.program = std::move(prog);
                    break;
                }
                case P_DECL_LIST_REC:
                    lhs_val.decl_list = std::move(rhs[0].decl_list);
                    if (rhs[1].ast_node) {
                        lhs_val.decl_list.push_back(std::move(rhs[1].ast_node));
                    }
                    break;
                case P_DECL_LIST_EMPTY:
                    break;
                case P_DECL_VAR:
                    lhs_val.ast_node = std::move(rhs[0].stmt);
                    break;
                case P_DECL_FUNC:
                    lhs_val.ast_node = std::move(rhs[0].ast_node);
                    break;

                case P_TYPE_INT16:  lhs_val.type_name = "int16"; break;
                case P_TYPE_INT32:  lhs_val.type_name = "int32"; break;
                case P_TYPE_UINT16: lhs_val.type_name = "uint16"; break;
                case P_TYPE_UINT32: lhs_val.type_name = "uint32"; break;
                case P_TYPE_REAL:   lhs_val.type_name = "real"; break;
                case P_TYPE_FLOAT:  lhs_val.type_name = "float"; break;
                case P_TYPE_CHAR:   lhs_val.type_name = "char"; break;
                case P_TYPE_VOID:   lhs_val.type_name = "void"; break;

                case P_VAR_DECL_SIMPLE:
                    lhs_val.stmt = std::make_unique<VarDeclAST>(
                        rhs[0].type_name, rhs[1].token.str_val, false, 0, nullptr, rhs[1].loc);
                    break;
                case P_VAR_DECL_ARRAY:
                    lhs_val.stmt = std::make_unique<VarDeclAST>(
                        rhs[0].type_name, rhs[1].token.str_val, true,
                        static_cast<int>(rhs[3].token.int_val), nullptr, rhs[1].loc);
                    break;
                case P_VAR_DECL_INIT:
                    lhs_val.stmt = std::make_unique<VarDeclAST>(
                        rhs[0].type_name, rhs[1].token.str_val, false, 0,
                        std::move(rhs[3].expr), rhs[1].loc);
                    break;

                case P_FUNC_DECL: {
                    auto* raw_block = dynamic_cast<CompoundStmtAST*>(rhs[5].stmt.get());
                    std::unique_ptr<CompoundStmtAST> body_block;
                    if (raw_block) {
                        rhs[5].stmt.release();
                        body_block.reset(raw_block);
                    }
                    lhs_val.ast_node = std::make_unique<FuncDeclAST>(
                        rhs[0].type_name, rhs[1].token.str_val,
                        std::move(rhs[3].param_list), std::move(body_block), rhs[1].loc);
                    break;
                }
                case P_PARAM_LIST_NE:
                    lhs_val.param_list = std::move(rhs[0].param_list);
                    break;
                case P_PARAM_LIST_EMPTY:
                    break;
                case P_PARAM_LIST_REC:
                    lhs_val.param_list = std::move(rhs[0].param_list);
                    lhs_val.param_list.push_back(std::move(rhs[2].param));
                    break;
                case P_PARAM_LIST_SINGLE:
                    lhs_val.param_list.push_back(std::move(rhs[0].param));
                    break;
                case P_PARAM_SCALAR:
                    lhs_val.param = Parameter{rhs[0].type_name, rhs[1].token.str_val, false, 0, rhs[1].loc, false};
                    break;
                case P_PARAM_ARRAY_SIZED:
                    lhs_val.param = Parameter{rhs[0].type_name, rhs[1].token.str_val, true,
                                              static_cast<int>(rhs[3].token.int_val), rhs[1].loc, false};
                    break;
                case P_PARAM_ARRAY_UNSIZED:
                    lhs_val.param = Parameter{rhs[0].type_name, rhs[1].token.str_val, true, 0, rhs[1].loc, true};
                    break;

                case P_COMPOUND: {
                    auto block = std::make_unique<CompoundStmtAST>(rhs[0].loc);
                    block->statements = std::move(rhs[1].stmt_list);
                    lhs_val.stmt = std::move(block);
                    break;
                }
                case P_STMT_LIST_REC:
                    lhs_val.stmt_list = std::move(rhs[0].stmt_list);
                    if (rhs[1].stmt) {
                        lhs_val.stmt_list.push_back(std::move(rhs[1].stmt));
                    }
                    break;
                case P_STMT_LIST_EMPTY:
                    break;

                case P_STMT_VAR:
                case P_STMT_ASSIGN:
                case P_STMT_SELECT:
                case P_STMT_ITER:
                case P_STMT_JUMP:
                case P_STMT_RETURN:
                case P_STMT_IO:
                case P_STMT_EXPR:
                case P_STMT_COMPOUND:
                    lhs_val.stmt = std::move(rhs[0].stmt);
                    break;

                case P_ASSIGN:
                    lhs_val.stmt = std::make_unique<AssignStmtAST>(
                        std::move(rhs[0].var_ref), std::move(rhs[2].expr), rhs[1].loc);
                    break;
                case P_IF:
                    lhs_val.stmt = std::make_unique<IfStmtAST>(
                        std::move(rhs[2].expr), std::move(rhs[5].stmt_list),
                        std::vector<std::unique_ptr<StmtNode>>{}, rhs[0].loc);
                    break;
                case P_IF_ELSE:
                    lhs_val.stmt = std::make_unique<IfStmtAST>(
                        std::move(rhs[2].expr), std::move(rhs[5].stmt_list),
                        std::move(rhs[7].stmt_list), rhs[0].loc);
                    break;
                case P_WHILE:
                    lhs_val.stmt = std::make_unique<WhileStmtAST>(
                        std::move(rhs[2].expr), std::move(rhs[5].stmt_list), rhs[0].loc);
                    break;
                case P_BREAK:
                    lhs_val.stmt = std::make_unique<BreakStmtAST>(rhs[0].loc);
                    break;
                case P_RETURN_VAL:
                    lhs_val.stmt = std::make_unique<ReturnStmtAST>(std::move(rhs[1].expr), rhs[0].loc);
                    break;
                case P_RETURN_VOID:
                    lhs_val.stmt = std::make_unique<ReturnStmtAST>(nullptr, rhs[0].loc);
                    break;
                case P_IO_DIKHAO:
                    lhs_val.stmt = std::make_unique<IOStmtAST>(true, std::move(rhs[2].expr), nullptr, rhs[0].loc);
                    break;
                case P_IO_PARHO:
                    lhs_val.stmt = std::make_unique<IOStmtAST>(false, nullptr, std::move(rhs[2].var_ref), rhs[0].loc);
                    break;
                case P_EXPR_STMT:
                    lhs_val.stmt = std::make_unique<ExprStmtAST>(std::move(rhs[0].expr), rhs[0].loc);
                    break;
                case P_EMPTY_STMT:
                    lhs_val.stmt = nullptr;
                    break;

                case P_EXPR:
                case P_OR_PASS:
                case P_AND_PASS:
                case P_EQ_PASS:
                case P_REL_PASS:
                case P_ADD_PASS:
                case P_MUL_PASS:
                case P_UNARY_PASS:
                case P_PRIM_CALL:
                case P_PRIM_LIT:
                    lhs_val.expr = std::move(rhs[0].expr);
                    break;
                case P_PRIM_VAR:
                    lhs_val.expr = std::move(rhs[0].var_ref);
                    break;
                case P_PRIM_PAREN:
                    lhs_val.expr = std::move(rhs[1].expr);
                    break;

                case P_OR:
                    lhs_val.expr = std::make_unique<BinaryExprAST>("||", std::move(rhs[0].expr), std::move(rhs[2].expr), rhs[1].loc);
                    break;
                case P_AND:
                    lhs_val.expr = std::make_unique<BinaryExprAST>("&&", std::move(rhs[0].expr), std::move(rhs[2].expr), rhs[1].loc);
                    break;
                case P_EQ:
                    lhs_val.expr = std::make_unique<BinaryExprAST>("==", std::move(rhs[0].expr), std::move(rhs[2].expr), rhs[1].loc);
                    break;
                case P_NEQ:
                    lhs_val.expr = std::make_unique<BinaryExprAST>("!=", std::move(rhs[0].expr), std::move(rhs[2].expr), rhs[1].loc);
                    break;
                case P_LT:
                    lhs_val.expr = std::make_unique<BinaryExprAST>("<", std::move(rhs[0].expr), std::move(rhs[2].expr), rhs[1].loc);
                    break;
                case P_LTE:
                    lhs_val.expr = std::make_unique<BinaryExprAST>("<=", std::move(rhs[0].expr), std::move(rhs[2].expr), rhs[1].loc);
                    break;
                case P_GT:
                    lhs_val.expr = std::make_unique<BinaryExprAST>(">", std::move(rhs[0].expr), std::move(rhs[2].expr), rhs[1].loc);
                    break;
                case P_GTE:
                    lhs_val.expr = std::make_unique<BinaryExprAST>(">=", std::move(rhs[0].expr), std::move(rhs[2].expr), rhs[1].loc);
                    break;
                case P_ADD:
                    lhs_val.expr = std::make_unique<BinaryExprAST>("+", std::move(rhs[0].expr), std::move(rhs[2].expr), rhs[1].loc);
                    break;
                case P_SUB:
                    lhs_val.expr = std::make_unique<BinaryExprAST>("-", std::move(rhs[0].expr), std::move(rhs[2].expr), rhs[1].loc);
                    break;
                case P_MUL:
                    lhs_val.expr = std::make_unique<BinaryExprAST>("*", std::move(rhs[0].expr), std::move(rhs[2].expr), rhs[1].loc);
                    break;
                case P_DIV:
                    lhs_val.expr = std::make_unique<BinaryExprAST>("/", std::move(rhs[0].expr), std::move(rhs[2].expr), rhs[1].loc);
                    break;
                case P_MOD:
                    lhs_val.expr = std::make_unique<BinaryExprAST>("%", std::move(rhs[0].expr), std::move(rhs[2].expr), rhs[1].loc);
                    break;

                case P_UNARY_PLUS:
                    lhs_val.expr = std::make_unique<UnaryExprAST>("+", std::move(rhs[1].expr), rhs[0].loc);
                    break;
                case P_UNARY_MINUS:
                    lhs_val.expr = std::make_unique<UnaryExprAST>("-", std::move(rhs[1].expr), rhs[0].loc);
                    break;
                case P_UNARY_NOT:
                    lhs_val.expr = std::make_unique<UnaryExprAST>("!", std::move(rhs[1].expr), rhs[0].loc);
                    break;

                case P_VAR_SCALAR:
                    lhs_val.var_ref = std::make_unique<VarRefAST>(rhs[0].token.str_val, nullptr, rhs[0].loc);
                    break;
                case P_VAR_INDEX:
                    lhs_val.var_ref = std::make_unique<VarRefAST>(rhs[0].token.str_val, std::move(rhs[2].expr), rhs[0].loc);
                    break;

                case P_CALL:
                    lhs_val.expr = std::make_unique<FuncCallAST>(rhs[0].token.str_val, std::move(rhs[2].expr_list), rhs[0].loc);
                    break;
                case P_ARG_LIST_NE:
                    lhs_val.expr_list = std::move(rhs[0].expr_list);
                    break;
                case P_ARG_LIST_EMPTY:
                    break;
                case P_ARG_LIST_REC:
                    lhs_val.expr_list = std::move(rhs[0].expr_list);
                    lhs_val.expr_list.push_back(std::move(rhs[2].expr));
                    break;
                case P_ARG_LIST_SINGLE:
                    lhs_val.expr_list.push_back(std::move(rhs[0].expr));
                    break;

                case P_LIT_INT:
                    lhs_val.expr = std::make_unique<LiteralAST>("int", std::to_string(rhs[0].token.int_val), rhs[0].loc);
                    break;
                case P_LIT_FLOAT:
                    lhs_val.expr = std::make_unique<LiteralAST>(
                        "float", std::to_string(rhs[0].token.float_val), rhs[0].token.float_val, rhs[0].loc);
                    break;
                case P_LIT_CHAR:
                    lhs_val.expr = std::make_unique<LiteralAST>("char", std::string(1, rhs[0].token.char_val), rhs[0].loc);
                    break;
                case P_LIT_STRING:
                    lhs_val.expr = std::make_unique<LiteralAST>("string", rhs[0].token.str_val, rhs[0].loc);
                    break;

                case P_ACCEPT:
                case P_COUNT:
                    break;
            }

            int top_state = stack.back().state;
            auto goto_it = goto_table[top_state].find(prod.lhs);
            if (goto_it == goto_table[top_state].end()) {
                ErrorReporter::instance().error("Internal SLR(1) GOTO error", lookahead.location);
                return nullptr;
            }
            stack.push_back(SLRStackEntry{goto_it->second, std::move(lhs_val)});
        } else if (action.kind == SLRAction::Kind::ACCEPT) {
            if (stack.size() >= 2 && stack[1].val.program) {
                return std::move(stack[1].val.program);
            }
            return std::make_unique<ProgramAST>();
        } else {
            // Syntax error
            std::string tok_desc = lookahead.lexeme.empty() ? "end of file" : ("'" + lookahead.lexeme + "'");
            auto expected = expected_terminals_in_state(state);
            std::string msg = "syntax error: unexpected " + tok_desc;
            if (!expected.empty()) {
                msg += ", expected ";
                size_t limit = std::min<size_t>(expected.size(), 6);
                for (size_t i = 0; i < limit; ++i) {
                    if (i > 0) msg += (i + 1 == limit && expected.size() <= 6) ? " or " : ", ";
                    msg += expected[i];
                }
                if (expected.size() > 6) msg += ", ...";
            }
            ErrorReporter::instance().error(msg, lookahead.location);
            return nullptr;
        }
    }

    return nullptr;
}

std::string SLR1Parser::dump_tables() const {
    std::ostringstream out;
    out << "=========================================================================================\n";
    out << "                         CITU SLR(1) PARSER GENERATOR REPORT\n";
    out << "=========================================================================================\n";
    out << "Terminals     : " << num_terminals << "\n";
    out << "Non-terminals : " << (symbols.size() - num_terminals) << "\n";
    out << "Productions   : " << productions.size() << "\n";
    out << "LR(0) States  : " << states.size() << "\n";
    out << "SLR Conflicts : " << conflicts.size()
        << (conflicts.empty() ? " (Grammar is strictly SLR(1))" : " (CONFLICTS DETECTED!)") << "\n\n";

    if (!conflicts.empty()) {
        out << "CONFLICTS:\n";
        for (const auto& c : conflicts) {
            out << "  - " << c.description << "\n";
        }
        out << "\n";
    }

    out << "--- PRODUCTIONS ---\n";
    for (size_t i = 0; i < productions.size(); ++i) {
        out << "  [" << std::setw(2) << i << "] " << format_production(static_cast<int>(i)) << "\n";
    }

    out << "\n--- FIRST & FOLLOW SETS ---\n";
    for (size_t i = num_terminals; i < symbols.size(); ++i) {
        out << "  " << std::left << std::setw(24) << symbols[i].name
            << " nullable=" << (nullable[i] ? "yes" : "no ") << "\n";
        out << "    FIRST : {";
        bool first = true;
        for (int t : first_sets[i]) {
            if (!first) out << ", ";
            out << symbols[t].name;
            first = false;
        }
        out << "}\n    FOLLOW: {";
        first = true;
        for (int t : follow_sets[i]) {
            if (!first) out << ", ";
            out << symbols[t].name;
            first = false;
        }
        out << "}\n";
    }

    out << "\n--- CANONICAL LR(0) STATES & SLR(1) ACTIONS ---\n";
    for (size_t i = 0; i < states.size(); ++i) {
        out << "State I" << i << ":\n";
        for (const auto& item : states[i]) {
            out << "    " << format_item(item) << "\n";
        }
        out << "  ACTION:\n";
        for (const auto& kv : action_table[i]) {
            out << "    " << std::left << std::setw(16) << symbols[kv.first].name
                << " -> " << action_to_string(kv.second) << "\n";
        }
        if (!goto_table[i].empty()) {
            out << "  GOTO:\n";
            for (const auto& kv : goto_table[i]) {
                out << "    " << std::left << std::setw(24) << symbols[kv.first].name
                    << " -> " << kv.second << "\n";
            }
        }
        out << "\n";
    }

    return out.str();
}
