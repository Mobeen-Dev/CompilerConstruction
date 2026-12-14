#ifndef CITU_X86_64_CODEGEN_HPP
#define CITU_X86_64_CODEGEN_HPP

#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>
#include "tac.hpp"

/**
 * GNU x86-64 Assembly Code Generator (Phase 6: Exe+ Gen & Linker).
 *
 * Translates Citu TAC IR (.tac or .opt.tac) into System V AMD64 ABI
 * compliant GNU x86-64 assembly (.asm) using RIP-relative addressing
 * and PLT calls to libc printf/scanf.
 */
class X86_64CodeGen {
private:
    enum class SlotKind {
        GLOBAL_SCALAR,
        GLOBAL_ARRAY,
        LOCAL_SCALAR,
        LOCAL_ARRAY,
        PARAM_ARRAY,
        TEMP
    };

    struct VarStorage {
        SlotKind kind = SlotKind::TEMP;
        std::string type;      // e.g. "int32", "real", "float", "char", "int16", "uint16", "uint32"
        std::string asm_name;  // for globals: citu_g_<name>
        int rbp_offset = 0;    // negative offset for locals/temps/local arrays
        int array_len = 0;
        bool is_float = false;
    };

    std::ostringstream rodata;
    std::ostringstream data_sec;
    std::ostringstream bss_sec;
    std::ostringstream text_sec;

    std::unordered_map<std::string, VarStorage> globals;
    std::unordered_map<std::string, std::string> func_ret_types;
    std::unordered_map<std::string, std::vector<std::string>> func_param_types;

    std::unordered_map<std::string, std::string> string_labels;
    std::unordered_map<std::string, std::string> float_labels;
    int rodata_str_counter = 0;
    int rodata_flt_counter = 0;

    // Per-function state
    std::unordered_map<std::string, VarStorage> locals;
    int current_stack_bytes = 0;
    std::string current_func_name;
    std::string current_func_ret_type;
    std::vector<std::string> pending_params;

    static int elem_size_bytes(const std::string& type_name);
    static bool is_float_type_name(const std::string& type_name);
    static bool is_int_lit(const std::string& s, int64_t& out);
    static bool is_float_lit(const std::string& s, double& out);
    static bool is_char_lit(const std::string& s, char& out);
    static bool is_string_lit(const std::string& s, std::string& out);
    static std::string escape_asm_string(const std::string& s);

    std::string intern_string(const std::string& unescaped);
    std::string intern_float(double val);

    const VarStorage* lookup_var(const std::string& name) const;
    bool is_float_operand(const std::string& op) const;
    std::string get_operand_type(const std::string& op) const;

    void emit_load_int(const std::string& op, const std::string& reg64);
    void emit_load_float(const std::string& op, const std::string& xmm_reg);
    void emit_load_addr(const std::string& arr_name, const std::string& reg64);
    void emit_store_int(const std::string& dst_name, const std::string& src_reg64);
    void emit_store_float(const std::string& dst_name, const std::string& src_xmm);

    void predeclare_function_signatures(const TACProgram& tac);
    void emit_globals(const TACProgram& tac);
    void emit_function(const std::vector<TACInstruction>& fn_insts);

public:
    std::string generate(const TACProgram& tac);
};

#endif // CITU_X86_64_CODEGEN_HPP
