// Bounded read-only inventory of genuine final scene+UI encoder methods.
// No shader queries, resource copying, UI input, commit, wait or presentation.
(() => {
  if(Process.id!==86029)throw Error('PID gate');
  const primary=Process.getModuleByName('libUnityFPSResolutionUnlocker.dylib');
  if(!primary.base.equals(ptr('0x1151c0000')))throw Error('primary base gate');
  function uuid(m){let p=m.base.add(32);for(let i=0;i<m.base.add(16).readU32();i++){
    const c=p.readU32(),n=p.add(4).readU32();if(n<8||n>1048576)throw Error('MachO');
    if(c===27)return Array.from(new Uint8Array(p.add(8).readByteArray(16)),v=>v.toString(16).padStart(2,'0')).join('');p=p.add(n);}return '';}
  if(uuid(primary)!=='090ca7c71f3733808603f05c2b8964ae')throw Error('UUID gate');
  const syms=primary.enumerateSymbols();
  const sym=n=>{const s=syms.find(s=>s.name===n);if(!s)throw Error(n);return s.address;};
  const key=sym('_ZL27g_ufr_cpp_spatial_frame_key');
  const nf=(n,r,a)=>new NativeFunction(Module.getGlobalExportByName(n),r,a);
  const assoc=nf('objc_getAssociatedObject','pointer',['pointer','pointer']);
  const clsOf=nf('object_getClass','pointer',['pointer']);
  const ivar=nf('class_getInstanceVariable','pointer',['pointer','pointer']);
  const offset=nf('ivar_getOffset','long',['pointer']);
  const method=nf('class_getInstanceMethod','pointer',['pointer','pointer']);
  const imp=nf('method_getImplementation','pointer',['pointer']);
  const sel=nf('sel_registerName','pointer',['pointer']);
  const selName=nf('sel_getName','pointer',['pointer']);
  const copyMethods=nf('class_copyMethodList','pointer',['pointer','pointer']);
  const superClass=nf('class_getSuperclass','pointer',['pointer']);
  const getMethodName=nf('method_getName','pointer',['pointer']);
  const getBlock=nf('imp_getBlock','pointer',['pointer']);
  const free=nf('free','void',['pointer']);
  const end=sel(Memory.allocUtf8String('endEncoding'));
  const slots=Memory.alloc(24);slots.writeByteArray(new Uint8Array(24));
  const counts=Memory.alloc(32);counts.writeByteArray(new Uint8Array(32));
  const records=Memory.alloc(4096*56);records.writeByteArray(new Uint8Array(4096*56));
  const endPointer=Memory.alloc(8).writePointer(end);
  const blocks=Memory.alloc(1024*16);blocks.writeByteArray(new Uint8Array(1024*16));
  const blockCount=Memory.alloc(4).writeU32(0);
  const native=new CModule(`
#include <gum/guminterceptor.h>
extern gpointer volatile slots[3];
extern gpointer end_selector;
extern guint counts[8];
extern guint64 records[4096][7];
extern gint atomic_increment(volatile gint*);
extern gpointer blocks[1024][2];
extern guint block_count;
void capture(GumInvocationContext* c){
 gpointer encoder=gum_invocation_context_get_nth_argument(c,0);
 gpointer selector=gum_invocation_context_get_nth_argument(c,1);
 for(guint i=0;i<block_count;i++)if(blocks[i][0]==encoder){encoder=selector;selector=blocks[i][1];break;}
 guint frame=3;for(guint i=0;i<3;i++)if(slots[i]==encoder){frame=i;break;}
 if(frame==3)return;
 guint n=(guint)atomic_increment((gint*)&counts[0])-1;
 if(n<4096){records[n][0]=frame;records[n][1]=(guint64)selector;
  for(guint j=0;j<5;j++)records[n][j+2]=(guint64)gum_invocation_context_get_nth_argument(c,j+2);}
 else atomic_increment((gint*)&counts[1]);
 if(selector==end_selector){slots[frame]=NULL;atomic_increment((gint*)&counts[2+frame]);}
}
`,{slots,counts,records,blocks,block_count:blockCount,end_selector:endPointer,atomic_increment:Module.getGlobalExportByName('OSAtomicIncrement32Barrier')});
  const hooks=[],implementations=new Set(),encoders=[],frames=[],methodNames=new Set(),ivars=new Map();
  const begin=Date.now();let done=false,poll,timer;
  function fields(object){const cls=clsOf(object),k=String(cls);if(!ivars.has(k)){
    const found={};for(const name of ['selected','encoded','pendingDescriptor']){
      const v=ivar(cls,Memory.allocUtf8String(name));if(v.isNull())throw Error('ivar '+name);found[name]=Number(offset(v));}
    ivars.set(k,found);}return ivars.get(k);}
  function finish(reason){if(done)return;done=true;hooks.forEach(h=>h.detach());clearInterval(poll);clearTimeout(timer);
    const total=counts.readU32(),events=[],histogram={};
    for(let i=0;i<Math.min(total,4096);i++){
      const r=records.add(i*56),selector=r.add(8).readPointer();
      const name=selName(selector).readUtf8String();histogram[name]=(histogram[name]||0)+1;
      events.push({frame:Number(r.readU64()),selector:name,args:Array.from({length:5},(_,j)=>String(r.add(16+j*8).readPointer()))});}
    const gameTmp = globalThis.UFR_GAME_TMP || './tmp';
    const path=`${gameTmp}/ufr-game-ui-inventory-86029.json`;
    const result={pid:Process.id,reason,readOnly:true,shaderQueries:false,frames,events,histogram,
      boundedEventLimit:4096,totalEvents:total,droppedEvents:counts.add(4).readU32(),elapsedMs:Date.now()-begin,
      observedSDKMethods:[...methodNames],hookedImplementations:implementations.size,hooksDetached:true,at:new Date().toISOString()};
    const file=new File(path,'w');file.write(JSON.stringify(result,null,2));file.flush();file.close();
    send({kind:'ui-inventory-finished',path,reason,frames:frames.length,totalEvents:total,droppedEvents:result.droppedEvents,
      histogram,hooksDetached:true,readOnly:true,elapsedMs:result.elapsedMs});}
  hooks.push(Interceptor.attach(sym('_ZL21ufr_cpp_spatial_beginP11objc_objectS0_P23MTLRenderPassDescriptor'),{onEnter(a){
    if(done||frames.length>=3)return;
    try{const frame=assoc(a[0],key);if(frame.isNull())return;const f=fields(frame);
      if(!frame.add(f.selected).readU8()||!frame.add(f.encoded).readU8()||!frame.add(f.pendingDescriptor).readPointer().equals(a[2]))return;
      const cls=clsOf(a[1]);
      if(!encoders.includes(String(cls))){encoders.push(String(cls));
        let owner=cls;
        while(!owner.isNull()){
          const count=Memory.alloc(4).writeU32(0),list=copyMethods(owner,count);
          try{for(let i=0;i<count.readU32();i++){
            const declared=list.add(i*8).readPointer(),selector=getMethodName(declared),name=selName(selector).readUtf8String();
            if(!/^(set(RenderPipelineState|Vertex(Bytes|Buffer|Buffers|BufferOffset|Texture|Textures|SamplerState|SamplerStates)|Fragment(Bytes|Buffer|Buffers|BufferOffset|Texture|Textures|SamplerState|SamplerStates)|Viewport|Viewports|ScissorRect|ScissorRects|FrontFacingWinding|CullMode|DepthClipMode|DepthBias|DepthStencilState|StencilReferenceValue|StencilFrontReferenceValue|BlendColorRed|TriangleFillMode|VisibilityResultMode|ColorStoreAction|DepthStoreAction|StencilStoreAction):|draw(Primitives|IndexedPrimitives):|use(Resource|Resources|Heap|Heaps):|memoryBarrierWith|updateFence:|waitForFence:|endEncoding$|insertDebugSignpost:|pushDebugGroup:|popDebugGroup$)/.test(name))continue;
            const m=method(cls,selector);if(m.isNull())continue;let address=imp(m);methodNames.add(name);
            const block=getBlock(address);
            if(!block.isNull()){
              const n=blockCount.readU32();if(n>=1024)throw Error('block map cap');
              blocks.add(n*16).writePointer(block);blocks.add(n*16+8).writePointer(selector);blockCount.writeU32(n+1);
              address=block.add(16).readPointer();
            }
            if(address.isNull()||implementations.has(String(address)))continue;implementations.add(String(address));hooks.push(Interceptor.attach(address,{onEnter:native.capture}));
          }}finally{if(!list.isNull())free(list);}
          owner=superClass(owner);
        }}
      const n=frames.length;frames.push({index:n,commandBuffer:String(a[0]),encoder:String(a[1]),descriptor:String(a[2]),at:new Date().toISOString()});
      slots.add(n*8).writePointer(a[1]);
    }catch(e){finish('inventory exception: '+e);}
  }}));
  poll=setInterval(()=>{if(frames.length===3&&[0,1,2].every(i=>counts.add((2+i)*4).readU32()===1))finish('three genuine final encoders ended');},25);
  timer=setTimeout(()=>finish('bounded 3s deadline'),3000);
  send({kind:'ui-inventory-ready',pid:Process.id,readOnly:true});
})();
