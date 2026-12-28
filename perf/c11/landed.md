# Whole films at every landing

**A landing may not make anybody's film more than 1.2 times as slow without saying why.** The fifty-second did, up to six times, and nobody knew for half a day: its frames and passes had been timed one by one, where the card's own time looked right, while films waited between them.

[`landed.py`](landed.py) makes four finished 1080p videos by the landing before and by the new one, on one quiet card, and names each that takes longer:

    tools/measure --quiet-gpu python3 -u -B -m perf.c11.landed BEFORE NOW OUT
    ... --explained wide/1/music="every lit scene has mirrored light now"

- **Which films:** `buildings_and_cities`, which the fifty-second slowed most, two more with 3D under lamps and a flat one, by lot from the commit of the landing before, which stays the same while a new one is mended and explained, out of 26 films that authors outside this work made. By lot, so that no four become what everybody works for. What slows two thirds of the lit films, as the fifty-second did, escapes three of them about once in thirty times.
- **What counts** is the second video of a daemon: a third takes the same within 2%. The first is recorded too, but has shaders to compile, which depends on the machine's cache. A film that is named is read again with `--films` before anybody looks for the cause.
- **What the checkouts need** in `build/release`: the daemon, `cpp/ir/pld-ir` (a film whose events wait for one another isn't built without a timing solver) and, for the last column, `pld-frame-stages`. A film that neither landing makes counts as a failure of the check.
- **What it shows beside the seconds:** how busy the card is, and how often the driver is asked for memory in a second of steady frames, where `pld-frame-stages` is built. An idle card beside a slower film means that something waits.
- **An explained film passes.** A picture that has more in it may take longer; the landing says what, and the word stands in the record and in its table.
- It is a check, not a record of how fast the engine is: that is the first video, on [sets that nobody has seen](unseen.md).

## What the fifty-second took, and what the fifty-fourth gives back

**Twelve films by new authors take, in the middle, 2.4 times as long by the fifty-second and 2.3 by the fifty-fourth as by the fifty-first: the fifty-fourth takes away the waiting and leaves the light.** Later videos, 1080p with motion blur, one after the other on one NVIDIA L4 with 16 processors:

| Film | Frames | 51st, s | 52nd, s | 54th, s | with quick light, s | 54th / 52nd | 54th / 51st | Card busy, 52nd and 54th |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| down_landscape | 3420 | 52.0 | 63.9 | **94.7** | – | 1.48 | 1.8 | 93%, 98% |
| saddle | 3120 | 40.1 | 81.3 | **95.3** | 67.0 | 1.17 | 2.4 | 96%, 98% |
| music | 480 | 7.9 | 37.5 | **41.5** | 18.2 | 1.11 | 5.2 | 80%, 98% |
| language_and_letters | 480 | 10.2 | 22.4 | **23.8** | – | 1.07 | 2.3 | 75%, 98% |
| hub_gear | 3360 | 108 | 226 | **217** | 115 | 0.96 | 2.0 | 98%, 99% |
| food | 480 | 11.9 | 26.9 | **25.3** | 14.4 | 0.94 | 2.1 | 68%, 98% |
| life_and_the_body | 480 | 10.4 | 44.2 | **41.5** | 28.1 | 0.94 | 4.0 | 66%, 98% |
| mathematics_in_space | 480 | 9.7 | 17.2 | **16.2** | – | 0.94 | 1.7 | 87%, 96% |
| medicine | 480 | 12.4 | 31.5 | **29.1** | 21.3 | 0.92 | 2.3 | 78%, 98% |
| drawn_and_strange | 480 | 32.7 | 107 | **98.0** | 92.2 | 0.92 | 3.0 | 94%, 99% |
| before_play | 2964 | 76.9 | 261 | **144** | – | 0.55 | 1.9 | 34%, 98% |
| buildings_and_cities | 480 | 5.7 | 39.2 | **15.0** | 11.2 | 0.38 | 2.6 | 24%, 93% |

- **Nothing waits any more:** the card is at least 93% busy in every film. Where the fifty-second kept it busy for a quarter or a third of the time, the films are made in 38 and 55% of its time.
- **What is left is mostly light that every lit scene has since the fifty-second,** asked for or not: how much of the sky each place sees, and what polished surfaces mirror. In `drawn_and_strange` the sky alone takes 96 of 185 ms a frame.
- **Quick light isn't a fast choice yet.** `--light quick` leaves out what is mirrored and keeps the sky, so it comes near the fifty-first in two films of eight and stays at 1.7 to 2.8 times in six.
- **One film got slower by more than the check allows:** `down_landscape`, 1.48 times, with a second look at the edges of authors' materials and a dearer resolve. The landing names it.

[Record](landed-54.json), 2026-12-28, by the closed head `fc814012c1`; the fifty-first and the fifty-second were each read when they landed ([one](unseen-51.md), [the other](wide/1/reading-52.json)).
