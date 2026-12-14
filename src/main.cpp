#include <iostream>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <memory>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "ast.hpp"
#include "ast_printer.hpp"
#include "error_reporter.hpp"
#include "slr_parser.hpp"
#include "semantic_analyzer.hpp"
#include "tac.hpp"
#include "tac_generator.hpp"
#include "tac_optimizer.hpp"
#include "tac_vm.hpp"
#include "x86_64_codegen.hpp"
#include "citu_parser.hpp"

extern FILE* yyin;
extern int yylex();
extern int yyparse();
extern int line_num;
extern int col_num;
extern int yyleng;
extern char* yytext;
extern void reset_lexer();
extern ProgramAST* g_program_ast;

std::string g_current_filename;

const char* token_id_to_name(int id) {
    switch (id) {
        case TOKEN_JABTAK:         return "TOKEN_JABTAK";
        case TOKEN_SHRO:           return "TOKEN_SHRO";
        case TOKEN_KHATAM:         return "TOKEN_KHATAM";
        case TOKEN_AGAR:           return "TOKEN_AGAR";
        case TOKEN_MAGAR:          return "TOKEN_MAGAR";
        case TOKEN_NIKAL:          return "TOKEN_NIKAL";
        case TOKEN_MEDALO:         return "TOKEN_MEDALO";
        case TOKEN_WAPIS:          return "TOKEN_WAPIS";
        case TOKEN_DIKHAO:         return "TOKEN_DIKHAO";
        case TOKEN_PARHO:          return "TOKEN_PARHO";
        case TOKEN_INT16:          return "TOKEN_INT16";
        case TOKEN_INT32:          return "TOKEN_INT32";
        case TOKEN_UINT16:         return "TOKEN_UINT16";
        case TOKEN_UINT32:         return "TOKEN_UINT32";
        case TOKEN_REAL:           return "TOKEN_REAL";
        case TOKEN_FLOAT:          return "TOKEN_FLOAT";
        case TOKEN_CHAR:           return "TOKEN_CHAR";
        case TOKEN_VOID:           return "TOKEN_VOID";
        case TOKEN_PLUS:           return "TOKEN_PLUS";
        case TOKEN_MINUS:          return "TOKEN_MINUS";
        case TOKEN_STAR:           return "TOKEN_STAR";
        case TOKEN_SLASH:          return "TOKEN_SLASH";
        case TOKEN_PERCENT:        return "TOKEN_PERCENT";
        case TOKEN_EQ:             return "TOKEN_EQ";
        case TOKEN_NEQ:            return "TOKEN_NEQ";
        case TOKEN_LT:             return "TOKEN_LT";
        case TOKEN_LTE:            return "TOKEN_LTE";
        case TOKEN_GT:             return "TOKEN_GT";
        case TOKEN_GTE:            return "TOKEN_GTE";
        case TOKEN_AND:            return "TOKEN_AND";
        case TOKEN_OR:             return "TOKEN_OR";
        case TOKEN_NOT:            return "TOKEN_NOT";
        case TOKEN_LPAREN:         return "TOKEN_LPAREN";
        case TOKEN_RPAREN:         return "TOKEN_RPAREN";
        case TOKEN_LBRACKET:       return "TOKEN_LBRACKET";
        case TOKEN_RBRACKET:       return "TOKEN_RBRACKET";
        case TOKEN_SEMICOLON:      return "TOKEN_SEMICOLON";
        case TOKEN_COMMA:          return "TOKEN_COMMA";
        case TOKEN_INT_LITERAL:    return "TOKEN_INT_LITERAL";
        case TOKEN_FLOAT_LITERAL:  return "TOKEN_FLOAT_LITERAL";
        case TOKEN_CHAR_LITERAL:   return "TOKEN_CHAR_LITERAL";
        case TOKEN_STRING_LITERAL: return "TOKEN_STRING_LITERAL";
        case TOKEN_IDENTIFIER:     return "TOKEN_IDENTIFIER";
        default:                   return "TOKEN_UNKNOWN";
    }
}

void print_help(const char* prog) {
    std::cout << "Usage: " << prog << " [options] <source.citu>\n\n"
              << "Options:\n"
              << "  --tokens                 Run lexer and emit token stream (to stdout or -o file)\n"
              << "  --ast                    Run parser and emit AST (to stdout or -o file)\n"
              << "  --sym                    Run semantic analyzer and emit symbol table (.sym)\n"
              << "  --tac                    Generate and emit Three-Address Code IR (.tac)\n"
              << "  --opt-tac                Generate and emit optimized TAC IR (.opt.tac)\n"
              << "  --asm                    Generate and emit GNU x86-64 assembly (.asm)\n"
              << "  --exe, --compile         Assemble and link native executable binary (via gcc)\n"
              << "  --opt                    Apply Optimizer 1 & 2 (-O2, default with --opt-tac)\n"
              << "  -O1, --opt1              Apply Optimizer 1 only (local, CSE & peephole)\n"
              << "  -O2, --opt2              Apply Optimizer 1 & 2 (global CFG, DCE, LICM)\n"
              << "  --run                    Execute generated Three-Address Code IR\n"
              << "  --dump-tokens            Alias for --tokens\n"
              << "  --dump-ast               Alias for --ast\n"
              << "  --dump-sym               Alias for --sym\n"
              << "  --dump-tac               Alias for --tac\n"
              << "  --dump-opt-tac           Alias for --opt-tac\n"
              << "  --dump-asm               Alias for --asm\n"
              << "  --json                   Format AST output as standard JSON\n"
              << "  --slr-table              Print SLR(1) grammar, FIRST/FOLLOW, LR(0) states, and tables\n"
              << "  --slr-trace              Print SLR(1) shift-reduce trace while parsing\n"
              << "  --bison                  Use Bison LALR(1) parser instead of default SLR(1) parser\n"
              << "  -o, --output <file>      Specify destination output file\n"
              << "  -v, --verbose            Verbose diagnostic logging\n"
              << "  -h, --help               Display this help message\n";
}

static bool write_output_text(const std::string& content, const std::string& output_file) {
    std::ofstream out_f(output_file);
    if (!out_f.is_open()) {
        std::cerr << "Error: Could not open output file '" << output_file << "' for writing.\n";
        return false;
    }
    out_f << content;
    if (!content.empty() && content.back() != '\n') {
        out_f << "\n";
    }
    out_f.close();
    return true;
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        print_help(argv[0]);
        return 1;
    }

    std::string source_file;
    std::string output_file;
    bool output_json = false;
    bool run_tokens_only = false;
    bool run_ast_output = false;
    bool run_sym_output = false;
    bool run_tac_output = false;
    bool run_tac_exec = false;
    bool run_asm_output = false;
    bool run_exe_build = false;
    bool run_optimize = false;
    OptLevel opt_level = OptLevel::O2;
    bool dump_slr_table = false;
    bool slr_trace = false;
    bool use_bison = false;
    bool verbose = false;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            print_help(argv[0]);
            return 0;
        } else if (arg == "--tokens" || arg == "--dump-tokens") {
            run_tokens_only = true;
        } else if (arg == "--ast" || arg == "--dump-ast") {
            run_ast_output = true;
        } else if (arg == "--sym" || arg == "--dump-sym") {
            run_sym_output = true;
        } else if (arg == "--tac" || arg == "--dump-tac") {
            run_tac_output = true;
        } else if (arg == "--opt-tac" || arg == "--dump-opt-tac") {
            run_tac_output = true;
            run_optimize = true;
        } else if (arg == "--asm" || arg == "--dump-asm") {
            run_asm_output = true;
        } else if (arg == "--exe" || arg == "--compile") {
            run_exe_build = true;
        } else if (arg == "--opt") {
            run_optimize = true;
        } else if (arg == "-O1" || arg == "--opt1") {
            run_optimize = true;
            opt_level = OptLevel::O1;
        } else if (arg == "-O2" || arg == "--opt2") {
            run_optimize = true;
            opt_level = OptLevel::O2;
        } else if (arg == "--run") {
            run_tac_exec = true;
        } else if (arg == "--json") {
            output_json = true;
        } else if (arg == "--slr-table") {
            dump_slr_table = true;
        } else if (arg == "--slr-trace") {
            slr_trace = true;
        } else if (arg == "--bison") {
            use_bison = true;
        } else if (arg == "-o" || arg == "--output") {
            if (i + 1 < argc) {
                output_file = argv[++i];
            } else {
                std::cerr << "Error: Missing filename after '" << arg << "'\n";
                return 1;
            }
        } else if (arg == "-v" || arg == "--verbose") {
            verbose = true;
        } else if (arg[0] != '-') {
            source_file = arg;
        } else {
            std::cerr << "Error: Unknown command line option '" << arg << "'\n";
            return 1;
        }
    }

    if (dump_slr_table && source_file.empty()) {
        SLR1Parser slr_parser;
        std::string table_dump = slr_parser.dump_tables();
        if (!output_file.empty()) {
            if (!write_output_text(table_dump, output_file)) return 1;
        } else {
            std::cout << table_dump;
        }
        return slr_parser.has_conflicts() ? 1 : 0;
    }

    if (source_file.empty()) {
        std::cerr << "Error: No input .citu source file specified.\n";
        return 1;
    }

    // Read full source content for diagnostics
    std::ifstream src_stream(source_file);
    if (!src_stream.is_open()) {
        std::cerr << "Error: Could not open source file '" << source_file << "'\n";
        return 1;
    }
    std::stringstream buffer;
    buffer << src_stream.rdbuf();
    std::string file_content = buffer.str();
    src_stream.close();

    g_current_filename = source_file;
    ErrorReporter::instance().clear();
    ErrorReporter::instance().set_file(source_file, file_content);

    FILE* fp = fopen(source_file.c_str(), "r");
    if (!fp) {
        std::cerr << "Error: Cannot open file '" << source_file << "' for reading.\n";
        return 1;
    }

    yyin = fp;
    reset_lexer();

    // Mode 1: Tokens only
    if (run_tokens_only) {
        std::ostringstream token_out;
        int tok;
        while ((tok = yylex()) != 0) {
            std::string loc_str = std::to_string(line_num) + ":" + std::to_string(col_num - yyleng);
            std::string tok_name = token_id_to_name(tok);

            token_out << loc_str;
            if (loc_str.length() < 8) token_out << "\t";
            token_out << "\t" << tok_name;
            if (tok_name.length() < 20) token_out << "\t";
            token_out << "\t\"" << yytext << "\"";

            if (tok == TOKEN_INT_LITERAL || tok == TOKEN_FLOAT_LITERAL) {
                token_out << "\t\t" << yytext;
            }
            token_out << "\n";

            if ((tok == TOKEN_STRING_LITERAL || tok == TOKEN_IDENTIFIER) && yylval.str_val) {
                std::free(yylval.str_val);
                yylval.str_val = nullptr;
            }
        }

        fclose(fp);

        if (ErrorReporter::instance().has_errors()) {
            ErrorReporter::instance().print_diagnostics();
            return 1;
        }

        if (!output_file.empty()) {
            if (!write_output_text(token_out.str(), output_file)) return 1;
            if (verbose) {
                std::cout << "[Citu Lexer] Token stream written to: " << output_file << "\n";
            }
        } else {
            std::cout << token_out.str();
        }
        return 0;
    }

    // Mode 2: Parse (SLR(1) default, or Bison with --bison)
    std::unique_ptr<ProgramAST> program_ast;
    if (use_bison) {
        g_program_ast = nullptr;
        int parse_result = yyparse();
        fclose(fp);
        program_ast.reset(g_program_ast);
        g_program_ast = nullptr;

        if (parse_result != 0 || ErrorReporter::instance().has_errors() || !program_ast) {
            ErrorReporter::instance().print_diagnostics();
            std::cerr << "\033[1;31m[Citu Compiler] Compilation failed with "
                      << ErrorReporter::instance().get_error_count() << " error(s).\033[0m\n";
            return 1;
        }
    } else {
        SLR1Parser slr_parser;
        if (dump_slr_table) {
            std::cout << slr_parser.dump_tables() << "\n";
        }

        std::vector<SLRToken> tokens = SLR1Parser::lex_tokens_from_yyin();
        fclose(fp);

        if (ErrorReporter::instance().has_errors()) {
            ErrorReporter::instance().print_diagnostics();
            std::cerr << "\033[1;31m[Citu Compiler] Compilation failed with "
                      << ErrorReporter::instance().get_error_count() << " error(s).\033[0m\n";
            return 1;
        }

        program_ast = slr_parser.parse(tokens, slr_trace, &std::cout);
        if (ErrorReporter::instance().has_errors() || !program_ast) {
            ErrorReporter::instance().print_diagnostics();
            std::cerr << "\033[1;31m[Citu Compiler] Compilation failed with "
                      << ErrorReporter::instance().get_error_count() << " error(s).\033[0m\n";
            return 1;
        }
    }

    // Mode 3: Semantic Analysis
    SemanticAnalyzer semantic_analyzer;
    bool sem_ok = semantic_analyzer.analyze(program_ast.get());
    if (!sem_ok || ErrorReporter::instance().has_errors()) {
        ErrorReporter::instance().print_diagnostics();
        std::cerr << "\033[1;31m[Citu Compiler] Semantic analysis failed with "
                  << ErrorReporter::instance().get_error_count() << " error(s).\033[0m\n";
        return 1;
    }

    // Emit requested representation / execute TAC
    if (run_sym_output) {
        std::string sym_dump = semantic_analyzer.dump_symbol_table();
        if (!output_file.empty()) {
            if (!write_output_text(sym_dump, output_file)) return 1;
            if (verbose) {
                std::cout << "[Citu Semantic Analyzer] Symbol table written to: " << output_file << "\n";
            }
        } else {
            std::cout << sym_dump;
        }
        return 0;
    }

    if (run_tac_output || run_tac_exec || run_asm_output || run_exe_build) {
        TACGenerator tac_gen;
        TACProgram tac_prog = tac_gen.generate(program_ast.get());

        if (run_optimize) {
            TACOptimizer optimizer;
            tac_prog = optimizer.optimize(tac_prog, opt_level);
            if (verbose) {
                const auto& st = optimizer.get_stats();
                std::cout << "[Citu Optimizer O" << static_cast<int>(st.level)
                          << "] TAC: " << st.original_count << " -> " << st.optimized_count
                          << " instructions (passes=" << st.iterations
                          << " | O1: folded=" << st.constants_folded
                          << ", algebraic=" << st.algebraic_simplifications
                          << ", cse=" << st.local_cse_eliminated
                          << ", prop=" << st.copies_propagated
                          << ", coalesced=" << st.temps_coalesced
                          << ", dead=" << st.dead_instructions_removed
                          << ", jumps=" << st.jumps_simplified
                          << " | O2: g_const=" << st.global_const_propagated
                          << ", g_dce=" << st.global_dce_removed
                          << ", licm=" << st.licm_hoisted
                          << ", j_thread=" << st.jumps_threaded << ")\n";
            }
        }

        if (run_tac_output) {
            std::string tac_dump = tac_prog.dump(run_optimize);
            if (!output_file.empty() && !run_asm_output && !run_exe_build) {
                if (!write_output_text(tac_dump, output_file)) return 1;
                if (verbose) {
                    std::cout << (run_optimize ? "[Citu CodeGen 2] Optimized TAC IR written to: "
                                               : "[Citu CodeGen 1] TAC IR written to: ")
                              << output_file << "\n";
                }
            } else {
                std::cout << tac_dump;
            }
        }

        if (run_asm_output || run_exe_build) {
            X86_64CodeGen codegen;
            std::string asm_text = codegen.generate(tac_prog);

            if (run_asm_output) {
                if (!output_file.empty() && !run_exe_build) {
                    if (!write_output_text(asm_text, output_file)) return 1;
                    if (verbose) {
                        std::cout << "[Citu Backend] x86-64 assembly written to: " << output_file << "\n";
                    }
                } else {
                    std::cout << asm_text;
                }
            }

            if (run_exe_build) {
                std::string exe_path = output_file.empty() ? "a.out" : output_file;
                std::string tmp_asm = exe_path + ".tmp_citu.s";
                if (!write_output_text(asm_text, tmp_asm)) return 1;

                std::string cmd = "gcc -x assembler \"" + tmp_asm + "\" -o \"" + exe_path + "\"";
                int link_rc = std::system(cmd.c_str());
                std::remove(tmp_asm.c_str());

                if (link_rc != 0) {
                    std::cerr << "\033[1;31m[Citu Linker] Assembly/linking failed (gcc exit "
                              << link_rc << ").\033[0m\n";
                    return 1;
                }
                std::cout << "\033[1;32m[Citu Linker] Built native executable: " << exe_path << "\033[0m\n";
            }
        }

        if (run_tac_exec) {
            TACVM vm;
            TACRunResult res = vm.execute(tac_prog, std::cin, std::cout);
            if (!res.success) {
                std::cerr << "\033[1;31m[Citu TAC VM] " << res.error_message << "\033[0m\n";
                return 1;
            }
            if (verbose) {
                std::cout << "[Citu TAC VM] Program exited with code " << res.exit_code << "\n";
            }
        }
        return 0;
    }

    std::string ast_representation;
    if (output_json) {
        ASTJsonPrinter json_printer;
        ast_representation = json_printer.print(program_ast.get());
    } else {
        ASTTreePrinter tree_printer;
        ast_representation = tree_printer.print(program_ast.get());
    }

    if (!output_file.empty()) {
        if (!write_output_text(ast_representation, output_file)) return 1;
        if (verbose) {
            std::cout << "[Citu Parser] AST representation written to: " << output_file << "\n";
        }
    } else if (run_ast_output) {
        std::cout << ast_representation << "\n";
    } else {
        std::cout << "\033[1;32m[Citu Compiler] Success: '" << source_file
                  << "' parsed (" << (use_bison ? "Bison" : "SLR-1")
                  << ") and semantically analyzed without errors.\033[0m\n";
    }

    return 0;
}
