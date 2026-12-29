# The HD graphics of our own launchers: cmake -C packaging/hd-links.cmake ...
# Upload the files to the release first, then change the links here.
# The release has to have exactly this tag.
set(release https://github.com/napcos/F1-Manager-Professional-Recomp/releases/download/0.10.5)
set(F1_HD_ITALIAN_URL ${release}/f1-hd.dat CACHE STRING "Link to f1-hd.dat for the Italian game" FORCE)
set(F1_HD_ENGLISH_URL ${release}/f1-hd-english.dat CACHE STRING "Link to f1-hd-english.dat for the English game" FORCE)
