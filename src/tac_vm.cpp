#include "tac_vm.hpp"
#include <cctype>
#include <stdexcept>

RuntimeValue TACVM::cast_to_type(const RuntimeValue& v, const std::string& type_name) {
    if (v.kind == RuntimeValue::Kind::ARRAY) {
        return v;
    }
    RuntimeValue res;
    if (type_name == "float") {
        res.kind = RuntimeValue::Kind::FLOAT;
        res.f_val = static_cast<double>(static_cast<float>(as_double(v)));
    } else if (type_name == "real") {
        res.kind = RuntimeValue::Kind::FLOAT;
        res.f_val = as_double(v);
    } else if (type_name == "int16") {
        res.kind = RuntimeValue::Kind::INT;
        res.i_val = static_cast<int16_t>(as_int(v));
    } else if (type_name == "uint16") {
        res.kind = RuntimeValue::Kind::INT;
        res.i_val = static_cast<uint16_t>(as_int(v));
    } else if (type_name == "int32") {
        res.kind = RuntimeValue::Kind::INT;
        res.i_val = static_cast<int32_t>(as_int(v));
    } else if (type_name == "uint32") {
        res.kind = RuntimeValue::Kind::INT;
        res.i_val = static_cast<uint32_t>(as_int(v));
    } else if (type_name == "char") {
        res.kind = RuntimeValue::Kind::INT;
        res.i_val = static_cast<uint8_t>(as_int(v));
    } else {
        return v;
    }
    return res;
}

double TACVM::as_double(const RuntimeValue& v) {
    if (v.kind == RuntimeValue::Kind::FLOAT) return v.f_val;
    return static_cast<double>(v.i_val);
}

int64_t TACVM::as_int(const RuntimeValue& v) {
    if (v.kind == RuntimeValue::Kind::FLOAT) return static_cast<int64_t>(v.f_val);
    return v.i_val;
}

bool TACVM::is_truthy(const RuntimeValue& v) {
    if (v.kind == RuntimeValue::Kind::FLOAT) return v.f_val != 0.0;
    return v.i_val != 0;
}

std::string TACVM::unescape_string(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == '\\' && i + 1 < raw.size()) {
            char next = raw[++i];
            switch (next) {
                case 'n':  out.push_back('\n'); break;
                case 't':  out.push_back('\t'); break;
                case 'r':  out.push_back('\r'); break;
                case '\\': out.push_back('\\'); break;
                case '"':  out.push_back('"'); break;
                case '\'': out.push_back('\''); break;
                default:   out.push_back(next); break;
            }
        } else {
            out.push_back(raw[i]);
        }
    }
    return out;
}

char TACVM::parse_char_literal(const std::string& raw) {
    if (raw.size() >= 3 && raw.front() == '\'' && raw.back() == '\'') {
        std::string inner = raw.substr(1, raw.size() - 2);
        std::string unesc = unescape_string(inner);
        return unesc.empty() ? '\0' : unesc[0];
    }
    return '\0';
}

bool TACVM::resolve_var_slot(const std::string& name, VarSlot*& out_slot) {
    if (!frames.empty()) {
        auto it = frames.back().locals.find(name);
        if (it != frames.back().locals.end()) {
            out_slot = &it->second;
            return true;
        }
    }
    auto git = globals.find(name);
    if (git != globals.end()) {
        out_slot = &git->second;
        return true;
    }
    return false;
}

RuntimeValue TACVM::eval_operand(const std::string& operand, std::string* out_declared_type) {
    if (operand == "_") return RuntimeValue{};

    // String literal "..."
    if (operand.size() >= 2 && operand.front() == '"' && operand.back() == '"') {
        RuntimeValue v;
        v.kind = RuntimeValue::Kind::STRING;
        v.s_val = unescape_string(operand.substr(1, operand.size() - 2));
        if (out_declared_type) *out_declared_type = "string";
        return v;
    }

    // Char literal '...'
    if (operand.size() >= 3 && operand.front() == '\'' && operand.back() == '\'') {
        RuntimeValue v;
        v.kind = RuntimeValue::Kind::INT;
        v.i_val = static_cast<unsigned char>(parse_char_literal(operand));
        if (out_declared_type) *out_declared_type = "char";
        return v;
    }

    // Numeric literal
    bool looks_numeric = std::isdigit(static_cast<unsigned char>(operand[0])) ||
                         ((operand[0] == '-' || operand[0] == '+') && operand.size() > 1 &&
                          std::isdigit(static_cast<unsigned char>(operand[1])));
    if (looks_numeric) {
        bool is_hex = (operand.rfind("0x", 0) == 0 || operand.rfind("0X", 0) == 0 ||
                       operand.rfind("-0x", 0) == 0 || operand.rfind("-0X", 0) == 0);
        if (!is_hex && (operand.find('.') != std::string::npos ||
                        operand.find('e') != std::string::npos ||
                        operand.find('E') != std::string::npos)) {
            RuntimeValue v;
            v.kind = RuntimeValue::Kind::FLOAT;
            v.f_val = std::stod(operand);
            if (out_declared_type) *out_declared_type = "float";
            return v;
        }
        RuntimeValue v;
        v.kind = RuntimeValue::Kind::INT;
        v.i_val = std::stoll(operand, nullptr, 0);
        if (out_declared_type) *out_declared_type = "int32";
        return v;
    }

    // Variable / temporary lookup
    VarSlot* slot = nullptr;
    if (resolve_var_slot(operand, slot)) {
        if (out_declared_type) *out_declared_type = slot->declared_type;
        return slot->val;
    }

    return RuntimeValue{};
}

void TACVM::assign_var(const std::string& name, const RuntimeValue& val) {
    VarSlot* slot = nullptr;
    if (resolve_var_slot(name, slot)) {
        slot->val = slot->declared_type.empty() ? val : cast_to_type(val, slot->declared_type);
        return;
    }
    // New temporary in current frame
    if (!frames.empty()) {
        frames.back().locals[name] = VarSlot{"", val};
    } else {
        globals[name] = VarSlot{"", val};
    }
}

TACRunResult TACVM::execute(const TACProgram& prog,
                            std::istream& in,
                            std::ostream& out,
                            size_t max_steps) {
    globals.clear();
    frames.clear();
    pending_params.clear();

    const auto& insts = prog.instructions;
    std::unordered_map<std::string, size_t> func_starts;
    std::unordered_map<std::string, size_t> labels;

    for (size_t i = 0; i < insts.size(); ++i) {
        if (insts[i].op == TACOp::FUNC_BEGIN) {
            func_starts[insts[i].arg1] = i;
        } else if (insts[i].op == TACOp::LABEL) {
            labels[insts[i].result] = i;
        }
    }

    // Initialize top-level global declarations (before first FUNC_BEGIN)
    for (size_t i = 0; i < insts.size(); ++i) {
        if (insts[i].op == TACOp::FUNC_BEGIN) break;
        if (insts[i].op == TACOp::GLOBAL_VAR) {
            RuntimeValue init_v;
            if (insts[i].result != "_") {
                init_v = cast_to_type(eval_operand(insts[i].result), insts[i].arg2);
            } else {
                init_v = cast_to_type(RuntimeValue{}, insts[i].arg2);
            }
            globals[insts[i].arg1] = VarSlot{insts[i].arg2, init_v};
        } else if (insts[i].op == TACOp::GLOBAL_ARR) {
            int sz = std::stoi(insts[i].result);
            RuntimeValue arr_v;
            arr_v.kind = RuntimeValue::Kind::ARRAY;
            arr_v.elem_type = insts[i].arg2;
            arr_v.arr_ptr = std::make_shared<std::vector<RuntimeValue>>(
                static_cast<size_t>(sz), cast_to_type(RuntimeValue{}, insts[i].arg2));
            globals[insts[i].arg1] = VarSlot{insts[i].arg2 + "[]", arr_v};
        }
    }

    auto main_it = func_starts.find("main");
    if (main_it == func_starts.end()) {
        return TACRunResult{false, 1, "Runtime error: 'main' function not found in TAC"};
    }

    frames.push_back(CallFrame{});
    size_t pc = main_it->second + 1;
    size_t steps = 0;

    while (pc < insts.size()) {
        if (++steps > max_steps) {
            return TACRunResult{false, 1, "Runtime error: execution step limit exceeded (infinite loop?)"};
        }

        const auto& inst = insts[pc];
        switch (inst.op) {
            case TACOp::FUNC_BEGIN:
            case TACOp::LABEL:
            case TACOp::GLOBAL_VAR:
            case TACOp::GLOBAL_ARR:
                pc++;
                break;

            case TACOp::PARAM_DECL: {
                auto& frame = frames.back();
                RuntimeValue arg_val;
                if (frame.next_arg_idx < frame.incoming_args.size()) {
                    arg_val = frame.incoming_args[frame.next_arg_idx++];
                }
                if (arg_val.kind == RuntimeValue::Kind::ARRAY) {
                    frame.locals[inst.arg1] = VarSlot{inst.arg2, arg_val};
                } else {
                    frame.locals[inst.arg1] = VarSlot{inst.arg2, cast_to_type(arg_val, inst.arg2)};
                }
                pc++;
                break;
            }

            case TACOp::ALLOC_VAR: {
                frames.back().locals[inst.arg1] = VarSlot{inst.arg2, cast_to_type(RuntimeValue{}, inst.arg2)};
                pc++;
                break;
            }

            case TACOp::ALLOC_ARR: {
                int sz = std::stoi(inst.result);
                RuntimeValue arr_v;
                arr_v.kind = RuntimeValue::Kind::ARRAY;
                arr_v.elem_type = inst.arg2;
                arr_v.arr_ptr = std::make_shared<std::vector<RuntimeValue>>(
                    static_cast<size_t>(sz), cast_to_type(RuntimeValue{}, inst.arg2));
                frames.back().locals[inst.arg1] = VarSlot{inst.arg2 + "[]", arr_v};
                pc++;
                break;
            }

            case TACOp::ASSIGN: {
                assign_var(inst.result, eval_operand(inst.arg1));
                pc++;
                break;
            }

            case TACOp::ADD:
            case TACOp::SUB:
            case TACOp::MUL:
            case TACOp::DIV:
            case TACOp::MOD:
            case TACOp::EQ:
            case TACOp::NEQ:
            case TACOp::LT:
            case TACOp::LTE:
            case TACOp::GT:
            case TACOp::GTE:
            case TACOp::AND:
            case TACOp::OR: {
                RuntimeValue l = eval_operand(inst.arg1);
                RuntimeValue r = eval_operand(inst.arg2);
                RuntimeValue res;

                if (inst.op == TACOp::AND) {
                    res.kind = RuntimeValue::Kind::INT;
                    res.i_val = (is_truthy(l) && is_truthy(r)) ? 1 : 0;
                } else if (inst.op == TACOp::OR) {
                    res.kind = RuntimeValue::Kind::INT;
                    res.i_val = (is_truthy(l) || is_truthy(r)) ? 1 : 0;
                } else if (l.kind == RuntimeValue::Kind::FLOAT || r.kind == RuntimeValue::Kind::FLOAT) {
                    double ld = as_double(l);
                    double rd = as_double(r);
                    if (inst.op == TACOp::ADD) { res.kind = RuntimeValue::Kind::FLOAT; res.f_val = ld + rd; }
                    else if (inst.op == TACOp::SUB) { res.kind = RuntimeValue::Kind::FLOAT; res.f_val = ld - rd; }
                    else if (inst.op == TACOp::MUL) { res.kind = RuntimeValue::Kind::FLOAT; res.f_val = ld * rd; }
                    else if (inst.op == TACOp::DIV) {
                        if (rd == 0.0) return TACRunResult{false, 1, "Runtime error: division by zero"};
                        res.kind = RuntimeValue::Kind::FLOAT;
                        res.f_val = ld / rd;
                    } else if (inst.op == TACOp::EQ)  { res.kind = RuntimeValue::Kind::INT; res.i_val = (ld == rd) ? 1 : 0; }
                    else if (inst.op == TACOp::NEQ) { res.kind = RuntimeValue::Kind::INT; res.i_val = (ld != rd) ? 1 : 0; }
                    else if (inst.op == TACOp::LT)  { res.kind = RuntimeValue::Kind::INT; res.i_val = (ld < rd) ? 1 : 0; }
                    else if (inst.op == TACOp::LTE) { res.kind = RuntimeValue::Kind::INT; res.i_val = (ld <= rd) ? 1 : 0; }
                    else if (inst.op == TACOp::GT)  { res.kind = RuntimeValue::Kind::INT; res.i_val = (ld > rd) ? 1 : 0; }
                    else if (inst.op == TACOp::GTE) { res.kind = RuntimeValue::Kind::INT; res.i_val = (ld >= rd) ? 1 : 0; }
                } else {
                    int64_t li = as_int(l);
                    int64_t ri = as_int(r);
                    res.kind = RuntimeValue::Kind::INT;
                    if (inst.op == TACOp::ADD) res.i_val = li + ri;
                    else if (inst.op == TACOp::SUB) res.i_val = li - ri;
                    else if (inst.op == TACOp::MUL) res.i_val = li * ri;
                    else if (inst.op == TACOp::DIV) {
                        if (ri == 0) return TACRunResult{false, 1, "Runtime error: division by zero"};
                        res.i_val = li / ri;
                    } else if (inst.op == TACOp::MOD) {
                        if (ri == 0) return TACRunResult{false, 1, "Runtime error: modulo by zero"};
                        res.i_val = li % ri;
                    } else if (inst.op == TACOp::EQ)  res.i_val = (li == ri) ? 1 : 0;
                    else if (inst.op == TACOp::NEQ) res.i_val = (li != ri) ? 1 : 0;
                    else if (inst.op == TACOp::LT)  res.i_val = (li < ri) ? 1 : 0;
                    else if (inst.op == TACOp::LTE) res.i_val = (li <= ri) ? 1 : 0;
                    else if (inst.op == TACOp::GT)  res.i_val = (li > ri) ? 1 : 0;
                    else if (inst.op == TACOp::GTE) res.i_val = (li >= ri) ? 1 : 0;
                }

                assign_var(inst.result, res);
                pc++;
                break;
            }

            case TACOp::UMINUS: {
                RuntimeValue v = eval_operand(inst.arg1);
                RuntimeValue res;
                if (v.kind == RuntimeValue::Kind::FLOAT) {
                    res.kind = RuntimeValue::Kind::FLOAT;
                    res.f_val = -v.f_val;
                } else {
                    res.kind = RuntimeValue::Kind::INT;
                    res.i_val = -v.i_val;
                }
                assign_var(inst.result, res);
                pc++;
                break;
            }

            case TACOp::UPLUS: {
                assign_var(inst.result, eval_operand(inst.arg1));
                pc++;
                break;
            }

            case TACOp::NOT: {
                RuntimeValue v = eval_operand(inst.arg1);
                RuntimeValue res;
                res.kind = RuntimeValue::Kind::INT;
                res.i_val = is_truthy(v) ? 0 : 1;
                assign_var(inst.result, res);
                pc++;
                break;
            }

            case TACOp::LOAD_ARR: {
                RuntimeValue arr = eval_operand(inst.arg1);
                int64_t idx = as_int(eval_operand(inst.arg2));
                if (arr.kind != RuntimeValue::Kind::ARRAY || !arr.arr_ptr) {
                    return TACRunResult{false, 1, "Runtime error: invalid array access on '" + inst.arg1 + "'"};
                }
                if (idx < 0 || static_cast<size_t>(idx) >= arr.arr_ptr->size()) {
                    return TACRunResult{false, 1, "Runtime error: array index out of bounds"};
                }
                assign_var(inst.result, (*arr.arr_ptr)[static_cast<size_t>(idx)]);
                pc++;
                break;
            }

            case TACOp::STORE_ARR: {
                RuntimeValue val = eval_operand(inst.arg1);
                RuntimeValue arr = eval_operand(inst.arg2);
                int64_t idx = as_int(eval_operand(inst.result));
                if (arr.kind != RuntimeValue::Kind::ARRAY || !arr.arr_ptr) {
                    return TACRunResult{false, 1, "Runtime error: invalid array store on '" + inst.arg2 + "'"};
                }
                if (idx < 0 || static_cast<size_t>(idx) >= arr.arr_ptr->size()) {
                    return TACRunResult{false, 1, "Runtime error: array index out of bounds"};
                }
                (*arr.arr_ptr)[static_cast<size_t>(idx)] = cast_to_type(val, arr.elem_type);
                pc++;
                break;
            }

            case TACOp::JUMP: {
                auto it = labels.find(inst.result);
                if (it == labels.end()) {
                    return TACRunResult{false, 1, "Runtime error: unknown label '" + inst.result + "'"};
                }
                pc = it->second;
                break;
            }

            case TACOp::JUMP_IF_FALSE: {
                if (!is_truthy(eval_operand(inst.arg1))) {
                    auto it = labels.find(inst.result);
                    if (it == labels.end()) {
                        return TACRunResult{false, 1, "Runtime error: unknown label '" + inst.result + "'"};
                    }
                    pc = it->second;
                } else {
                    pc++;
                }
                break;
            }

            case TACOp::JUMP_IF_TRUE: {
                if (is_truthy(eval_operand(inst.arg1))) {
                    auto it = labels.find(inst.result);
                    if (it == labels.end()) {
                        return TACRunResult{false, 1, "Runtime error: unknown label '" + inst.result + "'"};
                    }
                    pc = it->second;
                } else {
                    pc++;
                }
                break;
            }

            case TACOp::PARAM: {
                pending_params.push_back(eval_operand(inst.arg1));
                pc++;
                break;
            }

            case TACOp::CALL: {
                auto fn_it = func_starts.find(inst.arg1);
                if (fn_it == func_starts.end()) {
                    return TACRunResult{false, 1, "Runtime error: unknown function '" + inst.arg1 + "'"};
                }
                size_t nargs = static_cast<size_t>(std::stoul(inst.arg2));
                CallFrame new_frame;
                new_frame.return_pc = pc + 1;
                new_frame.return_dest = inst.result;

                if (nargs > 0 && pending_params.size() >= nargs) {
                    size_t start = pending_params.size() - nargs;
                    new_frame.incoming_args.assign(
                        pending_params.begin() + static_cast<std::ptrdiff_t>(start),
                        pending_params.end());
                    pending_params.resize(start);
                }

                frames.push_back(std::move(new_frame));
                pc = fn_it->second + 1;
                break;
            }

            case TACOp::RETURN:
            case TACOp::FUNC_END: {
                RuntimeValue ret_val;
                if (inst.op == TACOp::RETURN && inst.arg1 != "_") {
                    ret_val = eval_operand(inst.arg1);
                }

                CallFrame finished = std::move(frames.back());
                frames.pop_back();

                if (frames.empty()) {
                    return TACRunResult{true, as_int(ret_val), ""};
                }

                if (finished.return_dest != "_") {
                    assign_var(finished.return_dest, ret_val);
                }
                pc = finished.return_pc;
                break;
            }

            case TACOp::PRINT: {
                std::string decl_type;
                RuntimeValue v = eval_operand(inst.arg1, &decl_type);
                if (v.kind == RuntimeValue::Kind::STRING) {
                    out << v.s_val << "\n";
                } else if (v.kind == RuntimeValue::Kind::FLOAT) {
                    out << v.f_val << "\n";
                } else if (decl_type == "char") {
                    out << static_cast<char>(v.i_val) << "\n";
                } else {
                    out << v.i_val << "\n";
                }
                pc++;
                break;
            }

            case TACOp::READ: {
                VarSlot* slot = nullptr;
                if (resolve_var_slot(inst.result, slot)) {
                    if (slot->declared_type == "float" || slot->declared_type == "real") {
                        double d = 0.0;
                        if (in >> d) {
                            RuntimeValue v;
                            v.kind = RuntimeValue::Kind::FLOAT;
                            v.f_val = d;
                            slot->val = cast_to_type(v, slot->declared_type);
                        }
                    } else if (slot->declared_type == "char") {
                        char ch = '\0';
                        if (in >> ch) {
                            RuntimeValue v;
                            v.kind = RuntimeValue::Kind::INT;
                            v.i_val = static_cast<unsigned char>(ch);
                            slot->val = cast_to_type(v, slot->declared_type);
                        }
                    } else {
                        int64_t val = 0;
                        if (in >> val) {
                            RuntimeValue v;
                            v.kind = RuntimeValue::Kind::INT;
                            v.i_val = val;
                            slot->val = cast_to_type(v, slot->declared_type);
                        }
                    }
                }
                pc++;
                break;
            }

            case TACOp::READ_ARR: {
                RuntimeValue arr = eval_operand(inst.arg1);
                int64_t idx = as_int(eval_operand(inst.arg2));
                if (arr.kind == RuntimeValue::Kind::ARRAY && arr.arr_ptr &&
                    idx >= 0 && static_cast<size_t>(idx) < arr.arr_ptr->size()) {
                    if (arr.elem_type == "float" || arr.elem_type == "real") {
                        double d = 0.0;
                        if (in >> d) {
                            RuntimeValue v;
                            v.kind = RuntimeValue::Kind::FLOAT;
                            v.f_val = d;
                            (*arr.arr_ptr)[static_cast<size_t>(idx)] = cast_to_type(v, arr.elem_type);
                        }
                    } else {
                        int64_t val = 0;
                        if (in >> val) {
                            RuntimeValue v;
                            v.kind = RuntimeValue::Kind::INT;
                            v.i_val = val;
                            (*arr.arr_ptr)[static_cast<size_t>(idx)] = cast_to_type(v, arr.elem_type);
                        }
                    }
                }
                pc++;
                break;
            }
        }
    }

    return TACRunResult{true, 0, ""};
}
