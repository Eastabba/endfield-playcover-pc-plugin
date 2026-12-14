// Trusted explicitly loaded bounded controller, identity checked. No UI input,
// shader reflection, settings, queue commit/wait or frame presentation.
(() => {
  if(Process.id!==86029)throw Error('PID gate');
  const tag='worldA86029';
  const unity=Process.getModuleByName('UnityFramework');
  if(!unity.base.equals(ptr('0x13a604000')))throw Error('Unity base gate');
  function uuid(m){let p=m.base.add(32);for(let i=0;i<m.base.add(16).readU32();i++){
    const c=p.readU32(),n=p.add(4).readU32();if(n<8||n>1048576)throw Error('MachO');
    if(c===27)return Array.from(new Uint8Array(p.add(8).readByteArray(16)),v=>v.toString(16).padStart(2,'0')).join('');p=p.add(n);}return '';}
  if(uuid(unity)!=='40b9c95402073fd59e81e387d087d480')throw Error('Unity UUID gate');
  const primary=Process.getModuleByName('libUnityFPSResolutionUnlocker.dylib');
  if(uuid(primary)!=='090ca7c71f3733808603f05c2b8964ae')throw Error('Primary UUID gate');
  const symbols=primary.enumerateSymbols();
  function symbol(n){const s=symbols.find(x=>x.name===n);if(!s)throw Error(n);return s.address;}
  const driverPath = globalThis.UFR_GAME_FI_DRIVER || './libUFRGameFIProbeV4.dylib';
  const driver=Module.load(driverPath);
  const exp=n=>driver.getExportByName('ufr_game_fi_'+n);
  const observe=new NativeFunction(exp('observe'),'void',['pointer','pointer','int']);
  const encBegin=new NativeFunction(exp('encoder_begin'),'void',['pointer','pointer','pointer']);
  const arm=new NativeFunction(exp('arm'),'int',['pointer','pointer','uint','double','float','float','float','float','uint64','uint']);
  const state=new NativeFunction(exp('state'),'uint64',[]);
  const debug=new NativeFunction(exp('debug'),'uint64',['uint']);
  const stop=new NativeFunction(exp('stop'),'void',[]);
  const isMain=new NativeFunction(Module.getGlobalExportByName('pthread_main_np'),'int',[]);
  const clsOf=new NativeFunction(Module.getGlobalExportByName('object_getClass'),'pointer',['pointer']);
  const method=new NativeFunction(Module.getGlobalExportByName('class_getInstanceMethod'),'pointer',['pointer','pointer']);
  const implementation=new NativeFunction(Module.getGlobalExportByName('method_getImplementation'),'pointer',['pointer']);
  const sel=new NativeFunction(Module.getGlobalExportByName('sel_registerName'),'pointer',['pointer']);
  const selectors=['setVertexBuffer:offset:atIndex:','setFragmentBuffer:offset:atIndex:',
    'setVertexBuffers:offsets:withRange:','setFragmentBuffers:offsets:withRange:',
    'setVertexBytes:length:atIndex:','setFragmentBytes:length:atIndex:'].map(s=>sel(Memory.allocUtf8String(s)));
  const selectorData=selectors.map(s=>Memory.alloc(8).writePointer(s));
  const diagnostics=Memory.alloc(128);diagnostics.writeByteArray(new Uint8Array(128));
  const native=new CModule(`
#include <gum/guminterceptor.h>
extern void bind_one(void*,void*,guint64,guint,int);
extern void bind_array(void*,void*const*,const guint64*,guint64,guint64,int);
extern void bind_bytes(void*,const void*,guint64,guint,int);
extern void input_scene(const void*);
extern const void *sel_v,*sel_f,*sel_va,*sel_fa,*sel_vb,*sel_fb;
extern guint64 debug[16];
void bindings(GumInvocationContext* c){
 void* e=gum_invocation_context_get_nth_argument(c,0);
 const void* s=gum_invocation_context_get_nth_argument(c,1);
 void* b=gum_invocation_context_get_nth_argument(c,2);
 guint64 a=(guint64)gum_invocation_context_get_nth_argument(c,3);
 guint64 i=(guint64)gum_invocation_context_get_nth_argument(c,4);
 debug[0]++;debug[8]=(guint64)s;debug[9]=(guint64)sel_v;
 if(s==sel_v||s==sel_f){debug[1]++;bind_one(e,b,a,(guint)i,s==sel_f);}
 else if(s==sel_va||s==sel_fa){debug[2]++;bind_array(e,(void*const*)b,(const guint64*)a,i,(guint64)gum_invocation_context_get_nth_argument(c,5),s==sel_fa);}
 else if(s==sel_vb||s==sel_fb){debug[3]++;bind_bytes(e,b,a,(guint)i,s==sel_fb);}
}
void scene(GumInvocationContext* c){input_scene(gum_invocation_context_get_nth_argument(c,1));}
`,{bind_one:exp('bind'),bind_array:exp('bind_array'),bind_bytes:exp('inline_bytes'),input_scene:exp('render_input'),
    sel_v:selectorData[0],sel_f:selectorData[1],sel_va:selectorData[2],sel_fa:selectorData[3],
    sel_vb:selectorData[4],sel_fb:selectorData[5],debug:diagnostics});
  const capi=(n,r,a)=>new NativeFunction(unity.findExportByName(n)||Module.getGlobalExportByName(n),r,a);
  const objectClass=capi('il2cpp_object_get_class','pointer',['pointer']);
  const getMethod=capi('il2cpp_class_get_method_from_name','pointer',['pointer','pointer','int']);
  const invoke=capi('il2cpp_runtime_invoke','pointer',['pointer','pointer','pointer','pointer']);
  const unbox=capi('il2cpp_object_unbox','pointer',['pointer']);
  function camera(){
    const object=new NativeFunction(unity.base.add(0x10651f48),'pointer',[])();
    if(object.isNull())throw Error('no camera');const cls=objectClass(object),out={object:String(object)};
    for(const p of ['nearClipPlane','farClipPlane','fieldOfView','aspect']){
      const m=getMethod(cls,Memory.allocUtf8String('get_'+p),0);if(m.isNull())throw Error(p);
      const ex=Memory.alloc(8).writePointer(ptr(0));const value=invoke(m,object,ptr(0),ex);
      if(!ex.readPointer().isNull()||value.isNull())throw Error('getter exception');out[p]=unbox(value).readFloat();
    }return out;
  }
  const hooks=[],imps=new Set(),classes=new Set(),tagPointer=Memory.allocUtf8String(tag);
  const start=Date.now();let done=false,armed=null,timer,poll,cameraInput=null,callbacks=0;
  function readState(){const v=Number(state());return {encoded:v%65536,completed:Math.floor(v/65536)%65536,errors:Math.floor(v/4294967296)};}
  function finish(reason){if(done)return;done=true;for(const h of hooks)h.detach();clearTimeout(timer);clearInterval(poll);stop();
    send({kind:'game-fi-finished',tag,pid:Process.id,reason,armed,state:readState(),cameraInput,callbacks,
      scope:'outdoor offscreen input/MetalFX execution diagnostic; quality and presentation acceptance separate',
      nativeDebug:Array.from({length:12},(_,i)=>Number(debug(i))),
      nativeBindingDiagnostics:Array.from({length:16},(_,i)=>String(diagnostics.add(8*i).readU64())),
      retainedSelectorData:selectorData.map(p=>String(p.readPointer())),
      elapsedMs:Date.now()-start,at:new Date().toISOString(),hooksDetached:true,displayUnchanged:true,
      nativeModuleRetainedUntilProcessExit:true,encoderClasses:[...classes],bufferMethodImplementations:[...imps]});}
  hooks.push(Interceptor.attach(symbol('_ZL29ufr_cpp_spatial_before_renderP11objc_objectP23MTLRenderPassDescriptor'),{
    onEnter(a){this.cb=a[0];this.d=a[1];++callbacks;observe(this.cb,this.d,0);},
    onLeave(){observe(this.cb,this.d,1);}}));
  hooks.push(Interceptor.attach(symbol('_ZL21ufr_cpp_spatial_beginP11objc_objectS0_P23MTLRenderPassDescriptor'),{onEnter(a){
    if(done||armed!==1)return;const cls=clsOf(a[1]);if(!classes.has(String(cls))){classes.add(String(cls));
      for(const s of selectors){const m=method(cls,s);if(m.isNull())continue;const imp=implementation(m);
        if(imp.isNull()||imps.has(String(imp)))continue;imps.add(String(imp));hooks.push(Interceptor.attach(imp,{onEnter:native.bindings}));}}
    encBegin(a[0],a[1],a[2]);}}));
  hooks.push(Interceptor.attach(unity.base.add(0x117d3418),{onEnter:native.scene}));
  hooks.push(Interceptor.attach(symbol('_ZL9apply_allv'),{onLeave(){
    if(done||armed!==null||!isMain())return;
    try{cameraInput=camera();armed=arm(symbol('_ZL27g_ufr_cpp_spatial_frame_key'),tagPointer,4,6,
      cameraInput.nearClipPlane,cameraInput.farClipPlane,cameraInput.fieldOfView,cameraInput.aspect,uint64(cameraInput.object),0);
      send({kind:'game-fi-armed',tag,armed,cameraInput,at:new Date().toISOString()});if(armed!==1)finish('arm rejected');
    }catch(e){finish('main arm exception: '+e);}}}));
  poll=setInterval(()=>{if(armed!==1)return;const s=readState();
    if(s.encoded===4&&s.completed===4)finish('four actual source CBs completed');
    else if(s.errors&&s.completed===s.encoded)finish('native error, all accepted CBs completed');},100);
  timer=setTimeout(()=>finish('bounded timeout'),10000);
  send({kind:'game-fi-ready',tag,pid:Process.id,at:new Date().toISOString(),displayUnchanged:true});
})();
