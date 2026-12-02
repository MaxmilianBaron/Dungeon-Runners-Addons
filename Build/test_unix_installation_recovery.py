import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import uuid


REPO = Path(__file__).resolve().parents[1]
TARGET = 'Addons/Update.sh'
BEFORE = b'old updater'
AFTER = b'new updater'


def shell_body(source, delimiter):
    text = (REPO / source).read_text(encoding='utf-8')
    return text.split("<<'" + delimiter + "'\n", 1)[1].rsplit('\n' + delimiter, 1)[0]


def digest(data):
    return hashlib.sha256(data).hexdigest()


def setup(game, committed):
    identity = uuid.uuid4().hex
    backup = game / '.dr-client/android-addon-backups' / identity
    source = backup / TARGET
    source.parent.mkdir(parents=True)
    source.write_bytes(BEFORE)
    target = game / TARGET
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(AFTER)
    journal = game / '.dr-client/android-addon-install.json'
    journal.write_text(json.dumps({
        'id': identity, 'committed': committed,
        'files': [{'path': TARGET, 'before': digest(BEFORE), 'after': digest(AFTER)}],
    }), encoding='utf-8')
    return target, journal, backup


def exercise(game, recover):
    target, journal, backup = setup(game, False)
    recover(game)
    assert target.read_bytes() == BEFORE and (backup / 'restored.json').is_file() and not journal.exists()
    if sys.platform != 'win32':
        assert target.stat().st_mode & 0o100
    target, journal, backup = setup(game, True)
    recover(game)
    assert target.read_bytes() == AFTER and (backup / 'installed.json').is_file() and not journal.exists()
    target, journal, backup = setup(game, False)
    original = b'edited locally'
    target.write_bytes(original)
    try:
        recover(game)
    except RuntimeError as error:
        assert 'changed during recovery' in str(error), error
    else:
        raise AssertionError('Recovery accepted a conflicting local change.')
    assert target.read_bytes() == original and (backup / TARGET).read_bytes() == BEFORE and journal.exists()


def linux_recover(game):
    scope = {'__name__': 'addon_recovery_fixture'}
    exec(compile(shell_body('Addons/Update.sh', 'PYTHON'), 'Addons/Update.sh', 'exec'), scope)
    try:
        scope['recover_addons'](game)
    except scope['InstallError'] as error:
        raise RuntimeError(str(error)) from error


def mac_recover(game):
    code = shell_body('Addons/Update.command', 'JAVASCRIPT') + '''
function run(argv) {
    var game = argv[0];
    var work = safePath(game, '.dr-client');
    var lock = addonLock(work, 'update.lock');
    try { recoverAddons(game); }
    finally { lock.closeFile; }
}
'''
    result = subprocess.run(['/usr/bin/osascript', '-l', 'JavaScript', '-', str(game)],
                            input=code, capture_output=True, text=True, timeout=30)
    if result.returncode:
        raise RuntimeError(result.stderr)


if __name__ == '__main__':
    with tempfile.TemporaryDirectory(prefix='addon-recovery-', dir=sys.argv[1]) as directory:
        root = Path(directory).resolve()
        exercise(root / 'linux', linux_recover)
        if sys.platform == 'darwin':
            exercise(root / 'mac', mac_recover)
        print('PASS standalone addon recovery, completed commit and local-change protection.')
