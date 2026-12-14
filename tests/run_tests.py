#!/usr/bin/env python3
import json
import subprocess
import sys
import tempfile
from pathlib import Path

# ANSI colors
GREEN = "\033[92m"
RED = "\033[91m"
YELLOW = "\033[93m"
BLUE = "\033[94m"
RESET = "\033[0m"
BOLD = "\033[1m"


def run_command(cmd, stdin_data=None):
    result = subprocess.run(cmd, input=stdin_data, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    return result.returncode, result.stdout, result.stderr


def main():
    root_dir = Path(__file__).parent.parent
    citu_bin = root_dir / "bin" / "citu"

    if not citu_bin.exists():
        print(f"{RED}Error: Compiler binary not found at {citu_bin}. Run 'make' first.{RESET}")
        sys.exit(1)

    print(f"\n{BOLD}{BLUE}================================================================={RESET}")
    print(f"{BOLD}{BLUE}                CITU COMPILER TEST SUITE RUNNER                  {RESET}")
    print(f"{BOLD}{BLUE}================================================================={RESET}\n")

    passed_count = 0
    failed_count = 0
    total_tests = 0

    def record(ok, pass_msg, fail_msg, detail=""):
        nonlocal passed_count, failed_count, total_tests
        total_tests += 1
        if ok:
            print(f"  [{GREEN}PASS{RESET}] {pass_msg}")
            passed_count += 1
        else:
            print(f"  [{RED}FAIL{RESET}] {fail_msg}")
            if detail:
                print(f"         {detail}")
            failed_count += 1

    # 1. Canonical Examples (Must succeed with SLR-1 + Semantic Analyzer)
    print(f"{BOLD}1. Canonical Example Suite (examples/):{RESET}")
    example_files = sorted((root_dir / "examples").glob("*.citu"))
    for f in example_files:
        rc, out, err = run_command([str(citu_bin), str(f)])
        record(rc == 0, f"{f.name} (Valid syntax & semantics)",
               f"{f.name} (Expected success, returned {rc})", err.strip())

    # 2. Valid Feature Coverage Tests (Must succeed)
    print(f"\n{BOLD}2. Additional Feature Coverage Suite (tests/valid/):{RESET}")
    valid_files = sorted((root_dir / "tests" / "valid").glob("*.citu"))
    for f in valid_files:
        rc, out, err = run_command([str(citu_bin), str(f)])
        record(rc == 0, f"{f.name} (Valid syntax & semantics)",
               f"{f.name} (Expected success, returned {rc})", err.strip())

    # 3. Negative Lexical Tests (Must fail)
    print(f"\n{BOLD}3. Negative Lexical Error Suite (tests/invalid_lex/):{RESET}")
    lex_err_files = sorted((root_dir / "tests" / "invalid_lex").glob("*.citu"))
    for f in lex_err_files:
        rc, out, err = run_command([str(citu_bin), "--tokens", str(f)])
        record(rc != 0, f"{f.name} (Correctly rejected lexical error)",
               f"{f.name} (Expected lexical failure, but succeeded)")

    # 4. Negative Syntax Tests (Must fail)
    print(f"\n{BOLD}4. Negative Syntax Error Suite (tests/invalid_syntax/):{RESET}")
    syntax_err_files = sorted((root_dir / "tests" / "invalid_syntax").glob("*.citu"))
    for f in syntax_err_files:
        rc, out, err = run_command([str(citu_bin), str(f)])
        record(rc != 0, f"{f.name} (Correctly rejected syntax error)",
               f"{f.name} (Expected syntax failure, but succeeded)")

    # 5. Negative Semantic Tests (Must pass parser and fail in semantic analyzer)
    print(f"\n{BOLD}5. Negative Semantic Error Suite (tests/invalid_semantic/):{RESET}")
    sem_err_files = sorted((root_dir / "tests" / "invalid_semantic").glob("*.citu"))
    for f in sem_err_files:
        rc, out, err = run_command([str(citu_bin), str(f)])
        record(rc != 0 and "Semantic analysis failed" in err,
               f"{f.name} (Correctly rejected semantic error)",
               f"{f.name} (Expected semantic failure, rc={rc})", err.strip())

    # 6. SLR(1) Parser, Precedence, JSON AST, and Symbol Table Verification
    print(f"\n{BOLD}6. SLR(1) Parser, AST Parity & Symbol Table Verification:{RESET}")
    rc, out, err = run_command([str(citu_bin), "--slr-table"])
    record(rc == 0 and "SLR Conflicts : 0 (Grammar is strictly SLR(1))" in out,
           "--slr-table (0 SLR(1) conflicts verified)",
           "--slr-table (Unexpected conflict or non-zero exit)")

    for f in example_files:
        expected_ast = f.with_suffix(".ast")
        if expected_ast.exists():
            rc, out, err = run_command([str(citu_bin), "--ast", str(f)])
            record(rc == 0 and out == expected_ast.read_text(),
                   f"{f.name} --ast matches canonical {expected_ast.name}",
                   f"{f.name} --ast mismatch against {expected_ast.name}")

        rc, out, err = run_command([str(citu_bin), "--sym", str(f)])
        record(rc == 0 and "CITU COMPILER SYMBOL TABLE DUMP" in out and "SCOPE LEVEL 0 [GLOBAL]:" in out,
               f"{f.name} --sym emitted symbol table dump",
               f"{f.name} --sym failed")

    for f in valid_files:
        rc1, slr_ast, _ = run_command([str(citu_bin), "--ast", str(f)])
        rc2, bison_ast, _ = run_command([str(citu_bin), "--bison", "--ast", str(f)])
        record(rc1 == 0 and rc2 == 0 and slr_ast == bison_ast,
               f"{f.name} SLR(1) AST matches Bison AST",
               f"{f.name} SLR(1) vs Bison AST mismatch")

    prec_file = root_dir / "tests" / "valid" / "precedence_shadowing_and_types.citu"
    if prec_file.exists():
        rc, json_out, err = run_command([str(citu_bin), "--ast", "--json", str(prec_file)])
        ok_prec = False
        if rc == 0:
            try:
                ast_obj = json.loads(json_out)
                fn = ast_obj["declarations"][0]
                stmts = fn["body"]["statements"]
                left_sub = stmts[1]["initializer"]
                is_left_assoc = (
                    left_sub["node"] == "BinaryExprAST"
                    and left_sub["op"] == "-"
                    and left_sub["left"]["node"] == "BinaryExprAST"
                    and left_sub["left"]["op"] == "-"
                    and left_sub["right"]["value"] == "2"
                )
                res_expr = stmts[0]["initializer"]
                is_prec_ok = (
                    res_expr["op"] == "-"
                    and res_expr["left"]["op"] == "+"
                    and res_expr["left"]["right"]["op"] == "*"
                    and res_expr["right"]["op"] == "%"
                    and res_expr["right"]["left"]["op"] == "/"
                )
                ok_prec = is_left_assoc and is_prec_ok
            except Exception:
                ok_prec = False
        record(ok_prec,
               "SLR(1) stratified precedence & left-associativity verified via --ast --json",
               "SLR(1) precedence/associativity JSON AST check failed")

    rc, trace_out, _ = run_command([str(citu_bin), "--slr-trace", str(example_files[0])])
    record(rc == 0 and "=== SLR(1) Shift-Reduce Parse Trace ===" in trace_out and "-> acc" in trace_out,
           "--slr-trace emitted full shift-reduce trace ending in ACCEPT",
           "--slr-trace check failed")

    # 7. Exhaustive Grammar, Type Matrix, Semantic Edge-Case & CLI Coverage Suite
    print(f"\n{BOLD}7. Comprehensive Type, Grammar, Edge-Case & CLI Matrix:{RESET}")

    matrix_valid = [
        ("widening_uint32_to_real_and_float", """
            int32 main() shro
                uint32 u medalo 42 ;
                float f medalo u ;
                real r medalo u ;
                char c medalo 65 ;
                int16 s medalo c ;
                int32 i medalo s ;
                r medalo i ;
                wapis 0 ;
            khatam
        """),
        ("const_int_and_float_folding_in_bounds_and_div", """
            int32 main() shro
                int32 arr[12] ;
                int32 a medalo arr[1 * 2] ;
                int32 b medalo arr[6 / 2] ;
                int32 c medalo arr[7 % 3] ;
                int32 d medalo arr[(1 == 1) + (2 != 3) + (1 < 2) + (2 <= 2) + (3 > 1) + (3 >= 3)] ;
                int32 e medalo arr[(1 && 1) + (0 || 1) + (!0)] ;
                int32 f medalo arr[!1] ;
                real x medalo 10.0 / (+2.0 * 1.5) ;
                real y medalo 10.0 / (-1.5 + 3.0) ;
                char z medalo 'A' ;
                arr[z - 'A'] medalo a + b + c + d + e + f ;
                wapis 0 ;
            khatam
        """),
        ("boundary_int_literals_exact_limits", """
            int32 main() shro
                int16 smin medalo -32768 ;
                int16 smax medalo 32767 ;
                uint16 umin medalo 0 ;
                uint16 umax medalo 65535 ;
                uint32 u32max medalo 4294967295 ;
                int32 imin medalo -2147483647 ;
                char cmax medalo 255 ;
                dikhao(smin) ;
                dikhao(smax) ;
                dikhao(umin) ;
                dikhao(umax) ;
                dikhao(u32max) ;
                dikhao(imin) ;
                dikhao(cmax) ;
                wapis 0 ;
            khatam
        """),
        ("void_main_with_multiline_comment_and_empty_stmts", """
            /* multi-line
               comment test */
            void main() shro
                ;
                int32 x medalo 1 ;
                agar ( x = 1 ) shro
                    wapis ;
                khatam
            khatam
        """),
        ("nested_compound_returns_all_paths", """
            int32 classify(int32 x) shro
                agar ( x < 0 ) shro
                    shro
                        wapis -1 ;
                    khatam
                magar
                    agar ( x == 0 ) shro
                        wapis 0 ;
                    magar
                        wapis 1 ;
                    khatam
                khatam
            khatam
            int32 main() shro
                wapis classify(5) ;
            khatam
        """),
        ("global_var_and_char_escapes", """
            int32 g_a medalo 10 ;
            int32 g_b medalo g_a + 5 ;
            int32 main() shro
                char c1 medalo '\\t' ;
                char c2 medalo '\\r' ;
                char c3 medalo '\\\\' ;
                char c4 medalo '\\'' ;
                dikhao("escaped: \\\"hi\\\"") ;
                dikhao(c1) ; dikhao(c2) ; dikhao(c3) ; dikhao(c4) ;
                wapis g_b ;
            khatam
        """),
        ("all_relational_and_logical_ops", """
            int32 main() shro
                int32 a medalo 5 ;
                int32 b medalo 10 ;
                int32 r1 medalo (a < b) && (a <= b) && (b > a) && (b >= a) ;
                int32 r2 medalo (a != b) || (a == b) || (a = 5) ;
                int32 r3 medalo !0 + (+a) + (-a) ;
                wapis (r1 && r2) + r3 - r3 ;
            khatam
        """),
    ]

    matrix_invalid_semantic = [
        ("neg_const_to_uint16",
         "int32 main() shro uint16 u medalo -1 ; wapis 0 ; khatam",
         "negative constant -1 cannot be assigned to unsigned type 'uint16'"),
        ("neg_const_to_uint32",
         "int32 main() shro uint32 u medalo -5 ; wapis 0 ; khatam",
         "negative constant -5 cannot be assigned to unsigned type 'uint32'"),
        ("overflow_int16_const",
         "int32 main() shro int16 s medalo 40000 ; wapis 0 ; khatam",
         "integer constant 40000 is out of range for 'int16'"),
        ("overflow_uint16_const",
         "int32 main() shro uint16 u medalo 70000 ; wapis 0 ; khatam",
         "integer constant 70000 is out of range for 'uint16'"),
        ("overflow_char_const",
         "int32 main() shro char c medalo 300 ; wapis 0 ; khatam",
         "integer constant 300 is out of range for 'char'"),
        ("narrow_float_to_int32",
         "int32 main() shro float f medalo 1.5 ; int32 x medalo f ; wapis 0 ; khatam",
         "narrowing or incompatible conversion from 'float' to 'int32'"),
        ("narrow_int32_to_int16",
         "int32 main() shro int32 x medalo 5 ; int16 s medalo x ; wapis 0 ; khatam",
         "narrowing or incompatible conversion from 'int32' to 'int16'"),
        ("narrow_uint32_to_uint16",
         "int32 main() shro uint32 x medalo 5 ; uint16 s medalo x ; wapis 0 ; khatam",
         "narrowing or incompatible conversion from 'uint32' to 'uint16'"),
        ("assign_whole_array_to_scalar",
         "int32 main() shro int32 a[3] ; int32 x medalo a ; wapis 0 ; khatam",
         "Array 'a' must be indexed"),
        ("assign_func_to_scalar",
         "int32 f() shro wapis 1 ; khatam int32 main() shro int32 x medalo f ; wapis 0 ; khatam",
         "Cannot use function 'f'"),
        ("assign_to_func_target",
         "int32 f() shro wapis 1 ; khatam int32 main() shro f medalo 1 ; wapis 0 ; khatam",
         "Cannot use function 'f' as an assignable variable"),
        ("index_scalar_var",
         "int32 main() shro int32 x medalo 1 ; int32 y medalo x[0] ; wapis 0 ; khatam",
         "Cannot index non-array variable 'x'"),
        ("negative_array_index",
         "int32 main() shro int32 a[3] ; a[-1] medalo 5 ; wapis 0 ; khatam",
         "Array index -1 is negative"),
        ("zero_size_array_var",
         "int32 main() shro int32 a[0] ; wapis 0 ; khatam",
         "Array 'a' must have a positive size"),
        ("zero_size_array_param",
         "void f(int32 a[0]) shro wapis ; khatam int32 main() shro wapis 0 ; khatam",
         "Array parameter 'a' must have a positive size"),
        ("void_param",
         "void f(void x) shro wapis ; khatam int32 main() shro wapis 0 ; khatam",
         "cannot have type 'void'"),
        ("duplicate_function_decl",
         "void f() shro khatam void f() shro khatam int32 main() shro wapis 0 ; khatam",
         "Redeclaration of function 'f'"),
        ("main_wrong_return_type",
         "float main() shro wapis 1.0 ; khatam",
         "'main' function must return 'int32' or 'void'"),
        ("non_void_empty_return",
         "int32 f() shro wapis ; khatam int32 main() shro wapis f() ; khatam",
         "Non-void function 'f' must return a value"),
        ("return_type_mismatch",
         "int32 f() shro wapis 1.5 ; khatam int32 main() shro wapis f() ; khatam",
         "Invalid return type in function 'f'"),
        ("while_return_not_guaranteed",
         "int32 f(int32 n) shro jabtak ( n > 0 ) shro wapis n ; khatam khatam int32 main() shro wapis f(1) ; khatam",
         "does not return a value on all control paths"),
        ("wrong_arg_count",
         "int32 add(int32 a, int32 b) shro wapis a + b ; khatam int32 main() shro wapis add(1) ; khatam",
         "expects 2 argument(s), but got 1"),
        ("scalar_arg_for_array_param",
         "void f(int32 a[2]) shro khatam int32 main() shro int32 x medalo 1 ; f(x) ; wapis 0 ; khatam",
         "expects array 'int32[2]', got scalar 'int32'"),
        ("indexed_elem_for_array_param",
         "void f(int32 a[2]) shro khatam int32 main() shro int32 arr[2] ; f(arr[0]) ; wapis 0 ; khatam",
         "expects array 'int32[2]', got 'int32'"),
        ("array_base_type_mismatch",
         "void f(int32 a[2]) shro khatam int32 main() shro float arr[2] ; f(arr) ; wapis 0 ; khatam",
         "Array element type mismatch"),
        ("arg_scalar_type_narrowing",
         "void f(int16 x) shro khatam int32 main() shro int32 y medalo 5 ; f(y) ; wapis 0 ; khatam",
         "Type mismatch for argument 1 of 'f'"),
        ("dikhao_void_call",
         "void f() shro khatam int32 main() shro dikhao(f()) ; wapis 0 ; khatam",
         "Cannot output expression of type 'void'"),
        ("parho_array_target",
         "int32 main() shro int32 a[2] ; parho(a) ; wapis 0 ; khatam",
         "Array 'a' must be indexed"),
        ("non_scalar_agar_cond",
         "int32 main() shro agar ( \"hello\" ) shro khatam wapis 0 ; khatam",
         "Condition in 'agar' statement must be a scalar numeric expression"),
        ("non_scalar_jabtak_cond",
         "int32 main() shro jabtak ( \"hello\" ) shro khatam wapis 0 ; khatam",
         "Condition in 'jabtak' loop must be a scalar numeric expression"),
        ("logical_and_on_string",
         "int32 main() shro int32 x medalo (\"a\" && 1) ; wapis 0 ; khatam",
         "Logical operator '&&' requires scalar numeric operands"),
        ("unary_not_on_string",
         "int32 main() shro int32 x medalo !\"a\" ; wapis 0 ; khatam",
         "Logical NOT '!' cannot be applied to 'string'"),
        ("unary_plus_on_string",
         "int32 main() shro int32 x medalo +\"a\" ; wapis 0 ; khatam",
         "Unary operator '+' requires numeric operand"),
        ("arithmetic_on_strings",
         "int32 main() shro int32 x medalo \"a\" + 1 ; wapis 0 ; khatam",
         "invalid non-numeric operand types"),
        ("signed_unsigned_32_var_add",
         "int32 main() shro int32 s medalo 1 ; uint32 u medalo 2 ; int32 x medalo s + u ; wapis 0 ; khatam",
         "incompatible signed/unsigned operands"),
        ("const_float_div_by_zero",
         "int32 main() shro real x medalo 1.0 / (2.5 - 2.5) ; wapis 0 ; khatam",
         "Division by zero in constant expression"),
        ("const_modulo_by_zero",
         "int32 main() shro int32 x medalo 5 % (2 - 2) ; wapis 0 ; khatam",
         "Modulo by zero in constant expression"),
        ("self_referential_var_init",
         "int32 main() shro int32 x medalo x + 1 ; wapis 0 ; khatam",
         "Undeclared variable 'x'"),
        ("local_redecl_same_block",
         "int32 main() shro int32 x medalo 1 ; int32 x medalo 2 ; wapis 0 ; khatam",
         "Redeclaration of 'x' in the same scope"),
    ]

    matrix_invalid_syntax = [
        ("missing_lparen_agar", "int32 main() shro agar x == 1 ) shro khatam wapis 0 ; khatam"),
        ("missing_shro_jabtak", "int32 main() shro jabtak ( 1 ) khatam wapis 0 ; khatam"),
        ("bad_array_size_token", "int32 main() shro int32 a[abc] ; wapis 0 ; khatam"),
        ("missing_rparen_call", "int32 f(int32 x) shro wapis x ; khatam int32 main() shro wapis f(1 ; khatam"),
        ("trailing_comma_params", "int32 f(int32 a,) shro wapis a ; khatam int32 main() shro wapis 0 ; khatam"),
        ("trailing_comma_args", "int32 f(int32 a) shro wapis a ; khatam int32 main() shro wapis f(1,) ; khatam"),
    ]

    with tempfile.TemporaryDirectory() as tmpdir:
        tmp = Path(tmpdir)

        for name, code in matrix_valid:
            p = tmp / f"{name}.citu"
            p.write_text(code)
            rc, _, err = run_command([str(citu_bin), str(p)])
            record(rc == 0, f"matrix valid: {name}", f"matrix valid FAILED: {name}", err.strip())

        for name, code, expected_err in matrix_invalid_semantic:
            p = tmp / f"{name}.citu"
            p.write_text(code)
            rc, _, err = run_command([str(citu_bin), str(p)])
            record(rc != 0 and expected_err in err,
                   f"matrix semantic error: {name}",
                   f"matrix semantic error FAILED: {name} (expected '{expected_err}')",
                   err.strip())

        for name, code in matrix_invalid_syntax:
            p = tmp / f"{name}.citu"
            p.write_text(code)
            rc, _, err = run_command([str(citu_bin), str(p)])
            record(rc != 0 and "syntax error" in err,
                   f"matrix syntax error: {name}",
                   f"matrix syntax error FAILED: {name}",
                   err.strip())

        # CLI flags & error-path coverage
        all_tokens_file = tmp / "all_tokens.citu"
        all_tokens_file.write_text("""
            int16 f1(uint16 a, uint32 b, float c, real d, char e) shro
                int32 arr[2] ;
                arr[0] medalo 1 ;
                agar ( a < b && c <= d || !(a != b) ) shro
                    jabtak ( a >= 0 ) shro
                        a medalo a - 1 ;
                        nikal ;
                    khatam
                magar
                    parho(arr[1]) ;
                khatam
                dikhao("ok") ;
                wapis (1 + 2 - 3 * 4 / 2 % 2) ;
            khatam
            void v() shro wapis ; khatam
            int32 main() shro
                dikhao('x') ;
                dikhao(1.5) ;
                wapis f1(1, 2, 1.0, 2.0, 'a') ;
            khatam
        """)

        tok_out = tmp / "out.tok"
        ast_out = tmp / "out.ast"
        sym_out = tmp / "out.sym"
        tbl_out = tmp / "out.slr"

        rc, out, _ = run_command([str(citu_bin), "--help"])
        record(rc == 0 and "Usage:" in out, "CLI --help", "CLI --help failed")

        rc, _, _ = run_command([str(citu_bin)])
        record(rc != 0, "CLI no-args returns non-zero", "CLI no-args should fail")

        rc, _, err = run_command([str(citu_bin), "--unknown-opt"])
        record(rc != 0 and "Unknown command line option" in err, "CLI unknown option rejected", "CLI unknown option failed")

        rc, _, err = run_command([str(citu_bin), "-o"])
        record(rc != 0 and "Missing filename" in err, "CLI -o missing filename rejected", "CLI -o missing filename failed")

        rc, _, err = run_command([str(citu_bin), str(tmp / "does_not_exist.citu")])
        record(rc != 0 and "Could not open source file" in err, "CLI missing input file rejected", "CLI missing input failed")

        rc, _, err = run_command([str(citu_bin), "--ast", str(all_tokens_file), "-o", "/nonexistent_dir_xyz/out.ast"])
        record(rc != 0 and "Could not open output file" in err, "CLI unwritable output file rejected", "CLI unwritable output failed")

        rc, out, _ = run_command([str(citu_bin), "--tokens", str(all_tokens_file)])
        record(rc == 0 and "TOKEN_UINT32" in out and "TOKEN_REAL" in out and "TOKEN_CHAR_LITERAL" in out,
               "CLI --tokens emits full token spectrum to stdout", "CLI --tokens stdout failed")

        rc, out, _ = run_command([str(citu_bin), "--tokens", str(all_tokens_file), "-v", "-o", str(tok_out)])
        record(rc == 0 and tok_out.exists() and "[Citu Lexer]" in out,
               "CLI --tokens -v -o <file>", "CLI --tokens -v -o failed")

        rc, out, _ = run_command([str(citu_bin), "--ast", str(all_tokens_file), "-v", "-o", str(ast_out)])
        record(rc == 0 and ast_out.exists() and "[Citu Parser]" in out,
               "CLI --ast -v -o <file>", "CLI --ast -v -o failed")

        rc, out, _ = run_command([str(citu_bin), "--sym", str(all_tokens_file), "-v", "-o", str(sym_out)])
        record(rc == 0 and sym_out.exists() and "[Citu Semantic Analyzer]" in out and "f1" in sym_out.read_text(),
               "CLI --sym -v -o <file>", "CLI --sym -v -o failed")

        rc, _, _ = run_command([str(citu_bin), "--slr-table", "-o", str(tbl_out)])
        record(rc == 0 and tbl_out.exists() and "LR(0) States" in tbl_out.read_text(),
               "CLI --slr-table -o <file>", "CLI --slr-table -o failed")

        rc, out, _ = run_command([str(citu_bin), "--slr-table", str(all_tokens_file)])
        record(rc == 0 and "CITU SLR(1) PARSER GENERATOR REPORT" in out and "Success:" in out,
               "CLI --slr-table <file>", "CLI --slr-table <file> failed")

        rc, _, err = run_command([str(citu_bin), "--bison", str(root_dir / "tests" / "invalid_syntax" / "err_missing_semicolon.citu")])
        record(rc != 0 and "Compilation failed" in err,
               "CLI --bison rejects syntax error cleanly", "CLI --bison syntax error check failed")

    # 8. Code Gen 1: TAC IR Generation & End-to-End Runtime Execution
    print(f"\n{BOLD}8. Code Gen 1 (TAC IR & Runtime Execution Verification):{RESET}")
    for f in example_files + valid_files:
        rc, tac_out, err = run_command([str(citu_bin), "--tac", str(f)])
        record(rc == 0 and "FUNC_BEGIN main" in tac_out and "FUNC_END main" in tac_out,
               f"{f.name} --tac generated valid TAC IR",
               f"{f.name} --tac failed", err.strip())

    runtime_expectations = [
        (root_dir / "examples" / "01_linear_search.citu", None,
         ["Target element found at index:", "5"]),
        (root_dir / "examples" / "02_factorial_fibonacci.citu", None,
         ["Factorial of 5 is:", "120", "Approximation series sum:", "1.71667"]),
        (root_dir / "examples" / "03_bubble_sort.citu", None,
         ["Original array initialized.", "Array sorted successfully.", "11", "12", "22", "25", "34", "45", "64", "90"]),
        (root_dir / "tests" / "valid" / "arrays_and_calls.citu", None, ["100"]),
        (root_dir / "tests" / "valid" / "logical_ops.citu", None,
         ["Both conditions met with &&", "At least one condition met with ||", "Inequality verified with !"]),
        (root_dir / "tests" / "valid" / "nested_loops.citu", None, ["100"]),
        (root_dir / "tests" / "valid" / "binary_search_and_globals.citu", None,
         ["Element found at index:", "4", "Comparisons:", "2"]),
        (root_dir / "tests" / "valid" / "precedence_shadowing_and_types.citu", "7\n",
         ["Z", "42", "250.015", "4097"]),
        (root_dir / "tests" / "valid" / "semantic_types_and_scoping.citu", "55\n",
         ["99", "A", "19"]),
    ]

    for f, stdin_text, expected_lines in runtime_expectations:
        rc, run_out, err = run_command([str(citu_bin), "--run", str(f)], stdin_data=stdin_text)
        actual_lines = [line.strip() for line in run_out.strip().splitlines()]
        ok_run = rc == 0 and all(exp.strip() in actual_lines for exp in expected_lines)
        record(ok_run,
               f"{f.name} --run produced expected output",
               f"{f.name} --run output mismatch (rc={rc})",
               f"actual={actual_lines}, err={err.strip()}")

    with tempfile.TemporaryDirectory() as tmpdir:
        tmp = Path(tmpdir)
        tac_out_file = tmp / "sample.tac"
        rc, out, _ = run_command([str(citu_bin), "--tac", str(example_files[0]), "-v", "-o", str(tac_out_file)])
        record(rc == 0 and tac_out_file.exists() and "[Citu CodeGen 1]" in out and "FUNC_BEGIN linear_search" in tac_out_file.read_text(),
               "CLI --tac -v -o <file> wrote .tac file",
               "CLI --tac -v -o <file> failed")

        div0_prog = tmp / "rt_div0.citu"
        div0_prog.write_text("int32 main() shro int32 d medalo 0 ; int32 x medalo 10 / d ; wapis x ; khatam")
        rc, _, err = run_command([str(citu_bin), "--run", str(div0_prog)])
        record(rc != 0 and "division by zero" in err,
               "TAC VM runtime division-by-zero caught",
               "TAC VM runtime div-by-zero check failed", err.strip())

        oob_prog = tmp / "rt_oob.citu"
        oob_prog.write_text("int32 main() shro int32 idx medalo 9 ; int32 a[3] ; a[idx] medalo 1 ; wapis 0 ; khatam")
        rc, _, err = run_command([str(citu_bin), "--run", str(oob_prog)])
        record(rc != 0 and "array index out of bounds" in err,
               "TAC VM runtime out-of-bounds array access caught",
               "TAC VM runtime OOB check failed", err.strip())

    # 9. Code Gen 2: Safe TAC Optimization & Semantic Equivalence Verification
    print(f"\n{BOLD}9. Code Gen 2 (TAC Optimization & Equivalence Verification):{RESET}")
    for f, stdin_text, _ in runtime_expectations:
        rc_tac, opt_tac_out, err_tac = run_command([str(citu_bin), "--opt-tac", str(f)])
        record(rc_tac == 0 and "OPTIMIZED THREE-ADDRESS CODE (.opt.tac)" in opt_tac_out,
               f"{f.name} --opt-tac generated .opt.tac",
               f"{f.name} --opt-tac failed", err_tac.strip())

        rc_unopt, out_unopt, _ = run_command([str(citu_bin), "--run", str(f)], stdin_data=stdin_text)
        rc_o1, out_o1, err_o1 = run_command([str(citu_bin), "-O1", "--run", str(f)], stdin_data=stdin_text)
        rc_opt, out_opt, err_opt = run_command([str(citu_bin), "-O2", "--run", str(f)], stdin_data=stdin_text)
        record(rc_unopt == 0 and rc_o1 == 0 and out_unopt == out_o1,
               f"{f.name} -O1 --run matches unoptimized --run byte-for-byte",
               f"{f.name} -O1 --run output mismatch", err_o1.strip())
        record(rc_unopt == 0 and rc_opt == 0 and out_unopt == out_opt,
               f"{f.name} -O2 --run matches unoptimized --run byte-for-byte",
               f"{f.name} -O2 --run output mismatch", err_opt.strip())

    with tempfile.TemporaryDirectory() as tmpdir:
        tmp = Path(tmpdir)

        # Constant folding + algebraic identities + dead branch + unreachable code
        fold_prog = tmp / "opt_fold.citu"
        fold_prog.write_text("""
            int32 main() shro
                int32 a medalo 2 + 3 * 4 ;
                int32 b medalo a * 1 + 0 ;
                int32 c medalo b - b ;
                int32 d medalo b * 0 ;
                agar ( 1 ) shro
                    dikhao(a + c + d) ;
                magar
                    dikhao(999) ;
                khatam
                wapis 0 ;
                dikhao(888) ;
            khatam
        """)
        rc_t, opt_t, _ = run_command([str(citu_bin), "--opt-tac", str(fold_prog)])
        rc_r, opt_r, _ = run_command([str(citu_bin), "--opt", "--run", str(fold_prog)])
        record(rc_t == 0 and rc_r == 0 and opt_r.strip() == "14" and
               "999" not in opt_t and "888" not in opt_t and "MUL, 3, 4" not in opt_t,
               "CodeGen 2 folded constants, algebraic identities, dead branch, and unreachable code",
               "CodeGen 2 optimization folding check failed", opt_t)

        # Safety: side-effecting CALL with unused return value must NOT be eliminated
        side_prog = tmp / "opt_side_effect.citu"
        side_prog.write_text("""
            int32 g medalo 0 ;
            int32 bump() shro
                g medalo g + 1 ;
                wapis g ;
            khatam
            int32 main() shro
                bump() ;
                bump() ;
                dikhao(g) ;
                wapis 0 ;
            khatam
        """)
        rc_s, out_s, _ = run_command([str(citu_bin), "--opt", "--run", str(side_prog)])
        record(rc_s == 0 and out_s.strip() == "2",
               "CodeGen 2 preserves side-effecting CALL with unused return value",
               "CodeGen 2 CALL preservation check failed", out_s)

        # Safety: runtime div-by-zero must NOT be silently eliminated
        div0_opt = tmp / "opt_div0.citu"
        div0_opt.write_text("int32 main() shro int32 d medalo 0 ; int32 x medalo 10 / d ; dikhao(x) ; wapis 0 ; khatam")
        rc_d, _, err_d = run_command([str(citu_bin), "--opt", "--run", str(div0_opt)])
        record(rc_d != 0 and "division by zero" in err_d,
               "CodeGen 2 preserves runtime division-by-zero trap",
               "CodeGen 2 div-by-zero safety check failed", err_d.strip())

        opt_out_file = tmp / "sample.opt.tac"
        rc_o, out_o, _ = run_command([str(citu_bin), "--opt-tac", str(example_files[0]), "-v", "-o", str(opt_out_file)])
        record(rc_o == 0 and opt_out_file.exists() and "[Citu Optimizer O2]" in out_o,
               "CLI --opt-tac -v -o <file> wrote .opt.tac with O1/O2 stats",
               "CLI --opt-tac -v -o <file> failed")

        # Optimizer 1: Local CSE & strength reduction (x * 2 -> x + x)
        o1_prog = tmp / "o1_cse_strength.citu"
        o1_prog.write_text("""
            int32 compute(int32 a, int32 b) shro
                int32 r1 medalo (a + b) * 2 ;
                int32 r2 medalo (b + a) * 2 ;
                wapis r1 + r2 ;
            khatam
            int32 main() shro
                dikhao(compute(3, 4)) ;
                wapis 0 ;
            khatam
        """)
        rc_1t, out_1t, _ = run_command([str(citu_bin), "-O1", "--tac", "-v", str(o1_prog)])
        rc_1r, out_1r, _ = run_command([str(citu_bin), "-O1", "--run", str(o1_prog)])
        record(rc_1t == 0 and rc_1r == 0 and out_1r.strip() == "28" and
               "cse=" in out_1t and "cse=0" not in out_1t and "MUL" not in out_1t,
               "Optimizer 1 (-O1) performed commutative CSE and x*2 strength reduction",
               "Optimizer 1 CSE/strength reduction check failed", out_1t)

        # Optimizer 2: Global CFG constant propagation + liveness DCE
        o2_global_prog = tmp / "o2_global_df.citu"
        o2_global_prog.write_text("""
            int32 test_df(int32 n) shro
                int32 k medalo 10 ;
                int32 unused medalo n + 5 ;
                agar ( n > 0 ) shro
                    unused medalo 1 ;
                    wapis k + 5 ;
                magar
                    unused medalo 2 ;
                    wapis k + 15 ;
                khatam
            khatam
            int32 main() shro
                dikhao(test_df(1)) ;
                dikhao(test_df(0)) ;
                wapis 0 ;
            khatam
        """)
        rc_2t, out_2t, _ = run_command([str(citu_bin), "-O2", "--tac", "-v", str(o2_global_prog)])
        rc_2r, out_2r, _ = run_command([str(citu_bin), "-O2", "--run", str(o2_global_prog)])
        record(rc_2t == 0 and rc_2r == 0 and out_2r.strip().splitlines() == ["15", "25"] and
               "g_const=0" not in out_2t and "g_dce=0" not in out_2t,
               "Optimizer 2 (-O2) performed CFG global constant propagation and liveness DCE",
               "Optimizer 2 global dataflow check failed", out_2t)

        # Optimizer 2: Loop-Invariant Code Motion (LICM) with 0-trip and N-trip safety
        o2_licm_prog = tmp / "o2_licm.citu"
        o2_licm_prog.write_text("""
            int32 loop_sum(int32 n, int32 a, int32 b, int32 c) shro
                int32 i medalo 0 ;
                int32 sum medalo 0 ;
                int32 inv medalo 0 ;
                jabtak ( i < n ) shro
                    inv medalo (a * b) + c ;
                    sum medalo sum + inv + i ;
                    i medalo i + 1 ;
                khatam
                wapis sum ;
            khatam
            int32 main() shro
                dikhao(loop_sum(4, 2, 3, 5)) ;
                dikhao(loop_sum(0, 2, 3, 5)) ;
                wapis 0 ;
            khatam
        """)
        rc_lt, out_lt, _ = run_command([str(citu_bin), "-O2", "--tac", "-v", str(o2_licm_prog)])
        rc_lu, out_lu, _ = run_command([str(citu_bin), "--run", str(o2_licm_prog)])
        rc_lo, out_lo, _ = run_command([str(citu_bin), "-O2", "--run", str(o2_licm_prog)])
        record(rc_lt == 0 and rc_lu == 0 and rc_lo == 0 and
               out_lu == out_lo and out_lo.strip().splitlines() == ["50", "0"] and
               "licm=0" not in out_lt and
               out_lt.find("MUL, a, b") < out_lt.find("L_LOOP_START_"),
               "Optimizer 2 (-O2) hoisted loop-invariant code (LICM) preserving 0-trip & N-trip semantics",
               "Optimizer 2 LICM check failed", out_lt)

    # 10. Phase 6: x86-64 Assembly Gen, Linker & Native Executable Verification
    print(f"\n{BOLD}10. Phase 6 (x86-64 Assembly, Linker & Native Execution):{RESET}")
    with tempfile.TemporaryDirectory() as tmpdir:
        tmp = Path(tmpdir)

        for idx_f, (f, stdin_text, _) in enumerate(runtime_expectations):
            rc_asm, asm_out, err_asm = run_command([str(citu_bin), "--asm", str(f)])
            record(rc_asm == 0 and ".section .text" in asm_out and ".globl main" in asm_out,
                   f"{f.name} --asm generated x86-64 assembly",
                   f"{f.name} --asm failed", err_asm.strip())

            exe_unopt = tmp / f"bin_unopt_{idx_f}"
            exe_opt = tmp / f"bin_opt_{idx_f}"

            rc_e1, _, err_e1 = run_command([str(citu_bin), "--exe", str(f), "-o", str(exe_unopt)])
            rc_e2, _, err_e2 = run_command([str(citu_bin), "-O2", "--exe", str(f), "-o", str(exe_opt)])
            rc_vm, vm_out, _ = run_command([str(citu_bin), "--run", str(f)], stdin_data=stdin_text)

            ok_native = False
            detail = ""
            if rc_e1 == 0 and rc_e2 == 0 and exe_unopt.exists() and exe_opt.exists():
                rc_r1, nat_out1, nat_err1 = run_command([str(exe_unopt)], stdin_data=stdin_text)
                rc_r2, nat_out2, nat_err2 = run_command([str(exe_opt)], stdin_data=stdin_text)
                ok_native = (rc_r1 == 0 and rc_r2 == 0 and nat_out1 == vm_out and nat_out2 == vm_out)
                if not ok_native:
                    detail = f"r1={rc_r1}, r2={rc_r2}, vm={vm_out!r}, nat1={nat_out1!r}, nat2={nat_out2!r}, e={nat_err1}{nat_err2}"
            else:
                detail = f"link rc1={rc_e1} ({err_e1.strip()}), rc2={rc_e2} ({err_e2.strip()})"

            record(ok_native,
                   f"{f.name} native x86-64 binaries (unopt & -O2) match TAC VM output",
                   f"{f.name} native executable parity failed", detail)

        # Verify --asm -v -o <file>
        asm_file = tmp / "sample.asm"
        rc_af, out_af, _ = run_command([str(citu_bin), "--asm", str(example_files[0]), "-v", "-o", str(asm_file)])
        record(rc_af == 0 and asm_file.exists() and "[Citu Backend]" in out_af,
               "CLI --asm -v -o <file> wrote .asm file",
               "CLI --asm -v -o <file> failed")

        # Verify >6 arguments (stack-passed parameters on System V AMD64 ABI) + mixed float/int args
        many_args_src = tmp / "many_args.citu"
        many_args_src.write_text("""
            int32 sum8(int32 a, int32 b, int32 c, int32 d, int32 e, int32 f, int32 g, int32 h) shro
                wapis a + b + c + d + e + f + g + h ;
            khatam
            real mix_flt(int32 i, real r, float fl) shro
                wapis i + r + fl ;
            khatam
            int32 main() shro
                dikhao(sum8(1, 2, 3, 4, 5, 6, 7, 8)) ;
                dikhao(mix_flt(10, 2.5, 1.5)) ;
                wapis 0 ;
            khatam
        """)
        many_exe = tmp / "many_args_exe"
        rc_me, _, err_me = run_command([str(citu_bin), "-O2", "--exe", str(many_args_src), "-o", str(many_exe)])
        rc_mr, out_mr, _ = run_command([str(many_exe)]) if rc_me == 0 else (1, "", err_me)
        record(rc_me == 0 and rc_mr == 0 and out_mr.strip().splitlines() == ["36", "14"],
               "System V AMD64 >6 stack params & mixed int/float/real native execution verified",
               "System V AMD64 many-args native test failed", out_mr + err_me)

    # Summary
    print(f"\n{BOLD}{BLUE}================================================================={RESET}")
    print(f"{BOLD}Test Results Summary:{RESET}")
    print(f"  Total Tests : {total_tests}")
    print(f"  Passed      : {GREEN}{passed_count}{RESET}")
    print(f"  Failed      : {RED if failed_count > 0 else GREEN}{failed_count}{RESET}")
    print(f"{BOLD}{BLUE}================================================================={RESET}\n")

    if failed_count > 0:
        sys.exit(1)
    else:
        print(f"{BOLD}{GREEN}ALL {total_tests} TESTS PASSED SUCCESSFULLY!{RESET}\n")
        sys.exit(0)


if __name__ == "__main__":
    main()
