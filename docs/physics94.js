/* NHL Hockey '94 (Genesis) movement, in the game's own integer units.
   Positions are 16.16 fixed point in '94 pixels, velocities are the game's 16-bit words, y runs up the rink.
   One call is one pass; the game runs 60 a second. No drawing in here, and nothing that draws may change these values. */
const P94=(()=>{
const DIR=[[0,200],[141,141],[200,0],[141,-141],[0,-200],[-141,-141],[-200,0],[-141,141]];
const FULL=4096,BURST=26;
const drag=(v,k)=>v?v-((v>>k)||1):0;
/* $ABFA: friction on the ice (1/64 a pass for skaters, 1/512 for the puck), none in the air, then movement and gravity */
function move(o,k){
  const up=o.z>>16;                       // the game only looks at whole pixels of height
  if(up===0){o.vx=drag(o.vx,k);o.vy=drag(o.vy,k)}
  o.x+=o.vx*17;o.y+=o.vy*17;
  if(up>0||(up===0&&o.vz)){o.vz-=102;o.z+=o.vz*17;if(o.z<0){o.z=0;o.vz=(-o.vz)>>1}}
}
const puck=o=>move(o,9);
function cap2(speed,energy){
  const s=Math.min(30,speed+2),i=Math.min(15,((s>>1)*energy)>>12),a=(5500+275*i)**2;
  return(s&1)&&i<15?(a+(5500+275*(i+1))**2)/2:a;
}
const dirOf=(vx,vy)=>(Math.round(Math.atan2(vx,vy)/(Math.PI/4))+8)&7;
/* $10794 / $10B76 / $BB62: dir is 0-7 clockwise from up the rink, or -1 to glide. r = {weight, agility, speed} */
function skater(o,dir,r,burst){
  move(o,6);
  const push=f=>{
    const p=(64-(r.weight>>2)+r.agility+2)>>1,x=o.vx+((DIR[f][0]*p)>>5),y=o.vy+((DIR[f][1]*p)>>5);
    if(x*x+y*y<=cap2(r.speed,o.energy)){o.vx=x;o.vy=y}      // past top speed the whole push is dropped
  };
  if(o.burst>0){o.burst--;return}
  if(burst){const f=Math.floor(o.face)&7;o.energy=Math.max(0,o.energy-204);const m=o.energy>>7;o.vx+=DIR[f][0]*m;o.vy+=DIR[f][1]*m;o.burst=BURST;return}
  if(dir<0)return;
  const f=Math.floor(o.face)&7,k=(dir-f)&7;
  if(k===0)push(f);
  else if(k===4){
    if((o.vx||o.vy)&&((dirOf(o.vx,o.vy)-f+2)&7)<4){const b=v=>v>0?Math.max(0,v-150):Math.min(0,v+150);o.vx=b(o.vx);o.vy=b(o.vy)}
    else o.face=(o.face+1)%8;
  }else{
    const v2=(o.vx*o.vx+o.vy*o.vy)>>16;
    o.face=(o.face+(k<4?1:-1)*Math.max(384,768-v2)*16/65536+8)%8;
    if(v2>2)push(Math.floor(o.face)&7);
  }
}
/* measured off the boards: a quarter of the speed into the wall comes back, about 2% is lost along it */
function bounce(o,nx,ny){
  const n=o.vx*nx+o.vy*ny;if(n<=0)return false;
  const tx=o.vx-n*nx,ty=o.vy-n*ny;o.vx=Math.round(tx*.98-n*.25*nx);o.vy=Math.round(ty*.98-n*.25*ny);return true;
}
/* $C1B8-$C538: a shot always goes at the net, whichever way he faces. `aim` (0-7, or 8 for none) picks the spot: x, height */
const NET=264,SPOT=[[0,12],[16,12],[16,6],[16,0],[0,0],[-16,0],[-16,6],[-16,12],[0,6]];
/* The wind-up runs on the animation's position ($5A), which moves 4 at a time, once per drawing (about 5 passes each).
   Holding builds power for the first four drawings, about 20 passes. Letting go skips to the mirrored drawing on the way
   down (step = 28 - step), so a quick tap leaves within a pass or two and a full slap shot takes about 35. */
const WINDUP=28,DRAWING=5,rand=n=>Math.floor(Math.random()*n),either=n=>rand(2*n)-n;
/* one pass of the wind-up. s comes from startShot(); returns true on the pass the puck leaves */
function windup(s,dir,released,r){
  if(s.step>=WINDUP)return true;
  if(dir>=0)s.aim=dir;
  if(s.step<16){s.load++;if(r.power<20?s.step>8:released)s.step=WINDUP-s.step}   // weak shooters can't hold a slap shot
  if(--s.left<=0){s.step+=4;s.left=DRAWING}
  return false;
}
const startShot=()=>({step:0,left:DRAWING,load:15,aim:8});
/* up = 1 attacking up the rink, -1 down. Sets the puck's velocity. */
function shoot(o,up,s,r,energy,backhand){
  let load=s.load;if(backhand)load-=load>>2;
  let pw=((((r.power>>1)*energy)>>12)+20)*load*0x5249>>>16;if(r.power&1)pw+=pw>>4;
  let dx=SPOT[s.aim][0]-(o.x>>16),dy=up*NET-(o.y>>16),z=SPOT[s.aim][1];const d=Math.max(1,Math.floor(Math.hypot(dx,dy)));
  if(d>200||rand(16+r.accuracy)<=14){                                          // not a perfect shot: miss by distance, power and accuracy
    let e=(Math.max(0,(pw>>4)-(r.accuracy>>1)+16)*d)>>6;if(d<=250)e>>=1;e=Math.min(e,136);dx+=either(e);
    e=Math.min(e,60);dy+=either(dy<0?e>>1:e);z+=rand(e>>1);
  }
  o.vx=Math.trunc(pw*68*dx/d);o.vy=Math.trunc(pw*68*dy/d);if(o.vy*up<0)o.vy=up*14352;
  o.vz=z?Math.min(0x1800,Math.floor(z*pw*68/d)+Math.floor(d*2867/Math.max(1,pw))):0;return pw;
}
return{NET,WINDUP,windup,startShot,shoot,DIR,FULL,move,puck,skater,bounce,cap2,dirOf};
})();
if(typeof module!=='undefined')module.exports=P94;
