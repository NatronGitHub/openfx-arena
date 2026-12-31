# The cases of reader_malformed (tests/common/reader_malformed.cmake, which defines fails()): the
# readers on malformed or missing files, each a past bug. Each case names its issue, or the pull
# request that fixed it when the bug was found there and has no issue.
# fails(<identifier> <major> <file> <regex of the expected message> [hostDemo arguments...])
# The bad_ files, which make_samples.cpp writes:
# - bad_nosize.kra/.ora: no image size in the XML. getFrameBounds() returned true with the bounds
#   unset, and GenericReader made the RoD from an uninitialized rectangle (#129).
# - bad_hugexml, bad_hugepng: an XML or PNG entry whose size in the archive (2^64-1 or 2^63-1) is
#   far larger than its contents. The readers allocated that size (new char[size + 1] wrapped
#   around to new char[0] for 2^64-1, then zip_fread() wrote past it) (#128).
# - bad_hugecanvas.ora: a 200000000x200000000 canvas in stack.xml, which the host would allocate (#214).
# - bad_pngbomb.kra: a merged image whose PNG header says 65535x65535 (17 GB of RGBA) (#159).
# - bad_truncpng.kra: a merged image cut short in its image data, past a valid header: the decode
#   fails after lodepng_inspect() (decodePNG(), Extra/ReadZip.h; lodepng a8164821).
# - bad_huge.svg: a canvas too large for an int or for cairo (#158).
# - bad_corrupt: not a zip file (or CorelDRAW, BMP, PSD or SVG file) at all; bad_empty.svg: an empty canvas (#129);
#   missing.*: no such file.
fails(fr.inria.openfx.ReadKrita 2 bad_nosize.kra "Unable to read image")
fails(fr.inria.openfx.ReadKrita 2 bad_hugexml.kra "Unable to read image")
fails(fr.inria.openfx.ReadKrita 2 bad_hugepng.kra "Unable to read image")
fails(fr.inria.openfx.ReadKrita 2 bad_pngbomb.kra "Unable to read image")
fails(fr.inria.openfx.ReadKrita 2 bad_truncpng.kra "Unable to read image")
fails(fr.inria.openfx.ReadKrita 2 bad_corrupt.kra "Unable to read image")
fails(fr.inria.openfx.ReadKrita 2 missing.kra "Cannot load frame|No filename")
fails(fr.inria.openfx.OpenRaster 2 bad_nosize.ora "Unable to read image")
fails(fr.inria.openfx.OpenRaster 2 bad_hugecanvas.ora "Unable to read image")
fails(fr.inria.openfx.OpenRaster 2 bad_hugexml.ora "Unable to read image|Empty and/or corrupt image")
fails(fr.inria.openfx.OpenRaster 2 bad_hugepng.ora "Unable to read image")
fails(fr.inria.openfx.OpenRaster 2 bad_corrupt.ora "Unable to read image|Empty and/or corrupt image")
fails(fr.inria.openfx.OpenRaster 2 missing.ora "Cannot load frame|No filename")
fails(fr.inria.openfx.ReadCDR 1 bad_corrupt.cdr "Unsupported file format")
fails(fr.inria.openfx.ReadCDR 1 missing.cdr "Cannot load frame")
fails(net.fxarena.openfx.ReadSVG 4 bad_empty.svg "Empty or too large SVG canvas")
fails(net.fxarena.openfx.ReadSVG 3 bad_empty.svg "Empty or too large SVG canvas")
fails(net.fxarena.openfx.ReadSVG 4 bad_huge.svg "Empty or too large SVG canvas")
fails(net.fxarena.openfx.ReadSVG 3 bad_huge.svg "Empty or too large SVG canvas")
fails(net.fxarena.openfx.ReadSVG 4 missing.svg "Cannot load frame|No filename")
# ReadMisc reports ImageMagick's error, which used to leave guessParamsFromFilename() without a
# message: the host only reported that setting the file failed (#276)
fails(fr.inria.openfx.ReadMisc 1 bad_corrupt.bmp "Unable to read image: [^\n]+")
# the same file in a loaded project: the params were guessed when it was saved
# (ParamExistingInstance), so only getFrameBounds() reads the file, and its error escaped the same
# way (#276)
fails(fr.inria.openfx.ReadMisc 1 bad_corrupt.bmp "Unable to read image: [^\n]+" -s ParamExistingInstance=1)
fails(fr.inria.openfx.ReadMisc 1 missing.bmp "Cannot load frame|No filename")
if(READPDF)
  fails(fr.inria.openfx.ReadPDF 1 missing.pdf "Cannot load frame|No filename")
endif()
# ReadPSD: guessParamsFromFilename() threw on a file it couldn't read, instead of returning false
# as GenericReader expects (PR #362)
fails(net.fxarena.openfx.ReadPSD 2 bad_corrupt.psd "Unable to read image")
# ReadSVG and ReadPSD threw while the file was set, on a file they can't read or find, so the
# host's parameter change failed (PR #362)
fails(net.fxarena.openfx.ReadSVG 4 bad_corrupt.svg "Failed to read SVG")
fails(net.fxarena.openfx.ReadPSD 2 missing.psd "Cannot load frame|No filename")
