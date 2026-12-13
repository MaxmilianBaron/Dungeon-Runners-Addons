const encoder = new TextEncoder();
const sweepInterval = 600;
let nextSweep = 0;

async function opaqueSubject(secret, key) {
    if (typeof secret !== "string" || secret.length < 32) throw new Error("Missing rate limit secret");
    const hmacKey = await crypto.subtle.importKey("raw", encoder.encode(secret), { name: "HMAC", hash: "SHA-256" }, false, ["sign"]);
    const hash = await crypto.subtle.sign("HMAC", hmacKey, encoder.encode(key));
    return Array.from(new Uint8Array(hash), byte => byte.toString(16).padStart(2, "0")).join("");
}

export function limiter(db, secret, scope, maximum, now) {
    return {
        async limit({ key }) {
            const subject = await opaqueSubject(secret, key);
            const bucket = Math.floor(now / 60);
            const row = await db.prepare(
                "INSERT INTO trade_rate_limits (scope, subject, bucket, requests) VALUES (?, ?, ?, 1)" +
                " ON CONFLICT(scope, subject) DO UPDATE SET bucket=excluded.bucket," +
                " requests=CASE WHEN trade_rate_limits.bucket=excluded.bucket THEN trade_rate_limits.requests+1 ELSE 1 END" +
                " WHERE trade_rate_limits.bucket<excluded.bucket OR (trade_rate_limits.bucket=excluded.bucket AND trade_rate_limits.requests<?)" +
                " RETURNING requests"
            ).bind(scope, subject, bucket, maximum).first();
            return { success: row !== null };
        },
    };
}

export function sweepExpired(db, now) {
    const ticket = crypto.randomUUID();
    const claimed = " AND EXISTS (SELECT 1 FROM trade_maintenance WHERE task='expiry' AND ticket=?)";
    return db.batch([
        db.prepare(
            "INSERT INTO trade_maintenance (task, next_at, ticket) VALUES ('expiry', ?, ?)" +
            " ON CONFLICT(task) DO UPDATE SET next_at=excluded.next_at, ticket=excluded.ticket WHERE trade_maintenance.next_at<=?"
        ).bind(now + sweepInterval, ticket, now),
        db.prepare(
            "DELETE FROM offers WHERE id IN (SELECT id FROM offers WHERE expires_at<=?" + claimed + " ORDER BY expires_at LIMIT 128)"
        ).bind(now, ticket),
        db.prepare(
            "DELETE FROM trade_rate_limits WHERE (scope, subject) IN (SELECT scope, subject FROM trade_rate_limits WHERE bucket<?" +
            claimed + " ORDER BY bucket LIMIT 256)"
        ).bind(Math.floor(now / 60) - 1, ticket),
    ]);
}

export function maintain(db, now, ctx) {
    if (now < nextSweep) return;
    nextSweep = now + sweepInterval;
    ctx.waitUntil(sweepExpired(db, now).catch(() => {
        nextSweep = Math.min(nextSweep, now + 60);
        console.error("Trade Auction expiry cleanup failed");
    }));
}
