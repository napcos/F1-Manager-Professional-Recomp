# The links of our own launchers: cmake -C packaging/hd-links.cmake ...
# Upload the files to the release first, then change the links here.
# The release has to have exactly this tag.
set(release https://github.com/napcos/F1-Manager-Professional-Recomp/releases/download/0.10.5)
set(F1_HD_ITALIAN_URL ${release}/f1-hd.dat CACHE STRING "Link to f1-hd.dat for the Italian game" FORCE)
set(F1_HD_ENGLISH_URL ${release}/f1-hd-english.dat CACHE STRING "Link to f1-hd-english.dat for the English game" FORCE)
# The restored films have a release of their own, which stays as it is.
set(F1_FILMS_URL https://github.com/napcos/F1-Manager-Professional-Recomp/releases/download/hd-movies/f1-film.dat CACHE STRING "Link to f1-film.dat, the restored films for both" FORCE)
# "Check for updates" reads this list and takes the newest release whose tag is a version.
set(F1_RELEASES_URL https://api.github.com/repos/napcos/F1-Manager-Professional-Recomp/releases CACHE STRING "Address of the list of releases in GitHub's API" FORCE)
