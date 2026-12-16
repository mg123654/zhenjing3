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

// 0x11 / 0x12 复用网格命令的 CRC32，小端 float32。
const packetCrc32 = typeof module !== "undefined" ? require("./calibration.js").crc : Grid.crc;

function pramPayload(cx,cy,half) {
  if (![cx,cy,half].every(Number.isFinite)) throw Error("请填写全部三个参数");
  if ([cx,cy].some(n=>n < -655.36 || n > 1310.70)) throw Error("场中心超出坐标范围");
  if (half<0 || Math.fround(half)>=400) throw Error("工作半幅应大于等于 0 且小于 400 mm");
  const bytes=new Uint8Array(17), v=new DataView(bytes.buffer);
  bytes[0]=1;
  [cx,cy,half].forEach((n,i)=>v.setFloat32(1+i*4,n,true));
  v.setUint32(13,packetCrc32(bytes.subarray(0,13)),true);
  return bytes;
}

function readPram(bytes) {
  if (bytes.length===1) throw Error(({2:"参数长度错误",6:"参数 CRC32 错误",7:"版本或数值无效",
    8:"请停止轨迹后再写入参数",9:"FlashDB 读写失败"})[bytes[0]] || "参数命令失败");
  const v=new DataView(bytes.buffer,bytes.byteOffset,bytes.byteLength);
  if (bytes.length!==34 || bytes[0]!==1 || bytes[1]>2 ||
      packetCrc32(bytes.subarray(0,30))!==v.getUint32(30,true)) throw Error("参数应答格式或 CRC32 错误");
  const vals=Array.from({length:7},(_,i)=>v.getFloat32(2+4*i,true));
  const [cx,cy,workHalf,zRef,angle,step,lsb]=vals;
  if (!vals.every(Number.isFinite) || zRef<=0 || angle<=0 || angle>=90 || step<=0 ||
      lsb<=0 || workHalf<0 || workHalf>=40*step) throw Error("设备参数无效");
  return {cx,cy,workHalf,zRef,angle,step,lsb,pramSource:bytes[1]};
}

function planeLimit(device) {
  const zRef=device.zRef ?? 1000;
  if (device.workHalf) return device.workHalf/zRef;
  return device.grid ? 40*(device.step ?? 10)/zRef : Math.tan((device.angle ?? 22)*Math.PI/180);
}

function pointPayload(id, xyz, device) {
  const [x, y, z] = xyz;
  if (!xyz.every(Number.isFinite) || z <= 0) throw Error("请填写有效坐标，Z 必须大于零");
  const units = [x * 50, y * 50, z * 10];
  if (units.some(n => Math.abs(n - Math.round(n)) > 1e-7)) throw Error("X / Y 步距 0.02 mm，Z 步距 0.1 mm");
  const [lo, hi] = id === 0xf0 ? [0, 65535] : [-32768, 32767];
  if (units[2] > 65535 || units.slice(0, 2).some(n => n < lo || n > hi))
    throw Error(id === 0xf0 ? "F0 要求 XY 在 0 至 1310.70，Z ≤ 6553.5" : "XY 要求 −655.36 至 655.34，Z ≤ 6553.5");
  const limit = planeLimit(device);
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
  17: {name: "读取参数表", kind: "query", hint: "读取当前生效值和来源。读取后会同步视平面和写入表单。"},
  18: {name: "写入参数表", kind: "pram", hint: "停机后写入。工作半幅按参考距离 1000 mm 填写，0 表示不限制工作幅面，仍检查表和角度边界。"},
  240: {name: "无符号目标点", kind: "point", hint: "兼容原协议，X、Y 均不可为负。"},
  241: {name: "有符号目标点", kind: "point", hint: "支持四象限坐标。应答仅确认点已入队。"}
};
if (typeof module !== "undefined") module.exports = {hex, parseHex, crc8, pack, Decoder, pointPayload, info, commands, pramPayload, readPram, planeLimit};
