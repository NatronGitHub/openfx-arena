# The regression cases of reader_window (tests/common/reader_window.cmake, which defines check() and
# check_load_error()), the ctest test regression_reader_window: the Krita and OpenRaster placement
# bugs of #108 (PR #113), a PSD that can't be read in a loaded project (#316), a PSD sequence whose
# files differ in size (#320), a relative PDF filename (PR #348), a PSD's ICC menu after a filename
# change (https://github.com/NatronGitHub/Natron/issues/2536), and after a time change.
# check(<identifier> <major> <sample> [name=value...] [reader_window options])
# a PNG smaller than the image size in the XML: anchored at the top-left corner, black around it
# (#108; it used to fail). --placement checks where it lands: sample_xy's image, 64x48, at
# (0,12) in the 80x60 RoD; and the OpenRaster layer at x=10, y=5 from the top-left corner, at
# (10,60-5-48=7)
check(fr.inria.openfx.ReadKrita 2 sample_big.kra --placement "${SAMPLES}/sample_xy.kra" 0 12)
check(fr.inria.openfx.OpenRaster 2 sample_big.ora --placement "${SAMPLES}/sample_xy.ora" 0 12)
check(fr.inria.openfx.OpenRaster 2 sample_offset.ora --placement "${SAMPLES}/sample_xy.ora" 10 7)
check(fr.inria.openfx.OpenRaster 2 sample_offset.ora filePremult=1 --placement "${SAMPLES}/sample_xy.ora" 10 7)
# a saved project whose PSD can't be read: the read error escaped from the create instance action,
# and Natron dropped the node (#316). The instance must be created, and the RoD or the render report
# the error. bad_corrupt.psd is from make_samples.cpp
check_load_error(net.fxarena.openfx.ReadPSD 2 bad_corrupt.psd --expect-error "Unable to read image")
# a sequence whose files differ in size: the RoD and the render of a file other than the one loaded
# (--after: as a filename that varies with time) used the loaded file's size (#320). sample_half.psd
# is from make_samples.cpp, half of sample.psd's 64x48
check(net.fxarena.openfx.ReadPSD 2 sample.psd --after "filename=${SAMPLES}/sample_half.psd" --rod 0,0,32,24)
# a filename relative to WORK, the working directory of run_reader_window(): ReadPDF made poppler's
# URI with g_filename_to_uri(), which takes only absolute paths, so it couldn't read the file (PR #348)
if(READPDF)
  file(RELATIVE_PATH _relative "${WORK}" "${SAMPLES}/sample_xy.pdf")
  run_reader_window(fr.inria.openfx.ReadPDF 1 "${_relative}" "${WORK}" "filename=${_relative}")
endif()
# a profile name set without telling the plug-in, then a filename change, as Natron loads a Python
# project (its script sets the parameters, then Natron changes the filename): the menu stayed at its
# default, and Natron saved that. It must show the name, as the extra option of a missing profile
# (https://github.com/NatronGitHub/Natron/issues/2536)
check(net.fxarena.openfx.ReadPSD 2 sample.psd --after iccOutSelected=NoSuchProfile
      --changed "filename=${SAMPLES}/sample.psd"
      --expect "iccOut=NoSuchProfile (not installed)" --expect iccOutSelected=NoSuchProfile)
# a time change on the ICC menu or on its hidden profile name, which both animate: kOfxChangeTime says
# only that "the time has changed and this has affected the value of the object because it varies
# over time" (ofxCore.h), so ReadPSD must edit neither. The name and the menu are set without telling
# the plug-in, as the keys of an animated name and menu that don't line up (a key of the menu deleted,
# an expression on it). The menu branch wrote the menu's option into the name (it set "None"); the name
# branch put the menu back to the name's option, here the extra option "NoSuchProfile (not installed)"
check(net.fxarena.openfx.ReadPSD 2 sample.psd --after iccOutSelected=NoSuchProfile --after iccOut=0
      --time-changed iccOut=0 --expect iccOut=None --expect iccOutSelected=NoSuchProfile)
check(net.fxarena.openfx.ReadPSD 2 sample.psd --after iccOutSelected=NoSuchProfile --after iccOut=0
      --time-changed iccOutSelected=NoSuchProfile --expect iccOut=None --expect iccOutSelected=NoSuchProfile)
# a project saved while its file was missing (GenericReader's guessParamsPending, OpenFX-IO 20d3a8ef),
# loaded once the file is there: the create instance action guesses the params, then OpenRaster's own
# restoreStateFromParams() reads the file. File Premult must be the guessed UnPremultiplied (the
# default is PreMultiplied), and each window must match the full render of sample_xy.ora, whose alpha
# is below 1 in places
native(_file "${SAMPLES}/sample_xy.ora")
run_reader_window(fr.inria.openfx.OpenRaster 2 sample_xy.ora "${WORK}" "--before;filename=${_file}"
                  --before guessParamsPending=1 --expect filePremult=UnPreMultiplied)
# the control: the same load without the pending guess keeps the default
run_reader_window(fr.inria.openfx.OpenRaster 2 sample_xy.ora "${WORK}" "--before;filename=${_file}"
                  --expect filePremult=PreMultiplied)
