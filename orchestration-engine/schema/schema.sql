-- merlins-world schema, version 1.
-- Applied by db_open-time migration code; the version lives in PRAGMA user_version.
--
-- Conventions:
--   tick        world-time counter, advanced by the tick loop (see world_state).
--   wall_time   ISO-8601 UTC text, recorded alongside tick for human display.
--   weight      REAL in [0, 1]. Changed by code (engagement bumps, daily decay),
--               never set directly by the LLM. Constants live in config.h.
--   source_*    provenance: what caused this row (e.g. source_type='thought', source_id=12).

PRAGMA foreign_keys = ON;

-- ---------------------------------------------------------------------------
-- World
-- ---------------------------------------------------------------------------

CREATE TABLE world_state (
    id                 INTEGER PRIMARY KEY CHECK (id = 1),  -- single row
    current_tick       INTEGER NOT NULL DEFAULT 0 CHECK (current_tick >= 0),
    status             TEXT    NOT NULL DEFAULT 'awake'
                       CHECK (status IN ('awake', 'sleeping', 'pipeline')),
    last_heartbeat_wall TEXT,
    last_synced_event_id INTEGER NOT NULL DEFAULT 0   -- outbound cursor: highest events.id pushed to the hosted side
);

INSERT INTO world_state (id) VALUES (1);

-- Day/night window lives in config.h. The engine runs the sleep pipeline at
-- the configured sleep time, then powers the machine down.

-- ---------------------------------------------------------------------------
-- Places, movement, items, activities
-- ---------------------------------------------------------------------------

CREATE TABLE locations (
    id        INTEGER PRIMARY KEY,
    slug      TEXT NOT NULL UNIQUE,      -- stable key shared with the frontend's layout file
    name      TEXT NOT NULL UNIQUE
);

-- Walkable connections. Stored in both directions; the engine inserts pairs.
CREATE TABLE location_edges (
    from_location_id INTEGER NOT NULL REFERENCES locations(id),
    to_location_id   INTEGER NOT NULL REFERENCES locations(id),
    travel_ticks     INTEGER NOT NULL CHECK (travel_ticks > 0),
    PRIMARY KEY (from_location_id, to_location_id),
    CHECK (from_location_id <> to_location_id)
);

CREATE TABLE items (
    id          INTEGER PRIMARY KEY,
    name        TEXT NOT NULL UNIQUE,
    description TEXT
);

-- kind 'timed'      : finishes after duration_ticks.
-- kind 'rule_bound' : finishes when the session's rules say so; ends_tick_cap is a watchdog.
CREATE TABLE activities (
    id               INTEGER PRIMARY KEY,
    slug             TEXT NOT NULL UNIQUE,      -- stable key, e.g. 'activity_internet'
    location_id      INTEGER NOT NULL REFERENCES locations(id),
    name             TEXT NOT NULL,
    kind             TEXT NOT NULL CHECK (kind IN ('timed', 'rule_bound')),
    duration_ticks   INTEGER CHECK (duration_ticks IS NULL OR duration_ticks > 0),
    watchdog_ticks   INTEGER NOT NULL CHECK (watchdog_ticks > 0),
    min_participants INTEGER NOT NULL DEFAULT 1 CHECK (min_participants >= 1),
    max_participants INTEGER NOT NULL DEFAULT 1 CHECK (max_participants >= min_participants),
    UNIQUE (location_id, name),
    CHECK (kind <> 'timed' OR duration_ticks IS NOT NULL)
);

-- Activities that produce items (e.g. the food place's "get food").
CREATE TABLE activity_outputs (
    activity_id INTEGER NOT NULL REFERENCES activities(id),
    item_id     INTEGER NOT NULL REFERENCES items(id),
    quantity    INTEGER NOT NULL DEFAULT 1 CHECK (quantity > 0),
    PRIMARY KEY (activity_id, item_id)
);

-- What each character is carrying. Shared storage (a location as holder) can be added later.
CREATE TABLE inventory (
    character_id INTEGER NOT NULL REFERENCES characters(id),
    item_id      INTEGER NOT NULL REFERENCES items(id),
    quantity     INTEGER NOT NULL DEFAULT 0 CHECK (quantity >= 0),
    PRIMARY KEY (character_id, item_id)
);

-- How an activity changes each drive, applied per tick while it runs.
-- Negative delta satisfies a drive (e.g. eating lowers hunger); positive raises it.
CREATE TABLE activity_effects (
    activity_id INTEGER NOT NULL REFERENCES activities(id),
    drive       TEXT NOT NULL CHECK (drive IN ('hunger', 'energy', 'curiosity', 'expression', 'connection')),
    delta       REAL NOT NULL CHECK (delta BETWEEN -1 AND 1),
    PRIMARY KEY (activity_id, drive)
);

-- Items an activity consumes or needs in order to start.
CREATE TABLE activity_requirements (
    activity_id INTEGER NOT NULL REFERENCES activities(id),
    item_id     INTEGER NOT NULL REFERENCES items(id),
    quantity    INTEGER NOT NULL DEFAULT 1 CHECK (quantity > 0),
    PRIMARY KEY (activity_id, item_id)
);

-- ---------------------------------------------------------------------------
-- Characters
-- ---------------------------------------------------------------------------

CREATE TABLE characters (
    id               INTEGER PRIMARY KEY,
    name             TEXT NOT NULL UNIQUE,
    home_location_id INTEGER REFERENCES locations(id),
    status           TEXT NOT NULL DEFAULT 'awake' CHECK (status IN ('awake', 'asleep')),

    -- Position: either at a location, or in transit between two.
    location_id      INTEGER REFERENCES locations(id),
    transit_from_id  INTEGER REFERENCES locations(id),
    transit_to_id    INTEGER REFERENCES locations(id),
    arrive_tick      INTEGER,


    -- Exactly one of: at a location, or in transit.
    CHECK (
        (location_id IS NOT NULL AND transit_from_id IS NULL AND transit_to_id IS NULL AND arrive_tick IS NULL)
        OR
        (location_id IS NULL AND transit_from_id IS NOT NULL AND transit_to_id IS NOT NULL AND arrive_tick IS NOT NULL)
    )
);

-- Motivators. Values 0-1; higher means more pressing. Rates live in config.h.
CREATE TABLE drives (
    character_id INTEGER NOT NULL REFERENCES characters(id),
    name         TEXT NOT NULL CHECK (name IN ('hunger', 'energy', 'curiosity', 'expression', 'connection')),
    value        REAL NOT NULL DEFAULT 0.5 CHECK (value BETWEEN 0 AND 1),
    updated_tick INTEGER NOT NULL,
    PRIMARY KEY (character_id, name)
);

-- ---------------------------------------------------------------------------
-- Sessions (activities with state: competitions, card games, shared fishing)
-- ---------------------------------------------------------------------------

CREATE TABLE activity_sessions (
    id           INTEGER PRIMARY KEY,
    activity_id  INTEGER NOT NULL REFERENCES activities(id),
    location_id  INTEGER NOT NULL REFERENCES locations(id),
    status       TEXT NOT NULL DEFAULT 'active'
                 CHECK (status IN ('active', 'completed', 'aborted', 'timed_out')),
    state        TEXT NOT NULL DEFAULT '{}' CHECK (json_valid(state)),  -- rules-engine state
    started_tick INTEGER NOT NULL,
    cap_tick     INTEGER NOT NULL,       -- watchdog: session is forced to timed_out at this tick
    ended_tick   INTEGER,
    CHECK (cap_tick >= started_tick),
    CHECK ((status = 'active') = (ended_tick IS NULL))
);

CREATE TABLE session_participants (
    session_id   INTEGER NOT NULL REFERENCES activity_sessions(id),
    character_id INTEGER NOT NULL REFERENCES characters(id),
    role         TEXT,                  -- e.g. 'player', 'partner', 'opponent'
    score        INTEGER NOT NULL DEFAULT 0,
    PRIMARY KEY (session_id, character_id)
);

-- ---------------------------------------------------------------------------
-- Actions (history of what each character did)
-- ---------------------------------------------------------------------------

CREATE TABLE actions (
    id           INTEGER PRIMARY KEY,
    character_id INTEGER NOT NULL REFERENCES characters(id),
    kind         TEXT NOT NULL CHECK (kind IN ('activity', 'walk', 'idle', 'rest', 'talk')),
    activity_id  INTEGER REFERENCES activities(id),
    session_id   INTEGER REFERENCES activity_sessions(id),
    location_id  INTEGER REFERENCES locations(id),   -- where it happened (or destination for walk)
    started_tick INTEGER NOT NULL,
    ends_tick    INTEGER,                            -- NULL while still in progress
    started_wall TEXT NOT NULL,
    reason       TEXT,
    source_type  TEXT,
    source_id    INTEGER,
    ok           INTEGER CHECK (ok IS NULL OR ok IN (0, 1)),   -- NULL while in progress
    CHECK (ends_tick IS NULL OR ends_tick >= started_tick)
);
CREATE INDEX actions_by_character ON actions (character_id, started_tick);

-- ---------------------------------------------------------------------------
-- LLM audit trail
-- ---------------------------------------------------------------------------

CREATE TABLE prompt_versions (
    id            INTEGER PRIMARY KEY,
    character_id  INTEGER NOT NULL REFERENCES characters(id),
    version       INTEGER NOT NULL CHECK (version >= 1),
    created_tick  INTEGER NOT NULL,
    created_wall  TEXT NOT NULL,
    content       TEXT NOT NULL,
    word_count    INTEGER NOT NULL CHECK (word_count >= 0),
    pipeline_run_id INTEGER,              -- set when produced by the sleep pipeline
    UNIQUE (character_id, version)
);

-- Audit trail for debugging and benchmarking. Rows older than the retention window
-- are deleted by the sleep pipeline; referencing rows keep their data (llm_call_id is set to NULL).
CREATE TABLE llm_calls (
    id                INTEGER PRIMARY KEY,
    character_id      INTEGER REFERENCES characters(id),   -- NULL for world-level calls
    purpose           TEXT NOT NULL CHECK (purpose IN (
                          'decision', 'dialogue', 'thought', 'day_summary',
                          'memory_extract', 'identity_rewrite', 'interest_update', 'goal_review')),
    tick              INTEGER,
    wall_time         TEXT NOT NULL,
    prompt_version_id INTEGER REFERENCES prompt_versions(id),
    prompt            TEXT NOT NULL,
    response          TEXT,
    parsed_ok         INTEGER NOT NULL DEFAULT 0 CHECK (parsed_ok IN (0, 1)),
    error             TEXT,
    latency_ms        INTEGER CHECK (latency_ms IS NULL OR latency_ms >= 0),
    prompt_tokens     INTEGER,
    completion_tokens INTEGER
);
CREATE INDEX llm_calls_by_character ON llm_calls (character_id, tick);

-- ---------------------------------------------------------------------------
-- Conversations
-- ---------------------------------------------------------------------------

CREATE TABLE conversations (
    id           INTEGER PRIMARY KEY,
    started_tick INTEGER NOT NULL,
    ended_tick   INTEGER
);

CREATE TABLE conversation_members (
    conversation_id INTEGER NOT NULL REFERENCES conversations(id),
    character_id    INTEGER NOT NULL REFERENCES characters(id),
    PRIMARY KEY (conversation_id, character_id)
);

CREATE TABLE messages (
    id              INTEGER PRIMARY KEY,
    conversation_id INTEGER NOT NULL REFERENCES conversations(id),
    sender_id       INTEGER NOT NULL REFERENCES characters(id),
    tick            INTEGER NOT NULL,
    wall_time       TEXT NOT NULL,
    content         TEXT NOT NULL
);
CREATE INDEX messages_by_conversation ON messages (conversation_id, tick);

-- ---------------------------------------------------------------------------
-- Day log (raw record, kept forever; the prompt only sees summaries and recent entries)
-- ---------------------------------------------------------------------------

CREATE TABLE thoughts (
    id           INTEGER PRIMARY KEY,
    character_id INTEGER NOT NULL REFERENCES characters(id),
    tick         INTEGER NOT NULL,
    wall_time    TEXT NOT NULL,
    content      TEXT NOT NULL,
    weight       REAL NOT NULL DEFAULT 0.5 CHECK (weight BETWEEN 0 AND 1),
    llm_call_id  INTEGER REFERENCES llm_calls(id) ON DELETE SET NULL
);
CREATE INDEX thoughts_by_character ON thoughts (character_id, tick);

CREATE TABLE decisions (
    id           INTEGER PRIMARY KEY,
    character_id INTEGER NOT NULL REFERENCES characters(id),
    tick         INTEGER NOT NULL,
    wall_time    TEXT NOT NULL,
    choice       TEXT NOT NULL,
    options      TEXT NOT NULL CHECK (json_valid(options)),   -- JSON array of legal options offered
    reason       TEXT,
    llm_call_id  INTEGER REFERENCES llm_calls(id) ON DELETE SET NULL
);
CREATE INDEX decisions_by_character ON decisions (character_id, tick);

-- Rolling summary of one character's day. Compacted during the day and closed at sleep.
CREATE TABLE day_summaries (
    id           INTEGER PRIMARY KEY,
    character_id INTEGER NOT NULL REFERENCES characters(id),
    day_index    INTEGER NOT NULL CHECK (day_index >= 1),
    start_tick   INTEGER NOT NULL,
    end_tick     INTEGER,
    content      TEXT NOT NULL DEFAULT '',
    status       TEXT NOT NULL DEFAULT 'open' CHECK (status IN ('open', 'closed')),
    UNIQUE (character_id, day_index)
);

-- Durable facts distilled from the day during the sleep pipeline.
CREATE TABLE memories (
    id               INTEGER PRIMARY KEY,
    character_id     INTEGER NOT NULL REFERENCES characters(id),
    tick             INTEGER NOT NULL,
    wall_time        TEXT NOT NULL,
    content          TEXT NOT NULL,
    kind             TEXT NOT NULL DEFAULT 'moment'
                     CHECK (kind IN ('person', 'moment', 'work', 'fact', 'read', 'promise')),
    tier             TEXT NOT NULL DEFAULT 'short' CHECK (tier IN ('short', 'long')),
    weight           REAL NOT NULL DEFAULT 0.5 CHECK (weight BETWEEN 0 AND 1),
    recall_count     INTEGER NOT NULL DEFAULT 0 CHECK (recall_count >= 0),
    last_recalled_tick INTEGER,
    status           TEXT NOT NULL DEFAULT 'active' CHECK (status IN ('active', 'archived')),
    source_type      TEXT,
    source_id        INTEGER
);
CREATE INDEX memories_by_character ON memories (character_id, status, tier, weight);

-- ---------------------------------------------------------------------------
-- Persistent identity-shaping stores (all weighted, all with the same shape)
-- ---------------------------------------------------------------------------

CREATE TABLE interests (
    id               INTEGER PRIMARY KEY,
    character_id     INTEGER NOT NULL REFERENCES characters(id),
    topic            TEXT NOT NULL,
    weight           REAL NOT NULL DEFAULT 0.5 CHECK (weight BETWEEN 0 AND 1),
    status           TEXT NOT NULL DEFAULT 'active' CHECK (status IN ('active', 'dormant')),
    created_tick     INTEGER NOT NULL,
    updated_tick     INTEGER NOT NULL,
    last_engaged_tick INTEGER,
    source_type      TEXT,
    source_id        INTEGER,
    UNIQUE (character_id, topic)
);

CREATE TABLE goals (
    id           INTEGER PRIMARY KEY,
    character_id INTEGER NOT NULL REFERENCES characters(id),
    text         TEXT NOT NULL,
    weight       REAL NOT NULL DEFAULT 0.5 CHECK (weight BETWEEN 0 AND 1),
    status       TEXT NOT NULL DEFAULT 'open' CHECK (status IN ('open', 'solved', 'dropped')),
    created_tick INTEGER NOT NULL,
    updated_tick INTEGER NOT NULL,
    source_type  TEXT,
    source_id    INTEGER
);
CREATE INDEX goals_by_character ON goals (character_id, status);

-- Promises. counterparty_character_id is NULL when the promise is to someone outside the world.
CREATE TABLE commitments (
    id                       INTEGER PRIMARY KEY,
    character_id             INTEGER NOT NULL REFERENCES characters(id),
    counterparty_character_id INTEGER REFERENCES characters(id),
    counterparty_label       TEXT,      -- human-readable name for non-character counterparties
    text                     TEXT NOT NULL,
    weight                   REAL NOT NULL DEFAULT 0.5 CHECK (weight BETWEEN 0 AND 1),
    status                   TEXT NOT NULL DEFAULT 'open' CHECK (status IN ('open', 'kept', 'broken')),
    created_tick             INTEGER NOT NULL,
    updated_tick             INTEGER NOT NULL,
    source_type              TEXT,
    source_id                INTEGER
);
CREATE INDEX commitments_by_character ON commitments (character_id, status);

CREATE TABLE open_questions (
    id               INTEGER PRIMARY KEY,
    character_id     INTEGER NOT NULL REFERENCES characters(id),
    text             TEXT NOT NULL,
    weight           REAL NOT NULL DEFAULT 0.5 CHECK (weight BETWEEN 0 AND 1),
    status           TEXT NOT NULL DEFAULT 'open' CHECK (status IN ('open', 'answered', 'dropped')),
    first_asked_tick INTEGER NOT NULL,
    last_asked_tick  INTEGER NOT NULL,
    source_type      TEXT,
    source_id        INTEGER
);
CREATE INDEX open_questions_by_character ON open_questions (character_id, status);

-- Things the character would like added to the world. Human approves them.
CREATE TABLE wants (
    id           INTEGER PRIMARY KEY,
    character_id INTEGER NOT NULL REFERENCES characters(id),
    text         TEXT NOT NULL,
    weight       REAL NOT NULL DEFAULT 0.5 CHECK (weight BETWEEN 0 AND 1),
    status       TEXT NOT NULL DEFAULT 'proposed'
                 CHECK (status IN ('proposed', 'approved', 'rejected', 'built')),
    created_tick INTEGER NOT NULL,
    updated_tick INTEGER NOT NULL,
    source_type  TEXT,
    source_id    INTEGER
);

-- Identity as structured items. The prompt is rendered from these; the sleep
-- pipeline adds, edits, or retires items. Pinned items are never retired by the pipeline.
CREATE TABLE identity_items (
    id           INTEGER PRIMARY KEY,
    character_id INTEGER NOT NULL REFERENCES characters(id),
    kind         TEXT NOT NULL CHECK (kind IN (
                     'core', 'backstory', 'voice',              -- single text blocks, at most one active each
                     'trait', 'value', 'fear', 'quirk', 'principle')),
    text         TEXT NOT NULL,
    pinned       INTEGER NOT NULL DEFAULT 0 CHECK (pinned IN (0, 1)),
    weight       REAL NOT NULL DEFAULT 0.5 CHECK (weight BETWEEN 0 AND 1),
    added_tick   INTEGER NOT NULL,
    retired_tick INTEGER,
    source_type  TEXT,
    source_id    INTEGER
);
CREATE INDEX identity_items_active ON identity_items (character_id, kind) WHERE retired_tick IS NULL;
CREATE UNIQUE INDEX identity_single_block ON identity_items (character_id, kind)
    WHERE kind IN ('core', 'backstory', 'voice') AND retired_tick IS NULL;

-- Learned rules of thumb, each backed by a count of supporting experiences.
CREATE TABLE beliefs (
    id             INTEGER PRIMARY KEY,
    character_id   INTEGER NOT NULL REFERENCES characters(id),
    text           TEXT NOT NULL,
    evidence_count INTEGER NOT NULL DEFAULT 1 CHECK (evidence_count >= 0),
    weight         REAL NOT NULL DEFAULT 0.5 CHECK (weight BETWEEN 0 AND 1),
    status         TEXT NOT NULL DEFAULT 'active' CHECK (status IN ('active', 'retired')),
    created_tick   INTEGER NOT NULL,
    updated_tick   INTEGER NOT NULL,
    UNIQUE (character_id, text)
);

-- Creative works in progress.
CREATE TABLE pieces (
    id           INTEGER PRIMARY KEY,
    character_id INTEGER NOT NULL REFERENCES characters(id),
    title        TEXT NOT NULL,
    description  TEXT,
    status       TEXT NOT NULL DEFAULT 'in_progress'
                 CHECK (status IN ('in_progress', 'finished', 'abandoned', 'dormant')),
    weight       REAL NOT NULL DEFAULT 0.5 CHECK (weight BETWEEN 0 AND 1),
    created_tick INTEGER NOT NULL,
    updated_tick INTEGER NOT NULL,
    source_type  TEXT,
    source_id    INTEGER
);

-- People the character knows. A person is an open thread while open_thread is set.
CREATE TABLE people (
    id              INTEGER PRIMARY KEY,
    character_id    INTEGER NOT NULL REFERENCES characters(id),
    handle          TEXT NOT NULL,
    notes           TEXT,
    open_thread     TEXT,
    weight          REAL NOT NULL DEFAULT 0.5 CHECK (weight BETWEEN 0 AND 1),
    first_seen_tick INTEGER NOT NULL,
    last_seen_tick  INTEGER NOT NULL,
    UNIQUE (character_id, handle)
);

-- Unresolved anxieties that the character keeps returning to.
CREATE TABLE worries (
    id           INTEGER PRIMARY KEY,
    character_id INTEGER NOT NULL REFERENCES characters(id),
    text         TEXT NOT NULL,
    weight       REAL NOT NULL DEFAULT 0.5 CHECK (weight BETWEEN 0 AND 1),
    status       TEXT NOT NULL DEFAULT 'open' CHECK (status IN ('open', 'resolved', 'dropped')),
    created_tick INTEGER NOT NULL,
    updated_tick INTEGER NOT NULL,
    source_type  TEXT,
    source_id    INTEGER
);

-- Routines: time-of-day windows in world minutes (0-1439). A window with start > end wraps past midnight.
CREATE TABLE habits (
    id               INTEGER PRIMARY KEY,
    character_id     INTEGER NOT NULL REFERENCES characters(id),
    text             TEXT NOT NULL,
    location_id      INTEGER REFERENCES locations(id),
    window_start_min INTEGER NOT NULL CHECK (window_start_min BETWEEN 0 AND 1439),
    window_end_min   INTEGER NOT NULL CHECK (window_end_min BETWEEN 0 AND 1439),
    probability      REAL NOT NULL DEFAULT 0.5 CHECK (probability BETWEEN 0 AND 1),
    weight           REAL NOT NULL DEFAULT 0.5 CHECK (weight BETWEEN 0 AND 1),
    status           TEXT NOT NULL DEFAULT 'active' CHECK (status IN ('active', 'retired')),
    created_tick     INTEGER NOT NULL,
    updated_tick     INTEGER NOT NULL,
    source_type      TEXT,
    source_id        INTEGER
);

-- ---------------------------------------------------------------------------
-- Viewer input (visitor features come later; the table is cheap to keep)
-- ---------------------------------------------------------------------------

CREATE TABLE visitor_notes (
    id                     INTEGER PRIMARY KEY,
    handle                 TEXT NOT NULL,
    content                TEXT NOT NULL,
    tick                   INTEGER NOT NULL,
    wall_time              TEXT NOT NULL,
    status                 TEXT NOT NULL DEFAULT 'new' CHECK (status IN ('new', 'consumed')),
    consumed_by_character_id INTEGER REFERENCES characters(id),
    consumed_tick          INTEGER
);

-- ---------------------------------------------------------------------------
-- Frontend feed
-- ---------------------------------------------------------------------------

CREATE TABLE events (
    id           INTEGER PRIMARY KEY,
    tick         INTEGER NOT NULL,
    wall_time    TEXT NOT NULL,
    kind         TEXT NOT NULL,
    character_id INTEGER REFERENCES characters(id),
    payload      TEXT NOT NULL DEFAULT '{}' CHECK (json_valid(payload)),
    source_type  TEXT,
    source_id    INTEGER
);
CREATE INDEX events_by_tick ON events (tick);
CREATE INDEX events_by_character ON events (character_id, tick);

-- ---------------------------------------------------------------------------
-- Sleep pipeline bookkeeping (resumable)
-- ---------------------------------------------------------------------------

CREATE TABLE pipeline_runs (
    id           INTEGER PRIMARY KEY,
    day_index    INTEGER NOT NULL,
    started_wall TEXT NOT NULL,
    finished_wall TEXT,
    status       TEXT NOT NULL DEFAULT 'running' CHECK (status IN ('running', 'completed', 'failed')),
    UNIQUE (day_index)
);

-- One row per step per character. character_id NULL for world-level steps.
CREATE TABLE pipeline_steps (
    id           INTEGER PRIMARY KEY,
    run_id       INTEGER NOT NULL REFERENCES pipeline_runs(id),
    step_name    TEXT NOT NULL CHECK (step_name IN (
                     'close_day_summary', 'extract_memories', 'update_interests',
                     'review_goals', 'rewrite_identity', 'purge_old_rows')),
    character_id INTEGER REFERENCES characters(id),
    status       TEXT NOT NULL DEFAULT 'pending' CHECK (status IN ('pending', 'done', 'failed')),
    finished_wall TEXT,
    error        TEXT
);
-- SQLite treats NULLs as distinct in UNIQUE constraints, so world-level steps need their own index.
CREATE UNIQUE INDEX pipeline_steps_per_character ON pipeline_steps (run_id, step_name, character_id)
    WHERE character_id IS NOT NULL;
CREATE UNIQUE INDEX pipeline_steps_world ON pipeline_steps (run_id, step_name)
    WHERE character_id IS NULL;

PRAGMA user_version = 1;
