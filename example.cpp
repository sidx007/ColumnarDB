/// @file example.cpp
/// @brief Walkthrough example for ColumnarDB — demonstrates the full API.
///
/// Build (from project root):
///   cmake -B build -DCMAKE_BUILD_TYPE=Release
///   cmake --build build -j
///
/// Run (Windows PowerShell):
///   .\build\example.exe
///
/// Run (Linux / macOS):
///   ./build/example

#include "db.hpp"

#include <cstdio>
#include <string>
#include <variant>
#include <vector>

using namespace columnardb;

// ─── Helpers ──────────────────────────────────────────────────────────────────

/// Convert a Value variant to a printable string.
static std::string val_str(const Value& v) {
    return std::visit([](auto&& x) -> std::string {
        using T = std::decay_t<decltype(x)>;
        if constexpr (std::is_same_v<T, int32_t>)    return std::to_string(x);
        if constexpr (std::is_same_v<T, int64_t>)    return std::to_string(x);
        if constexpr (std::is_same_v<T, double>)      return std::to_string(x);
        if constexpr (std::is_same_v<T, std::string>) return x;
        return "NULL";
    }, v);
}

/// Pretty-print a ResultSet to stdout.
static void print_result(const ResultSet& rs, const char* label = nullptr) {
    if (label) std::printf("\n── %s ──\n", label);

    if (!rs.success) {
        std::printf("  ERROR: %s\n", rs.error.c_str());
        return;
    }
    if (!rs.message.empty()) {
        std::printf("  %s\n", rs.message.c_str());
        return;
    }

    // Header
    for (auto& col : rs.column_names)
        std::printf("  %-18s", col.c_str());
    std::printf("\n");
    for (size_t i = 0; i < rs.column_names.size(); i++)
        std::printf("  ------------------");
    std::printf("\n");

    // Rows
    for (auto& row : rs.rows) {
        for (auto& cell : row)
            std::printf("  %-18s", val_str(cell).c_str());
        std::printf("\n");
    }
    std::printf("  (%zu row(s))\n", rs.row_count());
}

// ─── Sections ─────────────────────────────────────────────────────────────────

/// 1. DDL — create and drop tables.
static void section_ddl(Database& db) {
    std::printf("\n╔══════════════════════════════════════╗\n");
    std::printf("║  1. DDL — CREATE / DROP TABLE        ║\n");
    std::printf("╚══════════════════════════════════════╝\n");

    print_result(db.execute(
        "CREATE TABLE employees ("
        "  id INT, name VARCHAR(100), department VARCHAR(50), salary DOUBLE"
        ")"), "CREATE TABLE employees");

    print_result(db.execute(
        "CREATE TABLE departments ("
        "  id INT, name VARCHAR(50), budget DOUBLE"
        ")"), "CREATE TABLE departments");

    // Duplicate table — should fail gracefully
    print_result(db.execute("CREATE TABLE employees (id INT)"),
                 "CREATE TABLE employees (duplicate — expected error)");
}

/// 2. INSERT rows.
static void section_insert(Database& db) {
    std::printf("\n╔══════════════════════════════════════╗\n");
    std::printf("║  2. INSERT                           ║\n");
    std::printf("╚══════════════════════════════════════╝\n");

    struct Row { int id; const char* name; const char* dept; double salary; };
    Row rows[] = {
        {1,  "Alice",   "Engineering", 95000.0},
        {2,  "Bob",     "Marketing",   72000.0},
        {3,  "Charlie", "Engineering", 88000.0},
        {4,  "Diana",   "HR",          65000.0},
        {5,  "Eve",     "Engineering", 102000.0},
        {6,  "Frank",   "Marketing",   78000.0},
        {7,  "Grace",   "HR",          61000.0},
        {8,  "Hank",    "Engineering", 91000.0},
    };

    for (auto& r : rows) {
        std::string sql =
            "INSERT INTO employees (id, name, department, salary) VALUES ("
            + std::to_string(r.id) + ", '"
            + r.name + "', '"
            + r.dept + "', "
            + std::to_string(r.salary) + ")";
        auto rs = db.execute(sql);
        if (!rs.success)
            std::printf("  INSERT failed: %s\n", rs.error.c_str());
    }
    std::printf("  Inserted %zu employees.\n", sizeof(rows) / sizeof(rows[0]));

    // Departments
    db.execute("INSERT INTO departments (id, name, budget) VALUES (1, 'Engineering', 500000.0)");
    db.execute("INSERT INTO departments (id, name, budget) VALUES (2, 'Marketing',   200000.0)");
    db.execute("INSERT INTO departments (id, name, budget) VALUES (3, 'HR',          150000.0)");
    std::printf("  Inserted 3 departments.\n");
}

/// 3. Basic SELECT queries.
static void section_select(Database& db) {
    std::printf("\n╔══════════════════════════════════════╗\n");
    std::printf("║  3. SELECT                           ║\n");
    std::printf("╚══════════════════════════════════════╝\n");

    // SELECT *
    print_result(db.execute("SELECT * FROM employees"),
                 "SELECT * FROM employees");

    // SELECT with WHERE
    print_result(db.execute(
        "SELECT name, salary FROM employees WHERE salary > 80000"),
        "WHERE salary > 80000");

    // SELECT with string equality via department column
    print_result(db.execute(
        "SELECT name, salary FROM employees WHERE department = 'Engineering'"),
        "WHERE department = 'Engineering'");

    // LIMIT
    print_result(db.execute("SELECT name, salary FROM employees LIMIT 3"),
                 "LIMIT 3");

    // ORDER BY salary DESC
    print_result(db.execute(
        "SELECT name, salary FROM employees ORDER BY salary DESC"),
        "ORDER BY salary DESC");
}

/// 4. Aggregates and GROUP BY.
static void section_aggregates(Database& db) {
    std::printf("\n╔══════════════════════════════════════╗\n");
    std::printf("║  4. Aggregates & GROUP BY            ║\n");
    std::printf("╚══════════════════════════════════════╝\n");

    print_result(db.execute("SELECT COUNT(*) FROM employees"),
                 "COUNT(*)");

    print_result(db.execute("SELECT SUM(salary) FROM employees"),
                 "SUM(salary)");

    print_result(db.execute("SELECT AVG(salary) FROM employees"),
                 "AVG(salary)");

    print_result(db.execute(
        "SELECT department, COUNT(*) FROM employees GROUP BY department"),
        "GROUP BY department — COUNT(*)");

    print_result(db.execute(
        "SELECT department, SUM(salary) FROM employees GROUP BY department"),
        "GROUP BY department — SUM(salary)");
}

/// 5. B+ Tree index and indexed lookup.
static void section_index(Database& db) {
    std::printf("\n╔══════════════════════════════════════╗\n");
    std::printf("║  5. B+ Tree Index                    ║\n");
    std::printf("╚══════════════════════════════════════╝\n");

    // Build an index on the id column
    db.create_index("employees", "id");
    std::printf("  Created B+ Tree index on employees.id\n");

    // Point lookup — should use the index
    print_result(db.execute("SELECT name, salary FROM employees WHERE id = 5"),
                 "Point lookup: WHERE id = 5 (uses index)");
}

/// 6. DROP TABLE.
static void section_drop(Database& db) {
    std::printf("\n╔══════════════════════════════════════╗\n");
    std::printf("║  6. DROP TABLE                       ║\n");
    std::printf("╚══════════════════════════════════════╝\n");

    print_result(db.execute("DROP TABLE departments"), "DROP TABLE departments");

    // Query the dropped table — should fail gracefully
    print_result(db.execute("SELECT * FROM departments"),
                 "SELECT after DROP (expected error)");
}

// ─── Main ─────────────────────────────────────────────────────────────────────

int main() {
    std::printf("┌────────────────────────────────────────┐\n");
    std::printf("│         ColumnarDB Example             │\n");
    std::printf("└────────────────────────────────────────┘\n");

    Database db;   // in-memory database — no files, no config needed

    section_ddl(db);
    section_insert(db);
    section_select(db);
    section_aggregates(db);
    section_index(db);
    section_drop(db);

    std::printf("\n✓ Done.\n\n");
    return 0;
}
