Noto Serif
==========

NotoSerif-Regular.ttf, NotoSerif-Bold.ttf, NotoSerif-Italic.ttf and
NotoSerif-BoldItalic.ttf are Noto Serif version 2.004 (Copyright 2015 Google
LLC), unmodified: the bytes of /usr/share/fonts/truetype/noto/NotoSerif-*.ttf
in Debian 13 (trixie)'s fonts-noto-core 20201225-2,

  https://deb.debian.org/debian/pool/main/f/fonts-noto/fonts-noto-core_20201225-2_all.deb
  sha256 97978d09b68445fcf85342b106cd2e812d7813e3d5626f9884a5f344c3a55973

  NotoSerif-Regular.ttf     9d7583b7dc9e812afd32a14280c5cac3160012efe50c8d08938f4fea266ff67f
  NotoSerif-Bold.ttf        0af0ff2be8f84910fb21ec5fe1b6b7395e3073250502a334baf6ca2f860c88fe
  NotoSerif-Italic.ttf      bc25600aa27cd409e1e5b3d86340df3a329bb860fcfbe57a03a95070b229e1b0
  NotoSerif-BoldItalic.ttf  78a6d685e5690b7dcda0f336b689193afc03b6bab5cf18fc1a9ecc3aa0600059

Why these. The owner's Manim videos were rendered in a python:3.14-slim-trixie
image with fonts-noto-core (and the URW base35 fonts ghostscript depends on),
where Pango sets Manim's Text (no font named) in Noto Serif. The glyph outlines
in those renders' media/texts SVGs are these faces' outlines at Pango's size,
so the SDK's default text face (the theme's `font`) is this family. The
package has these four faces of it and no others, so a weight between them
resolves to the nearer one, as fontconfig resolves it there.

Licence. The SIL Open Font License, version 1.1 (NotoSerif-OFL.txt, the Noto
project's licence file). The fonts carry no Reserved Font Name.
