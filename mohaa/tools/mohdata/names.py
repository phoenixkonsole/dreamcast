"""The names in a log of mohgame, for m3l3.txt.

    mohgame 60 +set dedicated 1 +set fs_debug 1 ... +map m3l3 | python3 -m mohdata.names > m3l3.txt"""
import re
import sys


def shorten(log):
    lines = re.findall(r'FS_FOpenFileRead: .+? \(found|FS_FOpenFileRead: \S+\.(?:tik|txt) |^\[(?:mesh|skin)\] .+$', log, re.M)
    return '\n'.join(dict.fromkeys(line.rstrip('\r') for line in lines)) + '\n'


if __name__ == '__main__':
    sys.stdout.reconfigure(encoding='latin1')
    print(end=shorten(open(0, encoding='latin1').read()))
