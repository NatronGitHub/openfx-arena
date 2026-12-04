# The cases of regression_text_srt (tests/common/text_srt.cmake, which defines check_keys()): the
# frames that TextOFX keys the cues of a subtitle file on. Version 7 keyed them one frame early,
# and version 6 must keep doing so for old projects (PR #349).

# Two cues, at 24 fps. Version 7 keys a cue at t seconds on the frame that covers t, frame 1
# covering [0, 1/24), as AudioCurve's frames (#326) and Natron's default first frame: the cue
# from 0 to 1 s is on frames 1 to 24, and the Text is empty from frame 25. Version 6 keys each
# cue one frame earlier (frame 0 for t = 0), and keeps that for old projects.
file(WRITE "${WORK}/two_cues.srt" "1\n00:00:00,000 --> 00:00:01,000\none\n\n2\n00:00:02,000 --> 00:00:03,500\ntwo\n")
check_keys(text7_srt 7 "${WORK}/two_cues.srt" 24 "1 one" "25 " "49 two" "85 ")
check_keys(text6_srt 6 "${WORK}/two_cues.srt" 24 "0 one" "24 " "48 two" "84 ")
