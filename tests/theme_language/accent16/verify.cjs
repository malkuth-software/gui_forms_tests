// Reference check for the proposed contract. Run with Node, no dependencies.
const fs=require('node:fs'),assert=require('node:assert/strict'),path=require('node:path')
const read=f=>fs.readFileSync(path.join(__dirname,f),'utf8').trim().split(/\r?\n/).slice(1).map(s=>s.split(','))
const entries=read('accent16.csv')
const clamp=x=>Math.max(0,Math.min(1,x))
const air=c=>252.5-3.5*clamp((c-.10)/.04)
function resolve(h,c){
 if(c<.025)return 'fallback'
 for(const [key,rgb,edge] of entries)if(h<(edge==='B(C)'?air(c):+edge))return key
 return 'Rose'
}
function colour(v){
 const [r,g,b]=v.slice(1).match(/../g).map(x=>parseInt(x,16)/255).map(x=>x<=.04045?x/12.92:Math.pow((x+.055)/1.055,2.4))
 const l=Math.cbrt(.4122214708*r+.5363325363*g+.0514459929*b)
 const m=Math.cbrt(.2119034982*r+.6806995451*g+.1073969566*b)
 const s=Math.cbrt(.0883024619*r+.2817188376*g+.6299787005*b)
 const a=1.9779984951*l-2.428592205*m+.4505937099*s
 const k=.0259040371*l+.7827717662*m-.808675766*s
 return {h:(Math.atan2(k,a)*180/Math.PI+360)%360,c:Math.hypot(a,k)}
}

function lookup(v){const {h,c}=colour(v);return resolve(h,c)}
assert.equal(entries.length,16)
assert.equal(resolve(0,.024999),'fallback')
assert.equal(resolve(0,.025),'Rose')
for(const c of [.025,.10,.12,.14,.2])for(let i=0;i<16;i++){
 const [key,rgb,end]=entries[i],b=end==='B(C)'?air(c):+end
 assert.equal(resolve(b-.00001,c),key)
 assert.equal(resolve(b,c),entries[(i+1)%16][0])
 assert.equal(resolve(b+.00001,c),entries[(i+1)%16][0])
}
let count=0
for(const [key,v] of entries.concat([['Cobalt','#0078D4'],['Cobalt','#0078D7'],['Cobalt','#007AFF'],['Cobalt','#0A84FF'],['Cobalt','#0000FF'],['Yellow','#FFFF00']])){
 const rgb=v.slice(1).match(/../g).map(x=>parseInt(x,16))
 for(let r=-3;r<=3;r++)for(let g=-3;g<=3;g++)for(let b=-3;b<=3;b++){
 const changed=[r,g,b].map((d,i)=>rgb[i]+d)
 if(changed.some(t=>t<0||t>255))continue
 const s='#'+changed.map(x=>x.toString(16).padStart(2,'0')).join('')
 assert.equal(lookup(s),key,s);count++
 }
}
for(const [v,k] of read('fixtures.csv'))assert.equal(lookup(v),k,v)
console.log('OK',count,'RGB neighbours, 240 boundary checks and all fixtures')
