// palladion-relay: records provider callbacks durably, keyed by client request id (C6-D12).
//
// Not trusted: a delivery is a hint the materializer confirms with the provider.
// R2 bucket binding BUCKET (palladion-relay), secrets RELAY_TOKEN (the read token)
// and OPENROUTER_RELAY_KEY (a dedicated low-limit key; the main key never enters
// Cloudflare). Layout:
//   expect/<cid>.json           {at[, refuse_until]}: a callback is expected
//   hooks/<cid>/<at>-<rand>.json  {received_at, headers, body[, answered]}: one per delivery
//   content/<cid>               the archived result
//   archive/<cid>.json          {job, session_id, size, sha256, cost, archived_at}
//
// Routes:
//   PUT  /v1/expect/<cid>   bearer  201 once the write resolved. Body (optional, for
//                                   measuring a sender's retries): {"refuse_until": ISO}
//                                   makes the hook record and refuse (503) deliveries until then.
//   POST /v1/hook/<cid>     none    404 unless expected; else stores the delivery (signed
//                                   `urls` removed) and answers 200 once the write resolved
//   GET  /v1/hook/<cid>     bearer  {expected, deliveries, archive}; a delivery names its object `key`
//   GET  /v1/content/<cid>  bearer  the archived result, or 404
//   GET  /v1/health         none    200
//
// Archive: for a completion callback on an expected id the Worker confirms the job
// with OpenRouter (/generation?id= echoes the client id as session_id), fetches the
// result into R2 and records the confirmation. Provider URLs are built from the
// validated job id; a URL the callback carries is never followed. A failed archive is
// retried on a repeated callback and on an authenticated read.

const CID = /^pldn-[0-9a-f]{32}$/;
const JOB = /^gen-[A-Za-z0-9_-]{1,120}$/;
const MAX_BODY = 64 * 1024;
const MAX_DELIVERIES = 50;
const API = "https://openrouter.ai/api/v1";
const DROP_HEADERS = new Set(["authorization", "cookie"]);

const json = (value, status = 200) =>
  new Response(JSON.stringify(value), { status, headers: { "content-type": "application/json" } });
const text = (body, status) => new Response(body, { status });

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

async function deliveries(env, cid) {
  const out = [];
  let cursor;
  do {
    const page = await env.BUCKET.list({ prefix: `hooks/${cid}/`, cursor });
    for (const o of page.objects) {
      const obj = await env.BUCKET.get(o.key);
      if (obj) out.push({ ...(await obj.json()), key: o.key });
    }
    cursor = page.truncated ? page.cursor : undefined;
  } while (cursor);
  return out;
}

function completedJob(delivery) {
  const body = delivery && delivery.body;
  const data = body && typeof body === "object" ? body.data : null;
  if (!data || typeof data !== "object" || delivery.answered) return null;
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

// Archive the result of `job` for `cid`, once. Returns the archive record or null.
async function archive(env, cid, job) {
  const have = await env.BUCKET.get(`archive/${cid}.json`);
  if (have) return have.json();
  if (!env.OPENROUTER_RELAY_KEY || !JOB.test(job)) return null;
  // /generation answers 404 for a few seconds after a job completes (measured): ask again briefly.
  let g;
  for (let i = 0; i < 4; i++) {
    g = await provider(env, `/generation?id=${job}`);
    if (g.status !== 404 || i === 3) break;
    await new Promise((resolve) => setTimeout(resolve, env.GENERATION_RETRY_MS ?? 5000));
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
  return record;
}

async function archiveFromDeliveries(env, cid, list) {
  for (const d of list) {
    const job = completedJob(d);
    if (job) {
      const rec = await archive(env, cid, job);
      if (rec) return rec;
    }
  }
  const have = await env.BUCKET.get(`archive/${cid}.json`);
  return have ? have.json() : null;
}

async function hook(request, env, ctx, cid) {
  const expectedObj = await env.BUCKET.get(`expect/${cid}.json`);
  if (!expectedObj) return text("not expected", 404); // stores nothing
  const expected = await expectedObj.json();
  const raw = await request.arrayBuffer();
  if (raw.byteLength > MAX_BODY) return text("body too large", 413);
  const page = await env.BUCKET.list({ prefix: `hooks/${cid}/`, limit: MAX_DELIVERIES });
  if (page.objects.length >= MAX_DELIVERIES) return text("too many deliveries", 429);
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
  const rand = [...crypto.getRandomValues(new Uint8Array(4))].map((b) => b.toString(16).padStart(2, "0")).join("");
  await env.BUCKET.put(`hooks/${cid}/${record.received_at}-${rand}.json`, JSON.stringify(record));
  if (refusing) return text("refused for measurement", 503);
  const job = completedJob(record);
  if (job) ctx.waitUntil(archive(env, cid, job).catch(() => null));
  return text("ok", 200);
}

export default {
  async fetch(request, env, ctx) {
    const url = new URL(request.url);
    if (url.pathname === "/v1/health") return request.method === "GET" ? text("ok", 200) : text("method", 405);
    const m = url.pathname.match(/^\/v1\/(expect|hook|content)\/([^/]+)$/);
    if (!m || !CID.test(m[2])) return text("not found", 404);
    const [, route, cid] = m;
    if (route === "hook" && request.method === "POST") return hook(request, env, ctx, cid);
    if (!authorized(request, env)) return text("unauthorized", 401);
    if (route === "expect" && request.method === "PUT") {
      const record = { at: new Date().toISOString() };
      const raw = await request.text();
      if (raw) {
        let opts;
        try {
          opts = JSON.parse(raw);
        } catch {
          return text("bad body", 400);
        }
        if (opts.refuse_until) record.refuse_until = String(opts.refuse_until);
      }
      const prior = await env.BUCKET.get(`expect/${cid}.json`);
      if (!prior) await env.BUCKET.put(`expect/${cid}.json`, JSON.stringify(record));
      return text("expected", 201);
    }
    if (route === "hook" && request.method === "GET") {
      const expected = (await env.BUCKET.head(`expect/${cid}.json`)) !== null;
      const list = expected ? await deliveries(env, cid) : [];
      const arch = expected ? await archiveFromDeliveries(env, cid, list).catch(() => null) : null;
      return json({ expected, deliveries: list, archive: arch });
    }
    if (route === "content" && request.method === "GET") {
      let obj = await env.BUCKET.get(`content/${cid}`);
      if (!obj && (await env.BUCKET.head(`expect/${cid}.json`))) {
        await archiveFromDeliveries(env, cid, await deliveries(env, cid)).catch(() => null);
        obj = await env.BUCKET.get(`content/${cid}`);
      }
      if (!obj) return text("not archived", 404);
      return new Response(obj.body, { status: 200, headers: { "content-type": "video/mp4", "content-length": String(obj.size) } });
    }
    return text("method", 405);
  },
};
