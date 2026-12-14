// Trusted bounded diagnostic; only explicit loading installs these temporary hooks.
// No reflection, game-setting mutation, synthetic input or generated-frame presentation.
(() => {
  if (Process.id !== 57634) throw Error('PID gate');
  const tag = 'uniformA57634';
  const unity = Process.getModuleByName('UnityFramework');
  if (!unity.base.equals(ptr('0x12b2c8000'))) throw Error('Unity identity/base gate');
  const primary = Process.getModuleByName('libUnityFPSResolutionUnlocker.dylib');
  const symbols = primary.enumerateSymbols();
  function symbol(name) { const v = symbols.find(x => x.name === name); if (!v) throw Error(name); return v.address; }
  const before = symbol('_ZL29ufr_cpp_spatial_before_renderP11objc_objectP23MTLRenderPassDescriptor');
  const begin = symbol('_ZL21ufr_cpp_spatial_beginP11objc_objectS0_P23MTLRenderPassDescriptor');
  const key = symbol('_ZL27g_ufr_cpp_spatial_frame_key');
  const driverPath = globalThis.UFR_GAME_FRAME_DRIVER || './libUFRGameFrameInputsV2.dylib';
  const driver = Module.load(driverPath);
  const observe = new NativeFunction(driver.getExportByName('ufr_fg_inputs_v2_observe'), 'void', ['pointer','pointer','int']);
  const encBegin = new NativeFunction(driver.getExportByName('ufr_fg_inputs_v2_encoder_begin'), 'void', ['pointer','pointer','pointer']);
  const arm = new NativeFunction(driver.getExportByName('ufr_fg_inputs_v2_arm'), 'int', ['pointer','pointer','uint','double']);
  const state = new NativeFunction(driver.getExportByName('ufr_fg_inputs_v2_state'), 'uint64', []);
  const isMain = new NativeFunction(Module.getGlobalExportByName('pthread_main_np'), 'int', []);
  const clsOf = new NativeFunction(Module.getGlobalExportByName('object_getClass'), 'pointer', ['pointer']);
  const getMethod = new NativeFunction(Module.getGlobalExportByName('class_getInstanceMethod'), 'pointer', ['pointer','pointer']);
  const getImp = new NativeFunction(Module.getGlobalExportByName('method_getImplementation'), 'pointer', ['pointer']);
  const sel = new NativeFunction(Module.getGlobalExportByName('sel_registerName'), 'pointer', ['pointer']);
  const selectors = ['setVertexBuffer:offset:atIndex:', 'setFragmentBuffer:offset:atIndex:',
    'setVertexBuffers:offsets:withRange:', 'setFragmentBuffers:offsets:withRange:'].map(s => sel(Memory.allocUtf8String(s)));
  const native = new CModule(`
#include <gum/guminterceptor.h>
extern void bind_one(void*,void*,guint64,guint,int);
extern void bind_array(void*,void*const*,const guint64*,guint64,guint64,int);
extern const void *sel_v, *sel_f, *sel_va, *sel_fa;
void bindings(GumInvocationContext *c) {
 void *e=gum_invocation_context_get_nth_argument(c,0);
 const void *s=gum_invocation_context_get_nth_argument(c,1);
 void *b=gum_invocation_context_get_nth_argument(c,2);
 guint64 a=(guint64)gum_invocation_context_get_nth_argument(c,3);
 guint64 i=(guint64)gum_invocation_context_get_nth_argument(c,4);
 if(s==sel_v || s==sel_f) bind_one(e,b,a,(guint)i,s==sel_f);
 else if(s==sel_va || s==sel_fa)
  bind_array(e,(void*const*)b,(const guint64*)a,i,
    (guint64)gum_invocation_context_get_nth_argument(c,5),s==sel_fa);
}`, {
    bind_one: driver.getExportByName('ufr_fg_inputs_v2_bind'),
    bind_array: driver.getExportByName('ufr_fg_inputs_v2_bind_array'),
    sel_v: Memory.alloc(Process.pointerSize).writePointer(selectors[0]),
    sel_f: Memory.alloc(Process.pointerSize).writePointer(selectors[1]),
    sel_va: Memory.alloc(Process.pointerSize).writePointer(selectors[2]),
    sel_fa: Memory.alloc(Process.pointerSize).writePointer(selectors[3])
  });
  const hooks = [], implementations = new Set(), classes = new Set(), records = [];
  const tagPointer = Memory.allocUtf8String(tag), start = Date.now();
  let done = false, armed = null, timer, poll, callbacks = 0;
  function readState() { const v=Number(state()); return {encoded:v%65536,completed:Math.floor(v/65536)%65536,errors:Math.floor(v/4294967296)}; }
  function finish(reason) {
    if(done)return;done=true;for(const h of hooks)h.detach();clearTimeout(timer);clearInterval(poll);
    send({kind:'uniform-finished',tag,pid:Process.id,reason,armed,state:readState(),callbacks,
      elapsedMs:Date.now()-start,at:new Date().toISOString(),records,
      encoderClasses:[...classes],actualBufferMethodImplementations:[...implementations],
      hooksDetached:true,displayUnchanged:true,
      cameraAssociation:'CPU snapshots are candidates; GPU-copied binding bytes must identify matching frame'});
  }
  hooks.push(Interceptor.attach(before, {
    onEnter(a){this.cb=a[0];this.d=a[1];callbacks++;observe(this.cb,this.d,0);},
    onLeave(){observe(this.cb,this.d,1);}
  }));
  hooks.push(Interceptor.attach(begin, {onEnter(a){
    if(done || armed!==1)return;
    const cls=clsOf(a[1]);if(!classes.has(cls.toString())){
      classes.add(cls.toString());
      for(const s of selectors){const m=getMethod(cls,s);if(m.isNull())continue;const imp=getImp(m);
        if(imp.isNull()||implementations.has(imp.toString()))continue;
        implementations.add(imp.toString());hooks.push(Interceptor.attach(imp,{onEnter:native.bindings}));}
    }
    encBegin(a[0],a[1],a[2]);
  }}));
  hooks.push(Interceptor.attach(unity.base.add(0x117d3418), {onEnter(a){
    if(done || records.length>=32)return;
    try {const p=a[1];if(p.isNull()||p.add(216).readInt()!==2016||p.add(220).readInt()!==1260)return;
      const v=p.add(40).readPointer(),o=p.add(24).readPointer();if(v.isNull()||o.isNull())return;
      records.push({at:new Date().toISOString(),frame:p.add(96).readUInt(),sceneFrameCount:o.add(64).readUInt(),
        threadId:this.threadId,viewConstants:Array.from({length:380},(_,i)=>v.add(4*i).readFloat()),
        otherFloats:Array.from({length:20},(_,i)=>o.add(4*i).readFloat()),
        basicTransformBytes:p.add(16).readInt(),globalBytes:p.add(12).readInt()});
    }catch(e){finish('CPU snapshot error:'+e);}
  }}));
  hooks.push(Interceptor.attach(symbol('_ZL9apply_allv'), {onLeave(){
    if(armed!==null||!isMain())return;armed=arm(key,tagPointer,2,5);
    send({kind:'uniform-armed',tag,armed,at:new Date().toISOString()});if(armed!==1)finish('arm-rejected');
  }}));
  poll=setInterval(()=>{if(armed!==1)return;const s=readState();if(s.errors)finish('native-error');else if(s.completed===2)finish('two-actual-GPU-readbacks-completed');},100);
  timer=setTimeout(()=>finish('bounded-timeout'),6500);
  send({kind:'uniform-ready',tag,pid:Process.id,at:new Date().toISOString(),nativeBindingCallbacks:true});
})();
