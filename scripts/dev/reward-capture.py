#!/usr/bin/env python3
"""Captures the quest result screen for issue #34 comparisons.

With a quest running (quest 1036 in the issue's captures), clears it with
the Autoclear cheat over the debug port, then waits for the
saved-scene state (0x8065B2C8/0x8065B2C9) the reward frames run in and grabs a
frame with the debug port's `shot` command. While that state holds, frames are
drawn with the blend the game left published (the UI sets none of its own), so
every capture sees the same draw state and the shots are comparable.

  reward-capture.py OUT.bmp [--port 7777] [--wait SECONDS] [--settle SECONDS]
"""
import argparse
import socket
import sys
import time

SAVED = 0x8065B2C8
SAVED_STATE = 0x8065B2C9


class Port:
    def __init__(self, address):
        host, _, port = address.rpartition(':')
        self.sock = socket.create_connection((host or '127.0.0.1', int(port)), timeout=600)
        self.reader = self.sock.makefile('r')

    def __call__(self, command):
        self.sock.sendall((command + '\n').encode())
        return self.reader.readline().strip()

    def u8(self, address):
        answer = self(f'peekb {address:08x}')

        if not answer.startswith('ok '):
            raise RuntimeError(f'debug port: {answer}')
        return int(answer.split()[1], 16)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('out')
    parser.add_argument('--port', default='7777')
    parser.add_argument('--wait', type=float, default=120, help='seconds to wait for the saved-scene state')
    parser.add_argument('--settle', type=float, default=3, help='seconds after the state before capturing')
    args = parser.parse_args()
    port = Port(args.port)
    print(port('peekb 8065b2c8'), port('peekb 8065b2d7'), 'quest state before clearing', flush=True)
    print('clearing quest with Autoclear', flush=True)
    print(port('cheat Autoclear (main and subs)=Always'), flush=True)
    deadline = time.monotonic() + args.wait

    while time.monotonic() < deadline:
        saved, state = port.u8(SAVED), port.u8(SAVED_STATE)

        if saved and state:
            print(f'saved-scene state holds ({saved:#x}/{state:#x})', flush=True)
            break
        time.sleep(0.25)
    else:
        print('timed out waiting for the reward screen', file=sys.stderr)
        return 1

    time.sleep(args.settle)
    print(port(f'shot {args.out}'), flush=True)
    return 0


if __name__ == '__main__':
    sys.exit(main())
