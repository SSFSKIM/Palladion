The faces text of an SVG file is set in
=======================================

A label in an SVG file is placed by the width of its letters. So these are the
free faces whose letters are as wide as those of the families that files name
most: a label drawn beside its line or into its box stays there (Noto Sans is
6 to 8% wider than Arial). src/svg/fonts.rs has the table: which family's
name takes which face, and whether exactly or only nearest. Only the SVG
import uses them; the typesetting library's faces are in
rust/palladion_typeset/fonts. All are unmodified.

  as wide as                                    face
  Arial, Helvetica; `sans-serif`                Liberation Sans
  Times New Roman, Times; `serif`               Liberation Serif
  Courier New, Courier; `monospace`             Liberation Mono
  Calibri                                       Carlito
  Cambria                                       Caladea
  Bitstream Vera Sans (Verdana is 2% wider)     DejaVu Sans
  Bitstream Vera Sans Mono, Menlo               DejaVu Sans Mono

Liberation 2.1.5
  https://github.com/liberationfonts/liberation-fonts/files/7261482/liberation-fonts-ttf-2.1.5.tar.gz
  sha256 7191c669bf38899f73a2094ed00f7b800553364f90e2637010a69c0e268f25d0
  LiberationMono-Bold.ttf           bd62a0672d0b9b6710b01df434c80ad54fa5f0835207eb7b17b7a761463067bb
  LiberationMono-BoldItalic.ttf     79451f3c09fe25116098853b7a2ca6e2436220ccc11af022979adbcf195be130
  LiberationMono-Italic.ttf         605c01c711b44480a7508d349dfbf3264e81fa43d69e61cfa7d10b86e764c4d1
  LiberationMono-Regular.ttf        f2b83c763e8afd21709333370bed4774337fae82267937e2b5aea7e2fbd922c1
  LiberationSans-Bold.ttf           788abee4c806d660e8aee46689dd8540cd4bb98da03dcc9d171ce3efd99a9173
  LiberationSans-BoldItalic.ttf     698da70fc191cc5f33ad4d6d3fe830fe4624b898ea2e3169955928b7c491f1ee
  LiberationSans-Italic.ttf         e5bae5c4cde31f22142753855f4f8fb86da6ff39955ed3c0a11248b0d16948b0
  LiberationSans-Regular.ttf        76d04c18ea243f426b7de1f3ad208e927008f961dc5945e5aad352d0dfde8ee8
  LiberationSerif-Bold.ttf          d754ba427cfe0bca54ae052384baa8f842da5bd6550ad4da024ac441e7a7d5ce
  LiberationSerif-BoldItalic.ttf    f17db8af71e24d2066b587546021d4f0b296be389512b658dec3c09affeb11a7
  LiberationSerif-Italic.ttf        0e3dea9f8d613e006ccfa62201f33e265d19167bd0907725c3e145368b04fc2e
  LiberationSerif-Regular.ttf       058ea80864aef09a23f45cbec2bb5400bc3dfbdea01c3f10538a21fcb497fb74
Licence. The SIL Open Font License, version 1.1 (Liberation-OFL.txt), with the
Reserved Font Names Arimo, Tinos, Cousine and Liberation.

Carlito, from Google Fonts at 605c9f29dd5770762bd7ee8ea8ac4ae7664b2b7b (ofl/carlito)
  Carlito-Bold.ttf                  bb5d20f79b82599ec72983597437373a80f2d2085fa91fc144fd74e876a594db
  Carlito-BoldItalic.ttf            b32928186c119599e03ca6a1ffc680fdcb7fac95772f4b95d989cf6cd3861517
  Carlito-Italic.ttf                0b019225e58d702bfedcbd35c21696769f8ee115cb6343f84c2f240312450d1c
  Carlito-Regular.ttf               f6418f708baede9789daef5d458c0f53d2a888af9820e8062934e504fedc6595
Licence. The SIL Open Font License, version 1.1 (Carlito-OFL.txt), with the
Reserved Font Name Carlito.

Caladea 1.002, as ChromeOS ships it
  https://commondatastorage.googleapis.com/chromeos-localmirror/distfiles/crosextrafonts-20130214.tar.gz
  sha256 c48d1c2fd613c9c06c959c34da7b8388059e2408d2bb19845dc3ed35f76e4d09
  Caladea-Bold.ttf                  74eda4fc5ffba0d8dc4aa76d41499f5ab76168d9ed6141c6417064c6244db9b6
  Caladea-BoldItalic.ttf            f47a35ad6cd0efa9914d93f9d03c93e30c55da43674bccfabac73b3c0d522c01
  Caladea-Italic.ttf                9c968bf60ba1e851cdfea77c71e3540c57792f77482dd241acc29d1425569c4e
  Caladea-Regular.ttf               d2f6cad33f191e65b68bd74e6d4f7708080a41b32db635866109df3090265d91
The Caladea of Google Fonts and of the designers' repository is another: its
letters are up to a tenth narrower than Cambria's. Don't update to it.
Licence. The Apache License, version 2.0 (Caladea-Apache-2.0.txt).
Copyright (c) 2012 Huerta Tipografia.

DejaVu 2.37
  https://github.com/dejavu-fonts/dejavu-fonts/releases/download/version_2_37/dejavu-fonts-ttf-2.37.tar.bz2
  sha256 fa9ca4d13871dd122f61258a80d01751d603b4d3ee14095d65453b4e846e17d7
  DejaVuSans-Bold.ttf               e6476c1b80502924294eed40894c5b18e06c181444ca953e5334262df9c27724
  DejaVuSans-BoldOblique.ttf        eb436dca0c2594b73d8b603b892e374fdfd8d885d25ffb4f18df4c4c0b49e50f
  DejaVuSans-Oblique.ttf            4af75fa16ee6d3ad43e1ecec41862c24954af26a55c6bb1ebb27bd486a50f5f4
  DejaVuSans.ttf                    7da195a74c55bef988d0d48f9508bd5d849425c1770dba5d7bfc6ce9ed848954
  DejaVuSansMono-Bold.ttf           bce60f1b4421acd9ea51ba6623d7024ecbe6817a953e3654df62a5e6bdf8f769
  DejaVuSansMono-BoldOblique.ttf    91713a71d550bba22c2a6b2bb2a9ad8f9a159e12e4e9f0a5b2677998ba21213e
  DejaVuSansMono-Oblique.ttf        742097840c541870e8d6dc5c9b37bb1ceeea6c0dedd1d475faf903ef9df734b0
  DejaVuSansMono.ttf                b4a6c3e4faab8773f4ff761d56451646409f29abedd68f05d38c2df667d3c582
Licence. Bitstream Vera's and Arev's (DejaVu-LICENSE.txt); DejaVu's own
changes are in the public domain.
