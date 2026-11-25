#ifndef CITU_SLR_PARSER_HPP
#define CITU_SLR_PARSER_HPP

#include <string>
#include <vector>
#include <map>
#include <set>
#include <memory>
#include <cstdint>
#include "ast.hpp"
#include "location.hpp"

// Token representation captured from the Flex scanner for the SLR(1) driver
struct SLRToken {
    int token_id = 0; // 0 = EOF, otherwise TOKEN_* from citu_parser.hpp
    std::string lexeme;
    SourceLocation location;
    int64_t int_val = 0;
    double float_val = 0.0;
    char char_val = '\0';
    std::string str_val;
};

// Symbol in the unambiguous Citu SLR(1) CFG
struct GrammarSymbol {
    int id = -1;
    std::string name;
    bool is_terminal = false;
    int bison_token_id = -1; // Valid when is_terminal == true
};

// Production rule: lhs -> rhs[0] rhs[1] ... rhs[k-1]
struct Production {
    int id = -1;
    int lhs = -1;
    std::vector<int> rhs;
};

// LR(0) item: [prod_id: lhs -> rhs[0..dot-1] . rhs[dot..]]
struct LR0Item {
    int prod_id = 0;
    int dot = 0;

    bool operator<(const LR0Item& other) const {
        if (prod_id != other.prod_id) return prod_id < other.prod_id;
        return dot < other.dot;
    }

    bool operator==(const LR0Item& other) const {
        return prod_id == other.prod_id && dot == other.dot;
    }
};

// Entry in the SLR(1) ACTION table
struct SLRAction {
    enum class Kind {
        ERROR,
        SHIFT,
        REDUCE,
        ACCEPT
    };

    Kind kind = Kind::ERROR;
    int value = -1; // Target state for SHIFT, production ID for REDUCE

    bool operator==(const SLRAction& other) const {
        return kind == other.kind && value == other.value;
    }
    bool operator!=(const SLRAction& other) const {
        return !(*this == other);
    }
};

struct SLRConflict {
    int state = -1;
    std::string terminal_name;
    SLRAction existing;
    SLRAction incoming;
    std::string description;
};

/**
 * SLR(1) parser generator and table-driven shift-reduce driver for Citu.
 *
 * Constructs an unambiguous stratified context-free grammar (eliminating
 * %left/%right precedence directives), computes FIRST/FOLLOW sets, builds
 * the canonical LR(0) item-set automaton, generates SLR(1) ACTION/GOTO tables,
 * verifies zero SLR(1) conflicts, and parses token streams into the Citu AST.
 */
class SLR1Parser {
private:
    std::vector<GrammarSymbol> symbols;
    std::vector<Production> productions;
    std::map<int, int> bison_to_sym;
    std::map<std::string, int> name_to_sym;

    int num_terminals = 0;
    int eof_sym = 0;
    int accept_sym = -1;

    // FIRST and FOLLOW sets indexed by symbol ID
    std::vector<bool> nullable;
    std::vector<std::set<int>> first_sets;
    std::vector<std::set<int>> follow_sets;

    // Canonical LR(0) collection and automaton transitions
    std::vector<std::vector<LR0Item>> states;
    std::vector<std::map<int, int>> transitions;

    // SLR(1) ACTION[state][term_sym_id] and GOTO[state][nonterm_sym_id]
    std::vector<std::map<int, SLRAction>> action_table;
    std::vector<std::map<int, int>> goto_table;
    std::vector<SLRConflict> conflicts;

    void init_grammar();
    void add_terminal(const std::string& name, int bison_token);
    int add_nonterminal(const std::string& name);
    int add_production(int lhs, const std::vector<int>& rhs);

    void compute_first_sets();
    void compute_follow_sets();
    std::vector<LR0Item> closure(const std::vector<LR0Item>& kernel) const;
    std::vector<LR0Item> goto_state(const std::vector<LR0Item>& state_items, int sym) const;
    void build_lr0_automaton();
    void build_slr1_tables();

    std::string format_production(int prod_id) const;
    std::string format_item(const LR0Item& item) const;
    std::string action_to_string(const SLRAction& act) const;
    std::vector<std::string> expected_terminals_in_state(int state) const;

public:
    SLR1Parser();

    bool has_conflicts() const { return !conflicts.empty(); }
    const std::vector<SLRConflict>& get_conflicts() const { return conflicts; }
    size_t state_count() const { return states.size(); }
    size_t production_count() const { return productions.size(); }

    // Lex all tokens from current yyin using the Flex scanner
    static std::vector<SLRToken> lex_tokens_from_yyin();

    // Parse a pre-lexed token stream into ProgramAST (returns nullptr on error)
    std::unique_ptr<ProgramAST> parse(const std::vector<SLRToken>& tokens,
                                      bool trace = false,
                                      std::ostream* trace_out = nullptr) const;

    // Dump grammar, FIRST/FOLLOW sets, LR(0) states, and SLR(1) ACTION/GOTO tables
    std::string dump_tables() const;
};

#endif // CITU_SLR_PARSER_HPP
