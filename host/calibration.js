"use strict";
// Row-major from (-0.40,-0.40). Each node is little-endian int16 du,dv.
const Grid = (() => {
  const count = 81 * 81, batch = 13, block = 16 * batch;
  const view = b => new DataView(b.buffer, b.byteOffset, b.byteLength);
  function crc(bytes) {
    let c = 0xffffffff;
    for (const b of bytes) {
      c ^= b;
      for (let i=0; i<8; ++i) c = (c >>> 1) ^ (c & 1 ? 0xedb88320 : 0);
    }
    return (c ^ 0xffffffff) >>> 0;
  }

  function parse(input) {
    let bytes;
    if (typeof input === "string") {
      const lines = input.trim().split(/\r?\n/);
      const fields = s => s.trim().split(/\s*[,;\t]\s*|\s+/);
      const header = fields(lines[0]).join(",").toLowerCase();
      const indexed = header === "row,col,du,dv";
      const offset = indexed || header === "du,dv" ? 1 : 0;
      if (lines.length - offset !== count) throw Error("需要 6,561 行节点，当前为 "+(lines.length-offset)+" 行");
      bytes = new Uint8Array(count*4);
      const v = view(bytes), seen = new Set();
      for (let i=0; i<count; ++i) {
        const parts=fields(lines[i+offset]), line="第 "+(i+offset+1)+" 行";
        if (parts.length!==(indexed?4:2) || parts.some(s=>!/^[-+]?\d+$/.test(s)))
          throw Error(line+" 需要整数 "+(indexed?"row,col,du,dv":"du,dv"));
        const vals=parts.map(Number);
        let index=i;
        if (indexed) {
          const [row,col]=vals.splice(0,2);
          if (row<0 || col<0 || row>80 || col>80) throw Error(line+" 行列号应为 0 至 80");
          index=row*81+col;
          if (seen.has(index)) throw Error(line+" 节点重复");
          seen.add(index);
        }
        if (vals.some(n=>n < -32768 || n > 32767)) throw Error(line+" 补偿量超出 int16 范围");
        v.setInt16(index*4, vals[0], true);
        v.setInt16(index*4+2, vals[1], true);
      }
    } else {
      bytes = new Uint8Array(input);
      if (bytes.length!==count*4) throw Error("BIN 文件必须为 26,244 字节，不含文件头");
    }
    return {bytes,id:crc(bytes)};
  }

  function packet(table, index) {
    const begin = index === undefined;
    if (!begin && (!Number.isInteger(index) || index<0 || index>=count || index%batch))
      throw Error("节点起始下标无效");
    const n = begin ? 0 : Math.min(batch,count-index);
    const data = new Uint8Array(begin ? 8 : 10+4*n), v=view(data);
    v.setUint32(0,table.id,true);
    if (!begin) {
      v.setUint16(4,index,true);
      data.set(table.bytes.subarray(4*index,4*(index+n)),6);
    }
    v.setUint32(data.length-4,crc(data.subarray(0,-4)),true);
    return data;
  }

  function ack(bytes, request) {
    const v=view(bytes);
    if (bytes.length!==13 || crc(bytes.subarray(0,9))!==v.getUint32(9,true))
      throw Error("校正表应答长度或 CRC32 错误");
    if (bytes[0]) throw Error(["","载荷长度错误","数据包 CRC32 错误","请重新协商续传位置",
      "FlashDB 读写失败","整表 CRC32 不符，请重新上传","运动通道忙，请停止轨迹后重试"][bytes[0]] || "未知更新错误");
    const r=view(request), next=v.getUint16(5,true), saved=v.getUint16(7,true);
    if (request.length<8 || v.getUint32(1,true)!==r.getUint32(0,true) || next>count ||
        saved!==(next===count ? count : Math.floor(next/block)*block) ||
        (request.length===8 ? next!==saved : next!==r.getUint16(4,true)+(request.length-10)/4))
      throw Error("应答与当前文件或进度不匹配");
    return {next,saved};
  }
  return {count,parse,crc,packet,ack};
})();
if (typeof module !== "undefined") module.exports=Grid;
