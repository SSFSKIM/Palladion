# 3D generators compared

Which way gets a person, an animal or a natural thing from words into a film that looks finished: our open models, a paid service, a library or a script? Stage 0 of [`C6-3d-assets`](../specs/2026-12-26-3d-assets.md), from 2026-12-27, on `scratch/meshes-compared`.

*In work. The answer comes on top when the comparison is done; what the services' calls look like stands already, because the materializer's requests are being shaped by it.*

## What the services' calls take, give and promise

Read from the services' own documents on 2026-12-27. Nothing here is tried yet unless it says so.

### What holds for every call of a service

| | Hi3D | Meshy (API v2) | Tripo (API v3) | open: Pixal3D, TRELLIS.2 on our card |
|---|---|---|---|---|
| address, key | `https://api.hitem3d.ai/open-api/v1`; an access key and a secret key buy a short token ([quickstart][h-quick]) | `https://api.meshy.ai/openapi/v2`; one bearer key. v1 ends on 2027-03-15 ([index][m-index]) | `https://openapi.tripo3d.ai/v3`; one bearer key ([intro][t-intro]) | a local program |
| newest models | `hi3dv3.0` (`2048flash`, `2048quality`, `2048master`) ([models][h-models]) | form `meshy-7.5` (= `latest`), few faces `meshy-t3-preview`; colour `meshy-7`, `meshy-n1` ([models][m-models]) | form `v3.5-20261108` (H3.5); clean few faces `P2-20260801`; colour `v3.5-20260815`, new `S-v1.0-20261209`; bones `v3.0-20260909` (people), `v2.5-20260210` (animals) ([image][t-image], [rig][t-rig]) | Pixal3D (last change 2026-09-01, several views since then), TRELLIS.2-4B (2025-12) |
| a seed | **none** ([every parameter][h-create]) | **none** (no page of v2 has one) | `model_seed`: "the same seed with the same input will produce an identical 3D mesh"; `texture_seed` likewise ([image][t-image]). Not for bones or parts | yes; the same card and version |
| an id of ours | none | a header `X-Meshy-Metadata`, but only for Studio and Enterprise; **ignored on Pro** ([metadata][m-meta]) | `external_task_id` (64 letters, digits, `_ . : -`) and up to 16 `metadata` pairs, on every call that makes a task ([changelog][t-change]) | file name |
| does the same request twice pay twice? | yes; nothing guards it | yes; nothing guards it | yes; the id is only a label, no document says that it is unique | |
| **finding a job after a lost reply** | not by the API: it knows only `task_id`, no list. The webhook carries the `task_id`, the console exports records by key and date ([process][h-process], [FAQ][h-faq]) | `GET /tasks?type=…&page_size=100`, newest first, each with `created_at` and **`input` as it was sent**. A picture sent as a public address comes back as that address: put our key into the path and the job is found for certain ([tasks][m-tasks]) | `GET /account/usage/history` gives `external_task_id` with `task_id`, but only of jobs that succeeded, and is meant for windows that ended 30 minutes ago ([history][t-history]) | |
| told when done | one webhook an account, up to three tries, after 10 and 30 s | webhooks (v2 form), may come twice or out of order | webhooks, signed (HMAC-SHA256), repeated ([webhooks][t-hook]) | |
| **how long results stay** | links 1 hour, renewed by asking for the `task_id` again; how long the file itself stays is **not said** ([process][h-process]) | **3 days**, then file and task are gone; the link isn't renewed ([retention][m-keep]) | **at least 7 days** (`files_expire_at`), then the file is gone and the task's record stays ([life][t-life]); signed links shorter, renewed by asking | |
| charged | when submitted; given back when it fails. Refused requests cost nothing ([FAQ][h-faq]) | when created; given back when it fails (`consumed_credits` 0); a job waiting can be deleted for its credits, a running one not ([tasks][m-tasks]) | frozen when created, taken on success, released on failure or cancelling ([billing][t-bill]) | seconds of our card |
| a credit | $0.020 ([prices][h-price]) | in a plan (Pro and up); no price for one credit in the documents ([prices][m-price]) | $0.01 ([billing][t-bill]) | |
| at once | 50 jobs; gives up after 60 minutes ([FAQ][h-faq]) | Pro 10 jobs, 20 requests a second ([limits][m-rate]) | 10 jobs of form, 10 of bones, 10 of mesh work, 5 of colour, 1 of pictures ([limits][t-rate]) | 1, some 16 GB |

### Calls

| call | service | goes in | comes out | knobs that matter to us | price | document |
|---|---|---|---|---|---:|---|
| **picture → mesh** | Hi3D `POST /submit-task`, `request_type` 3 (1: form only) | one PNG, JPEG, WebP up to 20 MB, as a file | **one** file: GLB, OBJ, FBX, STL, USDZ or 3MF; a preview | `face` 100,000 to 5,000,000; `pbr`; `shading` 0 to 1 (light taken out, .5 unless said); `rmbg` | .30, .90 or 2.90; form alone .10, .60, 2.60 | [create][h-create], [prices][h-price] |
| | Meshy `POST /image-to-3d` | an address or data URI, up to 20 MB | GLB and others at once; maps also as files | `geometry_resolution` standard, 2k, 4k; `texture_resolution` 2k, 4k, 8k; `enable_pbr` (off unless said); `add_low_poly`; `target_polycount` 100 to 300,000; `auto_size`; **`remove_lighting` is ignored** by today's colour models; `image_enhancement` changes the picture unless switched off | 30 credits, 35 at 8k, 20 without colour; 2k and 4k form 5 more | [image][m-image], [prices][m-price] |
| | Tripo `POST /generation/image-to-model` | an address or an uploaded file's token, up to 20 MB | GLB (quads as FBX, older models only) | `model_seed`, `texture_seed`; `face_limit` to 2,000,000 (5,000,000 detailed); `delight` (**off unless said**); `auto_size` in metres; `texture_quality` to 8K; `texture_version` | .40; HD .50; 8K .60; detailed form .15 more; without colour .30 | [image][t-image], [prices][t-price] |
| | Pixal3D, TRELLIS.2 | a picture; Pixal3D also the camera's angle | GLB: colour, metal and roughness, normals; the dense form beside it | seed, 1024 or 1536 cells, triangles, picture size | about 100 s of a card | [Pixal3D][p-read], [TRELLIS.2][r-read] |
| **several views → mesh** | Hi3D, the same call, `multi_images` | 2 to 4: front, back, left, right, front needed | as above | not with `2048flash` | as above | [create][h-create] |
| | Meshy `POST /multi-image-to-3d` | 1 to 4, front first; 7.5 also takes top and bottom | as above | | as above | [several][m-multi] |
| | Tripo `POST /generation/multiview-to-model` | 2 to 4, front needed | as above | | as above | [several][t-multi] |
| | Pixal3D `inference_mv.py` | views with their cameras; its own weights | GLB | | card | [Pixal3D][p-read] |
| **colour for a given mesh** | Hi3D, the same call, `request_type` 2 | **GLB** as a file or address (the only stated limit is 20 MB a file) and 1 picture or 2 to 4 | the coloured mesh | `pbr`, `shading` | .20, with `pbr` .30 | [create][h-create] |
| | Meshy `POST /retexture` | GLB, glTF, OBJ, FBX, STL: 400 MB by address, 100 MB inside the request; 1 to 4 pictures, or words | the coloured mesh as **one centred mesh**, its bones and place lost, its size kept | `uv_mode` auto, preserve, regenerate; 8k | 10 credits, 15 at 8k | [retexture][m-paint] |
| | Tripo `POST /models/texture` | a task or a file up to 150 MB; a picture, 2 to 4 views, or words | the coloured mesh, with `normalize_scale` and `normalize_translation` to put it back | `delight`; `texture_seed`; `bake` | .10, HD .20, 8K .30 | [texture][t-paint] |
| | TRELLIS.2 `Trellis2TexturingPipeline` | a mesh and one picture | GLB with new pictures | seed | card | [TRELLIS.2][r-read] |
| **bones** | Meshy `POST /rigging`, `/rigging/check` first | GLB facing +z, at most 380,000 triangles | GLB and FBX with the skin, a walk and a run | `animation_type` biped or **quadruped**; nine skeletons for people; `include_fingers` | 5 credits, check 1 | [rigging][m-rig] |
| | Tripo `POST /animations/rig`, `/animations/rig-check` first | a task or a file up to 150 MB, **at most 100,000 faces** | GLB or FBX | `rig_type` biped, quadruped, hexapod, octopod, **avian**, serpentine, aquatic, others | .25, check free | [rig][t-rig] |
| | Hi3D | none; "articulated figure" is for print, marked as coming | | | | [figure][h-fig] |
| | SkinTokens on our card | GLB | a skeleton without names, and weights | seed | about 60 s of a card | |
| **parts** | Hi3D `POST /split/create-task` | GLB, STL, OBJ up to 200 MB, anybody's | one file with the parts | `character` (2 to 6 parts, joints) or `general` (low, medium, high) | .40 | [split][h-split] |
| | Meshy `POST /print/split` | **only a task of Meshy's own** | GLB with up to 10 parts, colour kept with `keep_texture` | parts named in words | 10 credits | [split][m-split] |
| | Tripo `POST /mesh/segment`, then `/mesh/complete` for the cut faces | a task or a file up to 150 MB | named parts (`tripo_part_0` …) | words, a coloured picture, how fine; or at birth with `generate_parts`, then without colour | .40, completing .30 to .50 | [segment][t-seg], [complete][t-comp] |
| **light taken out** | Hi3D: `shading`; Tripo: `delight`; both inside the calls above. Meshy: nothing that works in v2. None sells it alone | | | | | |

### What follows for a request's record

1. **The entry must be written before the call, with a key of our own,** because none of the three refuses a double. How it is found again differs: Tripo by `external_task_id`, Meshy by the picture's address (send an address that carries our key, not the bytes), Hi3D only by its webhook or one job at a time with the balance before and after. So Hi3D's adapter should send, wait for the `task_id` and write it down before it sends the next.
2. **Fetch at once and keep.** An hour (Hi3D's link), 3 days (Meshy), 7 days (Tripo). A Meshy link that has run out isn't renewed.
3. **A seed is a field that only Tripo and our own card have.** With Hi3D and Meshy "once more" is always another thing.
4. **"Latest" is a name that moves** (Meshy says so itself): the exact model's name belongs in the request, and the answer's into the receipt.
5. **Colour for a given mesh** is a call of its own at all three, takes GLB everywhere, and may move, scale or join the mesh: what comes back has to be laid onto what was sent, not trusted.
6. **What a step after the first takes** is either the service's own task (while it lives) or a file. Files are what a lock can repeat; task ids die.
7. **Limits that will bite:** Tripo's bones 100,000 faces; Meshy's bones 380,000 triangles and facing +z; Hi3D's 20 MB a file.

[h-quick]: https://docs.hi3d.ai/en/api/getting-started/quickstart
[h-models]: https://docs.hi3d.ai/en/api/getting-started/introduction
[h-create]: https://docs.hi3d.ai/en/api/api-reference/list/create-task
[h-process]: https://docs.hi3d.ai/en/api/api-reference/process
[h-faq]: https://docs.hi3d.ai/en/api/getting-started/faq
[h-price]: https://docs.hi3d.ai/en/api/getting-started/pricing
[h-fig]: https://docs.hi3d.ai/en/api/api-reference/list/articulated-figure
[h-split]: https://docs.hi3d.ai/en/api/api-reference/list/split-create-task
[m-index]: https://docs.meshy.ai/llms.txt
[m-models]: https://docs.meshy.ai/api/v2/models
[m-meta]: https://docs.meshy.ai/api/v2/metadata
[m-tasks]: https://docs.meshy.ai/api/v2/tasks
[m-keep]: https://docs.meshy.ai/api/v2/asset-retention
[m-price]: https://docs.meshy.ai/api/pricing
[m-rate]: https://docs.meshy.ai/api/v2/rate-limits
[m-image]: https://docs.meshy.ai/api/v2/image-to-3d
[m-multi]: https://docs.meshy.ai/api/v2/multi-image-to-3d
[m-paint]: https://docs.meshy.ai/api/v2/retexture
[m-rig]: https://docs.meshy.ai/api/v2/rigging
[m-split]: https://docs.meshy.ai/api/v2/auto-split
[t-intro]: https://developers.tripo3d.ai/en/docs/introduction
[t-image]: https://developers.tripo3d.ai/en/docs/generation-image-to-model/standard
[t-multi]: https://developers.tripo3d.ai/en/docs/generation-multiview-to-model/standard
[t-paint]: https://developers.tripo3d.ai/en/docs/models-texture
[t-rig]: https://developers.tripo3d.ai/en/docs/animations-rig
[t-seg]: https://developers.tripo3d.ai/en/docs/mesh-segment
[t-comp]: https://developers.tripo3d.ai/en/docs/mesh-complete
[t-change]: https://developers.tripo3d.ai/en/docs/changelog
[t-history]: https://developers.tripo3d.ai/en/docs/account-usage-history
[t-life]: https://developers.tripo3d.ai/en/docs/task-lifecycle
[t-bill]: https://developers.tripo3d.ai/en/docs/billing
[t-rate]: https://developers.tripo3d.ai/en/docs/rate-limits
[t-hook]: https://developers.tripo3d.ai/en/docs/webhooks
[t-price]: https://developers.tripo3d.ai/en/pricing
[p-read]: https://github.com/TencentARC/Pixal3D
[r-read]: https://github.com/microsoft/TRELLIS.2
