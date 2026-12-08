"""Clear a build folder that was made in another Expanded, before the window builds.

The Expanded's CMake records the source and build folder in the build folder's
CMakeCache.txt.
A copy of a set-up Expanded - the way the Hub ships one, and the way anyone duplicates
an install - carries a cache naming the old folder, and cmake refuses it ("The current
CMakeCache.txt directory ... is different than the directory ... where CMakeCache.txt
was created"), so the update stops at "The build tools could not finish setup". A folder
this Expanded made is left alone: the rebuild keeps its speed.

Run by Setup Jarkins.cmd before it opens the window. Never stops an install.
"""
import pathlib
import re
import shutil

HERE = pathlib.Path(__file__).resolve()
ROOT = HERE.parents[3] if (HERE.parents[3] / 'game.toml').is_file() else HERE.parents[2]
mine = ROOT.resolve().as_posix().rstrip('/').lower()
for name in ('build-release', 'build-test'):
    try:
        cache = (ROOT / name / 'CMakeCache.txt').read_text(encoding='utf-8', errors='replace')
    except OSError:
        continue
    found = re.search(r'^CMAKE_HOME_DIRECTORY:INTERNAL=(.+?)\s*$', cache, re.MULTILINE)
    if not found:
        continue
    home = found[1].strip().replace('\\', '/').rstrip('/').lower()
    if home in ('', mine):
        continue
    shutil.rmtree(ROOT / name, ignore_errors=True)
    print('  ' + name + ' was made in another folder (' + found[1].strip() + '): cleared, '
          'the build makes it again here.')
