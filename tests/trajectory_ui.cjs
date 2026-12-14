// Run from project root with Playwright and Chrome. Uses an in-memory serial port only.
const {chromium}=require("playwright");
const assert=require("node:assert/strict");
(async()=>{
 const browser=await chromium.launch({channel:"chrome",headless:true});
 try {
  const p=await browser.newPage({viewport:{width:1280,height:920}});
  p.setDefaultTimeout(3500);
  p.on("pageerror",e=>{console.error(e);process.exitCode=1;});
  await p.goto(require("url").pathToFileURL(require("path").resolve("host/index.html")).href);
  await p.evaluate(()=>{
    window.sent=[];
    let rx;
    Object.defineProperty(navigator,"serial",{value:{requestPort:async()=>({
      open:async()=>{},close:async()=>{},
      readable:new ReadableStream({start(c){rx=c;}}),
      writable:new WritableStream({write(data){
        if(data[1]===241) sent.push(hex(data));
        const body=data[1]===1?[1,2,0,0,0,0,0,0,0,0,0,1,2,240,241]:window.full?[3]:[];
        const reply=pack(data[1],body,false);
        setTimeout(()=>rx.enqueue(reply),window.delay||2);
      }})
    })}});
  });
  await p.click("#path");
  await p.click("#plane");
  assert.match(await p.inputValue("#vertices"),/0.00, 0.00/);
  await p.click("#undo");
  await p.click("#connect");
  await p.waitForSelector("#log .rx");
  await p.fill("#vertices","0,0\n405,0");
  assert(await p.isDisabled("#startPath"));
  await p.setInputFiles("#pathFile",{name:"shape.csv",mimeType:"text/csv",buffer:Buffer.from("X,Y\n-200,-100\n0,200\n200,-100")});
  await p.waitForFunction(()=>document.getElementById("vertices").value.startsWith("X,Y"));
  await p.check("#closed");
  await p.fill("#step","10");
  await p.screenshot({path:"build/trajectory.png",fullPage:true});
  await p.uncheck("#closed");
  await p.fill("#vertices","0,0\n20,0\n20,-10");
  await p.click("#startPath");
  await p.waitForFunction(()=>document.querySelector("#pathStatus").textContent.includes("发送完成"));
  assert.deepEqual(await p.evaluate(()=>sent),[
    "55 F1 06 00 00 00 00 10 27 AA","55 F1 06 F4 01 00 00 10 27 AA",
    "55 F1 06 E8 03 00 00 10 27 AA","55 F1 06 E8 03 0C FE 10 27 AA"]);
  await p.evaluate(()=>window.full=true);
  await p.click("#startPath");
  await p.waitForFunction(()=>document.querySelector("#pathStatus").textContent.includes("已满"));
  assert.equal(await p.evaluate(()=>sent.length),5);
  await p.evaluate(()=>{window.full=false;window.delay=200});
  await p.click("#startPath");
  await p.click("#stopPath");
  await p.waitForFunction(()=>!document.getElementById("startPath").disabled);
  assert.equal(await p.evaluate(()=>sent.length),6);
  await p.click("#startPath");
  await p.click("#nav-console");
  await p.waitForFunction(()=>!document.getElementById("sync").disabled);
  assert.equal(await p.evaluate(()=>sent.length),7);
  await p.evaluate(()=>window.delay=2);
  await p.click("#nav-move");
  await p.selectOption("#shape","circle");
  await p.fill("#radius","405");
  assert(await p.isDisabled("#startPath"));
  await p.click("#plane");
  const box=await p.locator("#plane").boundingBox();
  await p.mouse.click(box.x+box.width/2+50,box.y+box.height/2);
  assert(Number(await p.inputValue("#radius"))>0 && Number(await p.inputValue("#radius"))<405);
  await p.fill("#radius","150");
  await p.check("#repeat");
  await p.screenshot({path:"build/circle.png",fullPage:true});
  await p.fill("#radius","10");
  await p.fill("#samples","8");
  await p.fill("#hz","50");
  await p.selectOption("#direction","cw");
  await p.evaluate(()=>sent.length=0);
  await p.click("#startPath");
  await p.waitForFunction(()=>sent.length>=18);
  await p.keyboard.press("Escape");
  await p.waitForFunction(()=>!document.getElementById("startPath").disabled);
  const packets=await p.evaluate(()=>sent.slice());
  assert.equal(packets[0],"55 F1 06 F4 01 00 00 10 27 AA");
  assert.equal(packets[2],"55 F1 06 00 00 0C FE 10 27 AA");
  assert.deepEqual(packets.slice(0,8),packets.slice(8,16));
  await p.waitForTimeout(100);
  assert.equal(await p.evaluate(()=>sent.length),packets.length);
  await p.uncheck("#repeat");
  await p.evaluate(()=>sent.length=0);
  await p.click("#startPath");
  await p.waitForFunction(()=>document.querySelector("#pathStatus").textContent.includes("发送完成"));
  assert.equal(await p.evaluate(()=>sent.length),9);
  assert(await p.evaluate(()=>sent[0]===sent[8]));
  console.log("PASS circle selection, two continuous laps, Esc stop and single circle");
  console.log("PASS preview, CSV, validation, F1 packets, queue full, stop, page switch");
 } finally {await browser.close()}
})().catch(e=>{console.error(e);process.exitCode=1});
