#include "symbol_table.hpp"

#include <algorithm>
#include <iomanip>
#include <sstream>

std::string data_type_to_string(DataType dt) {
    switch (dt) {
        case DataType::INT16:   return "int16";
        case DataType::INT32:   return "int32";
        case DataType::UINT16:  return "uint16";
        case DataType::UINT32:  return "uint32";
        case DataType::FLOAT:   return "float";
        case DataType::REAL:    return "real";
        case DataType::CHAR:    return "char";
        case DataType::STRING:  return "string";
        case DataType::VOID:    return "void";
        case DataType::UNKNOWN: return "unknown";
    }
    return "unknown";
}

DataType data_type_from_string(const std::string& s) {
    if (s == "int16")  return DataType::INT16;
    if (s == "int32")  return DataType::INT32;
    if (s == "uint16") return DataType::UINT16;
    if (s == "uint32") return DataType::UINT32;
    if (s == "float")  return DataType::FLOAT;
    if (s == "real")   return DataType::REAL;
    if (s == "char")   return DataType::CHAR;
    if (s == "string") return DataType::STRING;
    if (s == "void")   return DataType::VOID;
    return DataType::UNKNOWN;
}

std::string symbol_kind_to_string(SymbolKind kind) {
    switch (kind) {
        case SymbolKind::VARIABLE:  return "VARIABLE";
        case SymbolKind::FUNCTION:  return "FUNCTION";
        case SymbolKind::PARAMETER: return "PARAMETER";
        case SymbolKind::ARRAY:     return "ARRAY";
    }
    return "UNKNOWN";
}

int TypeInfo::element_size_in_bytes() const {
    switch (base_type) {
        case DataType::INT16:
        case DataType::UINT16: return 2;
        case DataType::INT32:
        case DataType::UINT32:
        case DataType::FLOAT:  return 4;
        case DataType::REAL:   return 8;
        case DataType::CHAR:   return 1;
        case DataType::STRING:
        case DataType::VOID:
        case DataType::UNKNOWN:
            return 0;
    }
    return 0;
}

int TypeInfo::storage_size_in_bytes(bool is_param) const {
    if (is_function) return 0;
    if (is_array && is_param) return 8; // Pointer on 64-bit ABI
    if (is_array) return element_size_in_bytes() * std::max(0, array_size);
    return element_size_in_bytes();
}

std::string TypeInfo::to_string() const {
    if (is_function) {
        std::ostringstream oss;
        oss << "(";
        for (size_t i = 0; i < param_types.size(); ++i) {
            if (i > 0) oss << ",";
            oss << param_types[i].to_string();
        }
        oss << ")->" << data_type_to_string(return_type);
        return oss.str();
    }
    if (is_array) {
        if (is_unsized_array) {
            return data_type_to_string(base_type) + "[]";
        }
        return data_type_to_string(base_type) + "[" + std::to_string(array_size) + "]";
    }
    return data_type_to_string(base_type);
}

bool Scope::insert(const SymbolEntry& entry) {
    if (index_by_name.find(entry.name) != index_by_name.end()) {
        return false;
    }
    index_by_name[entry.name] = ordered_entries.size();
    ordered_entries.push_back(entry);
    return true;
}

std::optional<SymbolEntry> Scope::lookup_local(const std::string& name) const {
    auto it = index_by_name.find(name);
    if (it != index_by_name.end()) {
        return ordered_entries[it->second];
    }
    return std::nullopt;
}

ScopedSymbolTable::ScopedSymbolTable() {
    auto global = std::make_shared<Scope>(0, 0, "GLOBAL");
    all_scopes.push_back(global);
    current_scope = global;
}

void ScopedSymbolTable::enter_scope(const std::string& label, bool is_function) {
    int new_id = static_cast<int>(all_scopes.size());
    int new_level = current_scope->level + 1;
    std::string parent_lbl = current_scope->label;
    int parent_lvl = current_scope->level;

    // Extract friendly parent name for block headers (e.g., "FUNCTION: linear_search" -> "linear_search")
    const std::string func_prefix = "FUNCTION: ";
    if (parent_lbl.rfind(func_prefix, 0) == 0) {
        parent_lbl = parent_lbl.substr(func_prefix.size());
    }

    auto child = std::make_shared<Scope>(
        new_id, new_level, label, current_scope->id, parent_lbl, parent_lvl, is_function);
    all_scopes.push_back(child);
    current_scope = child;

    if (is_function) {
        current_function_scope = child;
        func_local_offset = 0;
        func_param_count = 0;
    }
}

void ScopedSymbolTable::exit_scope() {
    if (current_scope && current_scope->parent_id >= 0) {
        if (current_scope == current_function_scope) {
            finalize_function_frame();
            current_function_scope = nullptr;
        }
        current_scope = all_scopes[current_scope->parent_id];
    }
}

void ScopedSymbolTable::finalize_function_frame() {
    if (!current_function_scope) return;
    int total_bytes = func_local_offset + (func_param_count * 8);
    // Align to 16-byte System V AMD64 stack frame boundary
    int aligned = ((total_bytes + 15) / 16) * 16;
    if (aligned == 0 && (func_local_offset > 0 || func_param_count > 0)) {
        aligned = 16;
    }
    current_function_scope->stack_frame_size = aligned;
}

bool ScopedSymbolTable::declare_function(const std::string& name, const TypeInfo& sig, const SourceLocation& loc) {
    SymbolEntry entry;
    entry.name = name;
    entry.kind = SymbolKind::FUNCTION;
    entry.type = sig;
    entry.scope_level = current_scope->level;
    entry.size_display = "0";
    entry.offset_display = "0x0000";
    entry.line_declared = loc.first_line;
    entry.location = loc;
    return current_scope->insert(entry);
}

bool ScopedSymbolTable::declare_parameter(const std::string& name, const TypeInfo& type, const SourceLocation& loc) {
    SymbolEntry entry;
    entry.name = name;
    entry.kind = SymbolKind::PARAMETER;
    entry.type = type;
    entry.scope_level = current_scope->level;

    if (type.is_array) {
        entry.size_display = "8 (ptr)";
    } else {
        entry.size_display = std::to_string(type.storage_size_in_bytes(true));
    }

    int slot_offset = 16 + (func_param_count * 8);
    func_param_count++;
    entry.offset_display = "+" + std::to_string(slot_offset) + "(%rbp)";
    entry.line_declared = loc.first_line;
    entry.location = loc;
    return current_scope->insert(entry);
}

bool ScopedSymbolTable::declare_variable(const std::string& name, const TypeInfo& type, const SourceLocation& loc) {
    SymbolEntry entry;
    entry.name = name;
    entry.kind = type.is_array ? SymbolKind::ARRAY : SymbolKind::VARIABLE;
    entry.type = type;
    entry.scope_level = current_scope->level;

    int bytes = type.storage_size_in_bytes(false);
    entry.size_display = std::to_string(bytes);

    if (current_scope->level == 0) {
        int align = std::max(1, type.element_size_in_bytes());
        if (global_byte_offset % align != 0) {
            global_byte_offset += align - (global_byte_offset % align);
        }
        std::ostringstream off;
        off << "0x" << std::hex << std::setw(4) << std::setfill('0') << global_byte_offset;
        global_byte_offset += bytes;
        entry.offset_display = off.str();
    } else {
        int align = std::min(8, std::max(1, type.element_size_in_bytes()));
        if (func_local_offset % align != 0) {
            func_local_offset += align - (func_local_offset % align);
        }
        func_local_offset += bytes;
        entry.offset_display = "-" + std::to_string(func_local_offset) + "(%rbp)";
    }

    entry.line_declared = loc.first_line;
    entry.location = loc;
    return current_scope->insert(entry);
}

std::optional<SymbolEntry> ScopedSymbolTable::lookup(const std::string& name) const {
    auto scope = current_scope;
    while (scope) {
        auto found = scope->lookup_local(name);
        if (found.has_value()) {
            return found;
        }
        if (scope->parent_id < 0) break;
        scope = all_scopes[scope->parent_id];
    }
    return std::nullopt;
}

std::optional<SymbolEntry> ScopedSymbolTable::lookup_local(const std::string& name) const {
    return current_scope ? current_scope->lookup_local(name) : std::nullopt;
}

std::string ScopedSymbolTable::dump_sym() const {
    std::ostringstream out;
    out << "=========================================================================================\n";
    out << "                               CITU COMPILER SYMBOL TABLE DUMP\n";
    out << "=========================================================================================\n";

    for (size_t s_idx = 0; s_idx < all_scopes.size(); ++s_idx) {
        const auto& scope = all_scopes[s_idx];
        out << "SCOPE LEVEL " << scope->level << " [" << scope->label << "]:\n";
        if (scope->parent_id >= 0) {
            out << "Parent Scope: " << scope->parent_label << " (" << scope->parent_level << ")\n";
        }
        if (scope->is_function_scope) {
            out << "Stack Frame Size: " << scope->stack_frame_size << " bytes\n";
        }

        // Compute dynamic column widths for clean alignment on long signatures
        size_t w_name = 16;
        size_t w_kind = 12;
        size_t w_type = 24;
        size_t w_size = 16;
        size_t w_off  = 12;
        for (const auto& e : scope->ordered_entries) {
            w_name = std::max(w_name, e.name.size() + 2);
            w_type = std::max(w_type, e.type.to_string().size() + 2);
            w_size = std::max(w_size, e.size_display.size() + 2);
            w_off  = std::max(w_off,  e.offset_display.size() + 2);
        }

        out << "-----------------------------------------------------------------------------------------\n";
        out << std::left
            << std::setw(static_cast<int>(w_name)) << "NAME"
            << std::setw(static_cast<int>(w_kind)) << "KIND"
            << std::setw(static_cast<int>(w_type)) << "TYPE"
            << std::setw(static_cast<int>(w_size)) << "SIZE (BYTES)"
            << std::setw(static_cast<int>(w_off))  << "OFFSET"
            << "LINE DECLARED\n";
        out << "-----------------------------------------------------------------------------------------\n";

        if (scope->ordered_entries.empty()) {
            out << "(No local variables declared; inner scope inherits level "
                << scope->parent_level << " identifiers)\n";
        } else {
            for (const auto& e : scope->ordered_entries) {
                out << std::left
                    << std::setw(static_cast<int>(w_name)) << e.name
                    << std::setw(static_cast<int>(w_kind)) << symbol_kind_to_string(e.kind)
                    << std::setw(static_cast<int>(w_type)) << e.type.to_string()
                    << std::setw(static_cast<int>(w_size)) << e.size_display
                    << std::setw(static_cast<int>(w_off))  << e.offset_display
                    << e.line_declared << "\n";
            }
        }
        out << "-----------------------------------------------------------------------------------------\n";
        if (s_idx + 1 < all_scopes.size()) {
            out << "\n";
        }
    }

    return out.str();
}
