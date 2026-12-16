"use strict";
const $ = id => document.getElementById(id);
const defaults = {cx:0, cy:0, grid:false, ready:false, ids:Object.keys(commands).map(Number)};
let device = defaults, page, selected = 0, port, reader, pending, synced = false;
let view, connecting = false;
let gridFile=null, uploading=false, pauseGrid=false;
let pathMode=false, run=null, vertices=[], planned=[], lastAck=0, painted=0;
const inPath = () => page==="move" && pathMode;
const circleMode = () => $("shape").value==="circle";
let pickingRadius=false;
const coords = () => ["x","y","z"].map(k => $(k).valueAsNumber);
const pointId = () => device.ids.includes(241) ? 241 : 240;
const current = () => page === "move" ? pointId() : selected;
const descriptor = id => commands[id] || {name:"扩展命令",kind:"hex",hint:"请根据固件定义填写十六进制载荷。"};
const isPoint = id => descriptor(id).kind === "point";

function log(message, cls="") {
  const row = document.createElement("div"), time = document.createElement("time");
  time.textContent = new Date().toLocaleTimeString("zh-CN",{hour12:false});
  row.className = cls;
  row.append(time, message);
  $("log").prepend(row);
  if ($("log").children.length > 300) $("log").lastChild.remove();
}
$("clear").onclick = () => $("log").replaceChildren();

function draw() {
  if (page !== "move") return;
  const canvas = $("plane"), w = canvas.clientWidth, h = canvas.clientHeight;
  const dpr = window.devicePixelRatio || 1;
  canvas.width = w * dpr;
  canvas.height = h * dpr;
  const c = canvas.getContext("2d");
  c.scale(dpr,dpr);
  const [x,y,z] = coords(), half = planeLimit(device)*z;
  view = null;
  $("range").textContent = "";
  if (!(half>0) || z>6553.5 || !w || !h) return;
  const r = Math.min(w-92,h-52)/2, ox = w/2, oy = h/2;
  view = {r,ox,oy,half};
  $("range").textContent = "半幅 " + half.toFixed(2) + " mm";
  c.fillStyle = "#f4faf9";
  c.fillRect(ox-r,oy-r,2*r,2*r);
  function line(x1,y1,x2,y2,color) {
    c.strokeStyle=color;
    c.beginPath(); c.moveTo(x1,y1); c.lineTo(x2,y2); c.stroke();
  }
  c.textAlign="center"; c.textBaseline="middle"; c.font="11px Consolas,monospace";
  for(let i=-8;i<=8;i++){
    const d = i*r/8, color = !i ? "#749394" : i%2 ? "#e1eceb" : "#c7dcda";
    line(ox+d,oy-r,ox+d,oy+r,color);
    line(ox-r,oy-d,ox+r,oy-d,color);
    if(i%4===0) {
      c.fillStyle="#536e7a";
      c.fillText(+(device.cx+i*half/8).toFixed(2),ox+d,oy+r+15);
      c.fillText(+(device.cy+i*half/8).toFixed(2),ox-r-24,oy-d);
    }
  }
  c.fillText("+X",ox+r+16,oy); c.fillText("+Y",ox,oy-r-13);
  if (inPath()) {
    const xy = ([a,b]) => [ox+(a-device.cx)*r/half,oy-(b-device.cy)*r/half];
    const path=planned.length ? planned : vertices;
    if(!path.length) return;
    c.save();
    c.beginPath(); c.rect(ox-r-6,oy-r-6,2*r+12,2*r+12); c.clip();
    const stroke = (n,color) => {
      c.beginPath(); c.moveTo(...xy(path[0]));
      for(let i=1;i<n;i++) c.lineTo(...xy(path[i]));
      c.strokeStyle=color; c.lineWidth=2; c.stroke();
    };
    stroke(path.length,planned.length?"#4473b6":"#b93f30");
    if(lastAck) stroke(lastAck,"#008473");
    function dot(point,color,size) {
      c.beginPath(); c.arc(...xy(point),size,0,Math.PI*2); c.fillStyle=color;c.fill();
    }
    if (planned.length<=300) for(const p of planned) dot(p,"#4473b6",1.8);
    if (vertices.length<=150) for(const p of vertices) dot(p,"#173d58",3);
    if(circleMode()) {
      const center=[$("cx").valueAsNumber,$("cy").valueAsNumber];
      const [a,b]=xy(center);
      line(a-5,b,a+5,b,"#4473b6"); line(a,b-5,a,b+5,"#4473b6");
      const [right,mid]=xy(path[0]);
      if(right-a>18) {
        const d=$("direction").value==="cw"?1:-1;
        const top=mid-(right-a);
        line(a-5*d,top-4,a+3*d,top,"#173d58");
        line(a-5*d,top+4,a+3*d,top,"#173d58");
      }
    }
    dot(path[0],"#d87a1d",5);
    if(lastAck) dot(path[lastAck-1],"#008473",6);
    c.restore();
    return;
  }
  const px=ox+(x-device.cx)*r/half, py=oy-(y-device.cy)*r/half;
  if(!(Math.abs(px-ox)<=r+.01 && Math.abs(py-oy)<=r+.01)) return;
  c.setLineDash([4,4]);
  line(ox,py,px,py,"#008473");line(px,oy,px,py,"#008473");
  c.setLineDash([]); c.fillStyle="#008473";
  c.beginPath();c.arc(px,py,6,0,Math.PI*2);c.fill();
  c.beginPath();c.arc(px,py,10,0,Math.PI*2);c.stroke();
}
$("plane").onclick = e => {
  if(!view || run) return;
  const {ox,oy,r,half} = view, dx=e.offsetX-ox, dy=oy-e.offsetY;
  if(Math.max(Math.abs(dx),Math.abs(dy))>r) return;
  const pair=[];
  for(const [key,center,delta] of [["x",device.cx,dx],["y",device.cy,dy]]) {
    const tick=Math.round((center+delta*half/r)*50);
    const value=(Math.min(Math.floor((center+half)*50),Math.max(Math.ceil((center-half)*50),tick))/50).toFixed(2);
    if(inPath()) pair.push(value);
    else $(key).value=value;
  }
  if(inPath()) {
    if(circleMode()) {
      if(pickingRadius) {
        const radius=Math.hypot(pair[0]-$("cx").valueAsNumber,pair[1]-$("cy").valueAsNumber);
        $("radius").value=(Math.round(radius*50)/50).toFixed(2);
      } else {
        [$("cx").value,$("cy").value]=pair;
      }
      pickingRadius=!pickingRadius;
      resetPath();
      return;
    }
    const input=$("vertices");
    input.value=(input.value.trimEnd()+"\n"+pair.join(", ")).trimStart();
    input.scrollTop=input.scrollHeight;
    resetPath();
    return;
  }
  refresh();
};
$("center").onclick = () => {
  $("x").value=Math.round(device.cx*50)/50;
  $("y").value=Math.round(device.cy*50)/50;
  refresh();
};
new ResizeObserver(draw).observe($("plane"));

function preparePath() {
  const z=$("z").valueAsNumber, hz=$("hz").valueAsNumber, id=pointId();
  const circle=circleMode(), repeat=$("repeat").checked;
  $("lineInputs").hidden=$("lineStep").hidden=circle;
  $("circleInputs").hidden=$("circleStep").hidden=!circle;
  $("startPath").textContent=repeat?"开始循环":"开始下发";
  $("pathHelp").textContent=circle?"每圈点数决定圆的细分精度。":
    "间距 0 按原始点发送，正值按线段插值。";
  const summary=$("summary");
  $("startPath").disabled=true;
  vertices=[]; planned=[];
  try {
    const check=([x,y],i)=>{
      try { pointPayload(id,[x,y,z],device); }
      catch(e) { throw Error("第 "+(i+1)+" 点 · "+e.message); }
    };
    let result;
    if(circle) {
      const cx=$("cx").valueAsNumber, cy=$("cy").valueAsNumber, r=$("radius").valueAsNumber;
      result=circlePath(cx,cy,r,$("samples").valueAsNumber,$("direction").value==="cw");
      // Validate extrema even if the sample count isn't a multiple of four.
      for(const [x,y] of [[cx+r,cy],[cx-r,cy],[cx,cy+r],[cx,cy-r]]) {
        pointPayload(id,[x,y,z],device);
      }
    } else {
      vertices=parsePath($("vertices").value);
      vertices.forEach(check);
      result=planPath(vertices,$("step").valueAsNumber,$("closed").checked);
      if(repeat) {
        const cycle=loopPath(result);
        $("pathHelp").textContent=cycle===result?"闭合路径沿原方向连续运行。":"开放路径沿原路往返，避免直接跳回起点。";
        result=cycle;
      }
    }
    result.forEach(check);
    planned=result;
    if (!(hz>=.1 && hz<=500)) throw Error("下发频率范围为 0.1 至 500 Hz");
    summary.className="packet";
    const duration=((planned.length-1)/hz).toFixed(2);
    summary.textContent=code(id)+" · "+(repeat?
      (planned.length-1)+" 点/周期 · 约 "+duration+" s/周期":
      planned.length+" 点 · 预计 "+duration+" s");
    $("startPath").disabled=!port || !!pending || !synced || !device.ready || !device.ids.includes(id);
    if($("startPath").disabled && !pending) summary.textContent+=" · 需连接并同步就绪设备";
  } catch(e) {
    summary.className="packet"+(!circle && !$("vertices").value.trim()?"":" error");
    summary.textContent=e.message;
  }
  if(lastAck>planned.length) lastAck=0;
  $("progress").max=(planned.length-(repeat?1:0))||1;
  $("progress").value=lastAck;
}
function resetPath() {
  lastAck=0;
  $("pathStatus").textContent="";
  refresh();
}
function reportPath(job,reason="",failed=false) {
  lastAck=job.progress;
  const now=performance.now();
  if(!reason && now-painted<60) return;
  painted=now;
  $("progress").value=lastAck;
  const text=(reason?reason+" · ":"")+(job.repeat?
    "已完成 "+job.laps+" 周期 · 已确认 "+job.done+" 点":"已确认 "+job.done+"/"+job.points.length)+
    (reason && pending?.ack?" · 末点已发，待应答":"")+
    (job.done>1?" · 平均 "+job.rate.toFixed(1)+" Hz":"");
  $("pathStatus").textContent=text;
  $("pathStatus").className=failed?"error":"";
  if(reason) log(text,failed?"error":"rx");
  draw();
}
$("single").onclick=()=>{pathMode=false; refresh();};
$("path").onclick=()=>{pathMode=true; refresh();};
for(const k of ["vertices","hz","step","closed","repeat","direction","samples"]) $(k).oninput=resetPath;
for(const k of ["shape","cx","cy","radius"]) $(k).oninput=()=>{pickingRadius=false;resetPath();};
$("undo").onclick=()=>{
  $("vertices").value=$("vertices").value.trimEnd().split("\n").slice(0,-1).join("\n");
  resetPath();
};
$("clearPath").onclick=()=>{ $("vertices").value=""; resetPath(); };
$("importPath").onclick=()=>$("pathFile").click();
$("pathFile").onchange=async e=>{
  const file=e.target.files[0];
  e.target.value="";
  if(!file) return;
  try {
    if(file.size>1024*1024) throw Error("文件超过 1 MB");
    const text=await file.text();
    parsePath(text);
    if(!run) { $("vertices").value=text; resetPath(); }
  } catch(err) { log("导入失败 · "+err.message,"error"); }
};
$("startPath").onclick=()=>{
  if(run || !inPath() || document.hidden) return;
  preparePath();
  if($("startPath").disabled) return;
  const hz=$("hz").valueAsNumber, z=$("z").valueAsNumber, id=pointId();
  run=new PathRun(planned,hz,([x,y])=>send(id,[x,y,z]),reportPath,(job,reason,failed)=>{
    run=null;
    reportPath(job,reason,failed);
    refresh();
  },$("repeat").checked);
  pickingRadius=false;
  log((circleMode()?"圆形":"折线")+(run.repeat?"循环":"单次")+"下发 "+code(id)+" · "+run.span+" 点 · "+hz+" Hz · Z "+z+" mm","tx");
  painted=0;
  reportPath(run);
  refresh();
  run.next();
};
$("stopPath").onclick=()=>run?.stop("已停止");
document.addEventListener("keydown",e=>{ if(e.key==="Escape") run?.stop("已停止"); });
document.addEventListener("visibilitychange",()=>{ if(document.hidden) run?.stop("页面隐藏，已停止"); });
window.addEventListener("pagehide",()=>run?.stop("页面关闭，已停止"));

const pramFields=["pramX","pramY","pramHalf"];
function requestBody(id) {
  if(id===18) return pramPayload(...pramFields.map(k=>$(k).valueAsNumber));
  if(isPoint(id)) return pointPayload(id,coords(),device);
  return descriptor(id).kind==="query" ? new Uint8Array() : parseHex($("hex").value);
}

function gridProgress(next,saved) {
  $("gridProgress").value=next;
  $("gridSaved").value=saved;
  $("gridCount").textContent=next+" / "+Grid.count;
  $("savedCount").textContent=saved+" / "+Grid.count;
}

function refreshGrid() {
  const supported=synced && device.ids.includes(16);
  $("gridLink").textContent=!synced?"连接串口后自动检查固件支持。":
    supported?"已支持 0x10 · 每帧最多 13 个节点":"当前固件不支持校正表更新";
  $("gridSend").disabled=!gridFile || !supported || !port || !!pending || !!run || uploading;
  $("gridPause").disabled=!uploading || pauseGrid;
  $("gridFile").disabled=uploading;
  for(const btn of $("nav").children) btn.disabled=uploading;
}

$("gridTemplate").onclick=()=>{
  const rows=["row,col,du,dv"];
  for(let i=0;i<Grid.count;i++) rows.push([Math.floor(i/81),i%81,"",""].join(","));
  const a=document.createElement("a");
  a.href=URL.createObjectURL(new Blob([rows.join("\r\n")],{type:"text/csv"}));
  a.download="calibration-81x81.csv";
  a.click();
  setTimeout(()=>URL.revokeObjectURL(a.href),1000);
};

$("gridFile").onchange=async e=>{
  const file=e.target.files[0];
  gridFile=null;
  gridProgress(0,0);
  refreshGrid();
  $("gridState").textContent="等待更新";
  $("gridState").className="";
  $("gridMap").hidden=true;
  $("gridScale").textContent="";
  const details=$("gridDetails");
  details.textContent="等待选择文件";
  details.className="packet";
  if(!file) return;
  try {
    if(file.size>1024*1024) throw Error("文件超过 1 MB");
    if(!/\.(bin|csv|txt)$/i.test(file.name)) throw Error("请选择 CSV、TXT 或 BIN");
    const data=await (/\.bin$/i.test(file.name)?file.arrayBuffer():file.text());
    if(file!==$("gridFile").files[0]) return;
    gridFile=Grid.parse(data);
    const v=new DataView(gridFile.bytes.buffer), values=[];
    for(let i=0;i<Grid.count;i++) values.push(Math.hypot(v.getInt16(i*4,true),v.getInt16(i*4+2,true)));
    const peak=Math.max(...values), ctx=$("gridMap").getContext("2d");
    values.forEach((n,i)=>{
      ctx.fillStyle="hsl(174 66% "+(96-67*n/(peak||1))+"%)";
      ctx.fillRect(i%81,80-Math.floor(i/81),1,1);
    });
    $("gridMap").hidden=false;
    $("gridScale").textContent="颜色越深，补偿幅值越大 · 峰值 "+peak.toFixed(2)+" × 10⁻⁶";
    details.textContent="6,561 节点 · 26,244 字节 · CRC32 "+gridFile.id.toString(16).padStart(8,"0").toUpperCase();
  } catch(err) {
    gridFile=null;
    details.className="packet error";
    details.textContent=err.message;
  }
  refreshGrid();
};

$("gridPause").onclick=()=>{
  pauseGrid=true;
  $("gridState").textContent="当前帧应答后暂停";
  refreshGrid();
};

$("gridSend").onclick=async()=>{
  if($("gridSend").disabled) return;
  uploading=true;
  pauseGrid=false;
  refresh();
  const state=$("gridState");
  state.className="";
  state.textContent="正在查询已保存进度…";
  try {
    let index;
    do {
      const body=Grid.packet(gridFile,index);
      const result=Grid.ack(await send(16,null,body),body);
      gridProgress(result.next,result.saved);
      if(index===undefined) log("网格更新 · 从节点 "+result.next+" 开始","tx");
      index=result.next;
      if(index===Grid.count) {
        state.textContent="校正表已校验并生效";
        device.grid=true;
        break;
      }
      state.textContent=pauseGrid? "已暂停 · 可从节点 "+result.saved+" 续传":"传输中 · "+(index/Grid.count*100).toFixed(1)+"%";
    } while(!pauseGrid);
    log(state.textContent,"rx");
  } catch(err) {
    state.textContent=err.message+"，可重新连接后续传";
    state.className="error";
    log(state.textContent,"error");
  } finally {
    uploading=false;
    refresh();
    if(port && $("gridSaved").value===Grid.count) await send(1);
  }
};

function refresh() {
  refreshGrid();
  const id=current(), point=isPoint(id), cmd=descriptor(id);
  $("status").textContent = uploading ? "校正表更新中" : run ? "轨迹下发中" : pending ? "等待 "+code(pending.id)+" 应答" : port ? "串口已连接" : "离线预览";
  $("status").className=port?"on":"";
  $("link").textContent=port?"已连接 · USB 串口":"未连接设备";
  $("connect").textContent=port?"断开连接":"连接串口";
  $("connect").disabled=connecting;
  $("crc").disabled=!!port || connecting;
  $("notice").textContent = "场中心 ("+device.cx.toFixed(2)+", "+device.cy.toFixed(2)+") mm  ·  "+
    (device.grid?"已配置校正表":"理想 TAN 映射")+"  ·  "+
    (device.workHalf?"参考面工作半幅 "+device.workHalf.toFixed(2)+" mm · ":"")+
    (device.pramSource===2?"参数存储不可用，使用默认值 · ":"")+
    (!synced?(device.ids.includes(17) && device!==defaults?"参数未同步，请读取参数表":device===defaults?"设备状态未同步，当前显示默认参数":"旧版固件，仅支持非负坐标，场中心与输出状态未知"):device.ready?"XY2 正在输出，无到位反馈":"XY2 输出未就绪，可试算或重新同步");
  $("source").textContent = device===defaults?"本地命令定义":synced || device.ids.includes(17)?"来自设备命令表":"旧版固件兼容列表";
  $("sync").disabled=uploading || !port || !!pending || !!run;
  $("list").replaceChildren();
  for(const key of device.ids) {
    const btn=document.createElement("button");
    btn.textContent=code(key)+"　"+descriptor(key).name;
    btn.className=key===selected?"selected":"";
    btn.onclick=()=>{selected=key;refresh();};
    $("list").append(btn);
  }
  $("cmdTitle").textContent=code(id)+"　"+cmd.name;
  $("hint").textContent=cmd.hint;
  $("payload").hidden=cmd.kind!=="hex";
  $("pramFields").hidden=id!==18;
  $("pramSummary").hidden=id!==17 && id!==18;
  for(const k of pramFields) $(k).disabled=!!pending;
  $("fields").hidden=!point;
  $("fields").classList.toggle("pathOnly",inPath());
  $("singleIntro").hidden=inPath();
  $("pathPanel").hidden=!inPath();
  $("actions").hidden=inPath();
  $("planeHint").textContent=run?(run.repeat?"循环下发 · Esc 停止":"下发中 · Esc 停止"):
    inPath()?(circleMode()?(pickingRadius?"单击确定半径 · mm":"单击设置圆心 · mm"):"单击添加路径点 · mm"):"单击选点 · 单位 mm";
  $("legend").textContent=inPath()?"橙色起点 · 绿色已入队":"◉ 目标点";
  $("single").setAttribute("aria-pressed",String(!pathMode));
  $("path").setAttribute("aria-pressed",String(pathMode));
  $("pathInputs").disabled=$("z").disabled=$("single").disabled=!!run;
  $("stopPath").disabled=!run;
  if(inPath() && !run) preparePath();
  $("center").hidden=!point;
  $("mode").textContent=code(id);
  $("send").textContent=id===18?"写入 Flash 并生效":id===2?"仅试算位置字（不移动）":point?"发送目标点":"发送命令";
  $("send").disabled=uploading || id===16 || !port || !!pending || device===defaults || !device.ids.includes(id) ||
    (id===18 && (!synced || device.pramSource!==0 && device.pramSource!==1)) ||
    (!synced && device.ids.includes(17) && point) ||
    (synced && !device.ready && (id===240 || id===241));
  try {
    $("preview").textContent="TX  "+hex(pack(id,requestBody(id),$("crc").checked));
    $("preview").className="packet";
  } catch(e) {
    $("preview").textContent=e.message;
    $("preview").className="packet error";
    $("send").disabled=true;
  }
  draw();
}
for(const k of ["x","y","z","hex","crc",...pramFields]) $(k).oninput=()=>inPath()?resetPath():refresh();

const pages = document.querySelectorAll("main > section[data-title]");
function show(id) {
  if (id!==page && run) run.stop("切换页面，已停止");
  page=id;
  for(const section of pages) {
    section.hidden=section.id!==id;
    $("nav-"+section.id).className=section.hidden?"":"selected";
  }
  $("title").textContent=$(id).dataset.title;
  if(id==="move" || id==="console") {
    const target=id==="move"?document.querySelector("#move .panel"):$("editor");
    if (id==="move") $("pathPanel").before($("fields"),$("actions"));
    else target.append($("fields"),$("actions"));
  }
  refresh();
}
for(const section of pages) {
  const button=document.createElement("button"), icon=document.createElement("b");
  button.id="nav-"+section.id;
  icon.textContent=section.dataset.icon;
  button.append(icon,section.dataset.title);
  button.onclick=()=>show(section.id);
  $("nav").append(button);
}

function feedback(id,body,request) {
  if(id===0) {
    if(hex(body)!==hex(request)) throw Error("回显内容不一致");
    return "回显一致 · "+body.length+" 字节";
  }
  if(body.length===1 && (id===1 || isPoint(id))) {
    if(id===1 && body[0]===1) {
      device={...defaults,ids:[0,240]};
      synced=false;
      selected=0;
      return "旧版固件不支持查询，已切换为 F0 无符号模式";
    }
    if (body[0]===5) device.ready=false;
    throw Error(({1:"未注册命令",2:"载荷长度错误",3:"缓冲区已满",4:"靶距无效、表外或角度超限",5:"XY2 输出未就绪"})[body[0]] || "设备错误 "+hex(body));
  }
  if(id===1) {
    device=info(body);
    synced=true;
    if(device.ids.includes(17)) {
      const currentDevice=device;
      synced=false;
      setTimeout(()=>{ if(port && device===currentDevice && !pending) send(17); },0);
    }
    if(!device.ids.includes(selected)) selected=device.ids[0];
    return "已同步 "+device.ids.length+" 条命令 · "+device.ids.map(code).join(" ");
  }
  if(id===17 || id===18) {
    const values=readPram(body);
    if(id===18 && (values.pramSource!==1 || hex(request.slice(1,13))!==hex(body.slice(2,14))))
      throw Error("写入值与回读不一致，请重新读取参数表");
    Object.assign(device,values);
    synced=true;
    const {cx,cy,workHalf,zRef,angle,step,lsb,pramSource}=values;
    [cx,cy,workHalf].forEach((n,i)=>$(pramFields[i]).value=Number(n.toPrecision(9)));
    const summary=["默认值","Flash 已保存","存储不可用，使用默认值"][pramSource]+
      " · 场中心 ("+cx.toFixed(3)+", "+cy.toFixed(3)+") mm · 工作半幅 "+
      (workHalf?workHalf.toFixed(3)+" mm":"未设置")+" · 参考距离 "+zRef+" mm · 半角 "+angle+
      "° · 网格 "+step+" mm · LSB "+Number(lsb.toPrecision(6))+" mm";
    $("pramSummary").textContent=summary;
    return summary;
  }
  if(id===2) {
    if(body.length!==4) throw Error("位置字应答格式错误");
    const v=new DataView(body.buffer,body.byteOffset,4);
    return "试算 WX = "+v.getUint16(0,true)+"，WY = "+v.getUint16(2,true)+" · 未下发运动，请在「视平面点动」发送目标点";
  }
  if(isPoint(id)) {
    if(body.length) throw Error("目标点应答格式错误");
    return "已入点队列 · 无到位反馈";
  }
  return "已应答 · "+body.length+" 字节";
}

function receive({id,body,raw}) {
  const prefix="RX  "+code(id)+"  "+hex(raw)+"　";
  if(!pending || pending.id!==id) return log(prefix+"未匹配请求","error");
  const req=pending;
  clearTimeout(req.timer);
  pending=null;
  if(req.grid) {
    req.ack.resolve(body);
    return;
  }
  if(req.ack) {
    try {
      const result=feedback(id,body,req.body);
      if(!run) log(prefix+"停止前发送的末点 · "+result,"rx");
      req.ack.resolve();
    }
    catch(e) { log(prefix+e.message,"error"); req.ack.reject(e); }
    if(!run) {
      $("pathStatus").textContent=$("pathStatus").textContent.replace("末点已发，待应答","末点反馈见记录");
      refresh();
    }
    return;
  }
  try { log(prefix+feedback(id,body,req.body),"rx"); }
  catch(e) {
    if(id===17 || id===18) {
      synced=false;
      $("pramSummary").textContent=e.message+"，请重新读取参数表";
    }
    log(prefix+e.message,"error");
  }
  refresh();
}

async function send(id,xyz,gridBody) {
  if(!port || pending || (run && !xyz) || (uploading && !gridBody)) {
    if(xyz || gridBody) throw Error("串口未连接或正在等待应答");
    return;
  }
  const active=port;
  let writer;
  try {
    const body=gridBody || (xyz?pointPayload(id,xyz,device):requestBody(id)), raw=pack(id,body,$("crc").checked);
    writer=active.writable.getWriter();
    const timer=setTimeout(()=>{
      log(code(id)+" 应答超时，已断开以避免迟到应答错配，请检查 CRC 和固件","error");
      disconnect();
    },gridBody || id===18?15000:1500);
    pending={id,body,timer,grid:!!gridBody};
    if(xyz || gridBody) {
      const ack=new Promise((resolve,reject)=>{pending.ack={resolve,reject};});
      const [,response]=await Promise.all([writer.write(raw),ack]);
      return response;
    } else {
      log("TX  "+code(id)+"  "+hex(raw)+(isPoint(id)?"　目标 ("+coords().join(", ")+") mm":""),"tx");
      refresh();
      await writer.write(raw);
    }
  } catch(e) {
    if(port===active && pending) {
      log(e.message,"error");
      disconnect();
    }
    if(xyz || gridBody) throw e;
  } finally { writer?.releaseLock(); }
}
async function disconnect() {
  if(!port) return;
  const active=port, stream=reader;
  port=reader=null;
  connecting=true;
  clearTimeout(pending?.timer);
  pending?.ack?.reject(Error("串口已断开"));
  pending=null;
  run?.stop("串口断开，已停止",true);
  device=defaults; synced=false; selected=0;
  for(const k of pramFields) $(k).value="";
  $("pramSummary").textContent="";
  refresh();
  try { await stream?.cancel(); } catch {}
  try { await active.close(); } catch(e) { log(e.message,"error"); }
  connecting=false;
  refresh();
}
async function readLoop(active,stream) {
  const decoder=new Decoder($("crc").checked);
  try {
    while(port===active) {
      const {done,value}=await stream.read();
      if(done || port!==active) break;
      for(const packet of decoder.push(value)) receive(packet);
    }
  } catch(e) { if(port===active) log(e.message,"error"); }
  finally {
    stream.releaseLock();
    if(port===active) await disconnect();
  }
}
$("connect").onclick=async()=>{
  if(port) return disconnect();
  if(!navigator.serial) return log("请使用桌面 Chrome 或 Edge 打开本地网页，允许串口访问","error");
  connecting=true;
  refresh();
  try {
    const active=await navigator.serial.requestPort();
    await active.open({baudRate:115200});
    port=active;
    reader=active.readable.getReader();
    readLoop(active,reader);
    log("串口已连接 · 115200 8N1");
    await send(1);
  } catch(e) {
    if(e.name!=="NotFoundError") log(e.message,"error");
    await disconnect();
  } finally { connecting=false; refresh(); }
};
$("sync").onclick=()=>send(1);
$("send").onclick=()=>send(current());
show("move");
log("就绪 · 选点只更新预览，点击发送后才会下发。");
