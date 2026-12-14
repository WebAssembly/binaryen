import os
import sys
import lit.formats

config.name = "Binaryen lit tests"
config.test_format = lit.formats.ShTest()

config.suffixes = ['.wat', '.wast', '.test']

config.test_source_root = os.path.dirname(__file__)
config.test_exec_root = os.path.join(config.binaryen_build_root, 'out', 'test')

config.environment = dict(os.environ)

# Replace all Binaryen tools with their absolute paths
bin_dir = os.path.join(config.binaryen_build_root, 'bin')
assert(os.path.isdir(bin_dir))

for tool_file in os.listdir(bin_dir):
    tool_path = config.binaryen_build_root + '/bin/' + tool_file
    tool = tool_file[:-4] if tool_file.endswith('.exe') else tool_file
    config.substitutions.append((tool, tool_path))

# Also make the `not` and `foreach` commands available
for tool in ('not', 'foreach'):
    tool_file = config.binaryen_src_root + '/scripts/' + tool + '.py'
    python = sys.executable.replace('\\', '/')
    # Add spaces to avoid replacing every 'not' in the command (like in
    # "--strip-anNOTations"; capitalization for emphasis).
    config.substitutions.append((' ' + tool + ' ',
                                 ' ' + python + ' ' + tool_file + ' '))

if 'linux' in sys.platform:
    config.available_features.add('linux')

# Finds the given executable 'program' in PATH.
# Operates like the Unix tool 'which'.
# This is similar to script/test/shared.py, but does not use binaryen_root, and
# instead is tuned to jsvu's install dir.
def which(program):
    def is_exe(fpath):
        return os.path.isfile(fpath) and os.access(fpath, os.X_OK)
    fpath, fname = os.path.split(program)
    if fpath:
        if is_exe(program):
            return program
    else:
        # Prefer the path, or jsvu's install dir.
        paths = os.environ['PATH'].split(os.pathsep) + [
          os.path.expanduser('~/.jsvu/bin'),
        ]
        for path in paths:
            path = path.strip('"')
            exe_file = os.path.join(path, program)
            if is_exe(exe_file):
                return exe_file
            if '.' not in fname:
                if is_exe(exe_file + '.exe'):
                    return exe_file + '.exe'
                if is_exe(exe_file + '.cmd'):
                    return exe_file + '.cmd'
                if is_exe(exe_file + '.bat'):
                    return exe_file + '.bat'

# v8 may be provided by jsvu, or it may be "d8". It may also not exist at all,
# in which case the lit tests that require v8 (marked with "REQUIRES: v8") are
# skipped, unless BINARYEN_REQUIRE_V8 is set (as on CI, so that the tests cannot
# silently be skipped due to v8 installation issues).
V8 = os.environ.get('V8') or which('v8') or which('d8')
if V8:
    config.substitutions.append(('v8', V8))
    config.available_features.add('v8')
elif os.environ.get('BINARYEN_REQUIRE_V8'):
    lit_config.fatal(
        'BINARYEN_REQUIRE_V8 is set, but v8 was not found (check PATH, '
        '~/.jsvu/bin, or set V8 to the v8/d8 executable).'
    )

# Detect Puppeteer (either full `puppeteer` or `puppeteer-core` with a system
# Chrome) so browser DevTools lit tests run when available and are skipped
# otherwise.
def has_puppeteer():
    if not which('node'):
        return False
    search_dirs = [
        p for p in os.environ.get('NODE_PATH', '').split(os.pathsep) if p
    ]
    cur = config.binaryen_src_root
    while True:
        search_dirs.append(os.path.join(cur, 'node_modules'))
        parent = os.path.dirname(cur)
        if parent == cur:
            break
        cur = parent
    for d in search_dirs:
        if os.path.isdir(os.path.join(d, 'puppeteer')):
            return True
        if os.path.isdir(os.path.join(d, 'puppeteer-core')):
            chrome = (
                os.environ.get('CHROME_PATH')
                or which('google-chrome-stable')
                or which('google-chrome')
                or which('chromium')
                or which('chromium-browser')
            )
            if chrome:
                return True
    return False

if has_puppeteer():
    config.available_features.add('puppeteer')
elif os.environ.get('BINARYEN_REQUIRE_PUPPETEER'):
    lit_config.fatal(
        'BINARYEN_REQUIRE_PUPPETEER is set, but Puppeteer was not found '
        '(check NODE_PATH / CHROME_PATH).'
    )
