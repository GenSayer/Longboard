"""Where the tools find other projects' checkouts (NetSurf legacy-Windows
port).

Some tools read data from projects that are not part of this repository:
web-platform-tests, the ICU source, test262, and local copies of test
sites (sitecopy.py).  Each is looked for in its own environment variable
first, then in a folder of that name under LONGBOARD_EXT, which defaults
to the folder "refs" at the top of the tree (ignored by git):

    WPT_ROOT        web-platform-tests checkout      LONGBOARD_EXT/wpt
    ICU_ROOT        ICU source checkout              LONGBOARD_EXT/icu
    TEST262_ROOT    test262 checkout                 LONGBOARD_EXT/test262
    SITECOPIES      sitecopy.py's output folder      LONGBOARD_EXT/sitecopies
"""

import os

REPO = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                     '..', '..'))
EXT = os.environ.get('LONGBOARD_EXT') or os.path.join(REPO, 'refs')


def ext(name, env):
    """The checkout called NAME, or the folder in environment variable ENV."""
    return os.path.normpath(os.environ.get(env) or os.path.join(EXT, name))


WPT = ext('wpt', 'WPT_ROOT')
ICU = ext('icu', 'ICU_ROOT')
TEST262 = ext('test262', 'TEST262_ROOT')
SITECOPIES = ext('sitecopies', 'SITECOPIES')
