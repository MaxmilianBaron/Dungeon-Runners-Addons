CREATE TABLE trade_rate_limits (
    scope TEXT NOT NULL,
    subject TEXT NOT NULL,
    bucket INTEGER NOT NULL,
    requests INTEGER NOT NULL,
    PRIMARY KEY (scope, subject)
) WITHOUT ROWID;

CREATE INDEX trade_rate_expiry ON trade_rate_limits (bucket);

CREATE TABLE trade_maintenance (
    task TEXT PRIMARY KEY,
    next_at INTEGER NOT NULL,
    ticket TEXT NOT NULL
);
