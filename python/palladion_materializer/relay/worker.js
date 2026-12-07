// palladion-relay: records provider callbacks durably, keyed by client request id (C6-D12).
//
// Not trusted: a delivery is a hint the materializer confirms with the provider.
// R2 bucket binding BUCKET (palladion-relay), secrets RELAY_TOKEN (the read token)
// and OPENROUTER_RELAY_KEY (a dedicated low-limit key; the main key never enters
// Cloudflare). Layout:
//   expect/<cid>.json        {at[, refuse_until]}: a callback is expected
//   hooks/<cid>/<NN>.json    {received_at, headers, body[, answered]}: delivery slot NN (00..49)
//   pending/<cid>/<job>.json {job, first_at, tries, last_at[, gave_up_at]}: a completion hint whose
//                            archive is still owed (one per job id named by a stored delivery)
//   content/<cid>            the archived result
//   archive/<cid>.json       {job, session_id, size, sha256, cost, archived_at}
//
// Routes:
//   PUT  /v1/expect/<cid>   bearer  201 once the write resolved. Body (optional, for
//                                   measuring a sender's retries): {"refuse_until": ISO}
//                                   makes the hook record and refuse (503) deliveries until then.
//   POST /v1/hook/<cid>     none    404 unless expected; else stores the delivery (signed
//                                   `urls` removed) once the write resolved; a completion
//                                   is answered 200 only once its result is archived, else 503
//                                   (the delivery stays recorded and the sender retries)
//   GET  /v1/hook/<cid>     bearer  {expected, deliveries, archive, owed}; a delivery and an owed
//                                   record name their object `key`
//   GET  /v1/content/<cid>  bearer  the archived result, or 404
//   GET  /v1/health         none    200
//
// Archive: for a completion callback on an expected id the Worker stores the delivery,
// records the archive it owes for that (client id, job id) before answering, confirms the
// job with OpenRouter (/generation?id= echoes the client id as session_id), fetches the
// result into R2 and records the confirmation. Every hint is owed on its own: an unverified
// one posted first must not shadow the job that does confirm. Provider URLs are built from
// the validated job id; a URL the callback carries is never followed. Owed archives are
// retried by the sender's own retries, on an authenticated read, and by a cron trigger that
// tries each owed job of a client id until one confirms (the rest are then dropped) or
// OpenRouter's retention has passed, so none depends on the materializer coming back.
//
// Caps hold at the resource boundary: a body over MAX_BODY is refused without being
// buffered, and a delivery takes a slot by a create-only conditional put, so concurrent
// deliveries cannot exceed MAX_DELIVERIES or overwrite one another. A hint is owed only
// after its delivery took a slot, so owed records per client id are bounded the same way.

const CID = /^pldn-[0-9a-f]{32}$/;
const JOB = /^gen-[A-Za-z0-9_-]{1,120}$/;
const MAX_BODY = 64 * 1024;
const MAX_DELIVERIES = 50;
const API = "https://openrouter.ai/api/v1";
const DROP_HEADERS = new Set(["authorization", "cookie"]);
const RETENTION_MS = 26 * 3600 * 1000; // OpenRouter keeps a result 24 h (S4); after that it cannot be archived

const json = (value, status = 200) =>
  new Response(JSON.stringify(value), { status, headers: { "content-type": "application/json" } });
const text = (body, status) => new Response(body, { status });
const slotKey = (cid, n) => `hooks/${cid}/${String(n).padStart(2, "0")}.json`;
const owedKey = (cid, job) => `pending/${cid}/${job}.json`;
const createOnly = () => new Headers({ "If-None-Match": "*" });

function authorized(request, env) {
  const got = request.headers.get("authorization") || "";
  const want = "Bearer " + (env.RELAY_TOKEN || "");
  if (!env.RELAY_TOKEN || got.length !== want.length) return false;
  let diff = 0;
  for (let i = 0; i < want.length; i++) diff |= got.charCodeAt(i) ^ want.charCodeAt(i);
  return diff === 0;
}

function stripUrls(body) {
  if (body && typeof body === "object") {
    delete body.urls;
    if (body.data && typeof body.data === "object") delete body.data.urls;
  }
  return body;
}

// The request body, or null when it exceeds `limit` (read no further than the limit).
async function boundedBody(request, limit) {
  const declared = Number(request.headers.get("content-length"));
  if (Number.isFinite(declared) && declared > limit) return null;
  if (!request.body) return new Uint8Array(0);
  const reader = request.body.getReader();
  const chunks = [];
  let total = 0;
  for (;;) {
    const { done, value } = await reader.read();
    if (done) break;
    total += value.byteLength;
    if (total > limit) {
      await reader.cancel();
      return null;
    }
    chunks.push(value);
  }
  const out = new Uint8Array(total);
  let at = 0;
  for (const c of chunks) {
    out.set(c, at);
    at += c.byteLength;
  }
  return out;
}

// Every object under `prefix`, parsed, with its key.
async function records(env, prefix) {
  const out = [];
  let cursor;
  do {
    const page = await env.BUCKET.list({ prefix, cursor });
    for (const o of page.objects) {
      const obj = await env.BUCKET.get(o.key);
      if (obj) out.push({ ...(await obj.json()), key: o.key });
    }
    cursor = page.truncated ? page.cursor : undefined;
  } while (cursor);
  return out;
}

const deliveries = (env, cid) => records(env, `hooks/${cid}/`);
const owedFor = (env, cid) => records(env, `pending/${cid}/`);

// Store a delivery in the first free slot; false when every slot is taken.
async function admit(env, cid, record) {
  const page = await env.BUCKET.list({ prefix: `hooks/${cid}/`, limit: MAX_DELIVERIES });
  for (let n = page.objects.length; n < MAX_DELIVERIES; n++) {
    if (await env.BUCKET.put(slotKey(cid, n), JSON.stringify(record), { onlyIf: createOnly() })) return true;
  }
  return false;
}

function completedJob(delivery) {
  const body = delivery && delivery.body;
  const data = body && typeof body === "object" ? body.data : null;
  if (!data || typeof data !== "object") return null;
  const done = data.status === "completed" || body.type === "video.generation.completed";
  return done && typeof data.id === "string" && JOB.test(data.id) ? data.id : null;
}

async function provider(env, path) {
  return fetch(API + path, { headers: { authorization: "Bearer " + env.OPENROUTER_RELAY_KEY } });
}

async function hex(buffer) {
  const d = await crypto.subtle.digest("SHA-256", buffer);
  return [...new Uint8Array(d)].map((b) => b.toString(16).padStart(2, "0")).join("");
}

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

// Archive the result of `job` for `cid`, once. Returns the archive record or null.
async function archive(env, cid, job) {
  const have = await env.BUCKET.get(`archive/${cid}.json`);
  if (have) return have.json();
  if (!env.OPENROUTER_RELAY_KEY || !JOB.test(job)) return null;
  // /generation answers 404 for a few seconds after a job completes (measured): ask again briefly.
  let g;
  for (let i = 0; i < 3; i++) {
    g = await provider(env, `/generation?id=${job}`);
    if (g.status !== 404 || i === 2) break;
    await sleep(env.GENERATION_RETRY_MS ?? 3000);
  }
  if (!g.ok) return null;
  const gen = ((await g.json()) || {}).data || {};
  if (gen.session_id !== cid) return null; // a hint that does not belong to this request
  const v = await provider(env, `/videos/${job}`);
  if (!v.ok) return null;
  const poll = await v.json();
  if (poll.status !== "completed") return null;
  const c = await provider(env, `/videos/${job}/content?index=0`);
  if (!c.ok) return null;
  const bytes = await c.arrayBuffer();
  await env.BUCKET.put(`content/${cid}`, bytes, { httpMetadata: { contentType: "video/mp4" } });
  const record = {
    job, session_id: cid, size: bytes.byteLength, sha256: await hex(bytes),
    cost: poll.usage && poll.usage.cost != null ? String(poll.usage.cost) : gen.total_cost != null ? String(gen.total_cost) : null,
    archived_at: new Date().toISOString(),
  };
  await env.BUCKET.put(`archive/${cid}.json`, JSON.stringify(record));
  await settle(env, cid);
  return record;
}

// The client id is archived: no other hint for it is owed any longer.
async function settle(env, cid) {
  for (const o of await owedFor(env, cid)) await env.BUCKET.delete(o.key);
}

// Record that an archive is owed for (`cid`, `job`) (before any answer that acknowledges it).
async function owe(env, cid, job) {
  if (await env.BUCKET.head(`archive/${cid}.json`)) return;
  const now = new Date().toISOString();
  await env.BUCKET.put(owedKey(cid, job), JSON.stringify({ job, first_at: now, tries: 0, last_at: null }),
    { onlyIf: createOnly() }); // a sender's repeat of the same hint changes nothing
}

async function tryArchive(env, cid, job) {
  return archive(env, cid, job).catch(() => null);
}

async function archiveFromDeliveries(env, cid, list) {
  for (const d of list) {
    const job = completedJob(d);
    if (job) {
      const rec = await tryArchive(env, cid, job);
      if (rec) return rec;
    }
  }
  const have = await env.BUCKET.get(`archive/${cid}.json`);
  return have ? have.json() : null;
}

async function hook(request, env, cid) {
  const expectedObj = await env.BUCKET.get(`expect/${cid}.json`);
  if (!expectedObj) return text("not expected", 404); // stores nothing
  const expected = await expectedObj.json();
  const raw = await boundedBody(request, MAX_BODY);
  if (raw === null) return text("body too large", 413);
  const bodyText = new TextDecoder().decode(raw);
  let body;
  try {
    body = stripUrls(JSON.parse(bodyText));
  } catch {
    body = bodyText;
  }
  const headers = {};
  for (const [k, v] of request.headers) if (!DROP_HEADERS.has(k.toLowerCase())) headers[k] = v;
  const now = new Date();
  const record = { received_at: now.toISOString(), headers, body };
  const refusing = expected.refuse_until && now < new Date(expected.refuse_until);
  if (refusing) record.answered = 503;
  const job = refusing ? null : completedJob(record);
  if (!(await admit(env, cid, record))) return text("too many deliveries", 429);
  if (job) await owe(env, cid, job); // durable before the delivery is acknowledged
  if (refusing) return text("refused for measurement", 503);
  if (job && !(await tryArchive(env, cid, job))) return text("recorded; archive pending", 503);
  return text("ok", 200);
}

// Cron: for each client id with owed archives, try its owed jobs in turn until one confirms
// and archives (which drops the rest); a job that does not is retried on later runs until
// OpenRouter's retention has passed.
async function retryOwed(env) {
  const cids = new Set();
  let cursor;
  do {
    const page = await env.BUCKET.list({ prefix: "pending/", cursor });
    for (const o of page.objects) {
      const cid = o.key.split("/")[1];
      if (CID.test(cid)) cids.add(cid);
    }
    cursor = page.truncated ? page.cursor : undefined;
  } while (cursor);
  for (const cid of cids) {
    if (await env.BUCKET.head(`archive/${cid}.json`)) {
      await settle(env, cid);
      continue;
    }
    for (const p of await owedFor(env, cid)) {
      if (p.gave_up_at) continue;
      if (await tryArchive(env, cid, p.job)) break;
      const { key, ...owed } = p;
      const now = new Date();
      owed.tries += 1;
      owed.last_at = now.toISOString();
      if (now - new Date(owed.first_at) > RETENTION_MS) owed.gave_up_at = owed.last_at;
      await env.BUCKET.put(key, JSON.stringify(owed));
    }
  }
}

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    if (url.pathname === "/v1/health") return request.method === "GET" ? text("ok", 200) : text("method", 405);
    const m = url.pathname.match(/^\/v1\/(expect|hook|content)\/([^/]+)$/);
    if (!m || !CID.test(m[2])) return text("not found", 404);
    const [, route, cid] = m;
    if (route === "hook" && request.method === "POST") return hook(request, env, cid);
    if (!authorized(request, env)) return text("unauthorized", 401);
    if (route === "expect" && request.method === "PUT") {
      const record = { at: new Date().toISOString() };
      const raw = await boundedBody(request, 4096);
      if (raw === null) return text("body too large", 413);
      if (raw.byteLength) {
        let opts;
        try {
          opts = JSON.parse(new TextDecoder().decode(raw));
        } catch {
          return text("bad body", 400);
        }
        if (opts.refuse_until) record.refuse_until = String(opts.refuse_until);
      }
      await env.BUCKET.put(`expect/${cid}.json`, JSON.stringify(record), { onlyIf: createOnly() });
      return text("expected", 201);
    }
    if (route === "hook" && request.method === "GET") {
      const expected = (await env.BUCKET.head(`expect/${cid}.json`)) !== null;
      const list = expected ? await deliveries(env, cid) : [];
      const arch = expected ? await archiveFromDeliveries(env, cid, list) : null;
      return json({ expected, deliveries: list, archive: arch, owed: await owedFor(env, cid) });
    }
    if (route === "content" && request.method === "GET") {
      let obj = await env.BUCKET.get(`content/${cid}`);
      if (!obj && (await env.BUCKET.head(`expect/${cid}.json`))) {
        await archiveFromDeliveries(env, cid, await deliveries(env, cid));
        obj = await env.BUCKET.get(`content/${cid}`);
      }
      if (!obj) return text("not archived", 404);
      return new Response(obj.body, { status: 200, headers: { "content-type": "video/mp4", "content-length": String(obj.size) } });
    }
    return text("method", 405);
  },

  async scheduled(event, env, ctx) {
    ctx.waitUntil(retryOwed(env));
  },
};
