// Unit test of worker.js under plain Node (no wrangler): an in-memory R2 bucket and a
// stubbed OpenRouter. Run: node relay/test_worker.mjs (tests/test_relay_worker.py runs it).
import assert from "node:assert/strict";
import worker from "./worker.js";

class Bucket {
  constructor() { this.m = new Map(); }
  _obj(key) {
    const v = this.m.get(key);
    if (v === undefined) return null;
    const bytes = typeof v === "string" ? new TextEncoder().encode(v) : new Uint8Array(v);
    return { key, size: bytes.byteLength, body: bytes, text: async () => new TextDecoder().decode(bytes),
             json: async () => JSON.parse(new TextDecoder().decode(bytes)), arrayBuffer: async () => bytes.buffer };
  }
  async get(key) { return this._obj(key); }
  async head(key) { return this.m.has(key) ? { key } : null; }
  async put(key, value) { this.m.set(key, typeof value === "string" ? value : value.slice(0)); }
  async list({ prefix, limit = 1000 }) {
    const keys = [...this.m.keys()].filter((k) => k.startsWith(prefix)).sort().slice(0, limit);
    return { objects: keys.map((key) => ({ key })), truncated: false };
  }
}

const CID = "pldn-" + "a".repeat(32);
const JOB = "gen-vid-1-abc";
const VIDEO = new Uint8Array([0, 1, 2, 3, 4, 5]);
let session = CID, providerCalls = [];
globalThis.fetch = async (url, init) => {
  providerCalls.push(url);
  assert.equal(init.headers.authorization, "Bearer relay-key");
  if (url.includes("/generation?id=")) return Response.json({ data: { session_id: session, total_cost: 0.06 } });
  if (url.endsWith("/content?index=0")) return new Response(VIDEO);
  if (url.includes(`/videos/${JOB}`)) return Response.json({ status: "completed", usage: { cost: 0.06 } });
  return new Response("no", { status: 404 });
};

const env = { BUCKET: new Bucket(), RELAY_TOKEN: "t0ken", OPENROUTER_RELAY_KEY: "relay-key", GENERATION_RETRY_MS: 1 };
const pending = [];
const ctx = { waitUntil: (p) => pending.push(p) };
const call = (method, path, { auth = true, body } = {}) =>
  worker.fetch(new Request("https://relay.test" + path, {
    method, body, headers: auth ? { authorization: "Bearer t0ken" } : {} }), env, ctx);
const done = () => Promise.all(pending.splice(0));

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

// Expected: stored without signed urls, archived from the provider (never from the callback's URLs).
assert.equal((await call("PUT", "/v1/expect/" + CID)).status, 201);
assert.equal((await call("POST", "/v1/hook/" + CID, { auth: false, body: completion })).status, 200);
await done();
const rec = await (await call("GET", "/v1/hook/" + CID)).json();
assert.equal(rec.expected, true);
assert.equal(rec.deliveries.length, 1);
assert.equal(rec.deliveries[0].body.data.urls, undefined);
assert.equal(rec.archive.job, JOB);
assert.equal(rec.archive.session_id, CID);
assert.equal(rec.archive.size, VIDEO.byteLength);
assert.ok(providerCalls.every((u) => u.startsWith("https://openrouter.ai/api/v1/")));
const content = await call("GET", "/v1/content/" + CID);
assert.equal(content.status, 200);
assert.deepEqual(new Uint8Array(await content.arrayBuffer()), VIDEO);

// A hint for another request is not archived; a later authenticated read retries the archive.
const other = "pldn-" + "b".repeat(32);
session = "pldn-" + "c".repeat(32);
await call("PUT", "/v1/expect/" + other);
assert.equal((await call("POST", "/v1/hook/" + other, { auth: false, body: completion })).status, 200);
await done();
assert.equal((await call("GET", "/v1/content/" + other)).status, 404);
session = other;
assert.equal((await call("GET", "/v1/content/" + other)).status, 200);

// Bodies and deliveries are capped.
const big = "pldn-" + "d".repeat(32);
await call("PUT", "/v1/expect/" + big);
assert.equal((await call("POST", "/v1/hook/" + big, { auth: false, body: "x".repeat(65 * 1024) })).status, 413);
for (let i = 0; i < 50; i++) await call("POST", "/v1/hook/" + big, { auth: false, body: "{}" });
assert.equal((await call("POST", "/v1/hook/" + big, { auth: false, body: "{}" })).status, 429);

// Measurement: deliveries are recorded and refused until refuse_until.
const slow = "pldn-" + "e".repeat(32);
const until = new Date(Date.now() + 60_000).toISOString();
await call("PUT", "/v1/expect/" + slow, { body: JSON.stringify({ refuse_until: until }) });
assert.equal((await call("POST", "/v1/hook/" + slow, { auth: false, body: completion })).status, 503);
const slowRec = await (await call("GET", "/v1/hook/" + slow)).json();
assert.equal(slowRec.deliveries[0].answered, 503);
assert.equal(slowRec.archive, null);
console.log("relay worker: all checks passed");
