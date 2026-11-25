#ifndef CITU_SYMBOL_TABLE_HPP
#define CITU_SYMBOL_TABLE_HPP

#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>
#include "location.hpp"

enum class DataType {
    INT16,
    INT32,
    UINT16,
    UINT32,
    FLOAT,
    REAL,
    CHAR,
    STRING,
    VOID,
    UNKNOWN
};

enum class SymbolKind {
    VARIABLE,
    FUNCTION,
    PARAMETER,
    ARRAY
};

std::string data_type_to_string(DataType dt);
DataType data_type_from_string(const std::string& s);
std::string symbol_kind_to_string(SymbolKind kind);

struct TypeInfo {
    DataType base_type = DataType::UNKNOWN;
    bool is_array = false;
    int array_size = 0;
    bool is_unsized_array = false;
    bool is_function = false;
    DataType return_type = DataType::VOID;
    std::vector<TypeInfo> param_types;

    TypeInfo() = default;
    explicit TypeInfo(DataType bt) : base_type(bt) {}

    int element_size_in_bytes() const;
    int storage_size_in_bytes(bool is_param = false) const;
    std::string to_string() const;
};

struct SymbolEntry {
    std::string name;
    SymbolKind kind = SymbolKind::VARIABLE;
    TypeInfo type;
    int scope_level = 0;
    std::string size_display;
    std::string offset_display;
    int line_declared = 0;
    SourceLocation location;
};

class Scope {
public:
    int id = 0;
    int level = 0;
    std::string label;
    int parent_id = -1;
    std::string parent_label;
    int parent_level = -1;
    bool is_function_scope = false;
    int stack_frame_size = 0;

    std::vector<SymbolEntry> ordered_entries;
    std::unordered_map<std::string, size_t> index_by_name;

    Scope(int scope_id, int lvl, std::string lbl, int pid = -1, std::string plbl = "", int plvl = -1, bool is_func = false)
        : id(scope_id), level(lvl), label(std::move(lbl)), parent_id(pid),
          parent_label(std::move(plbl)), parent_level(plvl), is_function_scope(is_func) {}

    bool insert(const SymbolEntry& entry);
    std::optional<SymbolEntry> lookup_local(const std::string& name) const;
};

class ScopedSymbolTable {
private:
    std::vector<std::shared_ptr<Scope>> all_scopes;
    std::shared_ptr<Scope> current_scope;
    std::shared_ptr<Scope> current_function_scope;

    int global_byte_offset = 0;
    int func_local_offset = 0;
    int func_param_count = 0;

public:
    ScopedSymbolTable();

    void enter_scope(const std::string& label, bool is_function = false);
    void exit_scope();
    void finalize_function_frame();

    bool declare_function(const std::string& name, const TypeInfo& sig, const SourceLocation& loc);
    bool declare_parameter(const std::string& name, const TypeInfo& type, const SourceLocation& loc);
    bool declare_variable(const std::string& name, const TypeInfo& type, const SourceLocation& loc);

    std::optional<SymbolEntry> lookup(const std::string& name) const;
    std::optional<SymbolEntry> lookup_local(const std::string& name) const;

    int current_level() const { return current_scope ? current_scope->level : 0; }
    std::string dump_sym() const;
};

#endif // CITU_SYMBOL_TABLE_HPP
