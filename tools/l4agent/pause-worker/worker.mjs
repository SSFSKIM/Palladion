// The L4's pause relay: a Cloudflare Worker that holds the provider key, so the L4 holds only a
// token that can pause one instance and nothing else.
//
// Contract:
//   POST /pause   with "Authorization: Bearer <token>"  -> pauses the one Running instance named
//                 env.INSTANCE_NAME; 204 when the provider accepted, 409 when no single such
//                 instance is Running, 503 when the lookup failed (no pause was sent), 502 when the
//                 pause call failed or broke off (it may have been taken).
//   POST /check   same token -> 204 when exactly one instance has that name, 404 otherwise
//                 (proves the lookup without pausing).
//   Anything else (method, path, a missing or wrong token) -> a bare 404.
// Every response the relay builds carries "X-Palladion-Relay: 1"; a status without it is the platform's.
// The request is read for its method, path and Authorization header only: no instance, parameter
// or body is taken from it. Responses carry a status and no body, never the provider's answer.
//
// Configuration (machine-local, never committed): secrets PROVIDER_KEY and RELAY_TOKEN; variable
// INSTANCE_NAME. The provider's endpoints are those of its own SDK (jarvislabs 0.2.19:
// transport.py, instances.py, constants.py).

const LIST_BASE = "https://backendn.jarvislabs.net/"; // the SDK's default region serves the list
const REGION_BASES = {
  "india-chennai-01": "https://backendc.jarvislabs.net/",
  "india-noida-01": "https://backendn.jarvislabs.net/",
  "europe-01": "https://backendeu.jarvislabs.net/",
};

// Every answer the relay makes carries this mark: the L4 reads a 409 or 503 as definite only when it is
// the relay's own, never one the platform returned in its place.
const MARK = { "X-Palladion-Relay": "1" };
const bare = (status) => new Response(null, { status, headers: MARK });

async function digest(s) {
  return new Uint8Array(await crypto.subtle.digest("SHA-256", new TextEncoder().encode(s)));
}

// Constant time over fixed-length digests, so neither content nor length leaks through timing.
async function tokenMatches(header, token) {
  if (typeof token !== "string" || token.length < 32) return false; // a relay without a real token refuses all
  const given = header && header.startsWith("Bearer ") ? header.slice(7) : "";
  const [a, b] = await Promise.all([digest(given), digest(token)]);
  let diff = 0;
  for (let i = 0; i < a.length; i++) diff |= a[i] ^ b[i];
  return diff === 0;
}

function succeeded(body) {
  const v = body && (body.success ?? body.sucess);
  return typeof v === "string" ? v.toLowerCase() === "true" : Boolean(v);
}

async function provider(env, method, url) {
  let r;
  try {
    r = await fetch(url, { method, headers: { Authorization: `Bearer ${env.PROVIDER_KEY}` } });
  } catch {
    return null; // the network: the caller decides whether the call may have landed
  }
  if (!r.ok) return null;
  try {
    return await r.json();
  } catch {
    return null;
  }
}

async function named(env) {
  const body = await provider(env, "GET", LIST_BASE + "users/fetch");
  if (!body || !succeeded(body) || !Array.isArray(body.instances)) return null;
  return body.instances.filter((i) => (i.name ?? i.instance_name) === env.INSTANCE_NAME);
}

function pauseEndpoint(inst) {
  const base = REGION_BASES[inst.region] ?? LIST_BASE;
  const kind = (inst.template ?? inst.framework) === "vm" ? (inst.gpu_type === "CPU" ? "templates/vm/cpu" : "templates/vm") : "misc";
  return `${base}${kind}/pause?machine_id=${encodeURIComponent(String(inst.machine_id))}`;
}

export default {
  async fetch(request, env) {
    const path = new URL(request.url).pathname;
    if (request.method !== "POST" || (path !== "/pause" && path !== "/check")) return bare(404);
    if (!env.INSTANCE_NAME || !(await tokenMatches(request.headers.get("Authorization"), env.RELAY_TOKEN))) {
      return bare(404);
    }
    const hits = await named(env);
    if (hits === null) return bare(503); // the lookup failed: nothing was sent
    if (path === "/check") return bare(hits.length === 1 ? 204 : 404);
    if (hits.length !== 1 || hits[0].status !== "Running") return bare(409);
    const res = await provider(env, "POST", pauseEndpoint(hits[0]));
    return bare(res && succeeded(res) ? 204 : 502);
  },
};
