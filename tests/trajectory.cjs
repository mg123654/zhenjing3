const assert=require("node:assert/strict");
const {parsePath,planPath,circlePath,loopPath,PathRun}=require("../host/trajectory.js");
const path=parsePath("X,Y\r\n-1, 0\n1 0\n1，2\n");
assert.deepEqual(path,[[-1,0],[1,0],[1,2]]);
assert.deepEqual(planPath(path,1,false),[[-1,0],[0,0],[1,0],[1,1],[1,2]]);
assert.deepEqual(planPath(path,0,true),[...path,path[0]]);
assert.deepEqual(planPath([...path,path[0]],0,true),[...path,path[0]]);
assert.deepEqual(planPath([[0,0],[0,0]],0,false),[[0,0],[0,0]]);
assert.throws(()=>parsePath("2,\n"));
assert.throws(()=>planPath(path,.001,false));
assert.throws(()=>planPath([[0,0],[1000,0]],.02,false));
const ring=circlePath(1,2,3,8,false);
assert.deepEqual(ring.filter((p,i)=>i%2===0),[[4,2],[1,5],[-2,2],[1,-1],[4,2]]);
assert.deepEqual(circlePath(1,2,3,8,true),ring.slice().reverse());
assert.throws(()=>circlePath(1,2,0,8,true));
assert.throws(()=>circlePath(1,2,1,8.5,true));
assert.throws(()=>circlePath(1,2,.02,100,true));
assert.deepEqual(loopPath(path),[...path,path[1],path[0]]);
assert.equal(loopPath(ring),ring);

(async()=>{
 const sent=[], times=[];
 let busy=false;
 const delay=ms=>new Promise(r=>setTimeout(r,ms));
 const tx=async p=>{
   assert(!busy); busy=true; sent.push(p);times.push(performance.now());
   await delay(sent.length===1?60:1); busy=false;
 };
 const result=await new Promise(resolve=>new PathRun(path,50,tx,()=>{},job=>resolve(job)).next());
 assert.equal(result.done,3);
 assert.deepEqual(sent,path);
 assert(times[1]-times[0]>=55 && times[2]-times[1]>=19.9);
 let calls=0;
 const job=new PathRun(path,50,async()=>{ calls++;await delay(10); },()=>{},()=>{});
 job.next();job.stop("cancel");await delay(60);assert.equal(calls,1);
 const fail=await new Promise(resolve=>new PathRun(path,50,async()=>{throw Error("full");},()=>{},(j,m)=>resolve(m)).next());
 assert.equal(fail,"full");
 for(const cycle of [ring,loopPath(path)]) {
   const order=[];
   const span=cycle.length-1;
   const loop=await new Promise(resolve=>new PathRun(cycle,500,async p=>order.push(p),
     j=>{if(j.done===2*span+1) j.stop("stop");},resolve,true).next());
   assert.equal(loop.laps,2);
   assert.equal(loop.progress,1);
   assert.deepEqual(order,[...cycle,...cycle.slice(1)]);
 }
 console.log("PASS circle direction, quantization, seamless laps, open path reversal");
 console.log("PASS path parsing, closed path, step, rate, slow ACK, cancel and error");
})().catch(e=>{console.error(e);process.exitCode=1});
