# Real Hybrid64 check for the six-fragment question

**No case here for changing the stock resolver.** The synthetic all-mask
study `c798dc148:perf/pq_shot/peel.md` tests the behaviour of an overflow;
its frequency is not a prediction of what Hybrid64 produces.

At `578cb6585`, `observe.h` is the research lead's `f31d8f034:perf/pq_shot/observe.h`
unchanged. With the same verified original packages and private build
as [BANDS](BANDS.md), build `pq-observe` and run on the CPU:

```sh
build/release/bin/pq-observe "$video/illustration.pldn" 181
build/release/bin/pq-observe "$video/recap.pldn" 677
```

One shutter step at 1920×1080. For each position the stock builder
prepared the entire frame, **not** a compact patch. The independent
observer matched the stock CPU mirror's premultiplied RGBA values at
every complex pixel and its overflow total. All those pixels also matched
direct compositing of 64 independent samples. No pixel needed a seventh
fragment; the proposed continuation was **not exercised** by these scenes.
This doesn't rule out overflow at other times, on other art or under
motion blur. No comparisons of simple tiles, labels or delivered bytes.

```text
position projected_IR_key complex_pixels
181 4d5023fdf6dc9d749fde9bf9cac6a0f6937a8d9bfa08514d7336ffdb313e07ea complex=207936
182 c743859fd47a0cee089e07dfbe663d4906e107083aa00008efadcb9eda93369f complex=208368
183 3c3be86f1f6f12d7b4809aceb6913adc4ce4bf518316678bdd43a7a60c350e69 complex=209152
677 5e4982008cc726131d192b8881be4e8e1b5058e0f691f238e64f7f4ccf9cf96e complex=304
678 425aef1ad2d99b8143ff94a65a555677b9fee7d85a68ee756167654d140d671a complex=304
679 ea7cb6ad416e4d9b4ad57adc4cfa12951633e640c59ab7e16c04a8b0bab08a98 complex=304
```
