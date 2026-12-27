"""build-linux.py - runs scripts/build.sh, the Linux build (roadmap task 0.12), under bash.

  python3 scripts/build-linux.py [--target candidate|src|all] [--core-dir D] [--class-dir D] [--alter-jobs N]

Written new in rdc-usb-dos (design record 0005, section 6). build.sh is held to the text
rule, ASCII with CRLF line endings (roadmap question 12), and bash reads a CR at a line's
end as part of the line. This launcher reads build.sh, checks that it is ASCII with every
line ending in CRLF, takes the CR out of each CRLF in memory, and gives bash the text with
bash -c, the arguments after it; the file is never changed and nothing is written. It
sets RDCU_REPO to this repository, which build.sh builds. Its exit code is bash's.
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)


def main(argv):
    path = os.path.join(HERE, 'build.sh')
    raw = open(path, 'rb').read()
    bad = [i for i, c in enumerate(raw) if c >= 0x80 or (c < 0x20 and c not in (9, 10, 13))]
    if bad:
        print('%s: byte %02X at offset %d is not ASCII text' % (path, raw[bad[0]], bad[0]))
        return 1
    if raw.count(b'\n') != raw.count(b'\r\n') or raw.count(b'\r') != raw.count(b'\r\n'):
        print('%s: a line does not end in CRLF' % path)
        return 1
    text = raw.replace(b'\r\n', b'\n').decode('ascii')
    env = dict(os.environ, RDCU_REPO=REPO)
    return subprocess.call(['bash', '-c', text, 'build.sh'] + argv[1:], env=env)


if __name__ == '__main__':
    sys.exit(main(sys.argv))
