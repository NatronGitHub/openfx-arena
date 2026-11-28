# fdo65220-2.cdr: the CorelDRAW sample of the ReadCDR tests

The file that the tests render with ReadCDR (`fr.inria.openfx.ReadCDR`, through libcdr): the
hostDemo render of `tests/functional/hostdemo/arena.txt` and the render windows of
`tests/functional/readerwindow/cases.cmake`. libcdr can only read CorelDRAW files, so the tests
can't generate one, as they do the other samples (`tests/common/make_samples.cpp`).

- Contents: a CorelDRAW X5 (version 15) drawing, A4 portrait (8.2677 x 11.6929 in, 744 x 1052 px
  at ReadCDR's default 90 DPI). It has five solid-filled shapes (#0000ff, #ff0000, #006633,
  #6699ff, #1b1918) with black strokes and a lens effect, on a transparent page: about 38% of the
  pixels are covered.
- Size: 10755 bytes
- SHA-256: `88e62beb7a7ebe812f6ce06238017d07d215de9dbf76323dde93200f2d5dd348`

## Origin

- First published as attachment 80103, "Lense.cdr" ("Original CDR"), of The Document Foundation's
  bug [tdf#65220](https://bugs.documentfoundation.org/show_bug.cgi?id=65220) ("import of lense
  effects faulty in CorelDraw 15 (X5) file", component libcdr), uploaded by the bug's reporter on
  2013-05-31: https://bugs.documentfoundation.org/attachment.cgi?id=80103
- Added to LibreOffice core as `writerperfect/qa/unit/data/draw/libcdr/pass/fdo65220-2.cdr` by
  commit [f18a86759b20d13c660a6224fe26451cb64bd92d](https://git.libreoffice.org/core/+/f18a86759b20d13c660a6224fe26451cb64bd92d)
  (David Tardon, 2014-06-04, "add random unversioned test files for libcdr"), where it is one of
  the files that LibreOffice's import tests expect to load.
- Copied unchanged, under its name there, from LibreOffice core at commit
  205505b753b425b58c3bfab22603c0177c7925cd (git blob aff705ffa5eefa8f98d7fbfa49c4f6793d2c3732):
  https://git.libreoffice.org/core/+/205505b753b425b58c3bfab22603c0177c7925cd/writerperfect/qa/unit/data/draw/libcdr/pass/fdo65220-2.cdr
  (mirror: https://github.com/LibreOffice/core/blob/205505b753b425b58c3bfab22603c0177c7925cd/writerperfect/qa/unit/data/draw/libcdr/pass/fdo65220-2.cdr).
  It is byte-identical to the Bugzilla attachment (same SHA-256).

## Licence

This file is distributed as part of LibreOffice core, under the Mozilla Public License 2.0.
It carries no notice of its own. Its original, the 2013 Bugzilla upload of tdf#65220, was given
no explicit licence: LibreOffice core's MPL-2.0 is the only licence on record for it, as for the
other test documents that LibreOffice redistributes this way. LibreOffice's source files say:

> This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of
> the MPL was not distributed with this file, You can obtain one at http://mozilla.org/MPL/2.0/.

The licence text is `MPL-2.0.txt`, next to this file (LibreOffice core's `COPYING.MPL` at the
commit above, git blob a612ad9813b006ce81d1ee438dd784da99a54007). It is redistributed here
unchanged, as test data only: it is not compiled into, or shipped with, openfx-arena's plug-ins,
whose own licence (GPL-2.0-or-later) does not apply to it.
