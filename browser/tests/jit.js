// The same output with and without the JIT: overflow, conversions, copies of variables. See js.sh
var v=[0,-0,.5,-.5,1.5,-1.5,65535.5,2147483647,2147483647.5,2147483648,2147483648.5,-2147483648,-2147483648.5,-2147483649,4294967295,4294967295.5,4294967296,4294967297.5,6442450944,1e10,-1e10,1e15,-1e15,1e20,1e300,NaN,Infinity,-Infinity,-1,-2,-4294967295,-4294967296,3355021733,.1,1e-310,255.9,-128.7,65536*65536*7+5];
var F={or:a=>a|0,ushr:a=>a>>>0,shr1:a=>a>>1,ushr1:a=>a>>>1,shl:a=>a<<1,and:a=>a&-1,xor:a=>a^5,not:a=>~a,mul:a=>(a>>>0)*2,add:a=>(a>>>0)+(a>>>0),sub:a=>-1-(a>>>0),neg:a=>-(a>>>0),inc:a=>{a=a>>>0;a++;return a},dec:a=>{a=a|0;a--;return a},uv:a=>1>>>a,div:a=>(a|0)/3,mod:a=>a%7,m2:a=>(a|0)%5,m3:a=>(a>>>0)%7,lt:a=>(a>>>0)<(a|0),addi:a=>(a|0)+(a|0),muli:a=>(a|0)*(a|0),subi:a=>-5-(a|0),us:a=>{var c=a;c>>>=0;return c+1},or2:a=>{var c=a>>>0;c|=0;return c},
usv:a=>{var c=a>>>0;return (c>>>1)+(c&3)+(c>>1)},acc:a=>{var x=0;for(var i=0;i<20;i++)x+=a>>>i;return x},acc2:a=>{var x=0;for(var i=0;i<20;i++)x-=a|0;return x},acc3:a=>{var x=a|0;for(var i=0;i<20;i++)x+=x;return x},acc4:a=>{var x=a|0;for(var i=0;i<9;i++){x*=3;x-=i}return x},
i32:a=>{var S=new Int32Array(2);for(var i=0;i<20;i++)S[i&1]=a;return S[0]+1},u32:a=>{var S=new Uint32Array(2);for(var i=0;i<20;i++)S[i&1]=a;return S[0]+1},u8:a=>{var S=new Uint8Array(2);for(var i=0;i<20;i++)S[i&1]=a;return S[0]+1},cl:a=>{var S=new Uint8ClampedArray(2);for(var i=0;i<20;i++)S[i&1]=a;return S[0]+1}};
for(var k in F){var f=F[k],o=[];for(var w=0;w<6;w++){for(var t=0;t<80;t++)f(v[(w*5+(t&w))%v.length]);for(var x of v){var r=f(x);o.push(Object.is(r,-0)?'-0':String(r))}}print(k+' '+o.join(' '))}
var log = [];
let L = 3;
function f1(a, n) { let c = 0, d = 128,x=0;
  for (let i = 0; i < n; i++) {
    a=i;if (a/7) x=1; c = (a / (((d / a) - L)|0));
    if(c!==c)log.push(i+' '+c);
  }
}
 f1(0.1, 200);
print(log.join("\n"));
