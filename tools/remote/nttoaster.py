#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
r"""nttoaster.py - drive NT-Toaster over its remote port, the way an ARexx script drove the Toaster.

Start NT-Toaster with the port open (nt-toaster --remote 2323, or remote_port=2323 in nt-toaster.ini),
then from Python:

    from nttoaster import Toaster
    t = Toaster()                      # 127.0.0.1:2323
    t.grid('A31'); t.auto()            # the Switcher's own verbs ...
    t.main(2); t.preview(3); t.take()
    print(t.stat('MAIN'), t.stat('TEXT'))
    t.wait(60)                         # 60 frames after the last FRES
    t('IN', 3, r'C:\clips\intro.mp4')  # ... and NT-Toaster's: any verb, any arguments
    t.put('logo.png', 'framestores/017.png')   # a picture becomes framestore 017
    t.fmld(17); t.main('DV1')
    open('now.png', 'wb').write(t.get('program.png'))

or from a shell:

    nttoaster.py GRID A31                 nttoaster.py STAT MAIN
    nttoaster.py get program.png now.png  nttoaster.py put logo.png framestores/017.png
    nttoaster.py dir framestores          nttoaster.py help
    nttoaster.py --tm GRID,A31            (send it in the 1991 ToastMaster framing: ESC ... GS)

Options: --host H --port P (default 127.0.0.1 2323), --serial COMn[:baud] (needs pyserial) for a real
serial link, --tm to speak the ToastMaster framing instead of plain lines.

Protocol (see REMOTE.md): one command per line, words separated by blanks or commas, "quotes" group;
answers "OK", "OK text" or "ERR reason"; a file or listing comes as "OK <bytes>" followed by the bytes.
The port greets with "ToastMaster> " (the 1991 banner), which this module swallows.
"""
import socket
import sys

ESC, GS, SUB, EM, FS, ACK, NAK = 0x1B, 0x1D, 0x1A, 0x19, 0x1C, 0x06, 0x15


class ToasterError(Exception):
    pass


class _Serial:
    """A COM port with the socket methods this module uses (pyserial)."""
    def __init__(self, spec):
        import serial
        name, _, baud = spec.partition(':')
        self.s = serial.Serial(name, int(baud or 9600), timeout=30)
    def sendall(self, b): self.s.write(b)
    def recv(self, n):
        b = self.s.read(1)
        if self.s.in_waiting: b += self.s.read(min(n - 1, self.s.in_waiting))
        return b
    def settimeout(self, t): self.s.timeout = t
    def close(self): self.s.close()


class Toaster:
    def __init__(self, host='127.0.0.1', port=2323, serial=None, tm=False, timeout=30):
        if serial:
            self.s = _Serial(serial)
        else:
            self.s = socket.create_connection((host, port), timeout=timeout)
        self.s.settimeout(timeout)
        self.tm = tm
        self.buf = b''
        self._swallow_prompt()

    # -- the wire --------------------------------------------------------
    def _fill(self):
        d = self.s.recv(65536)
        if not d:
            raise ToasterError('connection closed')
        self.buf += d

    def _swallow_prompt(self):
        try:
            self.s.settimeout(2)
            while not self.buf.endswith(b'ToastMaster> '):
                self._fill()
        except (socket.timeout, OSError):
            pass
        self.buf = b''
        self.s.settimeout(30)

    def _line(self):
        while b'\n' not in self.buf:
            self._fill()
        line, self.buf = self.buf.split(b'\n', 1)
        return line.rstrip(b'\r').decode('latin-1')

    def _bytes(self, n):
        while len(self.buf) < n:
            self._fill()
        d, self.buf = self.buf[:n], self.buf[n:]
        return d

    def _until(self, stop):
        while stop not in self.buf:
            self._fill()
        d, self.buf = self.buf.split(stop, 1)
        return d

    @staticmethod
    def _word(a):
        a = str(a)
        return '"%s"' % a if (' ' in a or ',' in a) and not a.startswith('"') else a

    def __call__(self, verb, *args):
        """Send a command; return its result text ('' when there is none) or bytes (a file). Raises ToasterError."""
        if self.tm:
            return self._tm_call(verb, *args)
        self.s.sendall((' '.join([verb] + [self._word(a) for a in args]) + '\r\n').encode('latin-1'))
        self.buf = self.buf.replace(b'ToastMaster> ', b'')
        reply = self._line()
        if reply.startswith('ERR'):
            raise ToasterError(reply[4:])
        if not reply.startswith('OK'):
            raise ToasterError('unexpected reply: ' + reply)
        text = reply[3:]
        if verb.upper() in ('GET', 'DIR', 'LS', 'TYPE', 'CAT', 'HELP', '?') and text.isdigit():
            return self._bytes(int(text))
        return text

    def _tm_call(self, verb, *args):
        """The 1991 framing: ESC verb,arg,arg GS -> ESC [result] ACK | ESC NAK."""
        self.s.sendall(bytes([ESC]) + ','.join([verb] + [str(a) for a in args]).encode('latin-1') + bytes([GS]))
        self.buf = self.buf.replace(b'ToastMaster> ', b'')
        self._until(bytes([ESC]))
        result = bytearray()
        while True:
            c = self._bytes(1)[0]
            if c == ACK:
                return result.decode('latin-1')
            if c == NAK:
                raise ToasterError('NAK')
            result.append(c)

    def host(self, line):
        """A ToastMaster host command (SUB ... EM): 'dir', 'pwd', 'cd x', 'get name', 'dos dir' ... Returns what came back before the next prompt."""
        self.s.sendall(bytes([SUB]) + line.encode('latin-1') + bytes([EM]))
        return self._until(b'ToastMaster> ')

    # -- the Switcher's verbs ---------------------------------------------
    def grid(self, cell): return self('GRID', cell)
    def auto(self): return self('AUTO')
    def take(self): return self('TAKE')
    def tbar(self, level): return self('TBAR', int(level))
    def speed(self, s): return self({'S': 'SLOW', 'M': 'MEDM', 'F': 'FAST'}[s[0].upper()])
    def freeze(self): return self('FREZ')
    def main(self, src): return self('M' + self._src(src))
    def preview(self, src): return self('P' + self._src(src))
    def stat(self, what): return self('STAT', what)
    def wait(self, frames): return self('WAIT', int(frames))
    def fres(self): return self('FRES')
    def fmld(self, n, bank=1): return self('FMLD', n, bank)
    def fmsv(self, n, name='', bank=1): return self('FMSV', n, name, bank)
    def card(self, which): return self('CARD', which)
    def input(self, n, source): return self('IN', n, source)
    @staticmethod
    def _src(s):
        s = str(s).upper()
        return '%03d' % int(s) if s.isdigit() else s

    # -- files ------------------------------------------------------------
    def put(self, local, remote):
        data = open(local, 'rb').read()
        self.s.sendall(('PUT %s %d\r\n' % (self._word(remote), len(data))).encode('latin-1') + data)
        self.buf = self.buf.replace(b'ToastMaster> ', b'')
        reply = self._line()
        if not reply.startswith('OK'):
            raise ToasterError(reply[4:])
        return reply[3:]
    def get(self, remote): return self('GET', remote)
    def dir(self, path=''): return self('DIR', path).decode('latin-1') if path else self('DIR').decode('latin-1')
    def close(self): self.s.close()


def main(argv):
    host, port, serial, tm = '127.0.0.1', 2323, None, False
    while argv and argv[0].startswith('--'):
        opt = argv.pop(0)
        if opt == '--host': host = argv.pop(0)
        elif opt == '--port': port = int(argv.pop(0))
        elif opt == '--serial': serial = argv.pop(0)
        elif opt == '--tm': tm = True
        else: sys.exit('unknown option ' + opt)
    if not argv:
        print(__doc__); return 0
    t = Toaster(host, port, serial, tm)
    verb = argv[0].lower()
    try:
        if verb == 'get' and len(argv) >= 2:
            data = t.get(argv[1])
            if len(argv) > 2:
                open(argv[2], 'wb').write(data); print('%d bytes -> %s' % (len(data), argv[2]))
            else:
                sys.stdout.buffer.write(data)
        elif verb == 'put' and len(argv) >= 3:
            print(t.put(argv[1], argv[2]))
        elif verb == 'host' and len(argv) >= 2:
            sys.stdout.buffer.write(t.host(' '.join(argv[1:])))
        else:
            r = t(*argv) if not tm else t._tm_call(*(','.join(argv).split(',')))
            if isinstance(r, bytes): sys.stdout.buffer.write(r)
            elif r: print(r)
            else: print('OK')
    except ToasterError as e:
        print('ERR', e); return 1
    finally:
        t.close()
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
