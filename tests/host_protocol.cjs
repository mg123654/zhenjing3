const assert = require("node:assert/strict");
const {parseHex, hex, pack, pointPayload, Decoder, info, crc8, pramPayload, readPram, planeLimit} = require("../host/protocol.js");
const d = info(parseHex("01 00 00 00 00 00 00 00 00 00 00 01 02 F0 F1"));
assert.deepEqual(d.ids,[0,1,2,240,241]);
assert.equal(hex(pointPayload(241,[-240,0,800],d)), "20 D1 00 00 40 1F");
assert.equal(hex(pointPayload(240,[240,0,800],d)), "E0 2E 00 00 40 1F");
assert.throws(()=>pointPayload(240,[-1,0,800],d));
assert.throws(()=>pointPayload(241,[0,0,0],d));
assert.throws(()=>pointPayload(241,[405,0,1000],d));
assert.throws(()=>pointPayload(241,[0,.01,1000],d));
assert.throws(()=>parseHex("A0 B"));
assert.equal(crc8(Buffer.from("123456789")), 0xf4);
assert.equal(hex(pramPayload(12.5,-6,200)), "01 00 00 48 41 00 00 C0 C0 00 00 48 43 5F EC EE B9");
assert.throws(()=>pramPayload(0,0,400));
assert.throws(()=>pramPayload(NaN,0,0));
assert.throws(()=>readPram(new Uint8Array(34)),/CRC32/);
const limited={...d,cx:12.5,cy:-6,zRef:1000,workHalf:200};
assert.equal(planeLimit(limited),0.2);
assert.doesNotThrow(()=>pointPayload(241,[112.5,-6,500],limited));
assert.throws(()=>pointPayload(241,[112.52,-6,500],limited));
assert.doesNotThrow(()=>pointPayload(241,[112.52,-6,1000],limited));
for(const crc of [false,true]){
  const decoder = new Decoder(crc);
  const frame = pack(0,[85,170,255],crc);
  const bad = pack(0,[1],crc);
  bad[4] ^= 1; // CRC byte when enabled, otherwise the tail
  assert.equal(decoder.push([0,1,...bad,...frame.slice(0,3)]).length,0);
  const packets = decoder.push([...frame.slice(3),...pack(241,[],crc)]);
  assert.deepEqual(packets.map(p=>[p.id,hex(p.body)]),[[0,"55 AA FF"],[241,""]]);
}
console.log("PASS protocol, coordinate limits, CRC and frame recovery");
