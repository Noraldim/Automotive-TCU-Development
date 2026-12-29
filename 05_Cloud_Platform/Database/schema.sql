-- Automotive TCU cloud database (SQLite 3; types are chosen so that it ports to PostgreSQL)
PRAGMA journal_mode = WAL;
PRAGMA foreign_keys = ON;

CREATE TABLE IF NOT EXISTS vehicle (
    vin         TEXT PRIMARY KEY CHECK (length(vin) = 17),
    state       TEXT NOT NULL DEFAULT 'unknown',    -- online, sleep, offline, unknown
    sw          TEXT, hw TEXT, serial TEXT, imei TEXT,
    ota_state   TEXT, ota_error INTEGER,
    dropped     INTEGER NOT NULL DEFAULT 0,         -- samples lost in the TCU buffer
    first_seen  REAL NOT NULL,
    last_seen   REAL NOT NULL
);

-- One row per sample. NULL means: the TCU did not have a valid signal.
CREATE TABLE IF NOT EXISTS telemetry (
    id       INTEGER PRIMARY KEY,
    vin      TEXT NOT NULL REFERENCES vehicle(vin),
    seq      INTEGER NOT NULL,
    ts       REAL NOT NULL,                         -- time of the sample (UTC, from GNSS)
    received REAL NOT NULL,
    lat REAL, lon REAL, alt INTEGER, heading REAL, sats INTEGER,
    speed REAL, brake INTEGER, rpm INTEGER, coolant INTEGER, throttle INTEGER,
    ignition INTEGER, fuel INTEGER, doors INTEGER, locked INTEGER, odometer REAL,
    vbat REAL, temp REAL, csq INTEGER, dtc_count INTEGER,
    buffered INTEGER NOT NULL DEFAULT 0,            -- 1: sent late, after a network loss
    UNIQUE (vin, seq, ts)                           -- MQTT QoS 1 may deliver twice
);
CREATE INDEX IF NOT EXISTS telemetry_time ON telemetry (vin, ts);

-- Fault memory as last reported by the vehicle.
CREATE TABLE IF NOT EXISTS dtc (
    vin TEXT NOT NULL REFERENCES vehicle(vin),
    code TEXT NOT NULL, status INTEGER NOT NULL, count INTEGER NOT NULL,
    first_seen REAL NOT NULL, last_seen REAL NOT NULL,
    PRIMARY KEY (vin, code)
);

-- What happened, in order: faults, connection changes, updates.
CREATE TABLE IF NOT EXISTS event (
    id INTEGER PRIMARY KEY, vin TEXT NOT NULL REFERENCES vehicle(vin),
    ts REAL NOT NULL, kind TEXT NOT NULL, text TEXT NOT NULL
);
CREATE INDEX IF NOT EXISTS event_time ON event (vin, id);

-- Remote diagnostics and update requests with their answers (audit trail).
CREATE TABLE IF NOT EXISTS command (
    id TEXT PRIMARY KEY, vin TEXT NOT NULL REFERENCES vehicle(vin),
    kind TEXT NOT NULL, request TEXT NOT NULL,
    created REAL NOT NULL, answered REAL, response TEXT
);

CREATE TABLE IF NOT EXISTS firmware (
    version INTEGER PRIMARY KEY, name TEXT NOT NULL, size INTEGER NOT NULL,
    sha256 TEXT NOT NULL, signature TEXT NOT NULL, uploaded REAL NOT NULL, image BLOB NOT NULL
);
