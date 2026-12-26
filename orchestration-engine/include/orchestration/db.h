#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <sqlite3.h>

struct Db {
    std::unique_ptr<sqlite3, decltype(&sqlite3_close_v2)> handle{nullptr, &sqlite3_close_v2};
};

struct Stmt {
    std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> handle{nullptr, &sqlite3_finalize};
};

enum DbError {
    DB_OK,
    DB_ERR_OPEN, // couldn't open the db file
    DB_ERR_EXEC, // db_exec failed
    DB_ERR_PREPARE, // sql didn't compile
    DB_ERR_BIND, // couldn't bind a value to a parameter
    DB_ERR_STEP, // statement failed while running
    DB_ERR_BUSY, // could not acquire lock, something is holding it
    DB_ERR_RANGE // parameter or column index out of range
};

inline const char *db_err_to_str(DbError err) {
    switch (err) {
        case DB_OK: return "DB_OK";
        case DB_ERR_OPEN: return "DB_ERR_OPEN";
        case DB_ERR_EXEC: return "DB_ERR_EXEC";
        case DB_ERR_PREPARE: return "DB_ERR_PREPARE";
        case DB_ERR_BIND: return "DB_ERR_BIND";
        case DB_ERR_STEP: return "DB_ERR_STEP";
        case DB_ERR_BUSY: return "DB_ERR_BUSY";
        case DB_ERR_RANGE: return "DB_ERR_RANGE";
    }

    return "UNKNOWN_DB_ERR";
}


// connection
DbError db_open(const std::string &path, Db &out);
DbError db_exec(Db &db, const std::string &sql);
std::string db_errmsg(const Db &db);
int64_t db_last_insert_id(const Db &db);

// statements
DbError db_prepare(Db &db, const std::string &sql, Stmt &out);
DbError db_bind_text(Stmt &stmt, int index, const std::string &value);
DbError db_bind_int64(Stmt &stmt, int index, int64_t value);
DbError db_bind_null(Stmt &stmt, int index);
DbError db_step(Stmt &stmt, bool &has_row);
DbError db_reset(Stmt &stmt);

// read col after db_step succeeded
bool db_column_is_null(Stmt &stmt, int col);
std::string db_column_text(Stmt &stmt, int col);
int64_t db_column_int64(Stmt &stmt, int col);

// transactions
DbError db_begin(Db &db);
DbError db_commit(Db &db);
DbError db_rollback(Db &db);

