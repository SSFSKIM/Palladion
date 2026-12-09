// node --test tools/l4agent/pause-worker/worker.test.mjs
import assert from "node:assert/strict";
import { test } from "node:test";
import worker from "./worker.mjs";

const TOKEN = "t".repeat(40);
const ENV = { PROVIDER_KEY: "provider-key-for-tests", RELAY_TOKEN: TOKEN, INSTANCE_NAME: "box-a" };

function provider(instances, { pauseOk = true, listOk = true } = {}) {
  const calls = [];
  globalThis.fetch = async (url, init) => {
    calls.push({ url, method: init.method, auth: init.headers.Authorization });
    if (url.endsWith("users/fetch")) {
      return new Response(JSON.stringify({ success: listOk, instances, account_detail: "secret-ish" }), { status: listOk ? 200 : 500 });
    }
    return new Response(JSON.stringify({ success: pauseOk ? "true" : "false", message: "provider says" }));
  };
  return calls;
}

const req = (path, { method = "POST", token = TOKEN, body } = {}) =>
  new Request(`https://relay.example${path}`, { method, body, headers: token === null ? {} : { Authorization: `Bearer ${token}` } });

const RUNNING = { machine_id: 42, name: "box-a", status: "Running", template: "vm", gpu_type: "L4", region: "india-noida-01" };

test("a right token pauses the one running instance it is configured for, and says only 204", async () => {
  const calls = provider([RUNNING, { ...RUNNING, machine_id: 7, name: "other" }]);
  const r = await worker.fetch(req("/pause"), ENV);
  assert.equal(r.status, 204);
  assert.equal(await r.text(), "");
  assert.equal(calls.length, 2);
  assert.equal(calls[1].method, "POST");
  assert.equal(calls[1].url, "https://backendn.jarvislabs.net/templates/vm/pause?machine_id=42");
  assert.ok(calls.every((c) => c.auth === "Bearer provider-key-for-tests"));
});

test("nothing in the request chooses the instance", async () => {
  const calls = provider([RUNNING, { ...RUNNING, machine_id: 7, name: "other" }]);
  const r = await worker.fetch(req("/pause?machine_id=7&name=other", { body: '{"machine_id": 7}' }), ENV);
  assert.equal(r.status, 204);
  assert.match(calls[1].url, /machine_id=42$/);
});

test("wrong token, missing token, wrong method and wrong path get the same bare refusal and reach no provider", async () => {
  const calls = provider([RUNNING]);
  for (const r of [req("/pause", { token: "x".repeat(40) }), req("/pause", { token: null }), req("/pause", { token: TOKEN + "x" }),
                   req("/pause", { method: "GET", token: TOKEN }), req("/", {}), req("/pause/", {}), req("/resume", {})]) {
    const res = await worker.fetch(r, ENV);
    assert.equal(res.status, 404);
    assert.equal(await res.text(), "");
  }
  assert.equal(calls.length, 0);
});

test("a relay deployed without a real token or name refuses everything", async () => {
  const calls = provider([RUNNING]);
  assert.equal((await worker.fetch(req("/pause", { token: "" }), { ...ENV, RELAY_TOKEN: "" })).status, 404);
  assert.equal((await worker.fetch(req("/pause"), { ...ENV, INSTANCE_NAME: "" })).status, 404);
  assert.equal(calls.length, 0);
});

test("not exactly one running instance is 409; a failed lookup (nothing sent) is 503; a failed pause call 502; none carries the provider's words", async () => {
  provider([{ ...RUNNING, status: "Paused" }]);
  assert.equal((await worker.fetch(req("/pause"), ENV)).status, 409);
  provider([RUNNING, RUNNING]);
  assert.equal((await worker.fetch(req("/pause"), ENV)).status, 409);
  provider([RUNNING], { pauseOk: false });
  const r = await worker.fetch(req("/pause"), ENV);
  assert.equal(r.status, 502);
  assert.equal(await r.text(), "");
  let calls = provider([RUNNING], { listOk: false });
  assert.equal((await worker.fetch(req("/pause"), ENV)).status, 503);
  assert.equal(calls.length, 1); // the lookup only: no pause was sent
  globalThis.fetch = async () => { throw new TypeError("network down"); };
  assert.equal((await worker.fetch(req("/pause"), ENV)).status, 503);
  calls = provider([RUNNING]);
  const list = globalThis.fetch;
  globalThis.fetch = async (url, init) => {
    if (!url.endsWith("users/fetch")) throw new TypeError("connection reset mid-call");
    return list(url, init);
  };
  assert.equal((await worker.fetch(req("/pause"), ENV)).status, 502); // it may have reached the provider
});

test("check proves the lookup and pauses nothing", async () => {
  let calls = provider([RUNNING]);
  assert.equal((await worker.fetch(req("/check"), ENV)).status, 204);
  assert.equal(calls.length, 1);
  calls = provider([{ ...RUNNING, name: "other" }]);
  assert.equal((await worker.fetch(req("/check"), ENV)).status, 404);
});

test("every answer the relay makes carries its mark, so a platform error is never read as its refusal", async () => {
  const answers = [];
  provider([RUNNING]);
  answers.push(await worker.fetch(req("/pause"), ENV)); // 204
  answers.push(await worker.fetch(req("/check"), ENV)); // 204
  answers.push(await worker.fetch(req("/pause", { token: null }), ENV)); // 404
  provider([{ ...RUNNING, status: "Paused" }]);
  answers.push(await worker.fetch(req("/pause"), ENV)); // 409
  provider([RUNNING], { listOk: false });
  answers.push(await worker.fetch(req("/pause"), ENV)); // 503
  provider([RUNNING], { pauseOk: false });
  answers.push(await worker.fetch(req("/pause"), ENV)); // 502
  assert.deepEqual(answers.map((r) => r.status), [204, 204, 404, 409, 503, 502]);
  for (const r of answers) assert.equal(r.headers.get("X-Palladion-Relay"), "1");
});
