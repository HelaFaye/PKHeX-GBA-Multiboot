#!/usr/bin/env python3
"""pk3broker.py -- the file broker for the GBA save editor (gba/BROKER.md).

The editor, multibooted on a GBA, finds this broker over the link port and
then offers Export (a Pokemon to a .pk3 file here) and Import (a .pk3 file
from here into a box). The broker drives a GB-Link adapter, or a gbagate
board presenting as one, in its GBA link relay mode (0x01), and keeps the
files in a folder.

    pk3broker.py FOLDER --serial /dev/ttyACM0     USB CDC (WebSerial's port)
    pk3broker.py FOLDER --ws ws://gbagate.local/gblink    gbagate over WiFi
    pk3broker.py FOLDER --usb                     the vendor interface (pyusb)

Standard library only, except --usb (pyusb) and, if present, pyserial.

The layers, each testable alone (test/test_broker.py):
  - pack/unpack: the editor's 16-byte commands (src/xfer.h);
  - Folder: the .pk3 files;
  - Broker: one command in, at most one reply out;
  - GBLink: the adapter, firmware 2.2.7 or 3.0, over any transport with
    send_cmd/send_data and that calls on_status/on_data.
"""
import argparse
import base64
import os
import re
import socket
import struct
import sys
import threading
import time

TAG = 0x504B
PAYLOAD = 9
VERSION = 1
HELLO, NAME, OPEN, READ, CREATE, SETNAME, WRITE, CLOSE = range(1, 9)
REPLY = 0x80
OK, ERR_NOFILE, ERR_RANGE, ERR_CHECK, ERR_STATE, ERR_IO = range(6)
MAX_FILE = 0x20000          # a whole save, should the editor send one
SUFFIXES = ('.pk3', '.3gpkm')


def crc8(data):
    c = 0
    for b in data:
        c ^= b
        for _ in range(8):
            c = ((c << 1) ^ 0x07) & 0xFF if c & 0x80 else (c << 1) & 0xFF
    return c


def crc32(data):
    import zlib
    return zlib.crc32(bytes(data)) & 0xFFFFFFFF


def pack(type_, seq, arg=0, payload=b''):
    payload = bytes(payload)
    assert len(payload) <= PAYLOAD
    b = bytes([arg, len(payload)]) + payload.ljust(PAYLOAD, b'\0')
    w1 = (type_ << 8 | seq) & 0xFFFF
    b += bytes([crc8(struct.pack('<HH', TAG, w1) + b)])
    return struct.pack('<HH', TAG, w1) + b


def unpack(cmd):
    """(type, seq, arg, payload) for one of ours, else None."""
    if len(cmd) != 16:
        return None
    tag, w1 = struct.unpack('<HH', cmd[:4])
    b = cmd[4:]
    if tag != TAG or b[1] > PAYLOAD or crc8(cmd[:15]) != b[11]:
        return None
    return w1 >> 8, w1 & 0xFF, b[0], bytes(b[2:2 + b[1]])


# ---- the folder ---------------------------------------------------------------

class Folder:
    def __init__(self, path):
        self.path = path
        os.makedirs(path, exist_ok=True)
        self.files = []
        self.refresh()

    def refresh(self):
        """The list the editor sees: taken at each HELLO, so indexes hold."""
        self.files = sorted((f for f in os.listdir(self.path)
                             if f.lower().endswith(SUFFIXES) and os.path.isfile(os.path.join(self.path, f))),
                            key=str.lower)
        return len(self.files)

    def read(self, i):
        with open(os.path.join(self.path, self.files[i]), 'rb') as f:
            return f.read(MAX_FILE + 1)

    @staticmethod
    def clean(name):
        """A safe file name from what the editor sent: no path, no control
        characters, a .pk3 suffix."""
        name = re.sub(r'[^A-Za-z0-9 ._()\-]', '_', name).strip(' .')
        if not name.lower().endswith('.pk3'):
            name = (name or 'pokemon') + '.pk3'
        return name[:80]

    def save(self, name, data):
        base = self.clean(name)
        stem, ext = base[:-4], base[-4:]
        k, path = 1, os.path.join(self.path, base)
        while os.path.exists(path):
            k += 1
            path = os.path.join(self.path, '%s (%d)%s' % (stem, k, ext))
        tmp = path + '.part'
        with open(tmp, 'wb') as f:
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
        os.replace(tmp, path)
        return path


# ---- the protocol ---------------------------------------------------------------

class Broker:
    """One command in, at most one reply out. A repeated command (the same
    type and sequence number as the last one: the editor sent it again or the
    relay repeated it) gets the same reply and is not done twice."""

    def __init__(self, folder, log=None):
        self.folder = folder
        self.log = log or (lambda s: None)
        self.last = None            # (type, seq) -> reply
        self.reply = None
        self.open = None            # bytes of the file being read
        self.up = None              # the file being written: dict(size, crc, name, data)
        self.saved = []             # paths written, for tests

    def handle(self, cmd):
        m = unpack(cmd)
        if m is None:
            return None
        type_, seq, arg, p = m
        if type_ & REPLY:
            return None
        if self.last == (type_, seq):
            return self.reply
        status, out = self.do(type_, arg, p)
        self.last = (type_, seq)
        self.reply = pack(type_ | REPLY, seq, status, out)
        return self.reply

    def do(self, type_, arg, p):
        u16 = struct.unpack('<H', p[:2])[0] if len(p) >= 2 else None
        u32 = struct.unpack('<I', p[:4])[0] if len(p) >= 4 else None
        if type_ == HELLO:
            n = self.folder.refresh()
            self.log('editor: hello (version %d), %d files' % (p[0] if p else 0, n))
            return OK, struct.pack('<BH', VERSION, min(n, 0xFFFF))
        if type_ == NAME:
            if u16 is None or u16 >= len(self.folder.files):
                return ERR_NOFILE, b''
            name = self.folder.files[u16].encode('ascii', 'replace')
            return OK, name[arg * PAYLOAD:(arg + 1) * PAYLOAD]
        if type_ == OPEN:
            if u16 is None or u16 >= len(self.folder.files):
                return ERR_NOFILE, b''
            try:
                data = self.folder.read(u16)
            except OSError:
                return ERR_IO, b''
            if len(data) > MAX_FILE:
                return ERR_RANGE, b''
            self.open = data
            self.log('editor: reading %s (%d bytes)' % (self.folder.files[u16], len(data)))
            return OK, struct.pack('<II', len(data), crc32(data))
        if type_ == READ:
            if self.open is None or u32 is None:
                return ERR_STATE, b''
            if u32 >= len(self.open):
                return ERR_RANGE, b''
            return OK, self.open[u32:u32 + PAYLOAD]
        if type_ == CREATE:
            if len(p) < 8:
                return ERR_STATE, b''
            size, crc = struct.unpack('<II', p[:8])
            if size > MAX_FILE:
                return ERR_RANGE, b''
            self.up = dict(size=size, crc=crc, name=bytearray(), data=bytearray(size))
            return OK, b''
        if type_ == SETNAME:
            if self.up is None or arg * PAYLOAD + len(p) > 255:
                return ERR_STATE, b''
            n = self.up['name']
            del n[arg * PAYLOAD:]
            n += b'\0' * (arg * PAYLOAD - len(n)) + p
            return OK, b''
        if type_ == WRITE:
            if self.up is None or u32 is None:
                return ERR_STATE, b''
            data = p[4:]
            if u32 + len(data) > self.up['size']:
                return ERR_RANGE, b''
            self.up['data'][u32:u32 + len(data)] = data
            return OK, b''
        if type_ == CLOSE:
            up, self.up = self.up, None
            if up is None:
                return ERR_STATE, b''
            if crc32(up['data']) != up['crc']:
                return ERR_CHECK, b''
            try:
                path = self.folder.save(up['name'].decode('ascii', 'replace'), bytes(up['data']))
            except OSError:
                return ERR_IO, b''
            self.saved.append(path)
            self.log('editor: saved %s (%d bytes)' % (path, up['size']))
            return OK, b''
        return ERR_STATE, b''


# ---- the adapter ------------------------------------------------------------------

ST_AWAIT = 0xFF02          # AwaitMode / AwaitPlayerSettings
ST_HANDSHAKE = 0xFF03
ST_CONNECTED = 0xFF05
ST_RECONNECTING = 0xFF06
ST_CLOSED = 0xFF07
ST_READY = 0xFF08
STATUS_NAMES = {ST_AWAIT: 'awaiting settings', ST_HANDSHAKE: 'handshake received', ST_CONNECTED: 'linked',
                ST_RECONNECTING: 'reconnecting', ST_CLOSED: 'closed', ST_READY: 'ready'}


class GBLink:
    """GB-Link's GBA link relay with the GBA as the parent (seat 0) and the
    adapter as its one child. 2.2.7: SetModeSlave, 16-byte commands (data
    messages of 64 bytes, 4 commands). 3.0: SetPlayerSettings, 17-byte rounds
    (the seat, then the command; up to 3 a message)."""

    def __init__(self, transport, broker, log=None, sleep=time.sleep):
        self.t = transport
        self.broker = broker
        self.log = log or (lambda s: None)
        self.sleep = sleep
        self.version = None
        self.cv = threading.Condition()
        self.statuses = []
        self.infos = []
        self.pending = []          # replies not yet sent
        self.commands = 0
        transport.on_status = self.on_status
        transport.on_data = self.on_data
        if hasattr(transport, 'start'):
            transport.start()                       # reading begins once someone listens

    @property
    def v3(self):
        return self.version is not None and self.version[0] >= 3

    def _wait(self, pred, timeout):
        end = time.time() + timeout
        with self.cv:
            while True:
                r = pred()
                if r is not None:
                    return r
                left = end - time.time()
                if left <= 0:
                    return None
                self.cv.wait(left)

    def on_status(self, word):
        if word < 0:
            self.log('adapter: the connection closed')
            return
        with self.cv:
            self.statuses.append(word)
            self.cv.notify_all()
        self.log('adapter: %s (%04X)' % (STATUS_NAMES.get(word, 'status'), word))
        if word == ST_CONNECTED:
            self.broker.last = None                 # a new link: sequence numbers may start again
        if word == ST_HANDSHAKE:
            self.t.send_cmd(bytes([0x12]))          # StartHandshake again: harmless if it was
        elif word == ST_RECONNECTING:
            threading.Thread(target=self._rearm, daemon=True).start()
        elif word == ST_CLOSED:
            threading.Thread(target=self.setup, daemon=True).start()

    def _rearm(self):
        self.sleep(0.5)            # the firmware pauses 400 ms between sections
        self.t.send_cmd(bytes([0x12]))

    def on_data(self, data):
        data = bytes(data)
        if self.version is None or (data[:1] == b'\x0f' and len(data) in (5, 6)):
            with self.cv:
                self.infos.append(data)
                self.cv.notify_all()
            return
        size = 17 if self.v3 else 16
        replies = []
        for at in range(0, len(data) - size + 1, size):
            cmd = data[at + size - 16:at + size]
            if not any(cmd):
                continue
            self.commands += 1
            r = self.broker.handle(cmd)
            if r is not None:
                replies.append(r)
        if replies:
            self.send(replies)

    def send(self, replies):
        if self.v3:
            for k in range(0, len(replies), 3):
                self.t.send_data(b''.join(b'\x01' + r for r in replies[k:k + 3]))
        else:
            for k in range(0, len(replies), 4):
                self.t.send_data(b''.join(replies[k:k + 4]).ljust(64, b'\0'))

    def setup(self, timeout=3.0):
        """Ask the firmware's version, then set the relay up. The link
        itself comes up when the editor looks for the broker."""
        self.t.send_cmd(bytes([0x01]))              # leave any mode
        self.sleep(0.05)
        self.version = None
        with self.cv:
            mark = len(self.infos)
        self.t.send_cmd(bytes([0x0F]))
        info = self._wait(lambda: next((d for d in self.infos[mark:] if d[:1] == b'\x0f'), None), timeout)
        if info is None or len(info) < 4:
            raise RuntimeError('the adapter did not say its version (GetFirmwareInfo)')
        self.version = tuple(info[1:4])
        self.log('adapter: GB-Link firmware %d.%d.%d' % self.version)
        with self.cv:
            mark = len(self.statuses)
        self.t.send_cmd(bytes([0x00, 0x01]))        # SetMode: GBA link relay
        if self._wait(lambda: True if ST_AWAIT in self.statuses[mark:] else None, timeout) is None:
            raise RuntimeError('the adapter did not take the relay mode')
        if self.v3:
            self.t.send_cmd(bytes([0x10, 2, 0]))    # two players, the GBA in seat 0
        else:
            self.t.send_cmd(bytes([0x11]))          # SetModeSlave: the GBA is the parent
        self.sleep(0.2)                             # the section is built on the firmware's thread
        self.t.send_cmd(bytes([0x12]))              # StartHandshake
        self.log('adapter: ready: open SAV in the editor to link')


# ---- transports --------------------------------------------------------------------

class Framed:
    """GB-Link's 'GB' framing (CDC and WebSocket): 47 42 ch len16 payload;
    channel 0 command, 1 data, 2 status."""

    def __init__(self):
        self.on_status = lambda w: None
        self.on_data = lambda d: None
        self.buf = bytearray()

    def frame(self, ch, body):
        return b'GB' + bytes([ch]) + struct.pack('<H', len(body)) + bytes(body)

    def feed(self, chunk):
        self.buf += chunk
        while True:
            i = self.buf.find(b'GB')
            if i < 0:
                del self.buf[:max(0, len(self.buf) - 1)]
                return
            if len(self.buf) < i + 5:
                return
            ch = self.buf[i + 2]
            n = self.buf[i + 3] | self.buf[i + 4] << 8
            if len(self.buf) < i + 5 + n:
                return
            body = bytes(self.buf[i + 5:i + 5 + n])
            del self.buf[:i + 5 + n]
            if ch == 2 and n >= 2:
                for k in range(0, n - 1, 2):
                    self.on_status(body[k] | body[k + 1] << 8)
            elif ch == 1:
                self.on_data(body)

    def send_cmd(self, body):
        self.write(self.frame(0, body))

    def send_data(self, body):
        self.write(self.frame(1, body))


class SerialTransport(Framed):
    def __init__(self, path):
        super().__init__()
        try:
            import serial  # pyserial
            self.s = serial.Serial(path, 115200, timeout=0.1)
            self.read = lambda: self.s.read(512)
            self.write = self.s.write
        except ImportError:
            import termios
            import tty
            fd = os.open(path, os.O_RDWR | os.O_NOCTTY)
            tty.setraw(fd)
            attrs = termios.tcgetattr(fd)
            attrs[6][termios.VMIN], attrs[6][termios.VTIME] = 0, 1
            termios.tcsetattr(fd, termios.TCSANOW, attrs)
            self.read = lambda: os.read(fd, 512)
            self.write = lambda b: os.write(fd, b)
        self.lock = threading.Lock()
        w = self.write
        self.write = lambda b: self._locked(w, b)

    def start(self):
        threading.Thread(target=self._reader, daemon=True).start()

    def _locked(self, w, b):
        with self.lock:
            w(b)

    def _reader(self):
        while True:
            chunk = self.read()
            if chunk:
                self.feed(chunk)


class WebSocketTransport(Framed):
    """A minimal RFC 6455 client (ws:// only): binary frames carrying the
    'GB'-framed stream, as gbagate's /gblink takes it."""

    def __init__(self, url):
        super().__init__()
        m = re.match(r'ws://([^/:]+)(?::(\d+))?(/.*)?$', url)
        if not m:
            raise ValueError('a ws:// URL, please: %s' % url)
        host, port, path = m.group(1), int(m.group(2) or 80), m.group(3) or '/'
        self.sock = socket.create_connection((host, port), timeout=10)
        key = base64.b64encode(os.urandom(16)).decode()
        self.sock.sendall(('GET %s HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n'
                           'Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n'
                           % (path, host, key)).encode())
        head = b''
        while b'\r\n\r\n' not in head:
            c = self.sock.recv(1)
            if not c:
                raise ConnectionError('no WebSocket upgrade')
            head += c
        if b' 101 ' not in head.split(b'\r\n')[0]:
            raise ConnectionError(head.split(b'\r\n')[0].decode('latin-1'))
        self.sock.settimeout(None)
        self.lock = threading.Lock()

    def start(self):
        threading.Thread(target=self._reader, daemon=True).start()

    def write(self, b):
        mask = os.urandom(4)
        n = len(b)
        hdr = bytes([0x82]) + (bytes([0x80 | n]) if n < 126 else bytes([0x80 | 126]) + struct.pack('>H', n))
        with self.lock:
            self.sock.sendall(hdr + mask + bytes(c ^ mask[i & 3] for i, c in enumerate(b)))

    def _recv(self, n):
        out = b''
        while len(out) < n:
            c = self.sock.recv(n - len(out))
            if not c:
                raise ConnectionError('closed')
            out += c
        return out

    def _reader(self):
        try:
            self._frames()
        except (ConnectionError, OSError):
            self.on_status(-1)                      # the board went away

    def _frames(self):
        while True:
            h = self._recv(2)
            n = h[1] & 0x7F
            if n == 126:
                n = struct.unpack('>H', self._recv(2))[0]
            elif n == 127:
                n = struct.unpack('>Q', self._recv(8))[0]
            mask = self._recv(4) if h[1] & 0x80 else None
            body = self._recv(n)
            if mask:
                body = bytes(c ^ mask[i & 3] for i, c in enumerate(body))
            op = h[0] & 0x0F
            if op in (1, 2, 0):
                self.feed(body)
            elif op == 8:
                return


class UsbTransport:
    """The vendor interface: EP1 OUT commands, EP1 IN status words, EP2
    OUT/IN data. Needs pyusb."""

    def __init__(self, vid=0x2FE3, pid=0x000A):
        import usb.core
        self.dev = usb.core.find(idVendor=vid, idProduct=pid)
        if self.dev is None:
            raise RuntimeError('no GB-Link on USB (%04X:%04X)' % (vid, pid))
        self.dev.set_configuration()
        self.on_status = lambda w: None
        self.on_data = lambda d: None

    def start(self):
        threading.Thread(target=self._reader, args=(0x81,), daemon=True).start()
        threading.Thread(target=self._reader, args=(0x82,), daemon=True).start()

    def _reader(self, ep):
        import usb.core
        while True:
            try:
                b = bytes(self.dev.read(ep, 64, timeout=0))
            except usb.core.USBTimeoutError:
                continue
            if ep == 0x81:
                for k in range(0, len(b) - 1, 2):
                    self.on_status(b[k] | b[k + 1] << 8)
            else:
                self.on_data(b)

    def send_cmd(self, body):
        self.dev.write(0x01, body)

    def send_data(self, body):
        self.dev.write(0x02, body)


def main(argv=None):
    ap = argparse.ArgumentParser(description='The file broker for the GBA save editor (gba/BROKER.md).')
    ap.add_argument('folder', help='where .pk3 files are kept')
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument('--serial', help='the adapter\'s CDC serial port')
    g.add_argument('--ws', help='a gbagate board\'s WebSocket, ws://host/gblink')
    g.add_argument('--usb', action='store_true', help='the adapter\'s vendor interface (pyusb)')
    a = ap.parse_args(argv)

    def log(s):
        print(time.strftime('%H:%M:%S'), s, flush=True)

    t = SerialTransport(a.serial) if a.serial else WebSocketTransport(a.ws) if a.ws else UsbTransport()
    link = GBLink(t, Broker(Folder(a.folder), log), log)
    link.setup()
    try:
        while True:
            time.sleep(1)
    except KeyboardInterrupt:
        t.send_cmd(bytes([0x01]))
    return 0


if __name__ == '__main__':
    sys.exit(main())
