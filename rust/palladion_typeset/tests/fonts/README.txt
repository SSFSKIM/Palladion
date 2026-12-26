Fonts for the tests of an author's own font files (own_fonts.rs, and python/palladion/text/tests)
================================================================================================

Small parts of four open typefaces, under the SIL Open Font License 1.1 (OFL.txt). None has a
reserved font name. The files were taken from https://github.com/google/fonts (main, 2026-12-24):

  ofl/outfit/Outfit[wght].ttf                                sha256 fc7287273e66929776e2ba54f144fe699080bec29f61bf649d70d871468aeade
    Copyright 2021 The Outfit Project Authors (https://github.com/Outfitio/Outfit-Fonts)
  ofl/amiri/Amiri-Regular.ttf                                sha256 ab391c4147d054c48976e98322ad0eefe1427aa0e0502a12a4c75d80a70cfcd7
    Copyright 2010-2022 The Amiri Project Authors (https://github.com/aliftype/amiri)
  ofl/tirodevanagarihindi/TiroDevanagariHindi-Regular.ttf    sha256 d2abcb4d352f0bfab91632df5d9c8173882073c182e662fa731a5a738e6681d7
    Copyright 2020 The Indigo Project Authors (https://github.com/TiroTypeworks/Indigo)
  ofl/gowunbatang/GowunBatang-Regular.ttf                    sha256 466c593e7147412e748af4856d5ad14709b5a860bdf62b9c2546f2c5874e9849
    Copyright 2021 The Gowun Batang Project Authors (https://github.com/yangheeryu/Gowun-Batang)

and cut by fontTools 4.63.0, `python3 -I -m fontTools.subset FILE --no-hinting
--name-IDs=0,1,2,3,4,5,6,13,14,16,17` with

  Outfit    --text="0123456789 abfijnoABV.,-−+%" --layout-features=kern,liga,tnum,ss01,rvrn
  Amiri     --text="سلام عليكم ـ 12" --layout-features='*'
  Tiro      --text="हिन्दी क्षत्रिय" --layout-features='*'
  Gowun     --text="별이 지는 밤, AVo" --layout-features=kern,liga,ccmp,ljmo,vjmo,tjmo
