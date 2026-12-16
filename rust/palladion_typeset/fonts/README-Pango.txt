The faces of Pango's text
=========================

The faces Manim's Text, MarkupText and Paragraph are drawn in where the owner's
videos were rendered, unmodified: the bytes of these files in Debian 13
(trixie)'s packages, which that image (python:3.14-slim-trixie) installs:
fonts-noto-core, the fonts-noto-mono it depends on, and the fonts-urw-base35
ghostscript depends on.

  fonts-noto-core 20201225-2     97978d09b68445fcf85342b106cd2e812d7813e3d5626f9884a5f344c3a55973
  fonts-noto-mono 20201225-2     7636f002caeb4a4082f69e2d9b8eb89da6c50b9c67f55db84e68638049b06006
  fonts-urw-base35 20200910-8    4ac978a355a84024ec94d0249d411de9eb50c89c8e39d292e303e61d1afa3f84
  https://deb.debian.org/debian/pool/main/f/fonts-noto/ and .../f/fonts-urw-base35/

From fonts-noto-core (/usr/share/fonts/truetype/noto/):
  NotoSerif-Regular.ttf          9d7583b7dc9e812afd32a14280c5cac3160012efe50c8d08938f4fea266ff67f
  NotoSerif-Bold.ttf             0af0ff2be8f84910fb21ec5fe1b6b7395e3073250502a334baf6ca2f860c88fe
  NotoSerif-Italic.ttf           bc25600aa27cd409e1e5b3d86340df3a329bb860fcfbe57a03a95070b229e1b0
  NotoSerif-BoldItalic.ttf       78a6d685e5690b7dcda0f336b689193afc03b6bab5cf18fc1a9ecc3aa0600059
  NotoSans-Regular.ttf           89c3c497f618fdaa0b2d1e98fef93582f28c71debd2c4a8cdf41f190ced2909d
  NotoSans-Bold.ttf              e83493c945848ecd4a9ad0f6d19164541a0d3e23a9c952304a00a46e00272ac5
  NotoSans-Italic.ttf            5d7618dda819443fd07301c84adcee9fe8960c873ea5e5e1f0f59db384b78082
  NotoSans-BoldItalic.ttf        4315b26e5afb62f70f5ffe0edaa3363e57765ff2af2beda12b6fef197e3e5f5a
  NotoSansSymbols2-Regular.ttf   876598db5f1e3bef2bc77c4d94c5b0d5d2c1620be4878a06f18fb5434e331688
  NotoSansMath-Regular.ttf       8242bd1e55368b27e32455260754cf9aa58f3ad7ea80664b66c21f1b09910d6c
From fonts-noto-mono (/usr/share/fonts/truetype/noto/):
  NotoSansMono-Regular.ttf       6b692c4b6d15ccf59f1c1fe8d11cb8a92f51960f3e9f1f523781755a3af7e29f
  NotoSansMono-Bold.ttf          b22563d5f03b345a62115e78d8789c9ed99c2cfa8059fad6e7a5c4ced288e21e
  NotoMono-Regular.ttf           41fd7ccc82375e2a1e47f0cc2c941c14d7c99ba2f57cf69c9f738d07fb257686
From fonts-urw-base35 (/usr/share/fonts/opentype/urw-base35/):
  NimbusRoman-Regular.otf        fd41669443616a7ae890c42e53a58f47fa24a940fd1e367acaff665cf5b6e9d8
  NimbusRoman-Bold.otf           e0ad81923bc6d85d5426f796217c87963ca1ae3c65e22c87a25b6c6353de299e
  NimbusRoman-Italic.otf         b7c424e6cb79baddfcdcd9a9d87f9fc4fdd06f0e5160066e2b2e47bcd647c7b9
  NimbusRoman-BoldItalic.otf     c84bcb17ab4ee54f16dadad6a3b0b2df37a24f9fc812897c4a59eeca785a5dec
  NimbusSans-Regular.otf         7c25be4d78155523080ab85b10277150657ff7dabbcad7037bdd536c9b6d0d08
  NimbusSans-Bold.otf            7f33328e6b4d4cd21b45fa625791928c9407dc702db6780e56b09ca9a3ecaa67
  NimbusSans-Italic.otf          7b0bef5686aa58c0fd0f0d01beeae56664208490e30ca6a25431281c9a0c6402
  NimbusSans-BoldItalic.otf      3f47fb34fcb7de09f8cbc9f305191340ddebf7a068419f4bb5f49287dea59b87

Why these. Pango asks fontconfig for the text's family and sets each
character with the first face of fontconfig's sort that has it. The image's
fontconfig (2.15, Debian's configuration) resolves Manim's unnamed family
(Pango's "serif") to Noto Serif, the names the owner's scripts give to Noto
Sans, Noto Sans Mono and, through its aliases, Noto Mono (monospace, DejaVu
Sans Mono), and falls back for what those lack to Nimbus Roman or Nimbus Sans
(the minus sign, approximately equal, arrows, square root, relations), Noto
Sans Symbols2 (check and ballot marks) and Noto Sans Math (midline and
vertical ellipses). The glyph outlines in the owner's renders' media/texts SVGs
are these faces' at Pango's size. src/fallback_table.rs, written by
gen/gen_fallback.py from the four packages above and fontconfig-config
2.15.0-2.3 (0475c00d02660c07a15085051818625331bb502e053242106aaaa1f2ddb41225),
holds fontconfig's order of these faces for each family and style, and the
names it resolves to them. With only these faces of each family, a weight
between two resolves to the nearer one, as fontconfig resolves it there.
Pango picks a character's face by its character map alone (spaces, controls
and default ignorables aside, which stay in the face around them), so a face
that lacks a precomposed character (not equal, U+2260, in Noto Serif) does not
draw it from a decomposition, as HarfBuzz could; the table lists those
characters for each face (DECOMPOSED_ONLY), and the text is set to take them
from the next face, as Pango does.

Licences.
  Noto (all Noto*.ttf): the SIL Open Font License, version 1.1 (Noto-OFL.txt,
  the Noto project's licence file). The fonts carry no Reserved Font Name.
  URW base35 (Nimbus*.otf): the GNU Affero General Public License, version 3
  (URW-COPYING.txt), with URW's font exception (URW-LICENSE.txt), as the
  upstream repository ArtifexSoftware/urw-base35-fonts states them at its tag
  20200910. Linked here on the owner's ruling of 2026-12-07 that licences
  constrain no choice for now.
