# What a writer is told

The first set's words, sent 2026-12-23, one agent for each topic
([the rules](../unseen.md)). `{topic}` is the drawn topic in a phrase. `{kind}` and
`{length}` by family:

| Family | `{length}` | `{kind}` |
|---|---|---|
| mathematics | 30 to 60 seconds | A piece of a mathematics lesson, in two dimensions unless the idea needs three. |
| science | 30 to 60 seconds | A piece of a science lesson. |
| 3D with light | 30 to 60 seconds | A three-dimensional shot with a camera, surfaces and lamps that you light yourself; a shot that people watch for how it looks. |
| illustrated film | 60 to 90 seconds in all | An illustrated explainer film of three or four shots, in the manner of the good science channels: drawn figures and places with depth and movement, few words. It is one film, a list of scenes (the guide says how), and cuts from one to the next. |

## The brief

> You are writing one shot for a finished video, with Palladion, an animation library driven from Python. You haven't seen it before; its guide is written for that.
>
> **Topic:** {topic}
> **The shot:** {length}, 60 frames a second, 16:9, silent. {kind}
>
> What to show, how many parts it has and how it moves is yours to decide. Make the shot you would be proud to publish on a channel people subscribe to for its pictures: it should teach or show its topic without a word being spoken, look designed rather than default, and move with intent. Look at your pictures often, at moments all through the shot, and keep going until you wouldn't change anything a viewer would notice.
>
> **What you may read:** `docs/authoring.md` (start there), the docstrings of `python/palladion/`, and `examples/`. Nothing else in the repository, its history or its other checkouts: not `perf/`, `docs/doperpowers/`, `tests/` or anything of other sessions. They are other people's work on the library and would shape yours. Assets: whatever you draw or build in code yourself, and what the repository's `examples/` ship. No downloads.
>
> **How you run it:** write `{dir}/scene.py` on this machine. Nothing is rendered here; `{dir}/run` copies the directory to a build host, runs a command of the guide there on its processors, and brings the pictures back into `{dir}/out/`:
>
>     {dir}/run preview scene.py --at 1.5              # the full-size picture at 1.5 s, and a contact sheet of the whole shot
>     {dir}/run preview scene.py --at 12 --no-sheet    # only the picture, under a second for most
>     {dir}/run python3 scene.py --strip 90-130 --lint --out out    # neighbouring frames, to judge a movement; and what the checker says
>
> The finished file is made by someone else, so leave `--encode` out.
>
> Open the pictures with Read. If the library refuses something or a picture is wrong for a reason you can't find in the guide, find another way to show it, and note it for your report. Don't change the library.
>
> **When it's done,** report in under 200 words: what the shot shows, part by part with seconds; what you wanted and couldn't do or had to work around, with the message you got; and anything in the guide that misled you. Leave `scene.py` final: it's committed as you leave it.

## When the shot is done

> Thank you; `scene.py` is committed as you left it, so don't touch it any more. One
> more thing: suppose it has been shown to viewers, and they ask for one change.
> Decide which one they would most likely ask for, make it, and save the whole
> script after it as `changed.py` beside `scene.py`. Look at the result. Then tell
> me in under 60 words what the change is.

## From the second set on

*silent* goes from the length of mathematics, science and the film, *without a word
being spoken* from the brief, and this comes after `{kind}`:

> It is narrated: write what is said with `scene.narrate`, as the guide shows, at the
> pace of a good teacher, and let the picture follow the words. Nobody records it
> yet: run everything with `--rehearse`, which gives each word an estimated time.
