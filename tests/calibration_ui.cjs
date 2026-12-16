// Chrome Web Serial mock. Route CMD_GRID payloads to the real C handler and KVDB.
const assert = require("node:assert/strict");
const {spawn} = require("node:child_process");
const {chromium} = require("playwright");
const Grid = require("../host/calibration.js");
const data = Array.from({length:Grid.count},(_,i)=>[Math.floor(i/81),i%81,i-3280,3280-i]);
const csv = "row,col,du,dv\n"+data.slice().reverse().join("\n");
const table = Grid.parse(csv);
assert.equal(Grid.crc(Buffer.from("123456789")),0xcbf43926);
assert.equal(Grid.parse("du,dv\n"+data.map(a=>a.slice(2)).join("\n")).id,table.id);
assert.equal(Grid.parse(table.bytes).id,table.id);
assert.throws(()=>Grid.parse(csv.replace("80,80,","80,79,")),/重复/);
assert.throws(()=>Grid.parse(csv.replace("3280","40000")),/int16/);
assert.throws(()=>Grid.parse(new Uint8Array(64)),/26,244/);
assert.throws(()=>Grid.ack(new Uint8Array(13),Grid.packet(table)),/CRC/);

(async()=>{
  const browser=await chromium.launch({channel:"chrome",headless:true});
  const card=spawn("./build/calibration_table_test.exe",["bridge"]);
  const lines=require("node:readline").createInterface({input:card.stdout})[Symbol.asyncIterator]();
  async function exchange(line) {
    card.stdin.write(line+"\n");
    for (;;) {
      const {done,value}=await lines.next();
      if(done) throw Error("Firmware mock exited");
      if(value==="RESET" || /^(?:[0-9a-f]{2})+$/.test(value)) return value;
    }
  }
  try {
    const page=await browser.newPage({viewport:{width:1280,height:820}});
    page.setDefaultTimeout(8500);
    page.on("pageerror",err=>{console.error(err);process.exitCode=1;});
    await page.exposeFunction("cardExchange",exchange);
    await page.goto(require("url").pathToFileURL(require("path").resolve("host/index.html")).href);
    await page.evaluate(()=>{
      window.historyGrid=[];
      let active=false;
      Object.defineProperty(navigator,"serial",{value:{requestPort:async()=>{
        let rx;
        return {
          open:async()=>{},close:async()=>{},
          readable:new ReadableStream({start(c){rx=c;}}),
          writable:new WritableStream({async write(data){
            const crc=document.getElementById("crc").checked;
            const [{id,body}]=new Decoder(crc).push(data);
            if(id===1) return rx.enqueue(pack(1,[1,active?3:2,0,0,0,0,0,0,0,0,0,1,2,16,17,18,240,241],crc));
            if(id===17 || id===18) {
              const reply=parseHex(await cardExchange((id===17?"P":"W")+hex(body).replaceAll(" ","")));
              return rx.enqueue(pack(id,reply,crc));
            }
            if(id!==16) throw Error("Unexpected command");
            const reply=parseHex(await cardExchange(hex(body).replaceAll(" ","")));
            const result=Grid.ack(reply,body);
            historyGrid.push(result);
            if(historyGrid.length===20) document.getElementById("gridPause").click();
            if(result.next===Grid.count) active=true;
            rx.enqueue(pack(16,reply,crc));
          }})
        };
      }}});
    });
    await page.click("#nav-grid");
    await page.setInputFiles("#gridFile",{name:"bad.csv",mimeType:"text/csv",buffer:Buffer.from("0,0")});
    await page.waitForSelector("#gridDetails.error");
    await page.setInputFiles("#gridFile",{name:"test.csv",mimeType:"text/csv",buffer:Buffer.from(csv)});
    await page.click("#connect");
    await page.click("#nav-console");
    await page.getByRole("button",{name:/0x12/}).click();
    await page.waitForFunction(()=>document.getElementById("pramX").value==="0");
    await page.fill("#pramX","12.5");
    await page.fill("#pramY","-6");
    await page.fill("#pramHalf","400");
    assert(await page.isDisabled("#send"));
    await page.fill("#pramHalf","200");
    await page.click("#send");
    await page.waitForFunction(()=>document.getElementById("pramSummary").textContent.includes("Flash 已保存"));
    await page.click("#nav-grid");
    await page.click("#gridSend");
    await page.waitForFunction(()=>document.getElementById("gridState").textContent.includes("已暂停"));
    assert.deepEqual(await page.evaluate(()=>historyGrid.at(-1)),{next:247,saved:208});
    await page.click("#connect");
    assert.equal(await exchange("RESET"),"RESET");
    await page.check("#crc");
    await page.click("#connect");
    await page.setInputFiles("#gridFile",{name:"test.bin",mimeType:"application/octet-stream",buffer:Buffer.from(table.bytes)});
    await page.click("#gridSend");
    await page.waitForFunction(()=>document.getElementById("notice").textContent.includes("已配置校正表"));
    await page.waitForFunction(()=>document.getElementById("notice").textContent.includes("参考面工作半幅 200"));
    assert.equal(await page.inputValue("#pramX"),"12.5");
    assert.equal(await page.inputValue("#pramY"),"-6");
    const frames=await page.evaluate(()=>historyGrid);
    assert.deepEqual(frames[20],{next:208,saved:208});
    assert.deepEqual(frames.at(-1),{next:6561,saved:6561});
    await page.screenshot({path:"build/grid.png",fullPage:true});
    await page.click("#gridSend");
    await page.waitForFunction(()=>!document.getElementById("gridSend").disabled);
    assert.equal(await page.evaluate(()=>historyGrid.length),frames.length+1);
    console.log("PASS CSV/BIN, Web Serial, pause, reset, resume, activation, idempotent re-upload");
  } finally {card.stdin.end();await browser.close();}
})().catch(e=>{console.error(e);process.exitCode=1;});
