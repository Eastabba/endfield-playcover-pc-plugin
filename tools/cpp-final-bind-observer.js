// Bounded read-only Frida ObjC snippet. Two public Metal fullscreen draws only.
// No private GPU/kernel queries, encoding, argument replacement, or UI input.
const hooks = [];
const targets = new Map();
let serial = 0, selected = 0, closed = false;
const maxTargets = 8, maxSelected = 2, maxEvents = 32, maxBytes = 512;
function close(reason) {
    if (closed) return;
    closed = true;
    hooks.forEach(h => h.detach());
    targets.clear();
    send({kind:'observerClosed', reason, selected});
}
function safe(fn) { try { return fn(); } catch (e) { return {error:String(e)}; } }
function number(x) { return Number(x.toString()); }
function texture(p) {
    if (p.isNull()) return null;
    return safe(() => {
        const t = new ObjC.Object(p);
        return {object:p.toString(), class:t.$className, width:number(t.width()), height:number(t.height()),
            format:number(t.pixelFormat()), storage:number(t.storageMode()), usage:number(t.usage())};
    });
}
function bytes(p, length) {
    const n = Math.min(length, maxBytes);
    if (p.isNull() || !Number.isSafeInteger(length) || length < 0) return null;
    return safe(() => {
        const a = new Uint8Array(p.readByteArray(n));
        const floats = [];
        const v = new DataView(a.buffer);
        for (let i=0; i+4<=a.length; i+=4) {
            const f=v.getFloat32(i,true); floats.push(Number.isFinite(f)?f:String(f));
        }
        return {suppliedBytes:length, recordedBytes:n, hex:Array.from(a,x=>x.toString(16).padStart(2,'0')).join(''), floats};
    });
}
function event(args, data) {
    const t = targets.get(args[0].toString());
    if (closed || !t || t.firstDraw || t.events.length>=maxEvents) return;
    t.events.push(data);
}
function bindBuffer(args, stage) {
    if (!targets.has(args[0].toString())) return;
    const item = safe(() => {
        const offset=number(args[3]), index=number(args[4]);
        if (args[2].isNull()) return {stage,kind:'buffer',object:null,offset,index};
        const b = new ObjC.Object(args[2]), length=number(b.length()), storage=number(b.storageMode());
        const info={stage,kind:'buffer',object:args[2].toString(),offset,index,length,storage};
        // Contents is only meaningful for CPU-addressable buffers. Never read Private GPU memory.
        if ((storage===0 || storage===1) && Number.isSafeInteger(offset) && offset>=0 && offset<length) {
            const p=b.contents(); if (!p.isNull()) info.bytes=bytes(p.add(offset),Math.min(length-offset,maxBytes));
        }
        return info;
    });
    event(args,item);
}
function hook(cls, name, callbacks) {
    const m=ObjC.classes[cls][name];
    if (!m) return;
    hooks.push(Interceptor.attach(m.implementation,callbacks));
}
hook('AGXG16XFamilyCommandBuffer','- renderCommandEncoderWithDescriptor:',{
    onEnter(args) {
        if (closed || targets.size>=maxTargets || selected>=maxSelected) return;
        const info=safe(()=> {
            const d=new ObjC.Object(args[2]);
            return texture(d.colorAttachments().objectAtIndexedSubscript_(0).texture().handle);
        });
        if (info && info.width===3024 && info.height===1890 && info.format===80)
            this.target={serial:++serial,commandBuffer:args[0].toString(),drawable:info,events:[],firstDraw:false};
    },
    onLeave(retval) {
        if (!this.target || closed || retval.isNull()) return;
        this.target.encoder=retval.toString();
        targets.set(retval.toString(),this.target);
    }
});
for (const stage of ['Vertex','Fragment']) {
    hook('AGXG16XFamilyRenderContext','- set'+stage+'Bytes:length:atIndex:',{
        onEnter(args) { if (targets.has(args[0].toString())) event(args,{stage,kind:'bytes',index:number(args[4]),bytes:bytes(args[2],number(args[3]))}); }
    });
    hook('AGXG16XFamilyRenderContext','- set'+stage+'Buffer:offset:atIndex:',{
        onEnter(args) { bindBuffer(args,stage); }
    });
}
hook('AGXG16XFamilyRenderContext','- setRenderPipelineState:',{
    onEnter(args) {
        if (!targets.has(args[0].toString())) return;
        event(args,safe(()=>({kind:'pipeline',object:args[2].toString(),class:new ObjC.Object(args[2]).$className,
            label:String(new ObjC.Object(args[2]).label())})));
    }
});
function fragment(args, p, index) {
    const t=targets.get(args[0].toString()); if (!t || t.firstDraw) return;
    const tex=texture(p); event(args,{kind:'fragmentTexture',index,texture:tex});
    if (index===0) t.source=tex;
}
hook('AGXG16XFamilyRenderContext','- setFragmentTexture:atIndex:',{
    onEnter(args) { if (targets.has(args[0].toString())) fragment(args,args[2],number(args[3])); }
});
hook('AGXG16XFamilyRenderContext','- setFragmentTextures:withRange:',{
    onEnter(args) {
        if (!targets.has(args[0].toString()) || args[2].isNull()) return;
        const start=number(args[3]), count=number(args[4]);
        if (!Number.isSafeInteger(start) || !Number.isSafeInteger(count) || count<0 || count>16) return;
        for (let i=0;i<count;i++) fragment(args,args[2].add(i*Process.pointerSize).readPointer(),start+i);
    }
});
function draw(args) {
    const t=targets.get(args[0].toString()); if (closed || !t || t.firstDraw) return;
    t.firstDraw=true;
    const source=t.source;
    if (!source || source.format!==70 || source.storage!==2 ||
        !((source.width===3024&&source.height===1890)||(source.width===2016&&source.height===1260)) ||
        number(args[4])!==3 || selected>=maxSelected) return;
    t.selected=true; ++selected;
    t.draw={primitive:number(args[2]),vertexStart:number(args[3]),vertexCount:number(args[4])};
    t.scope='public bind arguments before original fullscreen draw; CPU buffer snapshot only, not shader execution/pixel proof';
    send({kind:'finalFullscreenBind',...t});
}
for (const name of ['- drawPrimitives:vertexStart:vertexCount:',
    '- drawPrimitives:vertexStart:vertexCount:instanceCount:',
    '- drawPrimitives:vertexStart:vertexCount:instanceCount:baseInstance:'])
    hook('AGXG16XFamilyRenderContext',name,{onEnter:draw});
hook('AGXG16XFamilyRenderContext','- endEncoding',{
    onEnter(args) { this.target=targets.get(args[0].toString()); },
    onLeave() {
        if (!this.target) return;
        targets.delete(this.target.encoder);
        if (this.target.selected) send({kind:'finalOriginalEndReturned',serial:this.target.serial,encoder:this.target.encoder});
        if (selected>=maxSelected) setTimeout(()=>close('two-world-fullscreen-draws'),0);
    }
});
setTimeout(()=>close('10-second-bound'),10000);
send({kind:'observerInstalled',installedHooks:hooks.length,maxSelected,maxEvents,maxBytes,deadlineSeconds:10,readOnly:true});
