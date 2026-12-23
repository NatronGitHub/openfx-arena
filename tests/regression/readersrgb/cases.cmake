# The cases of the ctest test regression_reader_srgb (tests/common/reader_window.cmake, which defines
# check()), and of regression_reader_srgb_alias. Their configs name the sRGB colorspace "sRGB D65", as
# Natron 2.6's does: tests/common/config-srgb-d65.ocio has no "sRGB" (the readers guessed "sRGB" for a
# new file, and a colorspace that the config lacks made them fail: "Color space 'sRGB' could not be
# found"), and tests/common/config-srgb-alias.ocio has "sRGB" as its alias. Each must save the
# config's own name, "sRGB D65", as a menu edit does. check() sets the filename as a user does, with the instance
# changed actions, which runs the guess.
# check(<identifier> <major> <sample> [name=value...] [reader_window options])
check(net.fxarena.openfx.ReadSVG 4 sample.svg --expect "ocioInputSpace=sRGB D65")
check(net.fxarena.openfx.ReadSVG 3 sample.svg --expect "ocioInputSpace=sRGB D65")
check(fr.inria.openfx.ReadCDR 1 fdo65220-2.cdr --expect "ocioInputSpace=sRGB D65")
if(READPDF)
  check(fr.inria.openfx.ReadPDF 1 sample_xy.pdf --expect "ocioInputSpace=sRGB D65")
endif()
check(fr.inria.openfx.ReadKrita 2 sample_xy.kra --expect "ocioInputSpace=sRGB D65")
check(fr.inria.openfx.OpenRaster 2 sample_xy.ora --expect "ocioInputSpace=sRGB D65")
check(net.fxarena.openfx.ReadPSD 2 sample_xy.psd --expect "ocioInputSpace=sRGB D65")
check(fr.inria.openfx.ReadMisc 1 sample_xy.bmp --expect "ocioInputSpace=sRGB D65")
