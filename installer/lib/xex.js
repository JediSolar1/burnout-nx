// burnout-nx-installer: the title id and version in an Xbox 360 executable's header (XEX2), so the page can say which
// game or edition a refused default.xex is. Big endian: "XEX2", u32 module flags, u32 PE offset, u32 reserved,
// u32 security info offset, u32 optional header count, then { u32 key, u32 value } per optional header. Key
// 0x00040006 is the execution info (value: its offset): u32 media id, u32 version, u32 base version, u32 title id,
// u8 platform, u8 executable type, u8 disc number, u8 disc count. A version is 4 bits major, 4 minor, 16 build,
// 8 QFE.

export function xexInfo(bytes) {
  if (bytes.length < 24) return null;
  const v = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const magic = String.fromCharCode(bytes[0], bytes[1], bytes[2], bytes[3]);
  if (magic !== 'XEX2') return { magic };
  const count = v.getUint32(20);
  for (let i = 0; i < Math.min(count, 64); i++) {
    const at = 24 + i * 8;
    if (at + 8 > bytes.length) break;
    const key = v.getUint32(at), value = v.getUint32(at + 4);
    if (key !== 0x00040006) continue;
    if (value + 24 > bytes.length) return { magic };
    const version = v.getUint32(value + 4);
    return {
      magic,
      titleId: v.getUint32(value + 12).toString(16).toUpperCase().padStart(8, '0'),
      version: `${version >>> 28}.${(version >>> 24) & 15}.${(version >>> 8) & 0xffff}.${version & 0xff}`,
      disc: `${bytes[value + 18]} of ${bytes[value + 19]}`,
    };
  }
  return { magic };
}
