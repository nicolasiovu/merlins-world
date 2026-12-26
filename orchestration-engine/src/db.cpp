#include "orchestration/db.h"
#include "orchestration/config.h"
#include <cstdint>
#include <string>
#include <sqlite3.h>

DbError db_open(const std::string &path, Db &out) {
    sqlite3 *raw = nullptr;
    const int open_result = sqlite3_open_v2(path.c_str(), &raw, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);

    out.handle.reset(raw);
    if (open_result != SQLITE_OK) {
        return DB_ERR_OPEN;
    }

    sqlite3_busy_timeout(raw, DB_BUSY_TIMEOUT_MS); // make writers wait
    
    const DbError foreign_keys_exec = db_exec(out, "PRAGMA foreign_keys = ON;");
    if (foreign_keys_exec != DB_OK) {
        return foreign_keys_exec;
    }

    const DbError journal_mode_exec = db_exec(out, "PRAGMA journal_mode = WAL;");
    if (journal_mode_exec != DB_OK) {
        return journal_mode_exec;
    }

    return DB_OK;
}

DbError db_exec(Db &db, const std::string &sql) {
    char *errmsg = nullptr;
    if (sqlite3_exec(db.handle.get(), sql.c_str(), nullptr, nullptr, &errmsg) != SQLITE_OK) {
        if (errmsg != nullptr) {
            sqlite3_free(errmsg);
        }

        return DB_ERR_EXEC;
    }
    
    return DB_OK;
}

std::string db_errmsg(const Db &db) {
    const char *err = sqlite3_errmsg(db.handle.get());
    if (err == nullptr) {
        return "";
    }

    return std::string(err);
}

int64_t db_last_insert_id(const Db &db) {
    return sqlite3_last_insert_rowid(db.handle.get());
}

DbError db_prepare(Db &db, const std::string &sql, Stmt &out) {
    sqlite3_stmt *raw = nullptr;
    if (sqlite3_prepare_v2(db.handle.get(), sql.c_str(), -1, &raw, nullptr) != SQLITE_OK) {
        return DB_ERR_PREPARE;
    }

    out.handle.reset(raw);
    return DB_OK;
}

DbError db_bind_text(Stmt &stmt, int index, const std::string &value) {
    int err = sqlite3_bind_text(stmt.handle.get(), index, value.data(), static_cast<int>(value.size()), SQLITE_TRANSIENT);
    if (err == SQLITE_RANGE) {
        return DB_ERR_RANGE;
    }
    
    if (err != SQLITE_OK) {
        return DB_ERR_BIND;
    }

    return DB_OK;
}

DbError db_bind_int64(Stmt &stmt, int index, int64_t value) {
    const int err = sqlite3_bind_int64(stmt.handle.get(), index, value);
    if (err == SQLITE_RANGE) {
        return DB_ERR_RANGE;
    }

    if (err != SQLITE_OK) {
        return DB_ERR_BIND;
    }
    
    return DB_OK;
}

DbError db_bind_null(Stmt &stmt, int index) {
    const int err = sqlite3_bind_null(stmt.handle.get(), index);
    if (err == SQLITE_RANGE) {
        return DB_ERR_RANGE;
    }

    if (err != SQLITE_OK) {
        return DB_ERR_BIND;
    }

    return DB_OK;
}

DbError db_step(Stmt &stmt, bool &has_row) {
    has_row = false;
    int err = sqlite3_step(stmt.handle.get());
    if (err == SQLITE_ROW) {
        has_row = true;
        return DB_OK;
    }
    
    if (err == SQLITE_DONE) {
        return DB_OK;
    }
    
    if (err == SQLITE_BUSY) {
        return DB_ERR_BUSY;
    }
    
    return DB_ERR_STEP;
}

DbError db_reset(Stmt &stmt) {
    if (sqlite3_reset(stmt.handle.get()) != SQLITE_OK) {
        return DB_ERR_STEP;
    }

    return DB_OK;
}

bool db_column_is_null(Stmt &stmt, int col) {
    return sqlite3_column_type(stmt.handle.get(), col) == SQLITE_NULL;
}

std::string db_column_text(Stmt &stmt, int col) {
    const unsigned char *text = sqlite3_column_text(stmt.handle.get(), col);
    int len = sqlite3_column_bytes(stmt.handle.get(), col);

    if (text == nullptr) {
        return "";
    }

    return std::string(reinterpret_cast<const char*>(text), len);    
}

int64_t db_column_int64(Stmt &stmt, int col) {
    return sqlite3_column_int64(stmt.handle.get(), col);
}

DbError db_begin(Db &db) {
    return db_exec(db, "BEGIN IMMEDIATE;");   
}

DbError db_commit(Db &db) {
    return db_exec(db, "COMMIT;");
}

DbError db_rollback(Db &db) {
    return db_exec(db, "ROLLBACK;");
}

