#include <gtest/gtest.h>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>
#include "orchestration/db.h"

// ---------------------------------------------------------------------------
// Helpers. Each test gets its own ":memory:" database, so tests are isolated.
// ---------------------------------------------------------------------------

static DbError open_memory(Db &db) {
    return db_open(":memory:", db);
}

// Creates the scratch table used by most tests.
static void create_table(Db &db) {
    ASSERT_EQ(db_exec(db, "CREATE TABLE t (id INTEGER PRIMARY KEY, name TEXT, num INTEGER);"), DB_OK)
        << db_errmsg(db);
}

static void insert_name(Db &db, const std::string &name) {
    Stmt stmt;
    ASSERT_EQ(db_prepare(db, "INSERT INTO t (name) VALUES (?1);", stmt), DB_OK) << db_errmsg(db);
    ASSERT_EQ(db_bind_text(stmt, 1, name), DB_OK);
    bool has_row = false;
    ASSERT_EQ(db_step(stmt, has_row), DB_OK) << db_errmsg(db);
    EXPECT_FALSE(has_row);
}

static int64_t count_rows(Db &db) {
    Stmt stmt;
    EXPECT_EQ(db_prepare(db, "SELECT COUNT(*) FROM t;", stmt), DB_OK);
    bool has_row = false;
    EXPECT_EQ(db_step(stmt, has_row), DB_OK);
    EXPECT_TRUE(has_row);
    return db_column_int64(stmt, 0);
}

// ---------------------------------------------------------------------------
// Connection
// ---------------------------------------------------------------------------

TEST(Db, OpenMemoryDatabaseSucceeds) {
    Db db;
    EXPECT_EQ(open_memory(db), DB_OK);
}

TEST(Db, OpenBadPathReturnsOpenError) {
    Db db;
    // The directory does not exist, so SQLite cannot create the file.
    EXPECT_EQ(db_open("/nonexistent-dir-for-db-test/world.db", db), DB_ERR_OPEN);
}

TEST(Db, ForeignKeysAreEnabled) {
    Db db;
    ASSERT_EQ(open_memory(db), DB_OK);

    Stmt stmt;
    ASSERT_EQ(db_prepare(db, "PRAGMA foreign_keys;", stmt), DB_OK);
    bool has_row = false;
    ASSERT_EQ(db_step(stmt, has_row), DB_OK);
    ASSERT_TRUE(has_row);
    EXPECT_EQ(db_column_int64(stmt, 0), 1);
}

TEST(Db, ForeignKeyViolationIsRejected) {
    Db db;
    ASSERT_EQ(open_memory(db), DB_OK);
    ASSERT_EQ(db_exec(db, "CREATE TABLE parent (id INTEGER PRIMARY KEY);"), DB_OK);
    ASSERT_EQ(db_exec(db, "CREATE TABLE child (pid INTEGER REFERENCES parent(id));"), DB_OK);

    // No parent row 99 exists, so this insert must fail if foreign keys are on.
    Stmt stmt;
    ASSERT_EQ(db_prepare(db, "INSERT INTO child (pid) VALUES (99);", stmt), DB_OK);
    bool has_row = false;
    EXPECT_EQ(db_step(stmt, has_row), DB_ERR_STEP);
}

TEST(Db, FileDatabaseUsesWal) {
    const std::filesystem::path path = std::filesystem::temp_directory_path() / "orch-db-wal-test.db";
    std::filesystem::remove(path);
    std::filesystem::remove(path.string() + "-wal");
    std::filesystem::remove(path.string() + "-shm");

    {
        Db db;
        ASSERT_EQ(db_open(path.string(), db), DB_OK);

        Stmt stmt;
        ASSERT_EQ(db_prepare(db, "PRAGMA journal_mode;", stmt), DB_OK);
        bool has_row = false;
        ASSERT_EQ(db_step(stmt, has_row), DB_OK);
        ASSERT_TRUE(has_row);
        EXPECT_EQ(db_column_text(stmt, 0), "wal");
    }

    std::filesystem::remove(path);
    std::filesystem::remove(path.string() + "-wal");
    std::filesystem::remove(path.string() + "-shm");
}

// ---------------------------------------------------------------------------
// Exec and prepare
// ---------------------------------------------------------------------------

TEST(Db, ExecCreatesTable) {
    Db db;
    ASSERT_EQ(open_memory(db), DB_OK);
    EXPECT_EQ(db_exec(db, "CREATE TABLE t (id INTEGER);"), DB_OK);
}

TEST(Db, ExecBadSqlReturnsExecError) {
    Db db;
    ASSERT_EQ(open_memory(db), DB_OK);
    EXPECT_EQ(db_exec(db, "THIS IS NOT SQL;"), DB_ERR_EXEC);
    EXPECT_FALSE(db_errmsg(db).empty());
}

TEST(Db, PrepareBadSqlReturnsPrepareError) {
    Db db;
    ASSERT_EQ(open_memory(db), DB_OK);
    Stmt stmt;
    // The table does not exist.
    EXPECT_EQ(db_prepare(db, "SELECT * FROM no_such_table;", stmt), DB_ERR_PREPARE);
}

// ---------------------------------------------------------------------------
// Binding and reading
// ---------------------------------------------------------------------------

TEST(Db, InsertBindAndReadBackText) {
    Db db;
    ASSERT_EQ(open_memory(db), DB_OK);
    create_table(db);
    insert_name(db, "merlin");

    Stmt stmt;
    ASSERT_EQ(db_prepare(db, "SELECT name FROM t;", stmt), DB_OK);
    bool has_row = false;
    ASSERT_EQ(db_step(stmt, has_row), DB_OK);
    ASSERT_TRUE(has_row);
    EXPECT_EQ(db_column_text(stmt, 0), "merlin");
}

TEST(Db, BindInt64RoundTrip) {
    Db db;
    ASSERT_EQ(open_memory(db), DB_OK);
    create_table(db);

    const std::vector<int64_t> values = {INT64_MAX, INT64_MIN, 0, -1};
    for (int64_t value : values) {
        Stmt insert;
        ASSERT_EQ(db_prepare(db, "INSERT INTO t (num) VALUES (?1);", insert), DB_OK);
        ASSERT_EQ(db_bind_int64(insert, 1, value), DB_OK);
        bool has_row = false;
        ASSERT_EQ(db_step(insert, has_row), DB_OK);
    }

    Stmt select;
    ASSERT_EQ(db_prepare(db, "SELECT num FROM t ORDER BY id;", select), DB_OK);
    std::vector<int64_t> read;
    bool has_row = false;
    while (true) {
        ASSERT_EQ(db_step(select, has_row), DB_OK);
        if (!has_row) break;
        read.push_back(db_column_int64(select, 0));
    }
    EXPECT_EQ(read, values);
}

TEST(Db, BindNullAndReadIsNull) {
    Db db;
    ASSERT_EQ(open_memory(db), DB_OK);
    create_table(db);

    Stmt insert;
    ASSERT_EQ(db_prepare(db, "INSERT INTO t (name) VALUES (?1);", insert), DB_OK);
    ASSERT_EQ(db_bind_null(insert, 1), DB_OK);
    bool has_row = false;
    ASSERT_EQ(db_step(insert, has_row), DB_OK);

    Stmt select;
    ASSERT_EQ(db_prepare(db, "SELECT name FROM t;", select), DB_OK);
    ASSERT_EQ(db_step(select, has_row), DB_OK);
    ASSERT_TRUE(has_row);
    EXPECT_TRUE(db_column_is_null(select, 0));
    EXPECT_EQ(db_column_text(select, 0), "");
}

TEST(Db, TextWithEmbeddedNulAndUtf8RoundTrip) {
    Db db;
    ASSERT_EQ(open_memory(db), DB_OK);
    create_table(db);

    // Embedded NUL plus UTF-8 bytes ("é" is C3 A9). The length must be explicit.
    const std::string value("a\0b\xc3\xa9", 5);
    insert_name(db, value);

    Stmt select;
    ASSERT_EQ(db_prepare(db, "SELECT name FROM t;", select), DB_OK);
    bool has_row = false;
    ASSERT_EQ(db_step(select, has_row), DB_OK);
    ASSERT_TRUE(has_row);
    const std::string read = db_column_text(select, 0);
    EXPECT_EQ(read.size(), 5u);
    EXPECT_EQ(read, value);
}

TEST(Db, BindOutOfRangeReturnsRangeError) {
    Db db;
    ASSERT_EQ(open_memory(db), DB_OK);
    // A statement with one parameter, bound at index 5.
    Stmt stmt;
    ASSERT_EQ(db_prepare(db, "SELECT ?1;", stmt), DB_OK);
    EXPECT_EQ(db_bind_int64(stmt, 5, 1), DB_ERR_RANGE);
    EXPECT_EQ(db_bind_null(stmt, 5), DB_ERR_RANGE);
    EXPECT_EQ(db_bind_text(stmt, 5, "x"), DB_ERR_RANGE);
}

TEST(Db, LastInsertIdMatchesRowid) {
    Db db;
    ASSERT_EQ(open_memory(db), DB_OK);
    create_table(db);
    insert_name(db, "first");
    insert_name(db, "second");
    EXPECT_EQ(db_last_insert_id(db), 2);
}

// ---------------------------------------------------------------------------
// Stepping and reuse
// ---------------------------------------------------------------------------

TEST(Db, StepLoopReadsAllRows) {
    Db db;
    ASSERT_EQ(open_memory(db), DB_OK);
    create_table(db);
    insert_name(db, "a");
    insert_name(db, "b");
    insert_name(db, "c");

    Stmt stmt;
    ASSERT_EQ(db_prepare(db, "SELECT name FROM t ORDER BY id;", stmt), DB_OK);
    std::vector<std::string> names;
    bool has_row = false;
    while (true) {
        ASSERT_EQ(db_step(stmt, has_row), DB_OK);
        if (!has_row) break;
        names.push_back(db_column_text(stmt, 0));
    }
    EXPECT_EQ(names, (std::vector<std::string>{"a", "b", "c"}));
}

TEST(Db, ResetAllowsRerun) {
    Db db;
    ASSERT_EQ(open_memory(db), DB_OK);
    create_table(db);

    Stmt stmt;
    ASSERT_EQ(db_prepare(db, "INSERT INTO t (name) VALUES (?1);", stmt), DB_OK);

    bool has_row = false;
    ASSERT_EQ(db_bind_text(stmt, 1, "x"), DB_OK);
    ASSERT_EQ(db_step(stmt, has_row), DB_OK);
    ASSERT_EQ(db_reset(stmt), DB_OK);

    ASSERT_EQ(db_bind_text(stmt, 1, "y"), DB_OK);
    ASSERT_EQ(db_step(stmt, has_row), DB_OK);

    EXPECT_EQ(count_rows(db), 2);
}

// ---------------------------------------------------------------------------
// Transactions
// ---------------------------------------------------------------------------

TEST(Db, RollbackUndoesInserts) {
    Db db;
    ASSERT_EQ(open_memory(db), DB_OK);
    create_table(db);

    ASSERT_EQ(db_begin(db), DB_OK);
    insert_name(db, "temp");
    ASSERT_EQ(db_rollback(db), DB_OK);

    EXPECT_EQ(count_rows(db), 0);
}

TEST(Db, CommitKeepsInserts) {
    Db db;
    ASSERT_EQ(open_memory(db), DB_OK);
    create_table(db);

    ASSERT_EQ(db_begin(db), DB_OK);
    insert_name(db, "kept");
    ASSERT_EQ(db_commit(db), DB_OK);

    EXPECT_EQ(count_rows(db), 1);
}
