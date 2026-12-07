// Unit test of worker.js under plain Node (no wrangler): an in-memory R2 bucket that
// honours create-only conditional puts and yields between operations (so concurrent
// requests interleave), and a stubbed OpenRouter. Run: node relay/test_worker.mjs
// (tests/test_relay_worker.py runs it).
import assert from "node:assert/strict";
import worker from "./worker.js";

const tick = () => new Promise((resolve) => setTimeout(resolve, 0));

class Bucket {
  constructor() { this.m = new Map(); }
  _obj(key) {
    const v = this.m.get(key);
    if (v === undefined) return null;
    const bytes = typeof v === "string" ? new TextEncoder().encode(v) : new Uint8Array(v);
    return { key, size: bytes.byteLength, body: bytes, text: async () => new TextDecoder().decode(bytes),
             json: async () => JSON.parse(new TextDecoder().decode(bytes)), arrayBuffer: async () => bytes.buffer };
  }
  async get(key) { await tick(); return this._obj(key); }
  async head(key) { await tick(); return this.m.has(key) ? { key } : null; }
  async put(key, value, opts = {}) {
    await tick();
    const cond = opts.onlyIf;
    if (cond instanceof Headers && cond.get("If-None-Match") === "*" && this.m.has(key)) return null; // atomic here
    this.m.set(key, typeof value === "string" ? value : value.slice(0));
    return { key };
  }
  async delete(key) { await tick(); this.m.delete(key); }
  async list({ prefix, limit = 1000 }) {
    await tick();
    const keys = [...this.m.keys()].filter((k) => k.startsWith(prefix)).sort().slice(0, limit);
    return { objects: keys.map((key) => ({ key })), truncated: false };
  }
}

const CID = "pldn-" + "a".repeat(32);
const JOB = "gen-vid-1-abc";
const VIDEO = new Uint8Array([0, 1, 2, 3, 4, 5]);
// `session`: the client id OpenRouter echoes for a job, unless `owners` names another for it.
let session = CID, providerCalls = [], contentFailures = 0;
const owners = new Map();
globalThis.fetch = async (url, init) => {
  providerCalls.push(url);
  assert.equal(init.headers.authorization, "Bearer relay-key");
  const gen = url.match(/\/generation\?id=(.+)$/);
  if (gen) return Response.json({ data: { session_id: owners.get(gen[1]) ?? session, total_cost: 0.06 } });
  if (url.endsWith("/content?index=0")) {
    if (contentFailures > 0) { contentFailures--; return new Response("busy", { status: 503 }); }
    return new Response(VIDEO);
  }
  if (url.includes("/videos/gen-")) return Response.json({ status: "completed", usage: { cost: 0.06 } });
  return new Response("no", { status: 404 });
};

const env = { BUCKET: new Bucket(), RELAY_TOKEN: "t0ken", OPENROUTER_RELAY_KEY: "relay-key", GENERATION_RETRY_MS: 1 };
const call = (method, path, { auth = true, body, headers = {} } = {}) =>
  worker.fetch(new Request("https://relay.test" + path, {
    method, body, duplex: "half", headers: { ...(auth ? { authorization: "Bearer t0ken" } : {}), ...headers } }), env);
const scheduled = () => {
  const pending = [];
  return worker.scheduled({}, env, { waitUntil: (p) => pending.push(p) }).then(() => Promise.all(pending));
};
const keys = (prefix) => [...env.BUCKET.m.keys()].filter((k) => k.startsWith(prefix));

// Health; unknown routes and malformed ids.
assert.equal((await call("GET", "/v1/health", { auth: false })).status, 200);
assert.equal((await call("GET", "/v1/hook/pldn-XYZ")).status, 404);
assert.equal((await call("GET", "/v1/nope/" + CID)).status, 404);
// Reads and registration need the token.
assert.equal((await call("GET", "/v1/hook/" + CID, { auth: false })).status, 401);
assert.equal((await call("PUT", "/v1/expect/" + CID, { auth: false })).status, 401);

// An unexpected id: 404 and nothing stored.
const completion = JSON.stringify({ type: "video.generation.completed",
  data: { id: JOB, status: "completed", urls: ["https://signed.example/secret"], unsigned_urls: ["https://evil.example/x"], usage: { cost: 0.06 } } });
assert.equal((await call("POST", "/v1/hook/" + CID, { auth: false, body: completion })).status, 404);
assert.equal(env.BUCKET.m.size, 0);

// Expected: stored without signed urls, archived from the provider (never from the callback's URLs), then 200.
assert.equal((await call("PUT", "/v1/expect/" + CID)).status, 201);
assert.equal((await call("POST", "/v1/hook/" + CID, { auth: false, body: completion })).status, 200);
const rec = await (await call("GET", "/v1/hook/" + CID)).json();
assert.equal(rec.expected, true);
assert.equal(rec.deliveries.length, 1);
assert.equal(rec.deliveries[0].body.data.urls, undefined);
assert.equal(rec.archive.job, JOB);
assert.equal(rec.archive.session_id, CID);
assert.equal(rec.archive.size, VIDEO.byteLength);
assert.deepEqual(keys("pending/"), []);
assert.ok(providerCalls.every((u) => u.startsWith("https://openrouter.ai/api/v1/")));
const content = await call("GET", "/v1/content/" + CID);
assert.equal(content.status, 200);
assert.deepEqual(new Uint8Array(await content.arrayBuffer()), VIDEO);

// A failed archive: the delivery is kept, the owed archive recorded, the callback refused (503);
// the cron retries it with no read and no repeated callback.
const late = "pldn-" + "f".repeat(32);
session = late;
contentFailures = 1;
await call("PUT", "/v1/expect/" + late);
assert.equal((await call("POST", "/v1/hook/" + late, { auth: false, body: completion })).status, 503);
assert.deepEqual(keys(`hooks/${late}/`).length, 1);
assert.deepEqual(keys("pending/"), [`pending/${late}/${JOB}.json`]);
assert.equal(env.BUCKET.m.has(`archive/${late}.json`), false);
await scheduled();
assert.equal(env.BUCKET.m.has(`archive/${late}.json`), true);
assert.deepEqual(keys("pending/"), []);
// A sender's retry of a completion already archived is answered 200.
assert.equal((await call("POST", "/v1/hook/" + late, { auth: false, body: completion })).status, 200);

// An owed archive past OpenRouter's retention is given up, not retried forever.
const old = "pldn-" + "9".repeat(32);
await call("PUT", "/v1/expect/" + old);
contentFailures = 2;
session = old;
assert.equal((await call("POST", "/v1/hook/" + old, { auth: false, body: completion })).status, 503);
const oldKey = `pending/${old}/${JOB}.json`;
const owed = JSON.parse(env.BUCKET.m.get(oldKey));
owed.first_at = new Date(Date.now() - 27 * 3600 * 1000).toISOString();
env.BUCKET.m.set(oldKey, JSON.stringify(owed));
await scheduled();
assert.ok(JSON.parse(env.BUCKET.m.get(oldKey)).gave_up_at);
contentFailures = 0;
env.BUCKET.m.delete(oldKey); // keep later checks of pending/ about their own ids

// An unrelated hint posted first does not shadow the right one: each hint is owed on its
// own, and the cron tries them in turn until one confirms, then drops the rest.
const order = "pldn-" + "2".repeat(32);
const STRAY = "gen-unrelated-1";
owners.set(STRAY, "pldn-" + "3".repeat(32));
session = order;
await call("PUT", "/v1/expect/" + order);
const stray = JSON.stringify({ type: "video.generation.completed", data: { id: STRAY, status: "completed" } });
assert.equal((await call("POST", "/v1/hook/" + order, { auth: false, body: stray })).status, 503);
contentFailures = 1; // the right completion is stored, but its archive fails when it arrives
assert.equal((await call("POST", "/v1/hook/" + order, { auth: false, body: completion })).status, 503);
assert.deepEqual(keys(`pending/${order}/`).sort(), [`pending/${order}/${STRAY}.json`, `pending/${order}/${JOB}.json`].sort());
await scheduled();
const orderArchive = JSON.parse(env.BUCKET.m.get(`archive/${order}.json`));
assert.equal(orderArchive.job, JOB);
assert.equal(orderArchive.session_id, order);
assert.deepEqual(keys(`pending/${order}/`), []);
const orderRead = await (await call("GET", "/v1/hook/" + order)).json();
assert.deepEqual(orderRead.owed, []);
assert.equal(orderRead.deliveries.length, 2);

// A hint for another request is not archived; a later authenticated read retries the archive.
const other = "pldn-" + "b".repeat(32);
session = "pldn-" + "c".repeat(32);
await call("PUT", "/v1/expect/" + other);
assert.equal((await call("POST", "/v1/hook/" + other, { auth: false, body: completion })).status, 503);
assert.equal((await call("GET", "/v1/content/" + other)).status, 404);
session = other;
assert.equal((await call("GET", "/v1/content/" + other)).status, 200);

// A body over the cap is refused without being buffered: declared, or streamed without a length.
const big = "pldn-" + "d".repeat(32);
await call("PUT", "/v1/expect/" + big);
assert.equal((await call("POST", "/v1/hook/" + big, { auth: false, body: "x".repeat(65 * 1024) })).status, 413);
let pulled = 0;
const endless = new ReadableStream({ pull(c) { pulled += 16 * 1024; c.enqueue(new Uint8Array(16 * 1024)); } });
assert.equal((await call("POST", "/v1/hook/" + big, { auth: false, body: endless })).status, 413);
assert.ok(pulled <= 64 * 1024 + 3 * 16 * 1024, `read ${pulled} bytes of an endless body`);
assert.deepEqual(keys(`hooks/${big}/`), []);

// Concurrent deliveries: exactly 50 slots taken, none overwritten, the rest refused.
const many = "pldn-" + "e".repeat(32);
await call("PUT", "/v1/expect/" + many);
const answers = await Promise.all(Array.from({ length: 60 }, (_, i) =>
  call("POST", "/v1/hook/" + many, { auth: false, body: JSON.stringify({ n: i }) }).then((r) => r.status)));
assert.equal(answers.filter((s) => s === 200).length, 50);
assert.equal(answers.filter((s) => s === 429).length, 10);
const stored = (await (await call("GET", "/v1/hook/" + many)).json()).deliveries.map((d) => d.body.n);
assert.equal(new Set(stored).size, 50);

// Measurement: deliveries are recorded and refused until refuse_until.
const slow = "pldn-" + "1".repeat(32);
const until = new Date(Date.now() + 60_000).toISOString();
await call("PUT", "/v1/expect/" + slow, { body: JSON.stringify({ refuse_until: until }) });
assert.equal((await call("POST", "/v1/hook/" + slow, { auth: false, body: completion })).status, 503);
const slowRec = await (await call("GET", "/v1/hook/" + slow)).json();
assert.equal(slowRec.deliveries[0].answered, 503);
console.log("relay worker: all checks passed");
