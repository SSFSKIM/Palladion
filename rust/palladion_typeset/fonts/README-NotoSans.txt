Noto Sans, Noto Sans Mono, Noto Sans Symbols 2, Noto Sans Math
==============================================================

The Noto project's current releases, unmodified (the unhinted files, since only
outlines and metrics are read):

  https://github.com/notofonts/latin-greek-cyrillic/releases/download/NotoSans-v2.015/NotoSans-v2.015.zip
  sha256 0c34df072a3fa7efbb7cbf34950e1f971a4447cffe365d3a359e2d4089b958f5
  NotoSans-Regular.ttf          f3961a9cde016d41a4879aecda1474d3a36d6bf54fa0e4643de029cc2248b0e8
  NotoSans-Bold.ttf             87cb2d84472a7d66da659ee47b6cdb9552326e8c128245231f191b6ac72529d9
  NotoSans-Italic.ttf           678288f868807d4d64a6f3b51466871d117d915780381ce9d0ed4b3bcbd06d37
  NotoSans-BoldItalic.ttf       3d367743f371f28671d2764e911a53d7c20ec9b6aa8791d059e7090389fc52a5

  https://github.com/notofonts/latin-greek-cyrillic/releases/download/NotoSansMono-v2.015/NotoSansMono-v2.015.zip
  sha256 0ae8a469e7a4bcd2be9c340c3327c8caeb8455bc28d708a70ec3a7a824b8d455
  NotoSansMono-Regular.ttf      b08581eed23b186c88738cebd46f40773650fbf8abc985d439a1642b6886af20
  NotoSansMono-Bold.ttf         5ece4b76ba9cc3b8649dd3a8758f0fe69fc47ec7294c7c42a1eec3ea583fab4a

  https://github.com/notofonts/symbols/releases/download/NotoSansSymbols2-v2.008/NotoSansSymbols2-v2.008.zip
  sha256 346c930bbe8eb946701a05c54e9c11a2094dee1d93c387bf1771c0a3e335688f
  NotoSansSymbols2-Regular.ttf  c4a0a80f0041ce4be81e2478faad22776d23edb98ae3f0d19bd37044820ecf9d

  https://github.com/notofonts/math/releases/download/NotoSansMath-v3.000/NotoSansMath-v3.000.zip
  sha256 ac351837b41f8a897f020b97fb0f075ad574c1e9669fb5839ada1f92fd748356
  NotoSansMath-Regular.ttf      b127e84699212b6b2ef50aff58e0ebebeec04ffe6db1b9eb9e209c8c3d97b4aa

Why these. Noto Sans and Noto Sans Mono are the sans and the monospace face a
text can name ("sans-serif" and "monospace" mean them). The other two hold what
those and Noto Serif lack: check marks, stars and signs in Symbols 2, arrows,
operators and relations in Noto Sans Math, whose strokes are as heavy as a
regular text's; bold text takes the operators Noto Sans Mono has from its bold.
Palladion Math has most of these characters too, but its strokes are Computer Modern's thin
ones and its root hangs below the line, waiting for a formula to place it, so it
comes last (`FALLBACK` in src/world.rs, `fonts` in src/text.rs). The minus sign
of Noto Sans's two italics is the hyphen's outline, so italic text takes the
monospace's.

Noto Serif stays the older release that Manim's text is measured against
(README-NotoSerif.txt). It lacks the minus sign; Noto Sans has one.

Licence. The SIL Open Font License, version 1.1 (NotoSans-OFL.txt, as shipped
with Noto Sans). The other releases ship the same text, with their own line:
  Copyright 2022 The Noto Project Authors (https://github.com/notofonts/symbols)
  Copyright 2022 The Noto Project Authors (https://github.com/notofonts/math)
The fonts carry no Reserved Font Name.
