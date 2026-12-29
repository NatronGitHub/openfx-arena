# AlbertSans-wght.ttf: the variable font of the Font variations checks

The font that the test `text_font_variations` renders TextOFX 7 with, as its Custom font(s), in
the Font variations cases (`cases.cmake`, next to this file): a variable font is needed to
show that the Font variations parameter changes the rendering, and the systems that run the tests
don't all have one installed.

- Contents: Albert Sans, a sans-serif variable font (TrueType outlines) by Andreas Rasmussen, with
  one axis, `wght` (weight), from 100 to 900, and nine named instances (Thin to Black). Family name
  "Albert Sans".
- Size: 129000 bytes
- SHA-256: `8fe5d4cf5822d7096d4d17ad781c90f97c745ac13a22be619db74966fba45fda`

## Origin

- Copied unchanged from Google Fonts' repository https://github.com/google/fonts, file
  `ofl/albertsans/AlbertSans[wght].ttf` at commit 6386f1723b557025454470c7ce990837a5385b11
  (git blob aa28110751a034a03ba84a7de12d069c3f652fe7), renamed `AlbertSans-wght.ttf` here (no
  brackets in the file name):
  https://github.com/google/fonts/blob/6386f1723b557025454470c7ce990837a5385b11/ofl/albertsans/AlbertSans%5Bwght%5D.ttf
- Google Fonts' `METADATA.pb` at that commit gives its upstream source: `fonts/variable/AlbertSans[wght].ttf`
  of https://github.com/googlefonts/Albert-Sans at commit f7f46082233f5a29cb71d6ae1d8d0ef9c7962d6c.

## Licence

The font is licensed under the SIL Open Font License, Version 1.1, with the copyright notice
"Copyright 2021 The Albert Sans Project Authors (https://github.com/usted/Albert-Sans)" and no
Reserved Font Name. The licence text is `OFL.txt`, next to this file, copied unchanged from
`ofl/albertsans/OFL.txt` at the same commit (git blob 958d457848e6ed0643d0092fe7d7740adb88971a,
SHA-256 `5c856c086e8743b84932aae46ced424729a703932b601e9eb8aaeac15a617ec6`). It is redistributed
here as test data only: it is not compiled into, or shipped with, openfx-arena's plug-ins, whose
own licence (GPL-2.0-or-later) does not apply to it.
