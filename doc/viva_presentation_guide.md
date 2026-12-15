# Citu Compiler — Viva Presentation & Technical Decision Guide
**Scope:** Project Start (Phase 1) through Code Gen 2 (Slightly Optimized `.opt.tac`)  
**Student:** Mobeen Qamar (`BSCS23050`) — Information Technology University (ITU)  
**Repository:** https://github.com/Mobeen-Dev/CompilerConstruction  

---

## 1. Executive Summary & Compiler Pipeline

**Citu** is a statically typed, block-structured procedural language combining exact-width systems types (`int16`, `uint16`, `int32`, `uint32`, `float`, `real`, `char`, `void`) with Romanized Urdu control-flow and assignment keywords (`jabtak`, `shro`, `khatam`, `agar`, `magar`, `nikal`, `medalo`, `wapis`, `dikhao`, `parho`).

```mermaid
flowchart LR
    Src[".citu Source"] --> Lex["Flex Lexer (.tok)"]
    Lex --> Parse["SLR(1) Parser (.ast)"]
    Parse --> Sema["Semantic Analyzer (.sym)"]
    Sema --> CG1["Code Gen 1: 1-1 TAC (.tac)"]
    CG1 --> CG2["Code Gen 2: Safe Optimizer (.opt.tac)"]
    CG2 --> VM["TAC VM (--run)"]
```

---

## 2. Chronological Work Progress (Start → Code Gen 2)

| Stage | Commit | Key Deliverables | Verification |
| :--- | :--- | :--- | :--- |
| **Phase 1: Specification** | `9d25775` → `08361d1` (`phase-1`) | Language spec, Flex regexes, EBNF CFG, symbol table/AST/IR specs, 3 canonical examples (`01_linear_search`, `02_factorial_fibonacci`, `03_bubble_sort`), PDF/HTML docs | Spec & examples reviewed |
| **Phase 2: Lexer, Parser & AST** | `b1caecd` (`phase-2`) | Flex scanner ([citu_lexer.l](file:///run/media/mobeen/Projects/CC-proj/src/citu_lexer.l)), Bison LALR(1) parser ([citu_parser.y](file:///run/media/mobeen/Projects/CC-proj/src/citu_parser.y)), Visitor-pattern AST ([ast.hpp](file:///run/media/mobeen/Projects/CC-proj/include/ast.hpp)), Tree/JSON AST printers ([ast_printer.cpp](file:///run/media/mobeen/Projects/CC-proj/src/ast_printer.cpp)), caret diagnostics ([error_reporter.cpp](file:///run/media/mobeen/Projects/CC-proj/src/error_reporter.cpp)) | `12 / 12` tests |
| **Phase 3: SLR(1) & Semantic Analyzer** | `c5d62de` | Custom C++ SLR(1) parser generator & driver ([slr_parser.cpp](file:///run/media/mobeen/Projects/CC-proj/src/slr_parser.cpp)), Scoped Symbol Table ([symbol_table.cpp](file:///run/media/mobeen/Projects/CC-proj/src/symbol_table.cpp)), Semantic Analyzer ([semantic_analyzer.cpp](file:///run/media/mobeen/Projects/CC-proj/src/semantic_analyzer.cpp)) | `119 / 119` tests, `0` SLR(1) conflicts, `94.08%` weighted `gcov` line coverage |
| **Phase 4: Code Gen 1 (1-1 TAC)** | `b71b8aa` | Direct 1-to-1 AST-to-TAC quadruple generator ([tac.cpp](file:///run/media/mobeen/Projects/CC-proj/src/tac.cpp), [tac_generator.cpp](file:///run/media/mobeen/Projects/CC-proj/src/tac_generator.cpp)), `TACVM` stack-frame interpreter ([tac_vm.cpp](file:///run/media/mobeen/Projects/CC-proj/src/tac_vm.cpp)), `--tac` and `--run` CLI flags | `140 / 140` tests, end-to-end runtime output checks |
| **Phase 5: Code Gen 2 (Slightly Optimized)** | `6b7315f` | Conservative fixed-point `TACOptimizer` ([tac_optimizer.cpp](file:///run/media/mobeen/Projects/CC-proj/src/tac_optimizer.cpp)), `--opt-tac` and `--opt` CLI flags, comparison outputs in `test_outputs/` | `162 / 162` tests, byte-for-byte `--opt --run` vs `--run` equivalence |

*(Note: Full `-O1`/`-O2` and Phase 6 x86-64 Exe+ Gen & Linker were later added in `0d76e38`, bringing the suite to `194 / 194`.)*

---

## 3. Key Technical Decisions & Justifications

### 3.1 Language & Grammar Design (Phase 1 & 2)
1. **Eliminating Dangling-Else at the Grammar Level:**
   - In C, `if (c1) if (c2) s1 else s2` is ambiguous. In Citu, `magar` (`else`) is strictly inside its owning `agar ... shro ... khatam` block (`selection_statement -> agar ( expr ) shro stmt_list [magar stmt_list] khatam`). Every block has an explicit `khatam` terminator, making conditionals unambiguous.
2. **Separating Assignment (`medalo`) from Equality (`=` / `==`):**
   - Using `medalo` for assignment frees `=` and `==` to both map to `TOKEN_EQ`, eliminating accidental `if (a = 0)` bugs and preventing assignment expressions from appearing inside conditions.
3. **Visitor Pattern AST (`ASTVisitor`):**
   - `ASTNode::accept(ASTVisitor*)` decouples AST data structures from consumers (`ASTTreePrinter`, `ASTJsonPrinter`, `SemanticAnalyzer`, `TACGenerator`), so new compiler passes are added without modifying node classes.

### 3.2 Hand-Written SLR(1) Parser (`SLR1Parser`) (Phase 3)
1. **Why Stratify the Grammar Instead of Using `%left`/`%right`?**
   - Bison's `%left`/`%right` directives resolve conflicts in an ambiguous `expr -> expr + expr` grammar, which is **not** SLR(1).
   - `SLR1Parser` encodes operator precedence directly into a stratified CFG (`expression` → `logical_or_expr` → `logical_and_expr` → `equality_expr` → `relational_expr` → `additive_expr` → `multiplicative_expr` → `unary_expr` → `primary_expr`).
   - Result verified programmatically (`--slr-table`): **44 terminals, 34 non-terminals, 87 productions, 155 LR(0) states, 0 shift/reduce and 0 reduce/reduce conflicts**.
2. **Why Keep `--bison` as a Fallback?**
   - Keeping `citu_parser.y` selectable via `--bison` allowed automated cross-checking (`SLR(1) AST == Bison AST` on every valid program), which caught subtle edge cases (such as `arr[]` `is_unsized` flags and tiny float literals `0.0000001`).
3. **RAII Stack & Accurate Source Locations:**
   - The SLR(1) value stack (`SLRValue`) stores `std::unique_ptr` / `std::vector` / `std::string`, guaranteeing zero memory leaks even when syntax errors abort mid-parse.
   - Tokens retain exact `first_line` and `first_column` (`col_num - yyleng`), so `LINE DECLARED` in `.sym` and error carets `^` point to the exact identifier or operator rather than the closing `khatam`.

### 3.3 Semantic Analyzer & Scoped Symbol Table (Phase 3)
1. **Cactus-Style Retained Scopes for `.sym` Dumping:**
   - Instead of freeing popped scopes on `khatam`, `ScopedSymbolTable` stores all `Scope` records in `all_scopes` (preserving parent pointers and insertion order) while walking `parent_id` for lookup. This enables `--sym` to dump all global, function, and nested block scopes with `+16(%rbp)` parameter offsets and `-N(%rbp)` local offsets.
2. **Two-Pass Global Resolution:**
   - Pass 1 registers all `FuncDeclAST` signatures (enabling mutual recursion like `is_even`/`is_odd`), while Pass 2 processes global variable declarations in order and validates function bodies.
3. **Safe Numeric Widening + Constant Adaptability:**
   - Widening lattice: `char → int16 → int32 → float → real` and `uint16 → uint32 / int32 → float → real`.
   - Narrowing (`real → float`, `int32 → int16`, `float → int32`) and signed/unsigned mismatches (`int32 ↔ uint32`) are rejected as errors.
   - Pure integer constant expressions (`5`, `-1`, `0xFF`) adapt to `int16`/`uint16`/`uint32`/`char` targets **only when range-checked** (`-32768..32767`, `0..65535`, etc.), so `int16 s medalo s + 1;` works while `int16 s medalo 40000;` or `uint16 u medalo -1;` errors.
4. **Control-Flow & Exact Float Checks:**
   - `all_paths_return_stmt` ensures every non-`void` function returns on all paths (handling `agar ... magar` where both branches return, while conservatively treating `jabtak` as `false`).
   - `LiteralAST` stores `numeric_float` alongside `std::to_string(double)` so `0.0000001` does not round to `"0.000000"` and trigger false division-by-zero errors.

### 3.4 Code Gen 1: 1-to-1 TAC IR & `TACVM` (Phase 4)
1. **Quadruple Representation `(Opcode, Arg1, Arg2, Result)`:**
   - Lowered directly from the AST using a clean visitor (`TACGenerator`) with `t0, t1, ...` temporaries and `L_<kind>_<id>` labels.
2. **Scoped Name Disambiguation (`name#idx`):**
   - When an inner block shadows an outer local variable (e.g., `real x` shadowed by `int32 x` inside `shro ... khatam`), `TACGenerator` emits `x#1` for the inner variable so flat function-level TAC never aliases distinct variables.
3. **Pass-by-Reference Arrays in `TACVM`:**
   - Arrays are backed by `std::shared_ptr<std::vector<RuntimeValue>>`, so passing `data` into `bubble_sort(data, 8)` mutates `data` in place just like C pointers, without raw memory leaks.

### 3.5 Code Gen 2: Slightly Optimized TAC (`.opt.tac`) (Phase 5)
**Design Philosophy:** Apply **conservative, general, 100% semantics-preserving** passes in a fixed-point loop without risking miscompilation:
1. **Constant Folding:** Evaluates literal arithmetic/relational/logical/unary ops at compile time, explicitly **skipping** `DIV`/`MOD` by `0` and `INT64_MIN / -1` so runtime traps are preserved.
2. **Algebraic Identities:** Simplifies `+ 0`, `- 0`, `* 1`, `* 0`, `/ 1`, `% 1`, `x - x`, `x && 0`, `x || 1`, and unary `+`.
3. **Intra-Basic-Block Copy & Constant Propagation:** Resets at every `LABEL`, `JUMP*`, `CALL`, `RETURN`, and `READ*`, making cross-branch or cross-call miscompilation impossible. Skips `PRINT` so `char` formatting is preserved.
4. **Single-Use Temp-to-Target Coalescing:** Folds `OP ..., t_k` + `ASSIGN t_k, _, dst` directly into `OP ..., dst` when `t_k` has exactly 1 write and 1 read (e.g. `ADD, i, 1, t4` + `ASSIGN, t4, _, i` → `ADD, i, 1, i`).
5. **Jump Peephole & Dead/Unreachable Code Elimination:** Folds constant `JUMP_IF_FALSE`/`JUMP_IF_TRUE`, removes jumps to the immediately following label, drops unreferenced labels, removes unreachable code after `JUMP`/`RETURN`, and removes unread pure compiler temporaries — **never** eliminating `CALL` (side effects) or non-constant `DIV`/`MOD`.

**Observed Impact on Canonical Examples (Code Gen 2):**
- `01_linear_search.citu`: `56 → 51` TAC instructions
- `02_factorial_fibonacci.citu`: `62 → 53` TAC instructions
- `03_bubble_sort.citu`: `74 → 70` TAC instructions
- `05_logical_ops.citu`: `29 → 12` TAC instructions (constant branch folding)

---

## 4. Likely Viva Questions & Answers

**Q1: Why is your Citu grammar SLR(1), whereas C's grammar is not?**  
> Two reasons: (1) `agar ... shro ... [magar ...] khatam` bounds every `else` (`magar`) with `khatam`, eliminating dangling-else ambiguity. (2) Expressions are stratified across 8 precedence levels (`||` down to `primary_expr`), and `medalo` is only valid in statements, never inside expressions—so `FOLLOW(primary_expr)` does not contain `medalo`, `(` or `[`, giving 0 shift/reduce and 0 reduce/reduce conflicts across all 155 LR(0) states.

**Q2: How do `assignment_statement` and `expr_statement` avoid a conflict when both can start with `IDENTIFIER`?**  
> After shifting `IDENTIFIER`, `(` shifts into `func_call`, `[` shifts into array indexing, and any operator/`;` reduces `IDENTIFIER -> variable` because neither `(` nor `[` is in `FOLLOW(variable)`. After reducing `variable`, lookahead `medalo` shifts `assignment_statement`, while any expression operator reduces `variable -> primary_expr`, because `medalo` is not in `FOLLOW(primary_expr)`.

**Q3: Why does `02_factorial_fibonacci.citu` pass type checking when `sum` is `real` and `1.0` is `float`?**  
> Our semantic analyzer uses a widening lattice where `float` safely widens to `real` (64-bit IEEE double), and `int32` (`factorial(k)`) widens to `float`/`real` in `1.0 / factorial(k)`. Conversely, assigning `real` to `float` or `float` to `int32` is rejected as a narrowing error.

**Q4: How does your semantic analyzer handle `factorial` where `wapis` is inside `agar` and `magar`, with no `wapis` at the end of the function?**  
> `all_paths_return_stmt` returns `true` for an `IfStmtAST` when **both** `then_branch` and a non-empty `else_branch` guarantee a return on all paths. A `WhileStmtAST` (`jabtak`) returns `false` because a loop may execute 0 times.

**Q5: Why does `TACOptimizer` reset its copy/constant map at `CALL` and `LABEL`?**  
> Resetting at `LABEL`/`JUMP*` keeps propagation strictly intra-basic-block (safe against loop back-edges and conditional joins), and resetting at `CALL` prevents stale assumptions if a callee mutates global variables or arrays.

**Q6: Why not eliminate a `CALL` instruction whose return temp is unused?**  
> Because functions in Citu can have side effects (modifying global variables, mutating array parameters, or calling `dikhao`/`parho`). Only pure instructions writing to unread compiler temporaries are eliminated.

**Q7: Why didn't you fold `10 / 0` during constant folding?**  
> Folding `10 / 0` at compile time would either crash the compiler or silently alter semantics. Leaving zero-divisor `DIV`/`MOD` untouched preserves the runtime division-by-zero trap.

---

## 5. Quick Live Demo Commands for Viva

```bash
# 1. Show SLR(1) grammar, FIRST/FOLLOW, 155 LR(0) states, and 0 conflicts
./bin/citu --slr-table | head -n 30

# 2. Show AST and Symbol Table (.sym)
./bin/citu --ast examples/01_linear_search.citu
./bin/citu --sym examples/01_linear_search.citu

# 3. Compare Code Gen 1 (.tac) vs Code Gen 2 (.opt.tac) with stats
./bin/citu --tac examples/01_linear_search.citu
./bin/citu --opt-tac -v examples/01_linear_search.citu

# 4. Execute unoptimized vs optimized TAC and show identical output
./bin/citu --run examples/02_factorial_fibonacci.citu
./bin/citu --opt --run examples/02_factorial_fibonacci.citu

# 5. Run the complete automated test suite
make test
```
