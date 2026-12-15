"use strict";
const hex = bytes => Array.from(bytes, b => b.toString(16).padStart(2, "0")).join(" ").toUpperCase();
const code = id => "0x" + hex([id]);

function parseHex(text) {
  const s = text.replace(/\s/g, "");
  if (!/^([0-9a-f]{2}){0,64}$/i.test(s)) throw Error("请填写完整的十六进制字节，最多 64 字节");
  return Uint8Array.from(s.match(/../g) || [], b => parseInt(b, 16));
}

function crc8(bytes) {
  let c = 0;
  for (const b of bytes) {
    c ^= b;
    for (let i = 0; i < 8; i++) c = ((c << 1) ^ (c & 128 ? 7 : 0)) & 255;
  }
  return c;
}

function pack(id, body, crc) {
  if (body.length > 64) throw Error("载荷过长");
  const data = [id, body.length, ...body];
  if (crc) data.push(crc8(data));
  return Uint8Array.of(0x55, ...data, 0xaa);
}

class Decoder {
  constructor(crc) { this.crc = crc; this.buf = []; }
  push(bytes) {
    this.buf.push(...bytes);
    const packets = [];
    while (this.buf.length) {
      if (this.buf[0] !== 0x55) { this.buf.shift(); continue; }
      if (this.buf.length < 3) break;
      const n = this.buf[2], size = 4 + n + Number(this.crc);
      if (n > 64) { this.buf.shift(); continue; }
      if (this.buf.length < size) break;
      if (this.buf[size - 1] !== 0xaa ||
          (this.crc && crc8(this.buf.slice(1, n + 3)) !== this.buf[n + 3])) {
        this.buf.shift();
        continue;
      }
      const raw = Uint8Array.from(this.buf.splice(0, size));
      packets.push({id: raw[1], body: raw.slice(3, n + 3), raw});
    }
    return packets;
  }
}

function pointPayload(id, xyz, device) {
  const [x, y, z] = xyz;
  if (!xyz.every(Number.isFinite) || z <= 0) throw Error("请填写有效坐标，Z 必须大于零");
  const units = [x * 50, y * 50, z * 10];
  if (units.some(n => Math.abs(n - Math.round(n)) > 1e-7)) throw Error("X / Y 步距 0.02 mm，Z 步距 0.1 mm");
  const [lo, hi] = id === 0xf0 ? [0, 65535] : [-32768, 32767];
  if (units[2] > 65535 || units.slice(0, 2).some(n => n < lo || n > hi))
    throw Error(id === 0xf0 ? "F0 要求 XY 在 0 至 1310.70，Z ≤ 6553.5" : "XY 要求 −655.36 至 655.34，Z ≤ 6553.5");
  const limit = device.grid ? 0.4 : Math.tan(22 * Math.PI / 180);
  if (Math.max(Math.abs(x - device.cx), Math.abs(y - device.cy)) > limit * z + 1e-9)
    throw Error("目标超出当前靶距允许的几何范围");
  const view = new DataView(new ArrayBuffer(6));
  units.forEach((n, i) => view.setUint16(i * 2, Math.round(n), true));
  return new Uint8Array(view.buffer);
}

function info(body) {
  if (body.length < 11 || body[0] !== 1) throw Error("无法识别设备信息");
  const v = new DataView(body.buffer, body.byteOffset, body.byteLength);
  const cx = v.getFloat32(2, true), cy = v.getFloat32(6, true);
  if (![cx, cy].every(Number.isFinite)) throw Error("场中心数据无效");
  return {cx, cy, grid: !!(body[1] & 1), ready: !!(body[1] & 2), ids: [...body.slice(10)]};
}

const commands = {
  0: {name: "通信回显", kind: "hex", hint: "输入十六进制载荷，返回内容应与发送内容一致。"},
  1: {name: "设备信息", kind: "query", hint: "读取场中心、校正表状态、输出状态和已注册命令。"},
  2: {name: "位置字试算", kind: "point", hint: "由控制卡计算 WX、WY，不入点队列，不驱动振镜。"},
  16: {name: "网格校正表更新", kind: "hex", hint: "请使用侧栏「校正表更新」导入文件、传输和续传。"},
  240: {name: "无符号目标点", kind: "point", hint: "兼容原协议，X、Y 均不可为负。"},
  241: {name: "有符号目标点", kind: "point", hint: "支持四象限坐标。应答仅确认点已入队。"}
};
if (typeof module !== "undefined") module.exports = {hex, parseHex, crc8, pack, Decoder, pointPayload, info, commands};
