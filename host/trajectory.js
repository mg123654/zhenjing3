"use strict";

// Each pair is an absolute XY coordinate in mm at one shared Z.
function parsePath(text) {
  const points = [];
  for (const [i, line] of text.split(/\r?\n/).entries()) {
    const s = line.trim();
    if (!s || (!points.length && /^x[,，;\s]+y$/i.test(s))) continue;
    const fields = s.split(/\s*[,，;]\s*|\s+/);
    if (fields.length !== 2 || fields.some(f => !/^[+-]?(?:\d+\.?\d*|\.\d+)$/.test(f)))
      throw Error("第 " + (i+1) + " 行需要两个数值 X, Y");
    points.push(fields.map(Number));
    if (points.length > 20000) throw Error("轨迹最多 20000 个点");
  }
  return points;
}

function planPath(vertices, step, closed) {
  if (vertices.length < 2) throw Error("请在网格上选取至少两个点");
  if (!Number.isFinite(step) || step < 0 || (step > 0 && step < .02))
    throw Error("间距填 0 或至少 0.02 mm");
  const points = [vertices[0]];
  const ends = vertices.slice(1);
  if (closed && vertices[0].some((v,i)=>v!==vertices.at(-1)[i])) ends.push(vertices[0]);
  for (const [x,y] of ends) {
    const [a,b] = points.at(-1);
    const distance = Math.hypot(x-a,y-b);
    const n = step ? Math.max(1,Math.ceil(distance/step - 1e-9)) : 1;
    if (points.length + n > 20000) throw Error("插值后超过 20000 点，请增加间距");
    for (let j=1; j<n; j++) {
      points.push([Math.round((a+(x-a)*j/n)*50)/50, Math.round((b+(y-b)*j/n)*50)/50]);
    }
    points.push([x,y]);
  }
  return points;
}

// Start at +X. Quantize each point from its absolute angle to avoid drift.
function circlePath(cx,cy,radius,samples,clockwise) {
  if (![cx,cy,radius].every(Number.isFinite) || radius<=0)
    throw Error("请填写圆心和大于零的半径");
  if ([cx,cy,radius].some(v=>Math.abs(v*50-Math.round(v*50))>1e-7))
    throw Error("圆心与半径步距为 0.02 mm");
  if (!Number.isInteger(samples) || samples<8 || samples>19999)
    throw Error("每圈点数须为 8 至 19999 的整数");
  const points=[];
  for(let i=0;i<samples;i++) {
    const angle=(clockwise?-1:1)*2*Math.PI*i/samples;
    const x=Math.round((cx+radius*Math.cos(angle))*50)/50;
    const y=Math.round((cy+radius*Math.sin(angle))*50)/50;
    points.push([x,y]);
  }
  points.push(points[0]);
  if(points.some(([x,y],i)=>i && x===points[i-1][0] && y===points[i-1][1]))
    throw Error("量化后相邻点重合，请增大半径或减少每圈点数");
  return points;
}

// Open polyline loops retrace their steps instead of jumping back to the start.
function loopPath(points) {
  if(points[0].every((v,i)=>v===points.at(-1)[i])) return points;
  return points.concat(points.slice(0,-1).reverse());
}

// One outstanding request. A late ACK shifts the schedule instead of causing a burst.
class PathRun {
  constructor(points,hz,transmit,update,finish,repeat=false) {
    this.points=points;
    this.repeat=repeat;
    this.span=repeat ? points.length-1 : points.length;
    this.period=1000/hz;
    this.transmit=transmit;
    this.update=update;
    this.finish=finish;
    this.done=0;
    this.active=true;
  }
  async next() {
    if (!this.active) return;
    const now=performance.now();
    if (this.done && now < this.last+this.period) {
      this.timer=setTimeout(()=>this.next(),Math.ceil(this.last+this.period-now));
      return;
    }
    if (!this.done) this.first=now;
    this.last=now;
    try {
      await this.transmit(this.points[this.done%this.span]);
      if (!this.active) return;
      this.done++;
      this.update(this);
      if (!this.active) return;
      if (!this.repeat && this.done===this.points.length) this.stop("发送完成");
      else this.timer=setTimeout(()=>this.next(),Math.max(0,this.last+this.period-performance.now()));
    } catch(e) { this.stop(e.message,true); }
  }
  get progress() { return this.done ? (this.done-1)%this.span+1 : 0; }
  get laps() { return this.repeat && this.done ? Math.floor((this.done-1)/this.span) : 0; }
  get rate() { return this.done>1 ? (this.done-1)*1000/(this.last-this.first) : 0; }
  stop(reason,failed=false) {
    if (!this.active) return;
    this.active=false;
    clearTimeout(this.timer);
    this.finish(this,reason,failed);
  }
}
if (typeof module!=="undefined") module.exports={parsePath,planPath,circlePath,loopPath,PathRun};
