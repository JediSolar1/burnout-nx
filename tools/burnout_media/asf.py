"""ASF (Advanced Systems Format) reading and writing for Burnout Revenge's movies (ovid/*.xmv).

The game's .xmv files are plain ASF: one WMV3 video stream (1280x720, 59.94 fps) and one WMA 2 audio stream, fixed
size data packets and a simple index. The H.265 movie packer (hevc_asf_pack.py) keeps every header object and the
audio stream as they are, replaces each video media object by an H.265 access unit (Annex B) and writes new data
packets and a new simple index. The game's XMedia player still sees a WMV3 stream (same stream properties and sequence
header); app/src/cpu/burnout_wmv_ffmpeg.cpp tells an H.265 access unit by its start code and decodes it with nxvideo.

Only the parts of ASF these movies use are written; reading follows the specification's general rules and refuses
what it does not handle (an error is better than a movie that plays wrong).
"""
import struct
import uuid

GUID_HEADER = uuid.UUID('75B22630-668E-11CF-A6D9-00AA0062CE6C')
GUID_DATA = uuid.UUID('75B22636-668E-11CF-A6D9-00AA0062CE6C')
GUID_FILE_PROPERTIES = uuid.UUID('8CABDCA1-A947-11CF-8EE4-00C00C205365')
GUID_STREAM_PROPERTIES = uuid.UUID('B7DC0791-A9B7-11CF-8EE6-00C00C205365')
GUID_SIMPLE_INDEX = uuid.UUID('33000890-E5B1-11CF-89F4-00A0C90349CB')
GUID_VIDEO_MEDIA = uuid.UUID('BC19EFC0-5B4D-11CF-A8FD-00805F5C442B')
GUID_AUDIO_MEDIA = uuid.UUID('F8699E40-5B4D-11CF-A8FD-00805F5C442B')


def guid(b, off=0):
    return uuid.UUID(bytes_le=bytes(b[off:off + 16]))


class AsfError(Exception):
    pass


def _read_var(b, pos, kind):
    """A field whose length type is kind (0 absent, 1 byte, 2 word, 3 dword)."""
    if kind == 0:
        return 0, pos
    if kind == 1:
        return b[pos], pos + 1
    if kind == 2:
        return struct.unpack_from('<H', b, pos)[0], pos + 2
    return struct.unpack_from('<I', b, pos)[0], pos + 4


class Payload:
    __slots__ = ('stream', 'key', 'obj', 'offset', 'repl', 'data', 'packet', 'send_time')

    def __init__(self, stream, key, obj, offset, repl, data, packet, send_time):
        self.stream, self.key, self.obj, self.offset = stream, key, obj, offset
        self.repl, self.data, self.packet, self.send_time = repl, data, packet, send_time


class MediaObject:
    """One whole media object (a video frame or an audio block) put back together from its payloads."""
    __slots__ = ('stream', 'number', 'key', 'pres_time', 'repl', 'data', 'first_packet', 'send_time')

    def __init__(self, stream, number, key, pres_time, repl, first_packet, send_time):
        self.stream, self.number, self.key, self.pres_time = stream, number, key, pres_time
        self.repl, self.data, self.first_packet, self.send_time = repl, bytearray(), first_packet, send_time


class Asf:
    def __init__(self, data):
        self.raw = data
        if guid(data) != GUID_HEADER:
            raise AsfError('not an ASF file')
        self.header_size = struct.unpack_from('<Q', data, 16)[0]
        count = struct.unpack_from('<I', data, 24)[0]
        pos = 30
        self.header_objects = []  # (guid, offset, size)
        self.streams = {}         # number -> 'video' | 'audio' | other
        self.video_extra = None
        self.fp_offset = None
        for _ in range(count):
            g, size = guid(data, pos), struct.unpack_from('<Q', data, pos + 16)[0]
            self.header_objects.append((g, pos, size))
            if g == GUID_FILE_PROPERTIES:
                self.fp_offset = pos
            elif g == GUID_STREAM_PROPERTIES:
                stype = guid(data, pos + 24)
                ts_len = struct.unpack_from('<I', data, pos + 64)[0]
                flags = struct.unpack_from('<H', data, pos + 72)[0]
                number = flags & 0x7F
                if flags & 0x8000:
                    raise AsfError('encrypted stream')
                self.streams[number] = ('video' if stype == GUID_VIDEO_MEDIA else
                                        'audio' if stype == GUID_AUDIO_MEDIA else str(stype))
                if stype == GUID_VIDEO_MEDIA:
                    ts = data[pos + 78: pos + 78 + ts_len]
                    # width, height, flags, format data size, then BITMAPINFOHEADER (40) and its extra bytes
                    self.video_size = struct.unpack_from('<II', ts, 0)
                    self.video_fourcc = bytes(ts[11 + 16: 11 + 20])
                    self.video_extra = bytes(ts[11 + 40:])
            pos += size
        if self.fp_offset is None:
            raise AsfError('no file properties object')
        fp = self.fp_offset + 24
        (self.file_size, _created, self.packet_count, self.play_duration, self.send_duration, self.preroll,
         self.fp_flags, self.min_packet, self.max_packet, self.max_bitrate) = struct.unpack_from('<QQQQQQIIII', data,
                                                                                                fp + 16)
        if self.min_packet != self.max_packet:
            raise AsfError('packets of variable size')
        self.packet_size = self.min_packet
        self.data_offset = self.header_size
        if guid(data, self.data_offset) != GUID_DATA:
            raise AsfError('no data object after the header')
        self.data_size = struct.unpack_from('<Q', data, self.data_offset + 16)[0]
        self.data_packets = struct.unpack_from('<Q', data, self.data_offset + 40)[0]
        self.packets_offset = self.data_offset + 50
        self.trailing = []  # objects after the data object (guid, offset, size)
        pos = self.data_offset + self.data_size
        while pos + 24 <= len(data):
            g, size = guid(data, pos), struct.unpack_from('<Q', data, pos + 16)[0]
            if size < 24:
                break
            self.trailing.append((g, pos, size))
            pos += size

    def packet_bytes(self, i):
        o = self.packets_offset + i * self.packet_size
        return self.raw[o:o + self.packet_size]

    def payloads(self):
        """Every payload in file order."""
        for i in range(self.data_packets):
            yield from self._packet_payloads(i)

    def packet_send_time(self, i):
        return self._parse_packet_head(self.packet_bytes(i))[1]

    def _parse_packet_head(self, b):
        pos = 0
        if b[0] & 0x80:
            ec = b[0]
            if ec & 0x60:
                raise AsfError('opaque error correction data')
            pos = 1 + (ec & 0x0F)
        ltf, pf = b[pos], b[pos + 1]
        pos += 2
        packet_len, pos = _read_var(b, pos, (ltf >> 5) & 3)
        _seq, pos = _read_var(b, pos, (ltf >> 1) & 3)
        padding, pos = _read_var(b, pos, (ltf >> 3) & 3)
        send_time, duration = struct.unpack_from('<IH', b, pos)
        pos += 6
        return pos, send_time, duration, ltf, pf, packet_len, padding

    def _packet_payloads(self, i):
        b = self.packet_bytes(i)
        pos, send_time, _dur, ltf, pf, packet_len, padding = self._parse_packet_head(b)
        if packet_len == 0:
            packet_len = self.packet_size
        end = packet_len - padding
        multiple = ltf & 1
        if multiple:
            flags = b[pos]
            pos += 1
            n, len_kind = flags & 0x3F, flags >> 6
        else:
            n, len_kind = 1, 0
        for _ in range(n):
            sn = b[pos]
            pos += 1
            obj, pos = _read_var(b, pos, (pf >> 4) & 3)
            off, pos = _read_var(b, pos, (pf >> 2) & 3)
            rlen, pos = _read_var(b, pos, pf & 3)
            if rlen == 1:
                raise AsfError('compressed payloads (packet %d)' % i)
            repl = bytes(b[pos:pos + rlen])
            pos += rlen
            if multiple:
                plen, pos = _read_var(b, pos, len_kind)
            else:
                plen = end - pos
            yield Payload(sn & 0x7F, bool(sn & 0x80), obj, off, repl, bytes(b[pos:pos + plen]), i, send_time)
            pos += plen
        if pos > end:
            raise AsfError('packet %d: payloads past the packet end' % i)

    def media_objects(self):
        """Whole media objects in the order their first byte appears in the file."""
        open_objs = {}
        out = []
        for p in self.payloads():
            key = (p.stream, p.obj)
            m = open_objs.get(key)
            if p.offset == 0 and (m is None or len(m.data) >= _obj_size(m.repl)):
                if len(p.repl) < 8:
                    raise AsfError('a payload without the media object size and time')
                m = MediaObject(p.stream, p.obj, p.key, struct.unpack_from('<I', p.repl, 4)[0], p.repl, p.packet,
                                p.send_time)
                open_objs[key] = m
                out.append(m)
            elif m is None or p.offset != len(m.data):
                raise AsfError('stream %d object %d: a fragment at %d, %d bytes expected' %
                               (p.stream, p.obj, p.offset, len(m.data) if m else -1))
            m.data += p.data
        for m in out:
            if len(m.data) != _obj_size(m.repl):
                raise AsfError('stream %d object %d: %d of %d bytes' % (m.stream, m.number, len(m.data),
                                                                       _obj_size(m.repl)))
        return out

    def simple_index(self):
        for g, off, size in self.trailing:
            if g == GUID_SIMPLE_INDEX:
                interval, max_count, count = struct.unpack_from('<QII', self.raw, off + 40)
                entries = [struct.unpack_from('<IH', self.raw, off + 56 + 6 * k) for k in range(count)]
                return interval, max_count, entries
        return None


def _obj_size(repl):
    return struct.unpack_from('<I', repl, 0)[0]


# Writing -------------------------------------------------------------------------------------------------------------

# Packets as written: error correction 0x82 00 00 (as these files have it), multiple payloads, padding length as a
# WORD, packet length absent (the file's fixed size); property flags: replicated data length BYTE, offset into the
# media object DWORD, media object number BYTE, stream number BYTE; payload lengths as WORDs.
_LTF = 0x01 | (2 << 3)
_PF = 0x01 | (3 << 2) | (1 << 4) | (1 << 6)
_HEAD = 3 + 2 + 2 + 6 + 1          # EC, flags, padding, send time + duration, payload flags
_MAX_PAYLOADS = 63


def _payload_overhead(repl_len):
    return 1 + 1 + 4 + 1 + repl_len + 2


class PacketWriter:
    def __init__(self, packet_size):
        self.size = packet_size
        self.packets = []      # [send_time, [(stream, key, obj, offset, repl, data)]]
        self._cur = None
        self._used = 0

    def _new(self, send_time):
        self._cur = [send_time, []]
        self.packets.append(self._cur)
        self._used = _HEAD

    def room(self, repl_len):
        if self._cur is None or len(self._cur[1]) >= _MAX_PAYLOADS:
            return -1
        return self.size - self._used - _payload_overhead(repl_len)

    def add_object(self, stream, key, obj, repl, data, send_time, whole=False):
        """Writes a media object, split over packets unless whole (then it starts a packet if it does not fit)."""
        pos = 0
        if self._cur is None:
            self._new(send_time)
        while pos < len(data) or (pos == 0 and not data):
            room = self.room(len(repl))
            need = len(data) - pos
            if whole and pos == 0 and room < need:
                if _HEAD + _payload_overhead(len(repl)) + need > self.size:
                    raise AsfError('an object of %d bytes does not fit in one packet' % need)
                self._new(send_time)
                continue
            if room <= 0:
                self._new(send_time)
                continue
            take = min(room, need)
            self._cur[1].append((stream, key, obj, pos, repl, data[pos:pos + take]))
            self._used += _payload_overhead(len(repl)) + take
            pos += take
            if not data:
                break

    def bytes(self, durations):
        out = bytearray()
        for (send_time, pls), dur in zip(self.packets, durations):
            b = bytearray(b'\x82\x00\x00')
            b += bytes((_LTF, _PF))
            body = bytearray()
            body.append(len(pls) | (2 << 6))
            for stream, key, obj, offset, repl, data in pls:
                body.append(stream | (0x80 if key else 0))
                body.append(obj & 0xFF)
                body += struct.pack('<I', offset)
                body.append(len(repl))
                body += repl
                body += struct.pack('<H', len(data))
                body += data
            used = len(b) + 2 + 6 + len(body)
            padding = self.size - used
            if padding < 0:
                raise AsfError('packet overflow')
            b += struct.pack('<H', padding)
            b += struct.pack('<IH', send_time, min(dur, 0xFFFF))
            b += body
            b += bytes(padding)
            assert len(b) == self.size
            out += b
        return bytes(out)
