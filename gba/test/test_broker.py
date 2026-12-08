"""test_broker.py -- tools/pk3broker.py against the editor's own link and
protocol cores (src/xfer.c, as build/libxfer.so), through a model of GB-Link's
GBA link relay in each firmware version (BROKER.md):

    python3 -I test/test_broker.py build/libxfer.so

The model is the firmware as BROKER.md describes it: SetMode, the role
command (2.2.7 SetModeSlave 0x11; 3.0 SetPlayerSettings [0x10, 2, 0]),
StartHandshake (0xD15E before it, 0xB9A0 after), LinkConnected on 0x8FFF;
then each round a checksum and 8 words; GBA commands to the host in
messages of 4 (2.2.7, 64 bytes) or 3 (3.0, the seat first), an all-zero
message not sent; host commands queued (200 deep, dropped when full) and
played one a round, zeros when there are none. It runs in one thread, the
GBA's word exchange driving it, so a test is deterministic."""
import ctypes
import os
import random
import socket
import struct
import sys
import tempfile
import threading

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'tools'))
import pk3broker as B  # noqa: E402

fails = checks = 0


def check(what, ok):
    global fails, checks
    checks += 1
    if not ok:
        fails += 1
        print('  FAIL  %s' % what)


class Adapter:
    """GB-Link in mode 0x01, as the GBA's child, and the host's transport."""

    def __init__(self, version, latency=0, lose=0.0, queue=200, seed=1):
        self.version = version
        self.v3 = version[0] >= 3
        self.on_status = lambda w: None
        self.on_data = lambda d: None
        self.mode = None
        self.section = False
        self.enabled = False
        self.state = 'idle'        # idle, handshake, rounds
        self.pos = 0
        self.tx = [0] * 8
        self.rx = [0] * 8
        self.prev_sum = 0xB9A0
        self.queue = []            # host -> GBA
        self.qmax = queue
        self.buf = []              # GBA -> host, not yet sent
        self.later = []            # (round due, callable)
        self.latency = latency
        self.lose = lose
        self.rng = random.Random(seed)
        self.round = 0
        self.statuses = []
        self.commands_seen = []
        self.dropped = 0

    # -- the host's side ----------------------------------------------------
    def status(self, w):
        self.statuses.append(w)
        self.on_status(w)

    def send_cmd(self, body):
        body = bytes(body)
        c = body[0]
        if c == 0x01:
            self.mode, self.section, self.enabled, self.state = None, False, False, 'idle'
        elif c == 0x0F:
            info = bytes([0x0F]) + bytes(self.version) + (b'\x01' if self.v3 else b'\x01\x02')
            self.on_data(info)
        elif c == 0x00 and len(body) >= 2 and body[1] == 0x01:
            self.mode = 1
            if self.v3:
                self.status(0xFF08)
            self.status(0xFF02)
            self.state = 'handshake'
        elif self.mode == 1 and not self.v3 and c == 0x11:
            self.section = True
        elif self.mode == 1 and self.v3 and c == 0x10 and len(body) >= 3:
            self.section = body[1] == 2 and body[2] == 0
        elif c == 0x12 and self.section:
            self.enabled = True

    def send_data(self, body):
        body = bytes(body)
        if self.v3:
            cmds = [body[k + 1:k + 17] for k in range(0, len(body) - 16, 17)]
        else:
            body = body.ljust(64, b'\0')
            cmds = [body[k:k + 16] for k in range(0, 64, 16)]
        for c in cmds:
            if self.rng.random() < self.lose:
                continue
            self.later.append((self.round + self.latency, lambda c=c: self._queue(c)))

    def _queue(self, c):
        if len(self.queue) < self.qmax:
            self.queue.append(list(struct.unpack('<8H', c)))
        else:
            self.dropped += 1

    # -- the GBA's side -----------------------------------------------------
    def word(self, ctx, w):
        if self.state == 'idle':
            return 0xFFFF
        if self.state == 'handshake':
            if w == 0xB9A0 and 0xFF03 not in self.statuses:
                self.status(0xFF03)
            if w == 0x8FFF and self.enabled:
                self.state, self.pos, self.prev_sum = 'rounds', 0, 0xB9A0
                self.status(0xFF05)
                return 0xB9A0
            return 0xB9A0 if self.enabled else 0xD15E
        if self.pos == 0:
            self.round += 1
            due = [f for r, f in self.later if r <= self.round]
            self.later = [(r, f) for r, f in self.later if r > self.round]
            for f in due:
                f()
            self.tx = self.queue.pop(0) if self.queue else [0] * 8
            self.pos = 1
            return self.prev_sum
        i = self.pos - 1
        self.rx[i] = w
        r = self.tx[i]
        self.pos += 1
        if self.pos == 9:
            self.pos = 0
            self.prev_sum = sum(self.rx + self.tx) & 0xFFFF
            self.buf.append(struct.pack('<8H', *self.rx))
            self.commands_seen.append(bytes(self.buf[-1]))
            if len(self.buf) == (3 if self.v3 else 4):
                self._flush()
        return r

    def _flush(self):
        cmds, self.buf = self.buf, []
        if not any(any(c) for c in cmds):
            return
        if self.rng.random() < self.lose:
            return
        msg = b''.join((b'\x00' + c if self.v3 else c) for c in cmds)
        self.later.append((self.round + self.latency, lambda: self.on_data(msg)))


WORD_FN = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_void_p, ctypes.c_uint16)


class Editor:
    """The editor's src/xfer.c, through test/xfer_shim.c."""

    def __init__(self, lib, adapter, resend=12, give_up=600):
        self.lib = lib
        self.fn = WORD_FN(adapter.word)          # kept: ctypes must not free it
        lib.shim_init(self.fn, resend, give_up)

    def connect(self, tries=18):
        return self.lib.shim_connect(tries)

    def hello(self):
        v, n = ctypes.c_uint8(), ctypes.c_uint16()
        r = self.lib.shim_hello(ctypes.byref(v), ctypes.byref(n))
        return r, v.value, n.value

    def name(self, i, cap=64):
        out = ctypes.create_string_buffer(cap)
        r = self.lib.shim_name(i, out, cap)
        return r, out.value.decode('ascii')

    def get(self, i, cap=256):
        buf = (ctypes.c_uint8 * cap)()
        n = ctypes.c_uint32()
        r = self.lib.shim_get(i, buf, cap, ctypes.byref(n))
        return r, bytes(buf[:n.value])

    def put(self, name, data):
        return self.lib.shim_put(name.encode('ascii'), bytes(data), len(data))


def session(lib, version, latency=0, lose=0.0, queue=200, seed=1):
    d = tempfile.mkdtemp(prefix='pk3broker-')
    a = Adapter(version, latency, lose, queue, seed)
    log = []
    broker = B.Broker(B.Folder(d), log.append)
    link = B.GBLink(a, broker, log.append, sleep=lambda s: None)
    return d, a, broker, link, Editor(lib, a)


def sample_pk3(seed):
    b = bytearray((k * 37 + seed) & 0xFF for k in range(80))
    return bytes(b)


def test_protocol(lib):
    print('protocol: the same bytes as src/xfer.c')
    out = (ctypes.c_uint16 * 8)()
    for type_, seq, arg, p in [(1, 1, 0, b'\x01'), (0x87, 0xFE, 3, bytes(range(9))), (6, 0, 255, b'')]:
        lib.shim_pack(type_, seq, arg, p, len(p), out)
        c = struct.pack('<8H', *out)
        check('pack %02X/%02X matches the C' % (type_, seq), c == B.pack(type_, seq, arg, p))
        check('unpack %02X/%02X' % (type_, seq), B.unpack(c) == (type_, seq, arg, p))
    c = bytearray(B.pack(7, 9, 0, b'abcde'))
    bad = 0
    for k in range(2, 16):
        for bit in range(8):
            c[k] ^= 1 << bit
            bad += B.unpack(bytes(c)) is not None
            c[k] ^= 1 << bit
    check('every flipped bit after the tag is refused (%d not)' % bad, bad == 0)
    check('CRC-32 check value', B.crc32(b'123456789') == 0xCBF43926)


def test_broker_alone():
    print('broker: its rules, no link')
    d = tempfile.mkdtemp(prefix='pk3broker-')
    br = B.Broker(B.Folder(d))

    def call(type_, seq, arg=0, p=b''):
        return B.unpack(br.handle(B.pack(type_, seq, arg, p)))

    check('a reply is never answered', br.handle(B.pack(B.HELLO | B.REPLY, 1)) is None)
    check('nor a command without the tag', br.handle(b'\0' * 16) is None)
    check('hello: version, no files', call(B.HELLO, 1, 0, b'\x01')[2:] == (B.OK, b'\x01\x00\x00'))
    check('reading before opening', call(B.READ, 2, 0, b'\0\0\0\0')[2] == B.ERR_STATE)
    check('writing before creating', call(B.WRITE, 3, 0, b'\0\0\0\0ab')[2] == B.ERR_STATE)
    check('too big a file', call(B.CREATE, 4, 0, struct.pack('<II', B.MAX_FILE + 1, 0))[2] == B.ERR_RANGE)
    data = b'hello, world'
    check('create', call(B.CREATE, 5, 0, struct.pack('<II', len(data), B.crc32(data)))[2] == B.OK)
    check('a name with a path in it', call(B.SETNAME, 6, 0, b'../../etc')[2] == B.OK)
    check('its second part', call(B.SETNAME, 7, 1, b'/passwd')[2] == B.OK)
    check('write past the end', call(B.WRITE, 8, 0, struct.pack('<I', 10) + b'abcde')[2] == B.ERR_RANGE)
    check('write', call(B.WRITE, 9, 0, struct.pack('<I', 0) + data[:5])[2] == B.OK)
    # a repeat (same type and seq) is answered again, not done again
    check('a repeated write: the same reply', call(B.WRITE, 9, 0, struct.pack('<I', 0) + b'XXXXX')[2] == B.OK)
    check('... and not written twice', bytes(br.up['data'][:5]) == data[:5])
    call(B.WRITE, 10, 0, struct.pack('<I', 5) + data[5:10])
    call(B.WRITE, 11, 0, struct.pack('<I', 10) + data[10:])
    check('close: kept', call(B.CLOSE, 12)[2] == B.OK and len(br.saved) == 1)
    path = br.saved[0]
    check('the name cleaned, inside the folder: %s' % os.path.basename(path),
          os.path.dirname(path) == d and '/' not in os.path.basename(path) and path.endswith('.pk3'))
    check('the bytes', open(path, 'rb').read() == data)
    # damaged: the CRC does not match
    call(B.CREATE, 13, 0, struct.pack('<II', 3, 0))
    call(B.WRITE, 14, 0, struct.pack('<I', 0) + b'abc')
    check('a damaged file is not kept', call(B.CLOSE, 15)[2] == B.ERR_CHECK and len(br.saved) == 1)
    check('no partial file left', not [f for f in os.listdir(d) if f.endswith('.part')])
    # the same name again: not overwritten
    for s, (t, a_, p) in enumerate([(B.CREATE, 0, struct.pack('<II', 1, B.crc32(b'z'))),
                                    (B.SETNAME, 0, b'../../etc'), (B.SETNAME, 1, b'/passwd'),
                                    (B.WRITE, 0, b'\0\0\0\0z'), (B.CLOSE, 0, b'')]):
        call(t, 20 + s, a_, p)
    check('the same name again: a second file', len(br.saved) == 2 and br.saved[1] != br.saved[0]
          and open(br.saved[0], 'rb').read() == data)
    # listing: only .pk3 (and .3gpkm), sorted, taken at hello
    open(os.path.join(d, 'notes.txt'), 'w').write('x')
    open(os.path.join(d, 'a.PK3'), 'wb').write(b'q' * 80)
    r = call(B.HELLO, 30, 0, b'\x01')
    check('hello counts .pk3 files only (%d)' % r[3][1], r[3][1] == 3)
    names = [call(B.NAME, 31 + k, 0, struct.pack('<H', k))[3] for k in range(3)]
    check('sorted, case-blind: %s' % names, names == sorted(names, key=bytes.lower) and b'a.PK3' in names)
    check('a name past the list', call(B.NAME, 34, 0, b'\x09\0')[2] == B.ERR_NOFILE)
    i = names.index(b'a.PK3')
    check('open', call(B.OPEN, 33, 0, struct.pack('<H', i))[3] == struct.pack('<II', 80, B.crc32(b'q' * 80)))
    check('read past the end', call(B.READ, 34, 0, struct.pack('<I', 80))[2] == B.ERR_RANGE)
    check('read the last bytes', call(B.READ, 35, 0, struct.pack('<I', 76))[3] == b'qqqq')


def test_framing():
    print('transports: GB framing')
    f = B.Framed()
    st, da = [], []
    f.on_status, f.on_data = st.append, da.append
    stream = b'junkG' + f.frame(2, b'\x05\xff') + f.frame(1, b'abc') + f.frame(2, b'\x02\xff\x03\xff')
    for k in range(0, len(stream), 3):
        f.feed(stream[k:k + 3])
    check('status words and data, fed in pieces (%s %s)' % (st, da),
          st == [0xFF05, 0xFF02, 0xFF03] and da == [b'abc'])
    check('a command frame', f.frame(0, b'\x00\x01') == b'GB\x00\x02\x00\x00\x01')


def test_websocket():
    print('transports: the WebSocket client')
    srv = socket.socket()
    srv.bind(('127.0.0.1', 0))
    srv.listen(1)
    port = srv.getsockname()[1]
    got = {}

    def serve():
        c, _ = srv.accept()
        head = b''
        while b'\r\n\r\n' not in head:
            head += c.recv(1)
        got['head'] = head
        c.sendall(b'HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n'
                  b'Sec-WebSocket-Accept: x\r\n\r\n')
        frame = B.Framed().frame(2, b'\x08\xff')
        c.sendall(bytes([0x82, len(frame)]) + frame)
        h = c.recv(2)
        n = h[1] & 0x7F
        mask = c.recv(4)
        body = b''
        while len(body) < n:
            body += c.recv(n - len(body))
        got['body'] = bytes(b ^ mask[i & 3] for i, b in enumerate(body))
        got['masked'] = bool(h[1] & 0x80)
        c.close()

    t = threading.Thread(target=serve, daemon=True)
    t.start()
    ws = B.WebSocketTransport('ws://127.0.0.1:%d/gblink' % port)
    ev = threading.Event()
    st = []
    ws.on_status = lambda w: (st.append(w), w < 0 and ev.set())
    ws.start()
    ws.send_cmd(b'\x0f')
    t.join(5)
    ev.wait(5)
    check('the upgrade asks for /gblink', got.get('head', b'').startswith(b'GET /gblink HTTP/1.1'))
    check('a status word arrives, then the close (%s)' % st, st == [0xFF08, -1])
    check('a command goes out masked, framed', got.get('masked') and got.get('body') == b'GB\x00\x01\x00\x0f')


def test_session(lib, version, latency=0, lose=0.0, queue=200, seed=1):
    what = '%d.%d.%d' % version + (', %d rounds late' % latency if latency else '') + \
        (', %d%% lost' % int(lose * 100) if lose else '') + (', queue %d' % queue if queue != 200 else '')
    print('end to end: GB-Link %s' % what)
    d, a, broker, link, ed = session(lib, version, latency, lose, queue, seed)
    check('%s: before setup the editor finds no adapter' % what, ed.connect() == 0)
    link.setup()
    check('%s: the broker read the version' % what, link.version == version)
    check('%s: linked' % what, ed.connect() == 1 and 0xFF05 in a.statuses)
    r, v, n = ed.hello()
    check('%s: hello (%d, v%d, %d files)' % (what, r, v, n), r == B.OK and v == 1 and n == 0)
    pk = sample_pk3(5)
    r = ed.put('ZIGZAGOON 1A2B3C4D.pk3', pk)
    check('%s: export (%d)' % (what, r), r == B.OK)
    check('%s: the file in the folder' % what, os.listdir(d) == ['ZIGZAGOON 1A2B3C4D.pk3']
          and open(os.path.join(d, 'ZIGZAGOON 1A2B3C4D.pk3'), 'rb').read() == pk)
    other = sample_pk3(9) + bytes(20)                 # a party-sized one, from elsewhere
    open(os.path.join(d, 'A from PKHeX.pk3'), 'wb').write(other)
    r, v, n = ed.hello()
    check('%s: hello sees both (%d)' % (what, n), r == B.OK and n == 2)
    r, name = ed.name(0)
    check('%s: name 0 "%s"' % (what, name), r == B.OK and name == 'A from PKHeX.pk3')
    r, name = ed.name(1)
    check('%s: name 1 "%s"' % (what, name), r == B.OK and name == 'ZIGZAGOON 1A2B3C4D.pk3')
    r, data = ed.get(0)
    check('%s: import 100 bytes (%d, %d)' % (what, r, len(data)), r == B.OK and data == other)
    r, data = ed.get(1)
    check('%s: import ours back' % what, r == B.OK and data == pk)
    r, data = ed.get(0, cap=80)
    check('%s: into too small a buffer: refused (%d)' % (what, r), r == B.ERR_RANGE)
    check('%s: checksums all good (%d bad)' % (what, lib.shim_bad()), lib.shim_bad() == 0)
    rounds = lib.shim_rounds()
    print('    %d rounds (%.1f s at a round a frame), %d commands relayed, %d replies dropped'
          % (rounds, rounds / 59.73, len([c for c in a.commands_seen if any(c)]), a.dropped))
    return rounds


def main(argv):
    lib = ctypes.CDLL(os.path.abspath(argv[1]))
    lib.shim_init.argtypes = [WORD_FN, ctypes.c_int, ctypes.c_int]
    lib.shim_rounds.restype = lib.shim_bad.restype = ctypes.c_uint32
    test_protocol(lib)
    test_broker_alone()
    test_framing()
    test_websocket()
    for version in [(2, 2, 7), (3, 0, 0)]:
        test_session(lib, version)
        test_session(lib, version, latency=6)
        test_session(lib, version, latency=3, lose=0.15, seed=4)
        test_session(lib, version, latency=2, queue=2, seed=2)
    print('test_broker: %d checks, %s' % (checks, 'all passed' if not fails else '%d FAILED' % fails))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
