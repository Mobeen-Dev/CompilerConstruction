#include "x86_64_codegen.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <iomanip>

int X86_64CodeGen::elem_size_bytes(const std::string& type_name) {
    if (type_name == "char") return 1;
    if (type_name == "int16" || type_name == "uint16") return 2;
    if (type_name == "int32" || type_name == "uint32" || type_name == "float") return 4;
    if (type_name == "real") return 8;
    return 8;
}

bool X86_64CodeGen::is_float_type_name(const std::string& type_name) {
    return type_name == "float" || type_name == "real";
}

bool X86_64CodeGen::is_int_lit(const std::string& s, int64_t& out) {
    if (s.empty() || s == "_") return false;
    bool looks_num = std::isdigit(static_cast<unsigned char>(s[0])) ||
                     ((s[0] == '-' || s[0] == '+') && s.size() > 1 &&
                      std::isdigit(static_cast<unsigned char>(s[1])));
    if (!looks_num) return false;
    bool is_hex = (s.rfind("0x", 0) == 0 || s.rfind("0X", 0) == 0 ||
                   s.rfind("-0x", 0) == 0 || s.rfind("-0X", 0) == 0);
    if (!is_hex && (s.find('.') != std::string::npos ||
                    s.find('e') != std::string::npos ||
                    s.find('E') != std::string::npos)) {
        return false;
    }
    try {
        size_t idx = 0;
        out = std::stoll(s, &idx, 0);
        return idx == s.size();
    } catch (...) {
        return false;
    }
}

bool X86_64CodeGen::is_float_lit(const std::string& s, double& out) {
    if (s.empty() || s == "_") return false;
    bool looks_num = std::isdigit(static_cast<unsigned char>(s[0])) ||
                     ((s[0] == '-' || s[0] == '+') && s.size() > 1 &&
                      std::isdigit(static_cast<unsigned char>(s[1])));
    if (!looks_num) return false;
    bool is_hex = (s.rfind("0x", 0) == 0 || s.rfind("0X", 0) == 0 ||
                   s.rfind("-0x", 0) == 0 || s.rfind("-0X", 0) == 0);
    if (is_hex) return false;
    if (s.find('.') == std::string::npos &&
        s.find('e') == std::string::npos &&
        s.find('E') == std::string::npos) {
        return false;
    }
    try {
        size_t idx = 0;
        out = std::stod(s, &idx);
        return idx == s.size();
    } catch (...) {
        return false;
    }
}

bool X86_64CodeGen::is_char_lit(const std::string& s, char& out) {
    if (s.size() >= 3 && s.front() == '\'' && s.back() == '\'') {
        std::string inner = s.substr(1, s.size() - 2);
        if (inner.size() == 2 && inner[0] == '\\') {
            switch (inner[1]) {
                case 'n':  out = '\n'; return true;
                case 't':  out = '\t'; return true;
                case 'r':  out = '\r'; return true;
                case '\\': out = '\\'; return true;
                case '\'': out = '\''; return true;
                default:   out = inner[1]; return true;
            }
        }
        out = inner.empty() ? '\0' : inner[0];
        return true;
    }
    return false;
}

bool X86_64CodeGen::is_string_lit(const std::string& s, std::string& out) {
    if (s.size() >= 2 && s.front() == '"' && s.back() == '"') {
        std::string raw = s.substr(1, s.size() - 2);
        std::string res;
        for (size_t i = 0; i < raw.size(); ++i) {
            if (raw[i] == '\\' && i + 1 < raw.size()) {
                char nxt = raw[++i];
                switch (nxt) {
                    case 'n':  res.push_back('\n'); break;
                    case 't':  res.push_back('\t'); break;
                    case 'r':  res.push_back('\r'); break;
                    case '\\': res.push_back('\\'); break;
                    case '"':  res.push_back('"'); break;
                    default:   res.push_back(nxt); break;
                }
            } else {
                res.push_back(raw[i]);
            }
        }
        out = std::move(res);
        return true;
    }
    return false;
}

std::string X86_64CodeGen::escape_asm_string(const std::string& s) {
    std::ostringstream oss;
    for (unsigned char c : s) {
        if (c == '\\') oss << "\\\\";
        else if (c == '"') oss << "\\\"";
        else if (c == '\n') oss << "\\n";
        else if (c == '\t') oss << "\\t";
        else if (c == '\r') oss << "\\r";
        else if (c < 32 || c >= 127) {
            oss << "\\" << std::oct << std::setw(3) << std::setfill('0') << static_cast<int>(c) << std::dec;
        } else {
            oss << static_cast<char>(c);
        }
    }
    return oss.str();
}

std::string X86_64CodeGen::intern_string(const std::string& unescaped) {
    auto it = string_labels.find(unescaped);
    if (it != string_labels.end()) return it->second;
    std::string lbl = ".LC_STR_" + std::to_string(rodata_str_counter++);
    string_labels[unescaped] = lbl;
    rodata << lbl << ":\n    .string \"" << escape_asm_string(unescaped) << "\"\n";
    return lbl;
}

std::string X86_64CodeGen::intern_float(double val) {
    uint64_t bits = 0;
    std::memcpy(&bits, &val, sizeof(double));
    std::string key = std::to_string(bits);
    auto it = float_labels.find(key);
    if (it != float_labels.end()) return it->second;
    std::string lbl = ".LC_FLT_" + std::to_string(rodata_flt_counter++);
    float_labels[key] = lbl;
    rodata << "    .align 8\n" << lbl << ":\n    .quad " << bits << " # " << val << "\n";
    return lbl;
}

const X86_64CodeGen::VarStorage* X86_64CodeGen::lookup_var(const std::string& name) const {
    auto it = locals.find(name);
    if (it != locals.end()) return &it->second;
    auto git = globals.find(name);
    if (git != globals.end()) return &git->second;
    return nullptr;
}

bool X86_64CodeGen::is_float_operand(const std::string& op) const {
    double dv = 0.0;
    if (is_float_lit(op, dv)) return true;
    const VarStorage* vs = lookup_var(op);
    return vs && vs->is_float;
}

std::string X86_64CodeGen::get_operand_type(const std::string& op) const {
    double dv = 0.0;
    int64_t iv = 0;
    char cv = 0;
    std::string sv;
    if (is_string_lit(op, sv)) return "string";
    if (is_char_lit(op, cv)) return "char";
    if (is_float_lit(op, dv)) return "real";
    if (is_int_lit(op, iv)) return "int32";
    const VarStorage* vs = lookup_var(op);
    return vs ? vs->type : "int32";
}

void X86_64CodeGen::emit_load_int(const std::string& op, const std::string& reg64) {
    int64_t iv = 0;
    char cv = 0;
    if (is_int_lit(op, iv)) {
        text_sec << "    movabsq $" << iv << ", " << reg64 << "\n";
        return;
    }
    if (is_char_lit(op, cv)) {
        text_sec << "    movq $" << static_cast<int>(static_cast<unsigned char>(cv)) << ", " << reg64 << "\n";
        return;
    }
    const VarStorage* vs = lookup_var(op);
    if (!vs) {
        text_sec << "    xorq " << reg64 << ", " << reg64 << "\n";
        return;
    }
    if (vs->kind == SlotKind::GLOBAL_SCALAR) {
        text_sec << "    movq " << vs->asm_name << "(%rip), " << reg64 << "\n";
    } else {
        text_sec << "    movq " << vs->rbp_offset << "(%rbp), " << reg64 << "\n";
    }
}

void X86_64CodeGen::emit_load_float(const std::string& op, const std::string& xmm_reg) {
    double dv = 0.0;
    int64_t iv = 0;
    char cv = 0;
    if (is_float_lit(op, dv)) {
        std::string lbl = intern_float(dv);
        text_sec << "    movsd " << lbl << "(%rip), " << xmm_reg << "\n";
        return;
    }
    if (is_int_lit(op, iv) || is_char_lit(op, cv)) {
        emit_load_int(op, "%rax");
        text_sec << "    cvtsi2sdq %rax, " << xmm_reg << "\n";
        return;
    }
    const VarStorage* vs = lookup_var(op);
    if (!vs) {
        text_sec << "    pxor " << xmm_reg << ", " << xmm_reg << "\n";
        return;
    }
    if (vs->is_float) {
        if (vs->kind == SlotKind::GLOBAL_SCALAR) {
            text_sec << "    movsd " << vs->asm_name << "(%rip), " << xmm_reg << "\n";
        } else {
            text_sec << "    movsd " << vs->rbp_offset << "(%rbp), " << xmm_reg << "\n";
        }
    } else {
        emit_load_int(op, "%rax");
        text_sec << "    cvtsi2sdq %rax, " << xmm_reg << "\n";
    }
}

void X86_64CodeGen::emit_load_addr(const std::string& arr_name, const std::string& reg64) {
    const VarStorage* vs = lookup_var(arr_name);
    if (!vs) {
        text_sec << "    xorq " << reg64 << ", " << reg64 << "\n";
        return;
    }
    if (vs->kind == SlotKind::GLOBAL_ARRAY) {
        text_sec << "    leaq " << vs->asm_name << "(%rip), " << reg64 << "\n";
    } else if (vs->kind == SlotKind::LOCAL_ARRAY) {
        text_sec << "    leaq " << vs->rbp_offset << "(%rbp), " << reg64 << "\n";
    } else if (vs->kind == SlotKind::PARAM_ARRAY) {
        text_sec << "    movq " << vs->rbp_offset << "(%rbp), " << reg64 << "\n";
    } else if (vs->kind == SlotKind::GLOBAL_SCALAR) {
        text_sec << "    leaq " << vs->asm_name << "(%rip), " << reg64 << "\n";
    } else {
        text_sec << "    leaq " << vs->rbp_offset << "(%rbp), " << reg64 << "\n";
    }
}

void X86_64CodeGen::emit_store_int(const std::string& dst_name, const std::string& src_reg64) {
    const VarStorage* vs = lookup_var(dst_name);
    if (!vs) return;

    if (src_reg64 != "%rax") {
        text_sec << "    movq " << src_reg64 << ", %rax\n";
    }

    if (vs->type == "int16") {
        text_sec << "    movswq %ax, %rax\n";
    } else if (vs->type == "uint16") {
        text_sec << "    movzwq %ax, %rax\n";
    } else if (vs->type == "int32") {
        text_sec << "    cltq\n";
    } else if (vs->type == "uint32") {
        text_sec << "    movl %eax, %eax\n";
    } else if (vs->type == "char") {
        text_sec << "    movzbq %al, %rax\n";
    } else if (vs->is_float) {
        text_sec << "    cvtsi2sdq %rax, %xmm0\n";
        emit_store_float(dst_name, "%xmm0");
        return;
    }

    if (vs->kind == SlotKind::GLOBAL_SCALAR) {
        text_sec << "    movq %rax, " << vs->asm_name << "(%rip)\n";
    } else {
        text_sec << "    movq %rax, " << vs->rbp_offset << "(%rbp)\n";
    }
}

void X86_64CodeGen::emit_store_float(const std::string& dst_name, const std::string& src_xmm) {
    const VarStorage* vs = lookup_var(dst_name);
    if (!vs) return;

    if (!vs->is_float) {
        text_sec << "    cvttsd2siq " << src_xmm << ", %rax\n";
        emit_store_int(dst_name, "%rax");
        return;
    }

    if (vs->type == "float") {
        text_sec << "    cvtsd2ss " << src_xmm << ", %xmm15\n";
        text_sec << "    cvtss2sd %xmm15, " << src_xmm << "\n";
    }

    if (vs->kind == SlotKind::GLOBAL_SCALAR) {
        text_sec << "    movsd " << src_xmm << ", " << vs->asm_name << "(%rip)\n";
    } else {
        text_sec << "    movsd " << src_xmm << ", " << vs->rbp_offset << "(%rbp)\n";
    }
}

void X86_64CodeGen::predeclare_function_signatures(const TACProgram& tac) {
    func_ret_types.clear();
    func_param_types.clear();

    for (size_t i = 0; i < tac.instructions.size(); ++i) {
        const auto& in = tac.instructions[i];
        if (in.op == TACOp::FUNC_BEGIN) {
            std::string fname = in.arg1;
            func_ret_types[fname] = in.arg2;
            std::vector<std::string> ptypes;
            for (size_t k = i + 1; k < tac.instructions.size(); ++k) {
                const auto& pin = tac.instructions[k];
                if (pin.op == TACOp::PARAM_DECL) {
                    ptypes.push_back(pin.arg2);
                } else if (pin.op != TACOp::ALLOC_VAR && pin.op != TACOp::ALLOC_ARR) {
                    break;
                }
            }
            func_param_types[fname] = std::move(ptypes);
        }
    }
}

void X86_64CodeGen::emit_globals(const TACProgram& tac) {
    globals.clear();
    for (const auto& in : tac.instructions) {
        if (in.op == TACOp::FUNC_BEGIN) break;
        if (in.op == TACOp::GLOBAL_VAR) {
            std::string asm_lbl = "citu_g_" + in.arg1;
            VarStorage vs;
            vs.kind = SlotKind::GLOBAL_SCALAR;
            vs.type = in.arg2;
            vs.asm_name = asm_lbl;
            vs.is_float = is_float_type_name(in.arg2);
            globals[in.arg1] = vs;

            data_sec << "    .align 8\n" << asm_lbl << ":\n";
            if (vs.is_float) {
                double dv = 0.0;
                int64_t iv = 0;
                if (in.result != "_") {
                    if (is_float_lit(in.result, dv)) {
                        // ok
                    } else if (is_int_lit(in.result, iv)) {
                        dv = static_cast<double>(iv);
                    }
                }
                uint64_t bits = 0;
                std::memcpy(&bits, &dv, sizeof(double));
                data_sec << "    .quad " << bits << " # " << dv << "\n";
            } else {
                int64_t iv = 0;
                char cv = 0;
                if (in.result != "_") {
                    if (is_int_lit(in.result, iv)) {
                        // ok
                    } else if (is_char_lit(in.result, cv)) {
                        iv = static_cast<unsigned char>(cv);
                    }
                }
                data_sec << "    .quad " << iv << "\n";
            }
        } else if (in.op == TACOp::GLOBAL_ARR) {
            std::string asm_lbl = "citu_g_" + in.arg1;
            int cnt = std::stoi(in.result);
            int esz = elem_size_bytes(in.arg2);
            int total = std::max(8, ((cnt * esz + 7) / 8) * 8);

            VarStorage vs;
            vs.kind = SlotKind::GLOBAL_ARRAY;
            vs.type = in.arg2;
            vs.asm_name = asm_lbl;
            vs.array_len = cnt;
            vs.is_float = is_float_type_name(in.arg2);
            globals[in.arg1] = vs;

            bss_sec << "    .align 8\n" << asm_lbl << ":\n    .zero " << total << "\n";
        }
    }
}

void X86_64CodeGen::emit_function(const std::vector<TACInstruction>& fn_insts) {
    locals.clear();
    pending_params.clear();
    current_stack_bytes = 0;
    current_func_name = fn_insts.front().arg1;
    current_func_ret_type = fn_insts.front().arg2;

    std::vector<std::string> param_names_in_order;

    auto alloc_slot = [&](const std::string& name, SlotKind kind, const std::string& type_name, int arr_len = 0) {
        if (locals.count(name)) return;
        VarStorage vs;
        vs.kind = kind;
        vs.type = type_name;
        vs.array_len = arr_len;
        vs.is_float = is_float_type_name(type_name);
        int bytes = 8;
        if (kind == SlotKind::LOCAL_ARRAY) {
            int esz = elem_size_bytes(type_name);
            bytes = std::max(8, ((arr_len * esz + 7) / 8) * 8);
        }
        current_stack_bytes += bytes;
        vs.rbp_offset = -current_stack_bytes;
        locals[name] = vs;
    };

    // Pass 1: allocate slots for parameters, declared locals/arrays, and infer temp types
    for (size_t i = 1; i + 1 < fn_insts.size(); ++i) {
        const auto& in = fn_insts[i];
        if (in.op == TACOp::PARAM_DECL) {
            std::string pt = in.arg2;
            if (pt.size() >= 2 && pt.substr(pt.size() - 2) == "[]") {
                std::string elem_t = pt.substr(0, pt.size() - 2);
                alloc_slot(in.arg1, SlotKind::PARAM_ARRAY, elem_t);
            } else {
                alloc_slot(in.arg1, SlotKind::LOCAL_SCALAR, pt);
            }
            param_names_in_order.push_back(in.arg1);
        } else if (in.op == TACOp::ALLOC_VAR) {
            alloc_slot(in.arg1, SlotKind::LOCAL_SCALAR, in.arg2);
        } else if (in.op == TACOp::ALLOC_ARR) {
            alloc_slot(in.arg1, SlotKind::LOCAL_ARRAY, in.arg2, std::stoi(in.result));
        }
    }

    // Pass 2: infer & allocate compiler temporaries (or any undeclared temp targets)
    for (size_t i = 1; i + 1 < fn_insts.size(); ++i) {
        const auto& in = fn_insts[i];
        auto ensure_temp = [&](const std::string& name, const std::string& type_name) {
            if (name == "_" || lookup_var(name) != nullptr) return;
            alloc_slot(name, SlotKind::TEMP, type_name);
        };

        switch (in.op) {
            case TACOp::ASSIGN:
            case TACOp::UMINUS:
            case TACOp::UPLUS:
                ensure_temp(in.result, is_float_operand(in.arg1) ? "real" : "int32");
                break;
            case TACOp::NOT:
            case TACOp::EQ: case TACOp::NEQ: case TACOp::LT:
            case TACOp::LTE: case TACOp::GT: case TACOp::GTE:
            case TACOp::AND: case TACOp::OR:
                ensure_temp(in.result, "int32");
                break;
            case TACOp::ADD: case TACOp::SUB: case TACOp::MUL:
            case TACOp::DIV: case TACOp::MOD:
                ensure_temp(in.result,
                            (is_float_operand(in.arg1) || is_float_operand(in.arg2)) ? "real" : "int32");
                break;
            case TACOp::LOAD_ARR: {
                const VarStorage* arr_vs = lookup_var(in.arg1);
                ensure_temp(in.result, arr_vs ? arr_vs->type : "int32");
                break;
            }
            case TACOp::CALL:
                if (in.result != "_") {
                    auto rit = func_ret_types.find(in.arg1);
                    ensure_temp(in.result, (rit != func_ret_types.end()) ? rit->second : "int32");
                }
                break;
            default:
                break;
        }
    }

    // 16-byte align stack frame
    int aligned_frame = ((current_stack_bytes + 15) / 16) * 16;

    text_sec << "\n.globl " << current_func_name << "\n"
             << ".type " << current_func_name << ", @function\n"
             << current_func_name << ":\n"
             << "    pushq %rbp\n"
             << "    movq %rsp, %rbp\n";
    if (aligned_frame > 0) {
        text_sec << "    subq $" << aligned_frame << ", %rsp\n";
    }

    // Save incoming System V AMD64 ABI arguments into parameter slots
    const char* gp_regs[6] = {"%rdi", "%rsi", "%rdx", "%rcx", "%r8", "%r9"};
    int gp_idx = 0;
    int xmm_idx = 0;
    int stack_param_off = 16;
    for (const auto& pname : param_names_in_order) {
        const VarStorage& pvs = locals[pname];
        if (pvs.kind != SlotKind::PARAM_ARRAY && pvs.is_float) {
            if (xmm_idx < 8) {
                text_sec << "    movsd %xmm" << xmm_idx++ << ", " << pvs.rbp_offset << "(%rbp)\n";
            } else {
                text_sec << "    movsd " << stack_param_off << "(%rbp), %xmm0\n";
                text_sec << "    movsd %xmm0, " << pvs.rbp_offset << "(%rbp)\n";
                stack_param_off += 8;
            }
        } else {
            if (gp_idx < 6) {
                text_sec << "    movq " << gp_regs[gp_idx++] << ", " << pvs.rbp_offset << "(%rbp)\n";
            } else {
                text_sec << "    movq " << stack_param_off << "(%rbp), %rax\n";
                text_sec << "    movq %rax, " << pvs.rbp_offset << "(%rbp)\n";
                stack_param_off += 8;
            }
        }
    }

    std::string epilogue_lbl = ".L_EPILOGUE_" + current_func_name;

    for (size_t i = 1; i + 1 < fn_insts.size(); ++i) {
        const auto& in = fn_insts[i];
        switch (in.op) {
            case TACOp::PARAM_DECL:
            case TACOp::ALLOC_VAR:
            case TACOp::ALLOC_ARR:
                break;

            case TACOp::LABEL:
                text_sec << "." << in.result << ":\n";
                break;

            case TACOp::JUMP:
                text_sec << "    jmp ." << in.result << "\n";
                break;

            case TACOp::JUMP_IF_FALSE:
                if (is_float_operand(in.arg1)) {
                    emit_load_float(in.arg1, "%xmm0");
                    text_sec << "    pxor %xmm1, %xmm1\n"
                             << "    ucomisd %xmm1, %xmm0\n"
                             << "    je ." << in.result << "\n";
                } else {
                    emit_load_int(in.arg1, "%rax");
                    text_sec << "    testq %rax, %rax\n"
                             << "    je ." << in.result << "\n";
                }
                break;

            case TACOp::JUMP_IF_TRUE:
                if (is_float_operand(in.arg1)) {
                    emit_load_float(in.arg1, "%xmm0");
                    text_sec << "    pxor %xmm1, %xmm1\n"
                             << "    ucomisd %xmm1, %xmm0\n"
                             << "    jne ." << in.result << "\n";
                } else {
                    emit_load_int(in.arg1, "%rax");
                    text_sec << "    testq %rax, %rax\n"
                             << "    jne ." << in.result << "\n";
                }
                break;

            case TACOp::ASSIGN: {
                const VarStorage* dst_vs = lookup_var(in.result);
                bool dst_flt = (dst_vs && dst_vs->is_float) || is_float_operand(in.arg1);
                if (dst_flt) {
                    emit_load_float(in.arg1, "%xmm0");
                    emit_store_float(in.result, "%xmm0");
                } else {
                    emit_load_int(in.arg1, "%rax");
                    emit_store_int(in.result, "%rax");
                }
                break;
            }

            case TACOp::UPLUS:
                if (is_float_operand(in.arg1)) {
                    emit_load_float(in.arg1, "%xmm0");
                    emit_store_float(in.result, "%xmm0");
                } else {
                    emit_load_int(in.arg1, "%rax");
                    emit_store_int(in.result, "%rax");
                }
                break;

            case TACOp::UMINUS:
                if (is_float_operand(in.arg1)) {
                    emit_load_float(in.arg1, "%xmm0");
                    text_sec << "    pxor %xmm1, %xmm1\n"
                             << "    subsd %xmm0, %xmm1\n"
                             << "    movsd %xmm1, %xmm0\n";
                    emit_store_float(in.result, "%xmm0");
                } else {
                    emit_load_int(in.arg1, "%rax");
                    text_sec << "    negq %rax\n";
                    emit_store_int(in.result, "%rax");
                }
                break;

            case TACOp::NOT:
                if (is_float_operand(in.arg1)) {
                    emit_load_float(in.arg1, "%xmm0");
                    text_sec << "    pxor %xmm1, %xmm1\n"
                             << "    ucomisd %xmm1, %xmm0\n"
                             << "    sete %al\n"
                             << "    setnp %dl\n"
                             << "    andb %dl, %al\n"
                             << "    movzbq %al, %rax\n";
                } else {
                    emit_load_int(in.arg1, "%rax");
                    text_sec << "    testq %rax, %rax\n"
                             << "    sete %al\n"
                             << "    movzbq %al, %rax\n";
                }
                emit_store_int(in.result, "%rax");
                break;

            case TACOp::ADD:
            case TACOp::SUB:
            case TACOp::MUL:
            case TACOp::DIV:
            case TACOp::MOD: {
                bool use_flt = is_float_operand(in.arg1) || is_float_operand(in.arg2);
                if (use_flt) {
                    emit_load_float(in.arg1, "%xmm0");
                    emit_load_float(in.arg2, "%xmm1");
                    if (in.op == TACOp::ADD) text_sec << "    addsd %xmm1, %xmm0\n";
                    else if (in.op == TACOp::SUB) text_sec << "    subsd %xmm1, %xmm0\n";
                    else if (in.op == TACOp::MUL) text_sec << "    mulsd %xmm1, %xmm0\n";
                    else if (in.op == TACOp::DIV) text_sec << "    divsd %xmm1, %xmm0\n";
                    emit_store_float(in.result, "%xmm0");
                } else {
                    emit_load_int(in.arg1, "%rax");
                    emit_load_int(in.arg2, "%rcx");
                    if (in.op == TACOp::ADD) {
                        text_sec << "    addq %rcx, %rax\n";
                    } else if (in.op == TACOp::SUB) {
                        text_sec << "    subq %rcx, %rax\n";
                    } else if (in.op == TACOp::MUL) {
                        text_sec << "    imulq %rcx, %rax\n";
                    } else if (in.op == TACOp::DIV) {
                        text_sec << "    cqto\n    idivq %rcx\n";
                    } else if (in.op == TACOp::MOD) {
                        text_sec << "    cqto\n    idivq %rcx\n    movq %rdx, %rax\n";
                    }
                    emit_store_int(in.result, "%rax");
                }
                break;
            }

            case TACOp::EQ:
            case TACOp::NEQ:
            case TACOp::LT:
            case TACOp::LTE:
            case TACOp::GT:
            case TACOp::GTE: {
                bool use_flt = is_float_operand(in.arg1) || is_float_operand(in.arg2);
                if (use_flt) {
                    emit_load_float(in.arg1, "%xmm0");
                    emit_load_float(in.arg2, "%xmm1");
                    text_sec << "    ucomisd %xmm1, %xmm0\n";
                    if (in.op == TACOp::EQ)       text_sec << "    sete %al\n";
                    else if (in.op == TACOp::NEQ) text_sec << "    setne %al\n";
                    else if (in.op == TACOp::LT)  text_sec << "    setb %al\n";
                    else if (in.op == TACOp::LTE) text_sec << "    setbe %al\n";
                    else if (in.op == TACOp::GT)  text_sec << "    seta %al\n";
                    else if (in.op == TACOp::GTE) text_sec << "    setae %al\n";
                    text_sec << "    movzbq %al, %rax\n";
                } else {
                    emit_load_int(in.arg1, "%rax");
                    emit_load_int(in.arg2, "%rcx");
                    text_sec << "    cmpq %rcx, %rax\n";
                    if (in.op == TACOp::EQ)       text_sec << "    sete %al\n";
                    else if (in.op == TACOp::NEQ) text_sec << "    setne %al\n";
                    else if (in.op == TACOp::LT)  text_sec << "    setl %al\n";
                    else if (in.op == TACOp::LTE) text_sec << "    setle %al\n";
                    else if (in.op == TACOp::GT)  text_sec << "    setg %al\n";
                    else if (in.op == TACOp::GTE) text_sec << "    setge %al\n";
                    text_sec << "    movzbq %al, %rax\n";
                }
                emit_store_int(in.result, "%rax");
                break;
            }

            case TACOp::AND:
            case TACOp::OR: {
                auto test_to_bool = [&](const std::string& op, const std::string& dst_reg) {
                    if (is_float_operand(op)) {
                        emit_load_float(op, "%xmm0");
                        text_sec << "    pxor %xmm1, %xmm1\n"
                                 << "    ucomisd %xmm1, %xmm0\n"
                                 << "    setne %al\n"
                                 << "    movzbq %al, " << dst_reg << "\n";
                    } else {
                        emit_load_int(op, "%rax");
                        text_sec << "    testq %rax, %rax\n"
                                 << "    setne %al\n"
                                 << "    movzbq %al, " << dst_reg << "\n";
                    }
                };
                test_to_bool(in.arg1, "%rcx");
                test_to_bool(in.arg2, "%rax");
                if (in.op == TACOp::AND) text_sec << "    andq %rcx, %rax\n";
                else text_sec << "    orq %rcx, %rax\n";
                emit_store_int(in.result, "%rax");
                break;
            }

            case TACOp::LOAD_ARR: {
                const VarStorage* arr_vs = lookup_var(in.arg1);
                int esz = arr_vs ? elem_size_bytes(arr_vs->type) : 4;
                emit_load_int(in.arg2, "%rcx");
                emit_load_addr(in.arg1, "%rdx");
                if (arr_vs && arr_vs->is_float) {
                    if (arr_vs->type == "float") {
                        text_sec << "    movss (%rdx,%rcx,4), %xmm0\n"
                                 << "    cvtss2sd %xmm0, %xmm0\n";
                    } else {
                        text_sec << "    movsd (%rdx,%rcx,8), %xmm0\n";
                    }
                    emit_store_float(in.result, "%xmm0");
                } else {
                    if (esz == 1) {
                        text_sec << "    movzbq (%rdx,%rcx,1), %rax\n";
                    } else if (esz == 2) {
                        if (arr_vs && arr_vs->type == "uint16") {
                            text_sec << "    movzwq (%rdx,%rcx,2), %rax\n";
                        } else {
                            text_sec << "    movswq (%rdx,%rcx,2), %rax\n";
                        }
                    } else if (esz == 4) {
                        if (arr_vs && arr_vs->type == "uint32") {
                            text_sec << "    movl (%rdx,%rcx,4), %eax\n";
                        } else {
                            text_sec << "    movslq (%rdx,%rcx,4), %rax\n";
                        }
                    } else {
                        text_sec << "    movq (%rdx,%rcx,8), %rax\n";
                    }
                    emit_store_int(in.result, "%rax");
                }
                break;
            }

            case TACOp::STORE_ARR: {
                const VarStorage* arr_vs = lookup_var(in.arg2);
                int esz = arr_vs ? elem_size_bytes(arr_vs->type) : 4;
                emit_load_int(in.result, "%rcx"); // index
                emit_load_addr(in.arg2, "%rdx");  // base
                if (arr_vs && arr_vs->is_float) {
                    emit_load_float(in.arg1, "%xmm0");
                    if (arr_vs->type == "float") {
                        text_sec << "    cvtsd2ss %xmm0, %xmm0\n"
                                 << "    movss %xmm0, (%rdx,%rcx,4)\n";
                    } else {
                        text_sec << "    movsd %xmm0, (%rdx,%rcx,8)\n";
                    }
                } else {
                    emit_load_int(in.arg1, "%rax");
                    if (esz == 1)      text_sec << "    movb %al, (%rdx,%rcx,1)\n";
                    else if (esz == 2) text_sec << "    movw %ax, (%rdx,%rcx,2)\n";
                    else if (esz == 4) text_sec << "    movl %eax, (%rdx,%rcx,4)\n";
                    else               text_sec << "    movq %rax, (%rdx,%rcx,8)\n";
                }
                break;
            }

            case TACOp::PARAM:
                pending_params.push_back(in.arg1);
                break;

            case TACOp::CALL: {
                size_t nargs = static_cast<size_t>(std::stoul(in.arg2));
                std::vector<std::string> call_args;
                if (nargs > 0 && pending_params.size() >= nargs) {
                    size_t start = pending_params.size() - nargs;
                    call_args.assign(
                        pending_params.begin() + static_cast<std::ptrdiff_t>(start),
                        pending_params.end());
                    pending_params.resize(start);
                }

                const auto& ptypes = func_param_types[in.arg1];
                struct StackArg { std::string val; bool is_flt; bool is_arr; };
                std::vector<StackArg> stack_args;

                int c_gp = 0;
                int c_xmm = 0;
                for (size_t a = 0; a < call_args.size(); ++a) {
                    std::string pt = (a < ptypes.size()) ? ptypes[a] : "int32";
                    bool p_is_arr = (pt.size() >= 2 && pt.substr(pt.size() - 2) == "[]");
                    bool p_is_flt = !p_is_arr && is_float_type_name(pt);

                    if (p_is_flt) {
                        if (c_xmm < 8) {
                            emit_load_float(call_args[a], "%xmm" + std::to_string(c_xmm++));
                        } else {
                            stack_args.push_back({call_args[a], true, false});
                        }
                    } else {
                        if (c_gp < 6) {
                            if (p_is_arr) {
                                emit_load_addr(call_args[a], gp_regs[c_gp++]);
                            } else {
                                emit_load_int(call_args[a], gp_regs[c_gp++]);
                            }
                        } else {
                            stack_args.push_back({call_args[a], false, p_is_arr});
                        }
                    }
                }

                // Maintain 16-byte stack alignment if pushing extra stack args
                size_t stack_bytes = stack_args.size() * 8;
                size_t pad_bytes = (stack_bytes % 16 != 0) ? 8 : 0;
                if (pad_bytes > 0) text_sec << "    subq $8, %rsp\n";
                for (auto it = stack_args.rbegin(); it != stack_args.rend(); ++it) {
                    if (it->is_flt) {
                        emit_load_float(it->val, "%xmm0");
                        text_sec << "    subq $8, %rsp\n"
                                 << "    movsd %xmm0, (%rsp)\n";
                    } else {
                        if (it->is_arr) emit_load_addr(it->val, "%rax");
                        else emit_load_int(it->val, "%rax");
                        text_sec << "    pushq %rax\n";
                    }
                }

                text_sec << "    call " << in.arg1 << "\n";
                if (stack_bytes + pad_bytes > 0) {
                    text_sec << "    addq $" << (stack_bytes + pad_bytes) << ", %rsp\n";
                }

                if (in.result != "_") {
                    auto rit = func_ret_types.find(in.arg1);
                    bool ret_flt = (rit != func_ret_types.end() && is_float_type_name(rit->second));
                    if (ret_flt) emit_store_float(in.result, "%xmm0");
                    else emit_store_int(in.result, "%rax");
                }
                break;
            }

            case TACOp::RETURN:
                if (in.arg1 != "_") {
                    if (is_float_type_name(current_func_ret_type)) {
                        emit_load_float(in.arg1, "%xmm0");
                    } else {
                        emit_load_int(in.arg1, "%rax");
                    }
                } else if (current_func_name == "main") {
                    text_sec << "    xorl %eax, %eax\n";
                }
                text_sec << "    jmp " << epilogue_lbl << "\n";
                break;

            case TACOp::PRINT: {
                std::string str_content;
                std::string op_type = get_operand_type(in.arg1);
                if (is_string_lit(in.arg1, str_content)) {
                    std::string slbl = intern_string(str_content);
                    text_sec << "    leaq .FMT_STR(%rip), %rdi\n"
                             << "    leaq " << slbl << "(%rip), %rsi\n"
                             << "    xorl %eax, %eax\n"
                             << "    call printf@PLT\n";
                } else if (op_type == "float" || op_type == "real") {
                    emit_load_float(in.arg1, "%xmm0");
                    text_sec << "    leaq .FMT_FLT(%rip), %rdi\n"
                             << "    movl $1, %eax\n"
                             << "    call printf@PLT\n";
                } else if (op_type == "char") {
                    emit_load_int(in.arg1, "%rsi");
                    text_sec << "    leaq .FMT_CHAR(%rip), %rdi\n"
                             << "    xorl %eax, %eax\n"
                             << "    call printf@PLT\n";
                } else {
                    emit_load_int(in.arg1, "%rsi");
                    text_sec << "    leaq .FMT_INT(%rip), %rdi\n"
                             << "    xorl %eax, %eax\n"
                             << "    call printf@PLT\n";
                }
                break;
            }

            case TACOp::READ: {
                const VarStorage* vs = lookup_var(in.result);
                if (!vs) break;
                // Read into scratch 8-byte slot on stack (pushq/popq keeps 16-byte align with 16-byte sub)
                text_sec << "    subq $16, %rsp\n";
                if (vs->is_float) {
                    text_sec << "    leaq .FMT_SCAN_FLT(%rip), %rdi\n"
                             << "    movq %rsp, %rsi\n"
                             << "    xorl %eax, %eax\n"
                             << "    call scanf@PLT\n"
                             << "    movsd (%rsp), %xmm0\n"
                             << "    addq $16, %rsp\n";
                    emit_store_float(in.result, "%xmm0");
                } else if (vs->type == "char") {
                    text_sec << "    leaq .FMT_SCAN_CHAR(%rip), %rdi\n"
                             << "    movq %rsp, %rsi\n"
                             << "    xorl %eax, %eax\n"
                             << "    call scanf@PLT\n"
                             << "    movzbq (%rsp), %rax\n"
                             << "    addq $16, %rsp\n";
                    emit_store_int(in.result, "%rax");
                } else {
                    text_sec << "    leaq .FMT_SCAN_INT(%rip), %rdi\n"
                             << "    movq %rsp, %rsi\n"
                             << "    xorl %eax, %eax\n"
                             << "    call scanf@PLT\n"
                             << "    movq (%rsp), %rax\n"
                             << "    addq $16, %rsp\n";
                    emit_store_int(in.result, "%rax");
                }
                break;
            }

            case TACOp::READ_ARR: {
                const VarStorage* arr_vs = lookup_var(in.arg1);
                if (!arr_vs) break;
                int esz = elem_size_bytes(arr_vs->type);
                text_sec << "    subq $16, %rsp\n";
                if (arr_vs->is_float) {
                    text_sec << "    leaq .FMT_SCAN_FLT(%rip), %rdi\n"
                             << "    movq %rsp, %rsi\n"
                             << "    xorl %eax, %eax\n"
                             << "    call scanf@PLT\n"
                             << "    movsd (%rsp), %xmm0\n"
                             << "    addq $16, %rsp\n";
                    emit_load_int(in.arg2, "%rcx");
                    emit_load_addr(in.arg1, "%rdx");
                    if (arr_vs->type == "float") {
                        text_sec << "    cvtsd2ss %xmm0, %xmm0\n"
                                 << "    movss %xmm0, (%rdx,%rcx,4)\n";
                    } else {
                        text_sec << "    movsd %xmm0, (%rdx,%rcx,8)\n";
                    }
                } else {
                    text_sec << "    leaq .FMT_SCAN_INT(%rip), %rdi\n"
                             << "    movq %rsp, %rsi\n"
                             << "    xorl %eax, %eax\n"
                             << "    call scanf@PLT\n"
                             << "    movq (%rsp), %rax\n"
                             << "    addq $16, %rsp\n";
                    emit_load_int(in.arg2, "%rcx");
                    emit_load_addr(in.arg1, "%rdx");
                    if (esz == 1)      text_sec << "    movb %al, (%rdx,%rcx,1)\n";
                    else if (esz == 2) text_sec << "    movw %ax, (%rdx,%rcx,2)\n";
                    else if (esz == 4) text_sec << "    movl %eax, (%rdx,%rcx,4)\n";
                    else               text_sec << "    movq %rax, (%rdx,%rcx,8)\n";
                }
                break;
            }

            default:
                break;
        }
    }

    text_sec << epilogue_lbl << ":\n"
             << "    movq %rbp, %rsp\n"
             << "    popq %rbp\n"
             << "    ret\n";
}

std::string X86_64CodeGen::generate(const TACProgram& tac) {
    rodata.str("");
    rodata.clear();
    data_sec.str("");
    data_sec.clear();
    bss_sec.str("");
    bss_sec.clear();
    text_sec.str("");
    text_sec.clear();
    string_labels.clear();
    float_labels.clear();
    rodata_str_counter = 0;
    rodata_flt_counter = 0;

    rodata << ".section .rodata\n"
           << ".FMT_STR:\n    .string \"%s\\n\"\n"
           << ".FMT_INT:\n    .string \"%ld\\n\"\n"
           << ".FMT_CHAR:\n    .string \"%c\\n\"\n"
           << ".FMT_FLT:\n    .string \"%g\\n\"\n"
           << ".FMT_SCAN_INT:\n    .string \"%ld\"\n"
           << ".FMT_SCAN_FLT:\n    .string \"%lf\"\n"
           << ".FMT_SCAN_CHAR:\n    .string \" %c\"\n";

    data_sec << "\n.section .data\n";
    bss_sec << "\n.section .bss\n";
    text_sec << "\n.section .text\n";

    predeclare_function_signatures(tac);
    emit_globals(tac);

    size_t i = 0;
    while (i < tac.instructions.size()) {
        if (tac.instructions[i].op == TACOp::FUNC_BEGIN) {
            size_t fn_end = i + 1;
            while (fn_end < tac.instructions.size() &&
                   tac.instructions[fn_end].op != TACOp::FUNC_END) {
                fn_end++;
            }
            std::vector<TACInstruction> slice(
                tac.instructions.begin() + static_cast<std::ptrdiff_t>(i),
                tac.instructions.begin() + static_cast<std::ptrdiff_t>(fn_end + 1));
            emit_function(slice);
            i = fn_end + 1;
        } else {
            i++;
        }
    }

    std::ostringstream full;
    full << "# =========================================================================================\n"
         << "#                    CITU GNU x86-64 ASSEMBLY (System V AMD64 ABI)\n"
         << "# =========================================================================================\n"
         << rodata.str()
         << data_sec.str()
         << bss_sec.str()
         << text_sec.str()
         << "\n.section .note.GNU-stack,\"\",@progbits\n";
    return full.str();
}
