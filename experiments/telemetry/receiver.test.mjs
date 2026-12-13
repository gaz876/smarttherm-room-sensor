import test from 'node:test';
import assert from 'node:assert/strict';
import {DatabaseSync} from 'node:sqlite';
import {timingSafeEqual} from 'node:crypto';
import {readFileSync} from 'node:fs';
import {worker} from './receiver.mjs';

test('strict authenticated ingestion, deduplication, conflict, retention and no public read',async()=>{
 const sql=new DatabaseSync(':memory:');
 sql.exec(readFileSync(new URL('./schema.sql',import.meta.url),'utf8'));
 const token='1'.repeat(64), app=worker(timingSafeEqual,()=>12345);
 const env={ROOM_TOKEN:token,ROOM_ENABLED:'0',DB:{prepare(q){return {bind(...v){return {
  async run(){return {success:true,meta:{changes:Number(sql.prepare(q).run(...v).changes)}};},
  async first(){return sql.prepare(q).get(...v);}
 };}};}}};
 const s={v:1,boot:'a'.repeat(32),seq:1,monotonic_ms:0,
  indoor:{status:'ok',temperature_mdeg:20001,humidity_mpermille:51012},
  boiler:{flow_mdeg:40012,return_mdeg:null,modulation_mpermille:null,flame:0,ch:null}};
 const post=(body,auth=token)=>app.fetch(new Request('https://rr.invalid/room/v1/telemetry',{
  method:'POST',headers:{authorization:'Bearer '+auth,'content-type':'application/json'},body:JSON.stringify(body)
 }),env);
 assert.equal((await post(s)).status,503);
 env.ROOM_ENABLED='1';
 assert.equal((await post(s,'2'.repeat(64))).status,403);
 assert.equal((await post({...s,private:'forbidden'})).status,400);
 assert.equal((await post({...s,private:'x'.repeat(1024)})).status,413);
 assert.equal((await app.fetch(new Request('https://rr.invalid/room/v1/telemetry'),env)).status,404);
 assert.equal((await post(s)).status,204);
 assert.equal((await post(s)).status,204);
 assert.equal((await post({...s,monotonic_ms:5})).status,409);
 assert.equal((await post({...s,seq:2,indoor:{...s.indoor,status:'stale'}})).status,400);
 const one=sql.prepare('SELECT received_ms,payload FROM room_history').get();
 assert.equal(one.received_ms,12345);
 assert.equal(JSON.parse(one.payload).boiler.flame,0);
 const ins=sql.prepare('INSERT INTO room_history(boot,seq,received_ms,payload) VALUES(?,?,?,?)');
 sql.exec('BEGIN');
 for(let i=2;i<=10081;i++)ins.run(s.boot,i,12345,'{}');
 sql.exec('COMMIT');
 assert.equal(sql.prepare('SELECT count(*) AS n FROM room_history').get().n,10080);
 assert.equal(sql.prepare('SELECT min(seq) AS n FROM room_history').get().n,2);
 sql.close();
});
