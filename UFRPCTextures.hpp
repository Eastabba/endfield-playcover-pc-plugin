#pragma once
#include "UFRPCTexturePack.hpp"
#include "UFRPCTextureGPU.hpp"
#include <string>
#include <unordered_set>
#include <sys/stat.h>
#include <fcntl.h>

// Unity retains its platform-specific shaders, materials and asset containers.
// New Texture2D objects own decoded PC pixels; only proven material mappings
// may be rebound, after a GPU byte comparison on the game's command buffer.
#define UFR_PC_PACK_SYMBOLS(N) \
    extern "C" const unsigned char ufr_pc_texture_blob_part_##N[] __attribute__((weak_import)); \
    extern "C" const unsigned char ufr_pc_texture_blob_part_##N##_end[] __attribute__((weak_import));
UFR_PC_PACK_SYMBOLS(0) UFR_PC_PACK_SYMBOLS(1) UFR_PC_PACK_SYMBOLS(2) UFR_PC_PACK_SYMBOLS(3)
UFR_PC_PACK_SYMBOLS(4) UFR_PC_PACK_SYMBOLS(5) UFR_PC_PACK_SYMBOLS(6) UFR_PC_PACK_SYMBOLS(7)
#undef UFR_PC_PACK_SYMBOLS
namespace UFRPCTexturesV1 {
struct API {
    Il2CppClass* texture=nullptr;Il2CppClass* material=nullptr;
    Il2CppObject* (*objectNew)(Il2CppClass*)=nullptr;
    Il2CppObject* (*stringNew)(const char*)=nullptr;
    const Il2CppType* (*classType)(Il2CppClass*)=nullptr;
    Il2CppObject* (*typeObject)(const Il2CppType*)=nullptr;
    uintptr_t (*arrayLength)(Il2CppObject*)=nullptr;
    uint32_t (*arrayHeader)(void)=nullptr;
    uint32_t (*hold)(Il2CppObject*,bool)=nullptr;
    Il2CppObject* (*held)(uint32_t)=nullptr;
    void (*release)(uint32_t)=nullptr;
    char* (*typeName)(const Il2CppType*)=nullptr;
    void (*freeName)(void*)=nullptr;
    const MethodInfo *ctor=nullptr,*raw=nullptr,*apply=nullptr,*external=nullptr,*native=nullptr,*name=nullptr,*setName=nullptr,
        *width=nullptr,*height=nullptr,*mips=nullptr,*format=nullptr,*find=nullptr,*getTexture=nullptr,
        *setTexture=nullptr,*getShader=nullptr,*destroy=nullptr,*getFlags=nullptr,*setFlags=nullptr;
    const MethodInfo *propertyCount=nullptr,*propertyName=nullptr,*propertyType=nullptr;
    // Optional retained overloads; stripped Shader reflection must not make
    // initialization fail, nor force guesses about texture property names.
    const MethodInfo *texturePropertyIDs=nullptr,*getTextureID=nullptr,*setTextureID=nullptr;
};
static API api;
struct TextureSlot {
    NSString* name=nil;
    int32_t id=0;
    bool byID=false;
};
struct Item {
    NSDictionary* entry=nil;uint32_t handle=0;id<MTLTexture> native=nil;
    NSDictionary* gpu=nil;NSString* phase=@"pending";double uploadedAt=0;bool queued=false;
    bool preparationQueued=false;
    bool controlRestoreRequested=false;
    uint64_t bindings=0,generation=0;
    uint32_t originalRoot=0;
    bool originalProtected=false;
    NSString* boundSlot=nil;
    int32_t boundPropertyID=0;
    bool boundByPropertyID=false;
    NSString* boundShader=nil;
    int32_t originalWidth=0,originalHeight=0,originalMips=0,originalFormat=0;
    std::vector<uint32_t> materialRoots;
    std::shared_ptr<UFRPCTextureDrawV1::Record> drawAudit;
    std::shared_ptr<UFRPCTextureDrawV1::Record> originalDrawAudit;
    NSDictionary* originalDrawEvidenceAtRestore=nil;
};
struct ReadRequest { size_t index;uint64_t generation;id<MTLTexture> native;NSDictionary* entry;const uint8_t* payload;size_t bytes; };
static UFRPCTexturePackV1::Pack pack;
static std::vector<Item> items;
static std::mutex pendingMutex;
static std::vector<ReadRequest> pending;
static std::atomic<bool> hasPending{false};
static bool initialized=false,ready=false;
static NSString* initializationError=nil;
static uint64_t uploadedBytes=0;
static uint64_t configuredBudgetBytes=0,safeBudgetBytes=0,metalAllocatedAtInit=0,metalRecommendedAtInit=0;
static uint64_t nativePreparationStarted=0,nativePreparationCompleted=0,nativePreparationFailed=0;
static uint64_t externalWrapCompleted=0,externalFallbackManaged=0;
static double lastNativePreparationMs=0,lastExternalWrapMs=0;
static dispatch_queue_t nativePreparationQueue(void) {
    static dispatch_queue_t queue;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        queue=dispatch_queue_create("com.ufr.pc-textures.native-preparation", DISPATCH_QUEUE_SERIAL);
        dispatch_set_target_queue(queue, dispatch_get_global_queue(QOS_CLASS_UTILITY, 0));
    });
    return queue;
}
// Material discovery calls Resources.FindObjectsOfTypeAll plus managed shader
// reflection. Keep that work incremental; scanning all embedded entries in one
// main-queue tick can starve Unity's frame loop while it holds global locks.
static size_t bindCursor=0;
static uint64_t bindAttempts=0,bindCompleted=0;
static double lastBindElapsedMs=0;
static NSString* lastBindName=nil;
// Auto targets are keyed by the original Unity texture name. Build one
// scene-wide name index before attempting the expensive per-item material
// walk; otherwise every embedded entry enumerates every live material even
// when the current scene contains no actor asset.
static std::unordered_set<std::string> materialTextureNames;
static bool materialIndexReady=false;
static uint64_t materialIndexScans=0,materialIndexMatches=0;
static double materialIndexLastScan=-1000.0,materialIndexLastElapsedMs=0;
static bool materialIndexRefreshRequested=false;
static double materialIndexNextRefresh=-1000.0;
// A full Resources.FindObjectsOfTypeAll walk can cover several thousand
// materials. Keep the managed array rooted, then inspect it in short main
// queue slices so a refresh cannot monopolize a frame for a second or more.
static uint32_t materialScanRoot=0;
static uintptr_t materialScanCount=0,materialScanCursor=0,materialScanHeader=0;
static double materialScanStarted=0;
static bool materialScanInProgress=false;
static std::vector<TextureSlot> materialScanSlots;
static size_t materialScanSlotCursor=0;
static bool materialScanSlotsReady=false;
static std::unordered_set<std::string> materialScanWanted;
static std::unordered_set<std::string> materialScanMatches;
// The first scan can legitimately run while only bootstrap materials are
// alive.  Do one short retry after an empty result so a 300 s steady-state
// interval cannot leave every uploaded texture stuck in awaiting-mapped-
// material for the rest of a normal scene load.
static bool materialIndexEmptyRetryAttempted=false;
// The per-entry snapshot contains the full embedded inventory and can be
// several megabytes.  GPU readback completions arrive on the main queue, so
// serializing that document for every completed texture turns asynchronous
// verification into a repeated main-thread hitch.  Keep the snapshot useful
// for diagnostics while bounding its write cadence independently.
static double lastStatusWrite=-1000.0;
static uint64_t statusWriteCount=0;
static bool statusDirty=false;
static NSDictionary* lastControlRequest=nil;
static NSString* lastControlToken=nil;
static bool EntrySelected(NSDictionary* entry) {
    const char* name=cfg_value("UFR_PC_TEXTURE_ONLY");
    return !name||!*name||[entry[@"name"] isEqual:[NSString stringWithUTF8String:name]];
}

static bool Type(const Il2CppType* type,const char* expected) {
    if(!type||!api.typeName||!api.freeName)return false;
    char* name=api.typeName(type);bool same=name&&!strcmp(name,expected);if(name)api.freeName(name);return same;
}
static const MethodInfo* Method(Il2CppClass* cls,const char* name,bool isStatic,const char* returned,
    std::initializer_list<const char*> parameters) {
    if(!cls||!f_class_get_methods||!f_method_get_name||!f_method_get_flags||!f_method_get_param_count||
       !f_method_get_return_type||!f_method_get_param)return nullptr;
    void* iterator=nullptr;const MethodInfo* result=nullptr;
    while(const MethodInfo* method=f_class_get_methods(cls,&iterator)) {
        if(strcmp(f_method_get_name(method),name)||f_method_get_param_count(method)!=parameters.size())continue;
        uint32_t impl=0;if(((f_method_get_flags(method,&impl)&16)!=0)!=isStatic||!Type(f_method_get_return_type(method),returned))continue;
        bool match=true;uint32_t index=0;
        for(const char* parameter:parameters)if(!Type(f_method_get_param(method,index++),parameter))match=false;
        if(match){if(result)return nullptr;result=method;}
    }
    return result;
}
static bool Call(const MethodInfo* method,void* self,void** args,Il2CppObject** result=nullptr) {
    if(!method||!f_runtime_invoke)return false;
    Il2CppObject* exception=nullptr;Il2CppObject* value=f_runtime_invoke(method,self,args,&exception);
    if(exception)return false;if(result)*result=value;return true;
}
template<typename T>static bool ValueArgs(const MethodInfo* method,void* self,void** args,T& value) {
    Il2CppObject* box=nullptr;if(!Call(method,self,args,&box)||!box||!f_object_unbox)return false;
    void* p=f_object_unbox(box);if(!p)return false;memcpy(&value,p,sizeof(T));return true;
}
template<typename T>static bool Value(const MethodInfo* method,void* self,T& value) {
    return ValueArgs(method,self,nullptr,value);
}
static NSString* StringValue(Il2CppObject* value) {
    int32_t length=f_string_length?f_string_length(value):0;
    const uint16_t* chars=length>0&&length<=1024&&f_string_chars?f_string_chars(value):nullptr;
    return chars?[[NSString alloc] initWithCharacters:chars length:(NSUInteger)length]:nil;
}
static NSString* Name(Il2CppObject* object) {
    Il2CppObject* value=nullptr;if(!object||!Call(api.name,object,nullptr,&value)||!value)return nil;
    return StringValue(value);
}
static id<MTLTexture> Native(Il2CppObject* object) {
    void* p=nullptr;if(!object||!Value(api.native,object,p)||!p)return nil;
    // Unity's documented Metal GetNativeTexturePtr is id<MTLTexture>.
    id<MTLTexture> texture=(__bridge id<MTLTexture>)p;
    return [texture conformsToProtocol:@protocol(MTLTexture)]?texture:nil;
}
static bool InitializeAPI(void) {
    const char* assembly="?";
    api.texture=ufr_find_loaded_class("UnityEngine","Texture2D",&assembly);
    api.material=ufr_find_loaded_class("UnityEngine","Material",&assembly);
    Il2CppClass* texture=ufr_find_loaded_class("UnityEngine","Texture",&assembly);
    Il2CppClass* object=ufr_find_loaded_class("UnityEngine","Object",&assembly);
    Il2CppClass* resources=ufr_find_loaded_class("UnityEngine","Resources",&assembly);
#define UFR_PC_API(member,symbol) api.member=(decltype(api.member))dlsym(RTLD_DEFAULT,symbol)
    UFR_PC_API(objectNew,"il2cpp_object_new");UFR_PC_API(stringNew,"il2cpp_string_new");
    UFR_PC_API(classType,"il2cpp_class_get_type");UFR_PC_API(typeObject,"il2cpp_type_get_object");
    UFR_PC_API(arrayLength,"il2cpp_array_length");UFR_PC_API(arrayHeader,"il2cpp_array_object_header_size");
    UFR_PC_API(hold,"il2cpp_gchandle_new");UFR_PC_API(held,"il2cpp_gchandle_get_target");UFR_PC_API(release,"il2cpp_gchandle_free");
    UFR_PC_API(typeName,"il2cpp_type_get_name");UFR_PC_API(freeName,"il2cpp_free");
#undef UFR_PC_API
    if(!api.objectNew||!api.stringNew||!api.classType||!api.typeObject||!api.arrayLength||!api.arrayHeader||
       !api.hold||!api.held||!api.release||!api.typeName||!api.freeName)return false;
    api.ctor=Method(api.texture,".ctor",false,"System.Void",{"System.Int32","System.Int32","UnityEngine.TextureFormat","System.Int32","System.Boolean"});
    api.raw=Method(api.texture,"LoadRawTextureData",false,"System.Void",{"System.IntPtr","System.Int32"});
    api.apply=Method(api.texture,"Apply",false,"System.Void",{"System.Boolean","System.Boolean"});
    // Unity's documented external-texture bridge leaves the Metal allocation
    // and byte upload outside the managed main-thread upload path.  Keep the
    // old constructor/LoadRawTextureData path above as a verified fallback if
    // a future client build changes this signature.
    api.external=Method(api.texture,"CreateExternalTexture",true,"UnityEngine.Texture2D",
                        {"System.Int32","System.Int32","UnityEngine.TextureFormat","System.Boolean","System.Boolean","System.IntPtr"});
    api.native=Method(texture,"GetNativeTexturePtr",false,"System.IntPtr",{});
    api.name=Method(object,"get_name",false,"System.String",{});api.setName=Method(object,"set_name",false,"System.Void",{"System.String"});
    api.width=Method(texture,"get_width",false,"System.Int32",{});api.height=Method(texture,"get_height",false,"System.Int32",{});
    api.mips=Method(texture,"get_mipmapCount",false,"System.Int32",{});
    api.format=Method(api.texture,"get_format",false,"UnityEngine.TextureFormat",{});
    Il2CppClass* shader=ufr_find_loaded_class("UnityEngine","Shader",&assembly);
    api.propertyCount=Method(shader,"get_propertyCount",false,"System.Int32",{});
    api.propertyName=Method(shader,"GetPropertyName",false,"System.String",{"System.Int32"});
    api.propertyType=Method(shader,"GetPropertyType",false,"UnityEngine.Rendering.ShaderPropertyType",{"System.Int32"});
    if(!api.propertyType)api.propertyType=Method(shader,"GetPropertyType",false,"UnityEngine.ShaderPropertyType",{"System.Int32"});
    api.find=Method(resources,"FindObjectsOfTypeAll",true,"UnityEngine.Object[]",{"System.Type"});
    api.getTexture=Method(api.material,"GetTexture",false,"UnityEngine.Texture",{"System.String"});
    api.setTexture=Method(api.material,"SetTexture",false,"System.Void",{"System.String","UnityEngine.Texture"});
    api.texturePropertyIDs=Method(api.material,"GetTexturePropertyNameIDs",false,"System.Int32[]",{});
    api.getTextureID=Method(api.material,"GetTexture",false,"UnityEngine.Texture",{"System.Int32"});
    api.setTextureID=Method(api.material,"SetTexture",false,"System.Void",{"System.Int32","UnityEngine.Texture"});
    api.getShader=Method(api.material,"get_shader",false,"UnityEngine.Shader",{});
    api.destroy=Method(object,"Destroy",true,"System.Void",{"UnityEngine.Object"});
    api.getFlags=Method(object,"get_hideFlags",false,"UnityEngine.HideFlags",{});
    api.setFlags=Method(object,"set_hideFlags",false,"System.Void",{"UnityEngine.HideFlags"});
    return api.ctor&&api.raw&&api.apply&&api.native&&api.name&&api.setName&&api.width&&api.height&&api.mips&&
        api.format&&api.find&&api.getTexture&&api.setTexture&&api.getShader&&api.destroy&&api.getFlags&&api.setFlags;
}
static bool Flags(Il2CppObject* object,int32_t flags) {
    void* args[]={&flags};int32_t actual=0;
    return Call(api.setFlags,object,args)&&Value(api.getFlags,object,actual)&&actual==flags;
}
static void Discard(Item& item) {
    // Restore must finish before an owned texture can be destroyed.
    if(item.bindings||!item.materialRoots.empty()||item.originalRoot)return;
    UFRPCTextureDrawV1::Unregister(item.drawAudit);item.drawAudit.reset();
    UFRPCTextureDrawV1::Unregister(item.originalDrawAudit);item.originalDrawAudit.reset();
    Il2CppObject* object=item.handle?api.held(item.handle):nullptr;
    if(object){void* args[]={object};Call(api.destroy,nullptr,args);}
    if(item.handle)api.release(item.handle);item.handle=0;item.native=nil;
    ++item.generation;
}
static id<MTLTexture> PrepareExternalMetalTexture(NSDictionary* entry,NSString** error) {
    const uint64_t baseOffset = [entry[@"offset"] unsignedLongLongValue];
    const size_t bytes = [entry[@"bytes"] unsignedLongLongValue];
    UFRProbeScope internal;
    NSString* reason = nil;
    id<MTLTexture> texture = UFRPCTextureGPUV1::Upload(g_metalDevice ?: MTLCreateSystemDefaultDevice(),
        entry, bytes, [baseOffset](size_t offset, size_t length) { return pack.PayloadAt(baseOffset + offset, length); },
        reason);
    if (texture) texture.label = [@"UFR_PC_" stringByAppendingString:entry[@"name"]];
    if (error) *error = reason;
    return texture;
}
static bool WrapExternal(Item& item,id<MTLTexture> texture) {
    if(!texture||!api.external){item.phase=@"external-api-unavailable";return false;}
    NSDictionary* entry=item.entry;int32_t width=[entry[@"width"] intValue],height=[entry[@"height"] intValue];
    int32_t format=[entry[@"format"] intValue],mips=[entry[@"mip_count"] intValue];bool linear=[entry[@"linear"] boolValue];
    bool mipChain=mips>1;void* nativePointer=(__bridge void*)texture;
    void* arguments[]={&width,&height,&format,&mipChain,&linear,&nativePointer};Il2CppObject* object=nullptr;
    if(!Call(api.external,nullptr,arguments,&object)||!object){item.phase=@"external-texture-create-failed";return false;}
    item.handle=api.hold(object,false);
    if(!item.handle){item.phase=@"external-texture-root-failed";void* destroyArgs[]={object};Call(api.destroy,nullptr,destroyArgs);return false;}
    NSString* label=[@"UFR_PC_" stringByAppendingString:entry[@"name"]];Il2CppObject* name=api.stringNew(label.UTF8String);void* named[]={name};
    if(!Flags(object,32)||!Call(api.setName,object,named)) {item.phase=@"external-texture-lifetime-guard-failed";Discard(item);return false;}
    int32_t actualW=0,actualH=0,actualMips=0,actualFormat=0;
    id<MTLTexture> actualNative=Native(object);
    if(!actualNative||actualNative!=texture||!Value(api.width,object,actualW)||!Value(api.height,object,actualH)||
       !Value(api.mips,object,actualMips)||!Value(api.format,object,actualFormat)||actualW!=width||actualH!=height||
       actualMips!=mips||actualFormat!=format) {
        item.phase=@"external-texture-layout-mismatch";Discard(item);return false;
    }
    item.native=actualNative;item.phase=@"uploaded-external-awaiting-gpu-bytes";item.uploadedAt=since_start();
    uploadedBytes+=(uint64_t)[entry[@"bytes"] unsignedLongLongValue];++externalWrapCompleted;
    ULogD("[PCTEX] uploaded path=external name=%s format=%d size=%dx%d mips=%d bytes=%llu storage=%lu",
         [entry[@"name"] UTF8String],format,width,height,mips,(unsigned long long)[entry[@"bytes"] unsignedLongLongValue],
         (unsigned long)actualNative.storageMode);
    return true;
}
static void Upload(Item& item) {
    NSDictionary* e=item.entry;
    Il2CppObject* object=api.objectNew(api.texture);
    if(!object){item.phase=@"allocation-failed";return;}
    item.handle=api.hold(object,false);
    if(!item.handle){item.phase=@"gc-root-failed";return;}
    int32_t w=[e[@"width"] intValue],h=[e[@"height"] intValue],format=[e[@"format"] intValue],mips=[e[@"mip_count"] intValue];
    bool linear=[e[@"linear"] boolValue];void* constructor[]={&w,&h,&format,&mips,&linear};
    const uint64_t offset=[e[@"offset"] unsignedLongLongValue];int32_t size=[e[@"bytes"] intValue];
    const uint8_t* pixels=pack.PayloadAt(offset,(size_t)size);
    if(!pixels){item.phase=@"embedded-payload-range-unavailable";Discard(item);return;}
    const void* pixelPointer=pixels;void* raw[]={&pixelPointer,&size};
    bool regenerate=false,releaseCPU=true;void* apply[]={&regenerate,&releaseCPU};
    NSString* label=[@"UFR_PC_" stringByAppendingString:e[@"name"]];Il2CppObject* name=api.stringNew(label.UTF8String);void* named[]={name};
    if(!Call(api.ctor,object,constructor)||!Flags(object,32)||!Call(api.setName,object,named)||!Call(api.raw,object,raw)||!Call(api.apply,object,apply)) {
        item.phase=@"unity-upload-exception";Discard(item);return;
    }
    int32_t actualW=0,actualH=0,actualMips=0,actualFormat=0;
    if(!Value(api.width,object,actualW)||!Value(api.height,object,actualH)||!Value(api.mips,object,actualMips)||
       !Value(api.format,object,actualFormat)||actualW!=w||actualH!=h||actualMips!=mips||actualFormat!=format) {
        item.phase=@"unity-layout-mismatch";Discard(item);return;
    }
    item.native=Native(object);
    if(!item.native){item.phase=@"native-metal-texture-unavailable";Discard(item);return;}
    item.native.label=label;item.phase=@"uploaded-awaiting-gpu-bytes";item.uploadedAt=since_start();uploadedBytes+=(uint64_t)size;
    ULogD("[PCTEX] uploaded name=%s format=%d size=%dx%d mips=%d bytes=%d; GPU comparison pending",
        [e[@"name"] UTF8String],format,w,h,mips,size);
}
static void QueueExternalPreparation(size_t index) {
    if(index>=items.size())return;
    Item& item=items[index];
    if(item.preparationQueued||![item.phase isEqual:@"pending"])return;
    const uint64_t generation=item.generation;NSDictionary* entry=item.entry;
    item.preparationQueued=true;item.phase=@"preparing-metal-texture";++nativePreparationStarted;
    dispatch_async(nativePreparationQueue(),^{@autoreleasepool{
        const double started=CFAbsoluteTimeGetCurrent();NSString* error=nil;
        id<MTLTexture> texture=PrepareExternalMetalTexture(entry,&error);
        const double elapsed=(CFAbsoluteTimeGetCurrent()-started)*1000.0;
        dispatch_async(dispatch_get_main_queue(),^{@autoreleasepool{
            if(ufr_runtime_stopping()||index>=items.size()||items[index].generation!=generation)return;
            Item& current=items[index];current.preparationQueued=false;lastNativePreparationMs=elapsed;
            if(!texture){++nativePreparationFailed;++externalFallbackManaged;current.phase=@"external-fallback-managed";
                ULogD("[PCTEX] external preparation failed name=%s elapsed=%.2fms error=%s; using managed fallback",
                     [entry[@"name"] UTF8String],elapsed,error.UTF8String?:"unknown");Upload(current);return;}
            ++nativePreparationCompleted;
            const double wrapStarted=CFAbsoluteTimeGetCurrent();
            if(!WrapExternal(current,texture)) {
                ++nativePreparationFailed;++externalFallbackManaged;current.phase=@"external-fallback-managed";
                ULogD("[PCTEX] external wrapper failed name=%s elapsed=%.2fms; using managed fallback",
                     [entry[@"name"] UTF8String],(CFAbsoluteTimeGetCurrent()-wrapStarted)*1000.0);
                Upload(current);
            } else {
                lastExternalWrapMs=(CFAbsoluteTimeGetCurrent()-wrapStarted)*1000.0;
                ULogD("[PCTEX] external wrapper complete name=%s mainThreadMs=%.2f prepMs=%.2f",
                     [entry[@"name"] UTF8String],lastExternalWrapMs,elapsed);
            }
        }});
    }});
}
static bool Layout(Il2CppObject* texture,NSDictionary* target) {
    int32_t w=0,h=0,m=0,f=0;
    return Value(api.width,texture,w)&&Value(api.height,texture,h)&&Value(api.mips,texture,m)&&Value(api.format,texture,f)&&
        w==[target[@"width"] intValue]&&h==[target[@"height"] intValue]&&m==[target[@"mip_count"] intValue]&&f==[target[@"format"] intValue];
}
static bool GetSlot(Il2CppObject* material,const TextureSlot& slot,Il2CppObject** texture) {
    if(!slot.byID&&(!slot.name.length||!api.stringNew))return false;
    int32_t id=slot.id;
    Il2CppObject* name=slot.byID?nullptr:api.stringNew(slot.name.UTF8String);
    if(!slot.byID&&!name)return false;
    void* args[]={slot.byID?static_cast<void*>(&id):static_cast<void*>(name)};
    return Call(slot.byID?api.getTextureID:api.getTexture,material,args,texture);
}
static bool SetSlot(Il2CppObject* material,const TextureSlot& slot,Il2CppObject* texture) {
    if(!slot.byID&&(!slot.name.length||!api.stringNew))return false;
    int32_t id=slot.id;
    Il2CppObject* name=slot.byID?nullptr:api.stringNew(slot.name.UTF8String);
    if(!slot.byID&&!name)return false;
    void* args[]={slot.byID?static_cast<void*>(&id):static_cast<void*>(name),texture};
    return Call(slot.byID?api.setTextureID:api.setTexture,material,args);
}
static TextureSlot BoundSlot(const Item& item) {
    return {item.boundSlot?:item.entry[@"target"][@"slot"],item.boundPropertyID,item.boundByPropertyID};
}
static bool SameSlot(const TextureSlot& a,const TextureSlot& b) {
    return a.byID==b.byID&&(a.byID?a.id==b.id:[a.name isEqual:b.name]);
}
// A GC handle roots the managed wrapper but does not by itself protect Unity's
// native Texture from Resources.UnloadUnusedAssets. Flag32 protects only the
// plugin resource, plus the exact original while a reversible binding needs it.
// Do not overwrite a slot that the game has since changed to another texture.
static bool Restore(Item& item) {
    if(!item.originalRoot)return item.materialRoots.empty();
    Il2CppObject* original=api.held(item.originalRoot);
    const TextureSlot slot=BoundSlot(item);
    if(!slot.byID&&!slot.name){item.phase=@"restore-slot-unavailable";return false;}
    bool success=true;
    for(uint32_t root:item.materialRoots) {
        Il2CppObject* material=api.held(root);if(!material||!Name(material))continue;
        Il2CppObject* current=nullptr;
        if(!GetSlot(material,slot,&current)){success=false;continue;}
        if(Native(current)!=item.native)continue;
        if(!original||!Native(original)){item.phase=@"original-native-object-lost";return false;}
        Il2CppObject* actual=nullptr;
        if(!SetSlot(material,slot,original)||!GetSlot(material,slot,&actual)||Native(actual)!=Native(original))success=false;
    }
    if(!success){item.phase=@"restore-failed-retry-pending";return false;}
    if(item.originalProtected&&original&&Native(original)) {
        int32_t flags=0;
        if(!Value(api.getFlags,original,flags)||!Flags(original,flags&~32)){item.phase=@"original-flags-restore-failed";return false;}
    }
    for(uint32_t root:item.materialRoots)api.release(root);
    item.materialRoots.clear();api.release(item.originalRoot);item.originalRoot=0;item.originalProtected=false;
    UFRPCTextureDrawV1::Unregister(item.drawAudit);
    UFRPCTextureDrawV1::Unregister(item.originalDrawAudit);
    if(item.originalDrawAudit)item.originalDrawEvidenceAtRestore=UFRPCTextureDrawV1::Snapshot(item.originalDrawAudit);
    item.originalDrawAudit.reset();
    item.bindings=0;item.boundSlot=nil;item.boundShader=nil;
    item.boundPropertyID=0;item.boundByPropertyID=false;
    item.originalWidth=item.originalHeight=item.originalMips=item.originalFormat=0;
    item.phase=@"original-material-restored";return true;
}
// Never rescale/reinitialize an original streaming texture or replace shaders.
// A source object is selected by material, shader, slot, name and layout; all
// matching material instances must refer to the same original native texture.
static NSString* TargetShader(NSDictionary* target,NSString* material) {
    if([material isEqual:target[@"material"]])return target[@"shader"];
    for(NSDictionary* candidate in target[@"additional_materials"])
        if([material isEqual:candidate[@"material"]])return candidate[@"shader"];
    return nil;
}
static NSArray<NSString*>* FallbackSlots(NSDictionary* target) {
    id slots=target[@"slots"];
    return [slots isKindOfClass:NSArray.class]?slots:@[];
}
static NSArray<NSString*>* ShaderTextureSlots(Il2CppObject* shader,NSDictionary* target) {
    if(!shader||!api.propertyCount||!api.propertyName||!api.propertyType)return FallbackSlots(target);
    int32_t count=0;if(!Value(api.propertyCount,shader,count)||count<0||count>256)return FallbackSlots(target);
    NSMutableArray<NSString*>* slots=[NSMutableArray array];
    for(int32_t index=0;index<count;++index) {
        void* args[]={&index};Il2CppObject* name=nullptr;int32_t type=0;
        if(!Call(api.propertyName,shader,args,&name)||!ValueArgs(api.propertyType,shader,args,type))continue;
        NSString* slot=StringValue(name);
        if(type==4&&slot.length)[slots addObject:slot];
    }
    return slots.count?slots:FallbackSlots(target);
}
static bool MaterialTextureIDs(Il2CppObject* material,std::vector<TextureSlot>& slots) {
    if(!material||!api.texturePropertyIDs||!api.getTextureID||!api.setTextureID||
       !api.hold||!api.release||!api.arrayHeader||!api.arrayLength)return false;
    Il2CppObject* array=nullptr;
    if(!Call(api.texturePropertyIDs,material,nullptr,&array)||!array)return false;
    // Validate a readable array header BEFORE invoking array_length (which
    // dereferences it), then validate the complete bounded Int32 payload.
    const uintptr_t header=api.arrayHeader();std::vector<UFRRegion> regions;
    if(header<4*sizeof(void*)||header>256||header%alignof(int32_t)||
       reinterpret_cast<uintptr_t>(array)%alignof(void*)||!ufr_regions(array,header,regions))return false;
    const uint32_t root=api.hold(array,true);if(!root)return false;
    const uintptr_t count=api.arrayLength(array);
    const bool valid=count<=256&&ufr_regions(array,header+count*sizeof(int32_t),regions);
    if(valid) {
        const auto values=reinterpret_cast<const uint8_t*>(array)+header;
        for(uintptr_t i=0;i<count;++i) {
            int32_t id=0;memcpy(&id,values+i*sizeof(id),sizeof(id));
            if(std::none_of(slots.begin(),slots.end(),[id](const TextureSlot& slot){return slot.byID&&slot.id==id;}))
                slots.push_back({nil,id,true});
        }
    }
    api.release(root);return valid;
}
static std::vector<TextureSlot> MaterialTextureSlots(Il2CppObject* material,Il2CppObject* shader,NSDictionary* target) {
    std::vector<TextureSlot> slots;
    if(MaterialTextureIDs(material,slots)&&!slots.empty())return slots;
    for(NSString* name:ShaderTextureSlots(shader,target))if(name.length)slots.push_back({name,0,false});
    return slots;
}
static void Bind(Item& item) {
    if(item.controlRestoreRequested)return;
    NSDictionary* target=item.entry[@"target"];
    const bool materialMode=[target[@"mode"] isEqual:@"material"];
    const bool autoMode=[target[@"mode"] isEqual:@"auto"];
    if(!materialMode&&!autoMode)return;
    // Managed roots cannot keep native materials alive after a scene unload.
    // Re-evaluate saved slots before re-enumerating a later scene's materials.
    if(item.bindings) {
        uint64_t active=0;bool readable=true;
        const TextureSlot slot=BoundSlot(item);
        if(!slot.byID&&!slot.name){item.phase=@"bound-slot-unavailable";return;}
        for(uint32_t root:item.materialRoots) {
            Il2CppObject* material=api.held(root);if(!material||!Name(material))continue;
            Il2CppObject* current=nullptr;
            if(!GetSlot(material,slot,&current)){readable=false;continue;}
            if(Native(current)==item.native)++active;
        }
        item.bindings=active;
        if(active||!readable)return;
    }
    if(item.originalRoot&&!Restore(item))return;
    if(materialIndexReady) {
        const char* textureName=[item.entry[@"name"] UTF8String];
        if(!textureName||materialTextureNames.find(textureName)==materialTextureNames.end()) {
            // A scene can load after the initial index.  Request one bounded
            // refresh only after the cooldown has elapsed.  Without this
            // check every unresolved entry re-armed the request immediately
            // after a scan, so once the 30-second deadline passed Tick() did
            // a full Resources.FindObjectsOfTypeAll walk on every timer tick.
            const double now=since_start();
            if(!materialIndexRefreshRequested && now>=materialIndexNextRefresh)
                materialIndexRefreshRequested=true;
            item.phase=@"awaiting-mapped-material";
            return;
        }
    }
    Il2CppObject* type=api.typeObject(api.classType(api.material));void* args[]={type};Il2CppObject* array=nullptr;
    if(!type||!Call(api.find,nullptr,args,&array)||!array){item.phase=@"material-enumeration-failed";return;}
    uint32_t held=api.hold(array,true);if(!held){item.phase=@"material-array-root-failed";return;}
    const uintptr_t count=api.arrayLength(array),header=api.arrayHeader();std::vector<UFRRegion> regions;
    if(count>100000||header<16||header>256||!ufr_regions(array,header+count*sizeof(void*),regions)) {
        api.release(held);item.phase=@"invalid-material-array";return;
    }
    auto objects=(Il2CppObject**)((uint8_t*)array+header);std::vector<Il2CppObject*> matches;
    id<MTLTexture> identity=nil;Il2CppObject* original=nullptr;
    TextureSlot chosenSlot;NSString* chosenShader=nil;
    for(uintptr_t i=0;i<count;++i) {
        Il2CppObject* material=objects[i];NSString* materialName=Name(material);if(!materialName)continue;
        Il2CppObject *shader=nullptr;
        if(!Call(api.getShader,material,nullptr,&shader)||!shader)continue;
        NSString* shaderName=Name(shader);NSString* expectedShader=materialMode?TargetShader(target,materialName):nil;
        if(materialMode&&(!expectedShader||![shaderName isEqual:expectedShader]))continue;
        const std::vector<TextureSlot> slots=materialMode?std::vector<TextureSlot>{{target[@"slot"],0,false}}:
            MaterialTextureSlots(material,shader,target);
        for(const TextureSlot& candidateSlot:slots) {
            Il2CppObject* texture=nullptr;
            if(!GetSlot(material,candidateSlot,&texture)||![Name(texture) isEqual:item.entry[@"name"]])continue;
            if(materialMode&&!Layout(texture,target))continue;
            id<MTLTexture> native=Native(texture);if(!native)continue;
            if(identity&&native!=identity){api.release(held);item.phase=@"ambiguous-material-texture";return;}
            if(autoMode&&identity&&(!SameSlot(chosenSlot,candidateSlot)||![chosenShader isEqual:shaderName])) {
                api.release(held);item.phase=@"ambiguous-auto-material-slot";return;
            }
            identity=native;original=texture;chosenSlot=candidateSlot;chosenShader=shaderName;
            if(std::find(matches.begin(),matches.end(),material)==matches.end())matches.push_back(material);
        }
    }
    if(matches.empty()){api.release(held);item.phase=@"awaiting-mapped-material";return;}
    uint32_t originalRoot=api.hold(original,false);
    Il2CppObject* replacement=api.held(item.handle);
    if(!originalRoot||!replacement){if(originalRoot)api.release(originalRoot);api.release(held);item.phase=@"binding-root-failed";return;}
    const char* assembly="?";Il2CppClass* textureClass=ufr_find_loaded_class("UnityEngine","Texture",&assembly);
    for(const auto& setting: {std::make_pair("filterMode","UnityEngine.FilterMode"),std::make_pair("wrapModeU","UnityEngine.TextureWrapMode"),
                             std::make_pair("wrapModeV","UnityEngine.TextureWrapMode"),std::make_pair("wrapModeW","UnityEngine.TextureWrapMode"),
                             std::make_pair("anisoLevel","System.Int32")}) {
        const MethodInfo* get=Method(textureClass,(std::string("get_")+setting.first).c_str(),false,setting.second,{});
        const MethodInfo* set=Method(textureClass,(std::string("set_")+setting.first).c_str(),false,"System.Void",{setting.second});
        int32_t value=0;if(!get||!set||!Value(get,original,value)){api.release(originalRoot);api.release(held);item.phase=[@"sampler-signature-unavailable-" stringByAppendingString:@(setting.first)];return;}
        void* valueArgs[]={&value};if(!Call(set,replacement,valueArgs)){api.release(originalRoot);api.release(held);item.phase=[@"sampler-copy-failed-" stringByAppendingString:@(setting.first)];return;}
    }
    const MethodInfo* biasGet=Method(textureClass,"get_mipMapBias",false,"System.Single",{});
    const MethodInfo* biasSet=Method(textureClass,"set_mipMapBias",false,"System.Void",{"System.Single"});
    float bias=0;void* biasArgs[]={&bias};
    if(!biasGet||!biasSet||!Value(biasGet,original,bias)||!std::isfinite(bias)||!Call(biasSet,replacement,biasArgs)) {
        api.release(originalRoot);api.release(held);item.phase=@"sampler-copy-failed-mipMapBias";return;
    }
    int32_t originalFlags=0;
    if(Native(replacement)!=item.native||!Value(api.getFlags,original,originalFlags)||!Flags(original,originalFlags|32)) {
        api.release(originalRoot);api.release(held);item.phase=@"binding-native-lifetime-guard-failed";return;
    }
    item.originalRoot=originalRoot;item.originalProtected=!(originalFlags&32);
    item.boundSlot=chosenSlot.name;item.boundShader=chosenShader;
    item.boundPropertyID=chosenSlot.id;item.boundByPropertyID=chosenSlot.byID;
    Value(api.width,original,item.originalWidth);Value(api.height,original,item.originalHeight);
    Value(api.mips,original,item.originalMips);Value(api.format,original,item.originalFormat);
    for(Il2CppObject* material:matches) {
        uint32_t root=api.hold(material,false);
        if(!root){item.phase=@"material-root-failed";Restore(item);api.release(held);return;}
        item.materialRoots.push_back(root);
    }
    bool success=true;
    for(Il2CppObject* material:matches) {
        Il2CppObject* actual=nullptr;
        if(!SetSlot(material,chosenSlot,replacement)||!GetSlot(material,chosenSlot,&actual)||Native(actual)!=item.native){success=false;break;}
    }
    if(!success){if(Restore(item))item.phase=@"binding-failed-original-restored";}
    else {
        item.bindings=matches.size();item.phase=@"material-bound-render-output-unverified";
        if(cfg_integer("UFR_PC_TEXTURE_DRAW_AUDIT",0,0,1)) {
            item.drawAudit=UFRPCTextureDrawV1::Register(item.native,item.entry[@"name"]);
            item.originalDrawAudit=UFRPCTextureDrawV1::Register(identity,[@"ORIGINAL_" stringByAppendingString:item.entry[@"name"]]);
            item.originalDrawEvidenceAtRestore=nil;
        }
    }
    api.release(held);
}
static double MaterialIndexRefreshInterval(void) {
    return cfg_number("UFR_PC_TEXTURE_MATERIAL_SCAN_INTERVAL",300.0,30.0,900.0);
}
static double TextureStatusInterval(void) {
    return cfg_number("UFR_PC_TEXTURE_STATUS_INTERVAL",300.0,30.0,900.0);
}
static uintptr_t MaterialScanSliceObjects(void) {
    return (uintptr_t)cfg_integer("UFR_PC_TEXTURE_SCAN_SLICE",8,8,256);
}
static double MaterialScanSliceBudgetMs(void) {
    return cfg_number("UFR_PC_TEXTURE_SCAN_BUDGET_MS",3.0,1.0,12.0);
}
static bool ExternalUploadEnabled(void) {
    // External Unity textures were useful for measuring GPU byte equality, but
    // the Catalyst client can destroy/recreate the native texture during the
    // login->scene transition. Keep the managed path as the safe default; the
    // external path remains an explicit experiment for isolated validation.
    return cfg_integer("UFR_PC_TEXTURE_EXTERNAL",0,0,1)!=0;
}
#include "UFRPCTextureObserve.hpp"
static void ContinueMaterialTextureIndexScan(void) {
    if(!materialScanInProgress||!materialScanRoot)return;
    Il2CppObject* array=api.held(materialScanRoot);
    if(!array){
        materialScanInProgress=false;materialScanRoot=0;materialScanCount=materialScanCursor=materialScanHeader=0;
        materialScanSlots.clear();materialScanSlotCursor=0;materialScanSlotsReady=false;
        OriginalObservationScanError(@"material-scan-root-unavailable");
        return;
    }
    auto objects=(Il2CppObject**)((uint8_t*)array+materialScanHeader);
    const double sliceStarted=CFAbsoluteTimeGetCurrent();
    const uintptr_t objectLimit=MaterialScanSliceObjects();
    const double budgetSeconds=MaterialScanSliceBudgetMs()/1000.0;
    uintptr_t processed=0;
    while(materialScanCursor<materialScanCount) {
        Il2CppObject* material=objects[materialScanCursor];
        if(!materialScanSlotsReady) {
            Il2CppObject* shader=nullptr;
            if(material&&api.getShader)Call(api.getShader,material,nullptr,&shader);
            materialScanSlots=material?MaterialTextureSlots(material,shader,items.front().entry[@"target"]):std::vector<TextureSlot>{};
            materialScanSlotCursor=0;materialScanSlotsReady=true;
        }
        while(materialScanSlotCursor<materialScanSlots.size()) {
            const TextureSlot& slot=materialScanSlots[materialScanSlotCursor++];Il2CppObject* texture=nullptr;
            if(GetSlot(material,slot,&texture)&&texture) {
                NSString* name=Name(texture);const char* utf8=name.UTF8String;
                if(utf8&&materialScanWanted.find(utf8)!=materialScanWanted.end())materialScanMatches.emplace(utf8);
                ObserveOriginalCandidate(texture,name,material,slot);
            }
            // A single material may expose 256 texture IDs. Resume inside that
            // material rather than spending its whole list in one frame.
            if(CFAbsoluteTimeGetCurrent()-sliceStarted>=budgetSeconds) {
                OriginalObservationScanProgress(false,materialScanCount,materialScanCursor,false);
                return;
            }
        }
        materialScanSlots.clear();materialScanSlotCursor=0;materialScanSlotsReady=false;++materialScanCursor;
        // Keep each slice bounded by both object count and wall-clock budget.
        // Safe profiles use a small limit; isolated scene audits can raise it
        // without changing the production default or monopolizing the frame.
        if(++processed>=objectLimit||CFAbsoluteTimeGetCurrent()-sliceStarted>=budgetSeconds)break;
    }
    if(materialScanCursor<materialScanCount) {
        OriginalObservationScanProgress(false,materialScanCount,materialScanCursor,false);
        return;
    }
    api.release(materialScanRoot);materialScanRoot=0;materialScanInProgress=false;
    materialTextureNames.swap(materialScanMatches);materialScanMatches.clear();
    materialIndexReady=true;++materialIndexScans;
    materialIndexMatches=materialTextureNames.size();
    OriginalObservationScanProgress(false,materialScanCount,materialScanCursor,true);
    if(originalObservation.active)originalObservation.phase=@"observing-original-draws";
    materialIndexLastScan=since_start();
    if(originalObservation.active&&originalObservation.kind==OriginalObservationKind::ScenePropDiffuse)
        materialIndexNextRefresh=materialIndexLastScan+30.0;
    materialIndexLastElapsedMs=(CFAbsoluteTimeGetCurrent()-materialScanStarted)*1000.0;
    if(materialIndexMatches) {
        // A later scene may unload all previously indexed materials; permit
        // one short retry for that newly empty index as well.
        materialIndexEmptyRetryAttempted=false;
    } else if(!materialIndexEmptyRetryAttempted) {
        materialIndexEmptyRetryAttempted=true;
        materialIndexNextRefresh=materialIndexLastScan+
            std::min(MaterialIndexRefreshInterval(),30.0);
        materialIndexRefreshRequested=false;
    }
    ULog("[PCTEX] material index scan=%llu live=%llu packedMatches=%llu elapsed=%.2fms slices=chunked",
         (unsigned long long)materialIndexScans,(unsigned long long)materialScanCount,
         (unsigned long long)materialIndexMatches,materialIndexLastElapsedMs);
    materialScanCount=materialScanCursor=materialScanHeader=0;
    materialScanWanted.clear();
}
static void RefreshMaterialTextureIndex(void) {
    if(materialScanInProgress){ContinueMaterialTextureIndexScan();return;}
    const double now=since_start();
    if(now<materialIndexNextRefresh)return;
    materialIndexRefreshRequested=false;
    materialIndexNextRefresh=now+MaterialIndexRefreshInterval();
    if(!api.material||!api.find||!api.typeObject||!api.classType||!api.hold||!api.release||
       !api.arrayLength||!api.arrayHeader||!api.getTexture||!api.name||items.empty()) {
        OriginalObservationScanError(@"material-scan-api-unavailable");return;
    }
    materialScanWanted.clear();materialScanWanted.reserve(items.size());
    for(const Item& item:items) {
        const char* name=[item.entry[@"name"] UTF8String];
        if(name&&*name)materialScanWanted.emplace(name);
    }
    Il2CppObject* type=api.typeObject(api.classType(api.material));
    void* args[]={type};Il2CppObject* array=nullptr;
    if(!type||!Call(api.find,nullptr,args,&array)||!array) {
        OriginalObservationScanError(@"material-scan-enumeration-failed");return;
    }
    uint32_t held=api.hold(array,true);const uintptr_t header=api.arrayHeader();
    const uintptr_t count=api.arrayLength(array);std::vector<UFRRegion> regions;
    if(!held||count>100000||header<16||header>256||!ufr_regions(array,header+count*sizeof(void*),regions)) {
        if(held)api.release(held);
        OriginalObservationScanError(@"material-scan-array-invalid");return;
    }
    materialScanMatches.clear();materialScanMatches.reserve(materialScanWanted.size());
    materialScanSlots.clear();materialScanSlotCursor=0;materialScanSlotsReady=false;
    materialScanRoot=held;materialScanCount=count;materialScanCursor=0;materialScanHeader=header;
    materialScanStarted=CFAbsoluteTimeGetCurrent();materialScanInProgress=true;
    OriginalObservationScanProgress(true,count,0,false);
    ContinueMaterialTextureIndexScan();
}
static void Snapshot(bool force=false) {
    const double now=since_start();
    if(!force&&now-lastStatusWrite<TextureStatusInterval()){statusDirty=true;return;}
    NSMutableArray* records=[NSMutableArray array];
    for(const Item& item:items) {
        NSDictionary* drawEvidence = item.drawAudit ? UFRPCTextureDrawV1::Snapshot(item.drawAudit) : nil;
        NSMutableDictionary* r=[@{@"name":item.entry[@"name"],@"source":item.entry[@"source"],@"target":item.entry[@"target"],
            @"width":item.entry[@"width"],@"height":item.entry[@"height"],@"mipCount":item.entry[@"mip_count"],
            @"format":item.entry[@"format"],@"linear":item.entry[@"linear"],
            @"sourcePayloadSHA256":item.entry[@"sha256"],@"phase":item.phase,@"materialBindings":@(item.bindings),
            @"bindingSuppressed":@(item.controlRestoreRequested),
            @"gpuByteReadback":item.gpu?:@{},@"renderedImprovementVerified":@NO,
            @"gpuDrawEvidence":drawEvidence?:@{},
            @"renderedImprovementEvidence":@"A completed draw with the replacement texture proves render-path use only; shader sampling and visible pixel gain remain unverified"} mutableCopy];
        if(drawEvidence)r[@"drawAudit"]=drawEvidence;
        if(item.originalDrawAudit)r[@"originalGPUDrawEvidence"]=UFRPCTextureDrawV1::Snapshot(item.originalDrawAudit);
        else if(item.originalDrawEvidenceAtRestore)r[@"originalGPUDrawEvidenceAtRestore"]=item.originalDrawEvidenceAtRestore;
        Il2CppObject* object=item.handle?api.held(item.handle):nullptr;int32_t flags=0;
        r[@"unityNativeObjectAlive"]=@(object&&Native(object)==item.native);
        if(object&&Value(api.getFlags,object,flags))r[@"unityHideFlags"]=@(flags);
        if(item.native)r[@"metal"]=@{@"identity":[NSString stringWithFormat:@"%p",(__bridge void*)item.native],
            @"width":@(item.native.width),@"height":@(item.native.height),@"mipCount":@(item.native.mipmapLevelCount),
            @"pixelFormat":@(item.native.pixelFormat),@"storageMode":@(item.native.storageMode),@"label":item.native.label?:@""};
        if(item.boundSlot)r[@"boundSlot"]=item.boundSlot;
        if(item.originalRoot) {
            r[@"bindingDiscoveryMethod"]=item.boundByPropertyID?@"Material.GetTexturePropertyNameIDs":@"named-texture-slot";
            if(item.boundByPropertyID) {
                r[@"boundPropertyID"]=@(item.boundPropertyID);
                r[@"propertyIDScope"]=@"diagnostic only, valid for this pid; never used as persisted asset identity";
            }
        }
        if(item.boundShader)r[@"boundShader"]=item.boundShader;
        if(item.originalRoot)r[@"originalLayout"]=@{@"width":@(item.originalWidth),@"height":@(item.originalHeight),
            @"mipCount":@(item.originalMips),@"format":@(item.originalFormat)};
        if(item.originalRoot) {
            id<MTLTexture> original=Native(api.held(item.originalRoot));
            if(original)r[@"originalMetal"]=@{@"width":@(original.width),@"height":@(original.height),
                @"mipCount":@(original.mipmapLevelCount),@"pixelFormat":@(original.pixelFormat),
                @"identity":[NSString stringWithFormat:@"%p",(__bridge void*)original]};
        }
        [records addObject:r];
    }
    id<MTLDevice> device=g_metalDevice;
    NSDictionary* budget=@{@"configuredBytes":@(configuredBudgetBytes),@"safeBytes":@(safeBudgetBytes),
        @"metalAllocatedAtInit":@(metalAllocatedAtInit),@"metalRecommendedAtInit":@(metalRecommendedAtInit),
        @"metalCurrentAllocated":device?@(device.currentAllocatedSize):(id)[NSNull null],
        @"metalRecommendedWorkingSet":device?@(device.recommendedMaxWorkingSetSize):(id)[NSNull null],
        @"physicalMemory":@(NSProcessInfo.processInfo.physicalMemory),
        @"policy":@"config <= min(device recommended working set - current allocation - 1 GiB reserve, physical-memory fallback); embedded compressed payload is not capped at 512 MiB"};
    NSDictionary* record=@{@"schema":@"ufr.pc-textures.status.v1",@"pid":@(getpid()),@"timeUnixSeconds":@(NSDate.date.timeIntervalSince1970),
        @"mode":@(cfg_integer("UFR_PC_TEXTURES",0,0,2)),@"initialized":@(initialized),@"ready":@(ready),
        @"initializationError":initializationError?:@"",@"decodedPackBytes":@(pack.payloadBytes),@"uploadedBytes":@(uploadedBytes),
        @"bindingCursor":@(bindCursor),@"bindingAttempts":@(bindAttempts),@"bindingCompleted":@(bindCompleted),
        @"bindingBudget":@(cfg_integer("UFR_PC_TEXTURE_BIND_BATCH",1,1,4)),
        @"lastBindElapsedMs":@(lastBindElapsedMs),@"lastBindName":lastBindName?:@"",
        @"materialIndexReady":@(materialIndexReady),@"materialIndexScans":@(materialIndexScans),
        @"materialIndexMatches":@(materialIndexMatches),@"materialIndexLastScan":@(materialIndexLastScan),
        @"materialIndexLastElapsedMs":@(materialIndexLastElapsedMs),
        @"materialIndexScanInProgress":@(materialScanInProgress),
        @"materialIndexScanCursor":@(materialScanCursor),@"materialIndexScanCount":@(materialScanCount),
        @"materialScanSliceObjects":@(MaterialScanSliceObjects()),
        @"materialScanSliceBudgetMs":@(MaterialScanSliceBudgetMs()),
        @"materialScanSlotCursor":@(materialScanSlotCursor),@"materialScanSlotCount":@(materialScanSlots.size()),
        @"materialPropertyIDAPI":@(api.texturePropertyIDs&&api.getTextureID&&api.setTextureID),
        @"managedArrayHeaderBytes":@(api.arrayHeader?api.arrayHeader():0),
        @"materialIndexRefreshRequested":@(materialIndexRefreshRequested),
        @"materialIndexNextRefresh":@(materialIndexNextRefresh),
        @"statusDirty":@(statusDirty),@"statusWriteCount":@(statusWriteCount),
        @"statusLastWrite":@(lastStatusWrite),
        @"uploadPath":(ExternalUploadEnabled()&&api.external)?@"metal-external-async":@"unity-managed-fallback",
        @"externalTextureMethod":@(api.external!=nullptr),@"nativePreparationStarted":@(nativePreparationStarted),
        @"nativePreparationCompleted":@(nativePreparationCompleted),@"nativePreparationFailed":@(nativePreparationFailed),
        @"externalWrapCompleted":@(externalWrapCompleted),@"externalFallbackManaged":@(externalFallbackManaged),
        @"lastNativePreparationMs":@(lastNativePreparationMs),@"lastExternalWrapMs":@(lastExternalWrapMs),
        @"sourceSHA256":@UFR_BUILD_SOURCE_SHA,@"budget":budget,@"entries":records,
        @"selectedTextureName":cfg_value("UFR_PC_TEXTURE_ONLY")?@(cfg_value("UFR_PC_TEXTURE_ONLY")):@"",
        @"lastControlRequest":lastControlRequest?:@{},
        @"originalObservation":OriginalObservationSnapshot(),
        @"interpretation":@"GPU byte equality proves the declared Metal texture contains the exact embedded source bytes. The preferred path prepares MTLTexture data on a utility queue and only wraps it with Unity CreateExternalTexture on the main queue; managed LoadRawTextureData/Apply is retained as a compatibility fallback. Auto material binding additionally requires the live material, shader texture property and original texture name to match. Neither upload nor binding alone proves visible image improvement; no game shader/VFS mutation."};
    NSData* json=[NSJSONSerialization dataWithJSONObject:record options:NSJSONWritingPrettyPrinted error:nullptr];
    if(json&&[json writeToFile:[NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-pc-textures.status.json"] atomically:YES]){
        lastStatusWrite=now;++statusWriteCount;statusDirty=false;
    }
}
// The local diagnostic channel can only act on an already selected pack item,
// in this process, using the same main-thread Bind/Restore and GPU-byte gates.
static void ControlRequest(int mode) {
    // Boot's internal scope must leave a pending capture for a normal tick.
    if(g_probeInternal)return;
    NSString* path=[NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-pc-textures.request.json"];
    struct stat st={};if(lstat(path.fileSystemRepresentation,&st))return;
    NSData* data=nil;
    if(S_ISREG(st.st_mode)&&st.st_size>0&&st.st_size<=8192) {
        const int fd=open(path.fileSystemRepresentation,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
        if(fd>=0) {
            uint8_t bytes[8193];const ssize_t count=read(fd,bytes,sizeof(bytes));close(fd);
            if(count>0&&count<=8192)data=[NSData dataWithBytes:bytes length:(NSUInteger)count];
        }
    }
    // unlink never recursively removes an unexpected directory at this path.
    unlink(path.fileSystemRepresentation);
    id parsed=data?[NSJSONSerialization JSONObjectWithData:data options:0 error:nullptr]:nil;
    NSDictionary* request=[parsed isKindOfClass:NSDictionary.class]?parsed:@{};
    NSString* token=[request[@"token"] isKindOfClass:NSString.class]?request[@"token"]:@"";
    NSString* name=[request[@"name"] isKindOfClass:NSString.class]?request[@"name"]:@"";
    NSString* action=[request[@"action"] isKindOfClass:NSString.class]?request[@"action"]:@"";
    if(token.length&&[token isEqual:lastControlToken]) {
        // A repeated token must be observable as a rejected request.  Leaving
        // the previous acknowledgement in place lets a CLI poller mistake an
        // ignored request for a fresh one.
        lastControlRequest=@{ @"token":token, @"name":name, @"action":action,
            @"result":@"duplicate-token-ignored", @"pid":@(getpid()),
            @"timeUnixSeconds":@(NSDate.date.timeIntervalSince1970) };
        Snapshot(true);return;
    }
    NSString* result=@"invalid-request";
    const bool valid=[request[@"schema"] isEqual:@"ufr.pc-textures.request.v1"]&&
        [request[@"pid"] isKindOfClass:NSNumber.class]&&[request[@"pid"] longLongValue]==getpid()&&
        token.length>0&&token.length<=128&&name.length>0&&name.length<=256&&
        ([action isEqual:@"bind"]||[action isEqual:@"restore"]||[action isEqual:@"snapshot"]||[action isEqual:@"capture"]||
         [action isEqual:@"observe"]||[action isEqual:@"observe-scene"]||[action isEqual:@"observe-stop"]);
    if(valid) {
        Item* item=nullptr;
        for(Item& candidate:items)if(EntrySelected(candidate.entry)&&[candidate.entry[@"name"] isEqual:name]){item=&candidate;break;}
        if(!item)result=@"selected-texture-unavailable";
        else if([action isEqual:@"observe"]||[action isEqual:@"observe-scene"])
            result=mode==2?StartOriginalObservation(token,[action isEqual:@"observe-scene"]?
                OriginalObservationKind::ScenePropDiffuse:OriginalObservationKind::PCDiffuse):@"observation-disabled";
        else if([action isEqual:@"observe-stop"]) {
            if(!originalObservation.active&&!originalObservation.draining)result=@"original-observation-inactive";
            else { StopOriginalObservation(@"stopped");result=@"original-observation-stopped"; }
        }
        else if([action isEqual:@"snapshot"])result=@"snapshot";
        else if([action isEqual:@"capture"]) {
            if(mode!=2||!cfg_mtl()||!g_precisionCppResearchPersistent.load(std::memory_order_acquire)||
               !ufr_precision_cpp_safe_tag(token))result=@"persistent-spatial-capture-unavailable";
            else {
                // Read back the already active persistent Spatial path.
                // Do not call the scale/FX request controller or re-arm FX.
                const double now=since_start();ufr_cpp_spatial_evidence_arm(token,now+1.0,now+12.0);
                result=g_ufr_cpp_evidence_generation.load(std::memory_order_acquire)?@"pixel-capture-armed":@"pixel-capture-rejected";
            }
        }
        else if([action isEqual:@"restore"]) {
            item->controlRestoreRequested=true;
            result=Restore(*item)?@"restored":@"restore-retry-pending";
        } else if([action isEqual:@"bind"]) {
            if(originalObservation.active)result=@"original-observation-active";
            else if(mode!=2)result=@"binding-disabled";
            else if(![item->gpu[@"matched"] boolValue]||![item->gpu[@"gpuCompleted"] boolValue])result=@"gpu-bytes-unverified";
            else {
                item->controlRestoreRequested=false;Bind(*item);result=item->phase;
            }
        }
    }
    if(valid)lastControlToken=token;
    lastControlRequest=@{@"token":token,@"name":name,@"action":action,@"result":result,
        @"pid":@(getpid()),@"timeUnixSeconds":@(NSDate.date.timeIntervalSince1970)};
    Snapshot(true);
}
static void Tick(void) {
    // Production waits for the runtime bootstrap window; deterministic native
    // fixtures define UFR_TESTING and must exercise request/observation paths
    // immediately instead of sleeping for wall-clock time.
#if defined(UFR_TESTING)
    if(ufr_runtime_stopping())return;
#else
    if(ufr_runtime_stopping()||since_start()<10)return;
#endif
    if(OriginalObservationTick())Snapshot(true);
    const int mode=cfg_observe()?0:cfg_integer("UFR_PC_TEXTURES",0,0,2);
    if(mode!=2)for(Item& item:items)if(item.originalRoot)Restore(item);
    if(!mode) {
        StopOriginalObservation(@"pc-textures-disabled");
        if(!initialized)return;
        ControlRequest(mode);
        {std::lock_guard<std::mutex> lock(pendingMutex);pending.clear();hasPending.store(false,std::memory_order_release);}
        for(Item& item:items) {
            if(item.preparationQueued){++item.generation;item.preparationQueued=false;item.phase=@"pending";}
            if(!item.originalRoot&&item.handle) {
                const uint64_t bytes=[item.entry[@"bytes"] unsignedLongLongValue];Discard(item);uploadedBytes-=std::min(uploadedBytes,bytes);
                item.gpu=nil;item.queued=false;item.phase=@"pending";
            }
        }
        Snapshot();return;
    }
    if(!initialized) {
        initialized=true;
        const UFRPCTexturePackV1::EmbeddedPart embedded[] = {
            {ufr_pc_texture_blob_part_0,(size_t)((uintptr_t)ufr_pc_texture_blob_part_0_end-(uintptr_t)ufr_pc_texture_blob_part_0)},
            {ufr_pc_texture_blob_part_1,(size_t)((uintptr_t)ufr_pc_texture_blob_part_1_end-(uintptr_t)ufr_pc_texture_blob_part_1)},
            {ufr_pc_texture_blob_part_2,(size_t)((uintptr_t)ufr_pc_texture_blob_part_2_end-(uintptr_t)ufr_pc_texture_blob_part_2)},
            {ufr_pc_texture_blob_part_3,(size_t)((uintptr_t)ufr_pc_texture_blob_part_3_end-(uintptr_t)ufr_pc_texture_blob_part_3)},
            {ufr_pc_texture_blob_part_4,(size_t)((uintptr_t)ufr_pc_texture_blob_part_4_end-(uintptr_t)ufr_pc_texture_blob_part_4)},
            {ufr_pc_texture_blob_part_5,(size_t)((uintptr_t)ufr_pc_texture_blob_part_5_end-(uintptr_t)ufr_pc_texture_blob_part_5)},
            {ufr_pc_texture_blob_part_6,(size_t)((uintptr_t)ufr_pc_texture_blob_part_6_end-(uintptr_t)ufr_pc_texture_blob_part_6)},
            {ufr_pc_texture_blob_part_7,(size_t)((uintptr_t)ufr_pc_texture_blob_part_7_end-(uintptr_t)ufr_pc_texture_blob_part_7)},
        };
        NSString* packError=nil;
        if(!UFRPCTexturePackV1::OpenParts(embedded,sizeof(embedded)/sizeof(embedded[0]),pack,&packError)) {
            initializationError=packError;
            if(!initializationError)initializationError=@"embedded-pack-unavailable";Snapshot();return;
        }
        configuredBudgetBytes=(uint64_t)cfg_integer("UFR_PC_TEXTURE_BUDGET_MB",4096,1,8192)*1024*1024;
        id<MTLDevice> device=g_metalDevice?:MTLCreateSystemDefaultDevice();
        metalAllocatedAtInit=device?device.currentAllocatedSize:0;
        metalRecommendedAtInit=device?device.recommendedMaxWorkingSetSize:0;
        const uint64_t reserve=1024ull*1024*1024;
        const uint64_t physical=NSProcessInfo.processInfo.physicalMemory;
        const uint64_t deviceAvailable=metalRecommendedAtInit>metalAllocatedAtInit+reserve?
            metalRecommendedAtInit-metalAllocatedAtInit-reserve:0;
        const uint64_t fallback=physical/2;
        safeBudgetBytes=std::min(configuredBudgetBytes,deviceAvailable?deviceAvailable:fallback);
        NSMutableArray<NSDictionary*>* selected=[NSMutableArray array];uint64_t selectedBytes=0;
        for(NSDictionary* entry in pack.entries)if(EntrySelected(entry)) {
            const uint64_t bytes=[entry[@"bytes"] unsignedLongLongValue];
            if(bytes>safeBudgetBytes-selectedBytes){initializationError=@"decoded-selection-exceeds-metal-working-set-policy";Snapshot();return;}
            selectedBytes+=bytes;[selected addObject:entry];
        }
        if(!selected.count){initializationError=@"selected-texture-not-in-pack";Snapshot();return;}
        if(!InitializeAPI()){initializationError=@"exact-il2cpp-signatures-unavailable";Snapshot();return;}
        ULog("[PCTEX] upload path=%s CreateExternalTexture=%d managed fallback retained",
             ExternalUploadEnabled()&&api.external?"metal-external-async":"unity-managed",api.external!=nullptr);
        for(NSDictionary* e in selected){Item item;item.entry=e;
            item.controlRestoreRequested=cfg_integer("UFR_PC_TEXTURE_START_RESTORED",0,0,1)!=0;items.push_back(item);}ready=true;
    }
    if(!ready)return;
    for(Item& item:items)if(item.controlRestoreRequested&&item.originalRoot)Restore(item);
    ControlRequest(mode);
    // Discovery is already bounded inside a material and across objects.
    // Advance an active scan each tick; waiting ten ticks between slices turns
    // a few thousand materials into an hour-long startup for a single sample.
    if(materialScanInProgress)ContinueMaterialTextureIndexScan();
    const int uploadBudget=cfg_integer("UFR_PC_TEXTURE_BATCH",1,1,8);
    int uploadedThisTick=0;
    for(size_t i=0;i<items.size();++i) {
        Item& item=items[i];
        if([item.phase isEqual:@"pending"]&&uploadedThisTick<uploadBudget){
            if(ExternalUploadEnabled()&&api.external)QueueExternalPreparation(i);else Upload(item);
            ++uploadedThisTick;continue;
        }
        if(item.native&&!item.queued&&since_start()-item.uploadedAt>=2) {
            const size_t bytes=(size_t)[item.entry[@"bytes"] unsignedLongLongValue];
            const uint8_t* payload=pack.PayloadAt([item.entry[@"offset"] unsignedLongLongValue],bytes);
            if(!payload){item.phase=@"embedded-payload-range-unavailable";continue;}
            ReadRequest request{i,item.generation,item.native,item.entry,payload,bytes};
            {std::lock_guard<std::mutex> lock(pendingMutex);pending.push_back(request);}
            item.queued=true;item.phase=@"awaiting-game-command-buffer-readback";hasPending.store(true,std::memory_order_release);
        }
    }
    static unsigned ticks=0;
    if(++ticks%10==0) {
        if(cfg_integer("UFR_PC_TEXTURES",0,0,2)==2&&!items.empty()) {
            if(!materialScanInProgress&&(!materialIndexReady||
               (materialIndexRefreshRequested&&since_start()>=materialIndexNextRefresh)||
               (materialIndexReady&&!materialIndexMatches&&since_start()>=materialIndexNextRefresh)))
                RefreshMaterialTextureIndex();
            const size_t itemCount=items.size();
            const int bindBudget=cfg_integer("UFR_PC_TEXTURE_BIND_BATCH",1,1,4);
            size_t visited=0;int attempted=0;
            while(visited<itemCount&&attempted<bindBudget) {
                const size_t index=(bindCursor+visited)%itemCount;
                Item& item=items[index];++visited;
                if(item.controlRestoreRequested||!EntrySelected(item.entry)||
                   ![item.gpu[@"matched"] boolValue]||![item.gpu[@"gpuCompleted"] boolValue])continue;
                const double started=CFAbsoluteTimeGetCurrent();
                Bind(item);
                lastBindElapsedMs=(CFAbsoluteTimeGetCurrent()-started)*1000.0;
                lastBindName=item.entry[@"name"];
                ++bindAttempts;++attempted;
                if([item.phase isEqual:@"material-bound-render-output-unverified"])++bindCompleted;
            }
            bindCursor=(bindCursor+visited)%itemCount;
        }
        Snapshot();
    }
}
// Called before the real game's commit, after its encoders have closed. Copy
// commands therefore share Unity's actual command queue and upload ordering.
static void Commit(id commandBuffer) {
    if(!hasPending.load(std::memory_order_acquire)||ufr_runtime_stopping()||g_probeInternal)return;
    std::vector<ReadRequest> requests;
    {std::lock_guard<std::mutex> lock(pendingMutex);requests.swap(pending);hasPending.store(false,std::memory_order_release);}
    for(const auto& r:requests) {
        UFRProbeScope internal;size_t index=r.index;uint64_t generation=r.generation;
        UFRPCTextureGPUV1::Readback(r.native,r.entry,r.payload,r.bytes,^(NSDictionary* result){
            if(ufr_runtime_stopping())return;
            dispatch_async(dispatch_get_main_queue(),^{
                if(ufr_runtime_stopping()||index>=items.size()||items[index].generation!=generation)return;
                Item& item=items[index];item.gpu=result;
                item.phase=[result[@"gpuCompleted"] boolValue]&&[result[@"matched"] boolValue]?@"gpu-bytes-verified-render-binding-unverified":@"gpu-byte-verification-failed";
                ULogD("[PCTEX] GPU readback name=%s complete=%d equal=%d",[item.entry[@"name"] UTF8String],[result[@"gpuCompleted"] boolValue],[result[@"matched"] boolValue]);
                Snapshot();
            });
        },(id<MTLCommandBuffer>)commandBuffer);
    }
}
}
static void ufr_pc_texture_tick(void) { UFRPCTexturesV1::Tick(); }
static void ufr_pc_texture_commit(id commandBuffer) { UFRPCTexturesV1::Commit(commandBuffer); }
