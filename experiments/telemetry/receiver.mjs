// Disabled by default; single device, read access via separately authorized D1.
export const INSERT="INSERT INTO room_history(boot,seq,received_ms,payload) VALUES(?,?,?,?) ON CONFLICT(boot,seq) DO NOTHING";
const EXISTING="SELECT payload FROM room_history WHERE boot=? AND seq=?";
const cap=1024, enc=new TextEncoder();
const exact=(v,ks)=>v&&typeof v==='object'&&!Array.isArray(v)&&Object.keys(v).length===ks.length&&ks.every(k=>Object.hasOwn(v,k));
const number=(v,min,max)=>Number.isSafeInteger(v)&&min<=v&&v<=max;
const maybe=(v,min,max)=>v===null||number(v,min,max);
const hex=(s,n)=>typeof s==='string'&&s.length===n&&!/[^0-9a-f]/.test(s)&&s!=='0'.repeat(n);
export function projection(v){
 if(!exact(v,['v','boot','seq','monotonic_ms','indoor','boiler'])||v.v!==1||
    !hex(v.boot,32)||!number(v.seq,1,Number.MAX_SAFE_INTEGER)||!number(v.monotonic_ms,0,Number.MAX_SAFE_INTEGER))return null;
 const x=v.indoor;
 if(!exact(x,['status','temperature_mdeg','humidity_mpermille'])||
    !['ok','not_ready','io_error','invalid','stale'].includes(x.status)||
    (x.status==='ok'?(!number(x.temperature_mdeg,-55000,140000)||!number(x.humidity_mpermille,0,100000)):
                      (x.temperature_mdeg!==null||x.humidity_mpermille!==null)))return null;
 const y=v.boiler;
 if(!exact(y,['flow_mdeg','return_mdeg','modulation_mpermille','flame','ch'])||
    !maybe(y.flow_mdeg,-40000,150000)||!maybe(y.return_mdeg,-40000,150000)||
    !maybe(y.modulation_mpermille,0,100000)||!maybe(y.flame,0,1)||!maybe(y.ch,0,1))return null;
 return {v:1,boot:v.boot,seq:v.seq,monotonic_ms:v.monotonic_ms,
  indoor:{status:x.status,temperature_mdeg:x.temperature_mdeg,humidity_mpermille:x.humidity_mpermille},
  boiler:{flow_mdeg:y.flow_mdeg,return_mdeg:y.return_mdeg,modulation_mpermille:y.modulation_mpermille,flame:y.flame,ch:y.ch}};
}
async function bounded(req){
 const n=req.headers.get('content-length');
 if(!req.body||(n!==null&&(!/^[0-9]{1,4}$/.test(n)||Number(n)>cap)))return null;
 const out=new Uint8Array(cap);
 const r=req.body.getReader();
 let size=0;
 try{
  for(;;){
   const {done,value}=await r.read();
   if(done)break;
   if(value.length>cap-size){await r.cancel();return null;}
   out.set(value,size);size+=value.length;
  }
  if(size===0||(n!==null&&size!==Number(n)))return null;
  return new TextDecoder('utf-8',{fatal:true}).decode(out.slice(0,size));
 }finally{r.releaseLock();}
}
const reply=status=>new Response(null,{status,headers:{'Cache-Control':'no-store','X-Content-Type-Options':'nosniff'}});
export function worker(compare=(a,b)=>crypto.subtle.timingSafeEqual(a,b), now=()=>Date.now()){
 return {async fetch(req,env){
  const u=new URL(req.url);
  if(u.pathname!=='/room/v1/telemetry'||u.search||req.method!=='POST')return reply(404);
  if(env.ROOM_ENABLED!=='1'||!hex(env.ROOM_TOKEN,64)||!env.DB)return reply(503);
  const a=req.headers.get('Authorization')??'';
  if(a.length!==71||!a.startsWith('Bearer ')||!hex(a.slice(7),64))return reply(401);
  try{if(!compare(enc.encode(a.slice(7)),enc.encode(env.ROOM_TOKEN)))return reply(403);}catch{return reply(503);}
  if(req.headers.get('Content-Type')!=='application/json'||req.headers.has('Content-Encoding'))return reply(415);
  let sample;
  try{
   const body=await bounded(req);
   if(body===null)return reply(413);
   sample=projection(JSON.parse(body));
  }catch{return reply(400);}
  if(!sample)return reply(400);
  const raw=JSON.stringify(sample);
  try{
   const result=await env.DB.prepare(INSERT).bind(sample.boot,sample.seq,now(),raw).run();
   if(result?.success!==true||!number(result.meta?.changes,0,1))return reply(503);
   if(result.meta.changes===0){
    const old=await env.DB.prepare(EXISTING).bind(sample.boot,sample.seq).first();
    if(!old)return reply(503);
    if(old.payload!==raw)return reply(409);
   }
   return reply(204);
  }catch{return reply(503);}
 }};
}
export default worker();
