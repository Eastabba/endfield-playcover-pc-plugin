#define UFR_TESTING 1
#include "../UnityFPSResolutionUnlocker.mm"
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
using namespace UFRPCTexturesV1;

// Only the IL2CPP boundary is doubled. Bind/Restore, memory validation,
// native texture identity and managed-root ownership are production code.
struct Managed {
    std::u16string name;
    id<MTLTexture> texture=nil;
    Managed* shader=nullptr;
    std::map<int32_t,Managed*> slots;
    int32_t flags=0;
};
struct Array {
    uintptr_t klass=0,monitor=0,bounds=0,length=0;
    union { Il2CppObject* objects[512]; int32_t ids[1024]; } data={};
};
struct Signature { const char* name; const char* type; const char* parameter; };
static Signature samplerMethods[]={
    {"get_filterMode","UnityEngine.FilterMode",nullptr},{"set_filterMode","System.Void","UnityEngine.FilterMode"},
    {"get_wrapModeU","UnityEngine.TextureWrapMode",nullptr},{"set_wrapModeU","System.Void","UnityEngine.TextureWrapMode"},
    {"get_wrapModeV","UnityEngine.TextureWrapMode",nullptr},{"set_wrapModeV","System.Void","UnityEngine.TextureWrapMode"},
    {"get_wrapModeW","UnityEngine.TextureWrapMode",nullptr},{"set_wrapModeW","System.Void","UnityEngine.TextureWrapMode"},
    {"get_anisoLevel","System.Int32",nullptr},{"set_anisoLevel","System.Void","System.Int32"},
    {"get_mipMapBias","System.Single",nullptr},{"set_mipMapBias","System.Void","System.Single"}
};
static Managed original,replacement,other,shader,secondShader,material,secondMaterial;
static Array materialArray,propertyArray,secondPropertyArray;
static Il2CppObject* propertyResult=nullptr;
static uint32_t headerSize=32;
static std::vector<std::unique_ptr<Managed>> strings;
static std::map<uint32_t,Il2CppObject*> roots;
static uint32_t nextRoot=1;
static unsigned idReads=0,idWrites=0,enumerations=0,lengthReads=0;
static int32_t lastWriteID=0,integerBox=0;
static float floatBox=0;
static void* pointerBox=nullptr;
static bool failRestore=false,failReadback=false,delayReads=false,ignoreReplacement=false;
static constexpr int32_t textureID=-73162491;
static void Check(bool ok,const char* message) {
    if(!ok){fprintf(stderr,"FAIL %s (phase=%s)\n",message,items.empty()?"no item":items.front().phase.UTF8String);exit(1);}
}
static Il2CppObject* O(Managed* object){return reinterpret_cast<Il2CppObject*>(object);}
static const MethodInfo* M(uintptr_t value){return reinterpret_cast<const MethodInfo*>(value);}
static uint32_t Hold(Il2CppObject* object,bool){uint32_t root=nextRoot++;roots[root]=object;return root;}
static Il2CppObject* Held(uint32_t root){auto it=roots.find(root);return it==roots.end()?nullptr:it->second;}
static void Release(uint32_t root){roots.erase(root);}
static Il2CppObject* String(const char* utf8){auto s=std::make_unique<Managed>();for(;*utf8;++utf8)s->name.push_back(*utf8);strings.push_back(std::move(s));return O(strings.back().get());}
static Il2CppObject* Invoke(const MethodInfo* method,void* self,void** args,Il2CppObject** exception) {
    *exception=nullptr;Managed* object=static_cast<Managed*>(self);
    if(method==M(1))return O(object);
    if(method==M(2)){pointerBox=(__bridge void*)object->texture;return reinterpret_cast<Il2CppObject*>(&pointerBox);}
    if(method==M(3)){integerBox=object->flags;return reinterpret_cast<Il2CppObject*>(&integerBox);}
    if(method==M(4)){object->flags=*static_cast<int32_t*>(args[0]);return nullptr;}
    if(method==M(5)||method==M(6)){integerBox=2;return reinterpret_cast<Il2CppObject*>(&integerBox);}
    if(method==M(7)||method==M(8)){integerBox=1;return reinterpret_cast<Il2CppObject*>(&integerBox);}
    if(method==M(9))return O(object->shader);
    if(method==M(10))return reinterpret_cast<Il2CppObject*>(&materialArray);
    if(method==M(11)){++enumerations;return object==&secondMaterial?reinterpret_cast<Il2CppObject*>(&secondPropertyArray):propertyResult;}
    if(method==M(12)){++idReads;if(delayReads)usleep(1000);auto it=object->slots.find(*static_cast<int32_t*>(args[0]));return it==object->slots.end()?nullptr:O(it->second);}
    if(method==M(13)){
        ++idWrites;lastWriteID=*static_cast<int32_t*>(args[0]);auto next=reinterpret_cast<Managed*>(args[1]);
        if((failRestore&&next==&original)||(failReadback&&next==&replacement)){*exception=O(&other);return nullptr;}
        if(ignoreReplacement&&next==&replacement)return nullptr;
        object->slots[lastWriteID]=next;return nullptr;
    }
    // The old nine fallback names do not describe the retained ID in this shader.
    if(method==M(14)||method==M(15)){
        auto slot=reinterpret_cast<Managed*>(args[0]);if(slot->name!=u"_KnownLegacy")return nullptr;
        if(method==M(14))return O(object->slots[textureID]);
        object->slots[textureID]=reinterpret_cast<Managed*>(args[1]);return nullptr;
    }
    for(auto& signature:samplerMethods)if(method==reinterpret_cast<const MethodInfo*>(&signature)){
        if(signature.parameter)return nullptr;
        if(!strcmp(signature.type,"System.Single"))return reinterpret_cast<Il2CppObject*>(&floatBox);
        integerBox=1;return reinterpret_cast<Il2CppObject*>(&integerBox);
    }
    *exception=O(&other);return nullptr;
}
template<class T>static auto ConfigureIDs(T& value,int)->decltype(value.texturePropertyIDs=M(11),void()) {
    value.texturePropertyIDs=M(11);value.getTextureID=M(12);value.setTextureID=M(13);
}
template<class T>static void ConfigureIDs(T&,long) {}
static void Setup(id<MTLDevice> device) {
    api={};roots.clear();strings.clear();items.clear();nextRoot=1;
    original={};replacement={};other={};material={};secondMaterial={};shader={};secondShader={};
    original.name=u"T_actor_endminf_cloth_04_D";replacement.name=u"PC replacement";other.name=u"different";
    material.name=u"actor cloth";secondMaterial.name=u"second cloth";shader.name=u"HGRP/Actor";secondShader.name=u"HGRP/Other";
    material.shader=&shader;secondMaterial.shader=&shader;
    auto desc=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:2 height:2 mipmapped:NO];
    original.texture=[device newTextureWithDescriptor:desc];replacement.texture=[device newTextureWithDescriptor:desc];other.texture=[device newTextureWithDescriptor:desc];
    material.slots[textureID]=&original;secondMaterial.slots[textureID]=&original;
    materialArray={};materialArray.length=1;materialArray.data.objects[0]=O(&material);
    propertyArray={};propertyArray.length=1;propertyArray.data.ids[0]=textureID;secondPropertyArray=propertyArray;
    propertyResult=reinterpret_cast<Il2CppObject*>(&propertyArray);headerSize=32;
    materialIndexReady=false;materialIndexRefreshRequested=false;
    materialScanRoot=0;materialScanInProgress=false;materialScanCount=materialScanCursor=materialScanHeader=0;
    materialIndexNextRefresh=-1000;materialScanMatches.clear();materialScanWanted.clear();
    api.material=reinterpret_cast<Il2CppClass*>(1);api.hold=Hold;api.held=Held;api.release=Release;api.stringNew=String;
    api.classType=[](Il2CppClass*){return reinterpret_cast<const Il2CppType*>(1);};api.typeObject=[](const Il2CppType*){return O(&material);};
    api.arrayLength=[](Il2CppObject* array){++lengthReads;return reinterpret_cast<Array*>(array)->length;};api.arrayHeader=[](){return headerSize;};
    api.name=M(1);api.native=M(2);api.getFlags=M(3);api.setFlags=M(4);api.width=M(5);api.height=M(6);api.mips=M(7);api.format=M(8);
    api.getShader=M(9);api.find=M(10);api.getTexture=M(14);api.setTexture=M(15);
    ConfigureIDs(api,0);
    api.typeName=[](const Il2CppType* type){return strdup(reinterpret_cast<const char*>(type));};api.freeName=free;
    f_runtime_invoke=Invoke;f_object_unbox=[](Il2CppObject* object){return reinterpret_cast<void*>(object);};
    f_string_length=[](Il2CppObject* string){return int32_t(reinterpret_cast<Managed*>(string)->name.size());};
    f_string_chars=[](Il2CppObject* string){return reinterpret_cast<uint16_t*>(reinterpret_cast<Managed*>(string)->name.data());};
    f_domain_get=[](){return reinterpret_cast<Il2CppDomain*>(1);};
    f_domain_get_assemblies=[](Il2CppDomain*,size_t* count){static const Il2CppAssembly* assembly=reinterpret_cast<const Il2CppAssembly*>(1);*count=1;return &assembly;};
    f_assembly_get_image=[](const Il2CppAssembly*){return reinterpret_cast<const Il2CppImage*>(1);};
    f_image_get_name=[](const Il2CppImage*){return "Fixture";};
    f_class_from_name=[](const Il2CppImage*,const char*,const char*){return reinterpret_cast<Il2CppClass*>(1);};
    f_class_get_methods=[](Il2CppClass*,void** iterator)->const MethodInfo*{uintptr_t i=reinterpret_cast<uintptr_t>(*iterator);if(i>=std::size(samplerMethods))return nullptr;*iterator=reinterpret_cast<void*>(i+1);return reinterpret_cast<const MethodInfo*>(&samplerMethods[i]);};
    f_method_get_name=[](const MethodInfo* m){return reinterpret_cast<const Signature*>(m)->name;};
    f_method_get_flags=[](const MethodInfo*,uint32_t* impl){*impl=0;return uint32_t(0);};
    f_method_get_param_count=[](const MethodInfo* m){return uint32_t(reinterpret_cast<const Signature*>(m)->parameter?1:0);};
    f_method_get_param=[](const MethodInfo* m,uint32_t){return reinterpret_cast<const Il2CppType*>(reinterpret_cast<const Signature*>(m)->parameter);};
    f_method_get_return_type=[](const MethodInfo* m){return reinterpret_cast<const Il2CppType*>(reinterpret_cast<const Signature*>(m)->type);};
    Item item;item.entry=@{@"name":@"T_actor_endminf_cloth_04_D",@"source":@"fixture",@"width":@2,@"height":@2,
        @"mip_count":@1,@"format":@4,@"linear":@NO,@"bytes":@16,@"sha256":@"fixture",
        @"target":@{@"mode":@"auto",@"slots":@[@"_MainTex",@"_BaseMap"]}};
    item.native=replacement.texture;item.handle=Hold(O(&replacement),false);item.gpu=@{@"match":@YES};items.push_back(item);
    idReads=idWrites=enumerations=0;failRestore=failReadback=delayReads=ignoreReplacement=false;lastWriteID=0;
}
int main(){@autoreleasepool{
    id<MTLDevice> device=MTLCreateSystemDefaultDevice();Check(device!=nil,"real Metal device");
    Setup(device);Item& item=items.front();Bind(item);
    Check(item.bindings==1&&material.slots[textureID]==&replacement,"actual material ID outside fallback names binds exact replacement");
    Check(idReads>=2&&idWrites==1&&lastWriteID==textureID,"same signed ID selects, binds and reads back");
    Check(item.originalRoot&&roots.size()==3&&(original.flags&32),"original and material remain rooted/protected");
    Check(Restore(item)&&material.slots[textureID]==&original&&roots.size()==1,"same ID restores exact original and releases saved roots");
    Setup(device);material.slots[textureID]=&other;Bind(items.front());
    Check(!items.front().bindings&&!idWrites&&roots.size()==1,"different original texture name is rejected");
    Setup(device);materialArray.length=2;materialArray.data.objects[1]=O(&secondMaterial);
    other.name=original.name;secondMaterial.slots[textureID]=&other;Bind(items.front());
    Check(!items.front().bindings&&!idWrites&&roots.size()==1,"same name with distinct native texture is ambiguous");
    Setup(device);materialArray.length=2;materialArray.data.objects[1]=O(&secondMaterial);secondMaterial.shader=&secondShader;Bind(items.front());
    Check(!items.front().bindings&&!idWrites,"different shader identity rejects automatic binding");
    Setup(device);propertyArray.length=2;propertyArray.data.ids[1]=0;material.slots[0]=&original;Bind(items.front());
    Check(!items.front().bindings&&!idWrites,"two IDs for same target in one material are ambiguous");
    Setup(device);materialArray.length=2;materialArray.data.objects[1]=O(&secondMaterial);secondPropertyArray.data.ids[0]=0;secondMaterial.slots[0]=&original;secondMaterial.slots.erase(textureID);Bind(items.front());
    Check(!items.front().bindings&&!idWrites,"different IDs across materials reject automatic binding");
    Setup(device);propertyArray.data.ids[0]=0;material.slots[0]=&original;Bind(items.front());
    Check(items.front().bindings&&lastWriteID==0&&Restore(items.front())&&material.slots[0]==&original,"zero property ID is valid and reversible");
    Setup(device);propertyArray.length=2;propertyArray.data.ids[1]=textureID;Bind(items.front());
    Check(items.front().bindings==1&&idWrites==1,"duplicate identical IDs bind once");
    failRestore=true;Check(!Restore(items.front())&&items.front().originalRoot&&roots.size()==3,"failed ID restore retains all roots for retry");
    failRestore=false;Check(Restore(items.front())&&roots.size()==1,"ID restoration retry releases roots");
    Setup(device);Bind(items.front());material.slots[textureID]=&other;
    Check(Restore(items.front())&&material.slots[textureID]==&other&&roots.size()==1,"restoration preserves a slot subsequently changed by game");
    Setup(device);failReadback=true;Bind(items.front());
    Check(!items.front().bindings&&material.slots[textureID]==&original&&roots.size()==1,"failed ID set/readback rolls back and releases roots");
    Setup(device);ignoreReplacement=true;Bind(items.front());
    Check(!items.front().bindings&&material.slots[textureID]==&original&&roots.size()==1,"successful setter with mismatched readback is rejected");
    Setup(device);api.texturePropertyIDs=nullptr;
    items.front().entry=@{@"name":@"T_actor_endminf_cloth_04_D",@"target":@{@"mode":@"auto",@"slots":@[@"_KnownLegacy"]}};
    Bind(items.front());Check(items.front().bindings&&idWrites==0,"optional ID API unavailable preserves named-slot fallback");
    Check(Restore(items.front())&&material.slots[textureID]==&original,"legacy named restoration remains functional");
    Setup(device);items.front().entry=@{@"name":@"T_actor_endminf_cloth_04_D",@"target":@{@"mode":@"material",@"material":@"actor cloth",@"shader":@"HGRP/Actor",@"slot":@"_KnownLegacy",@"width":@2,@"height":@2,@"mip_count":@1,@"format":@1}};
    Bind(items.front());Check(items.front().bindings&&idWrites==0&&enumerations==0&&Restore(items.front()),"explicit named material mode preserves original layout/slot policy");
    Setup(device);std::vector<TextureSlot> slots;propertyArray.length=257;
    Check(!MaterialTextureIDs(O(&material),slots)&&slots.empty()&&roots.size()==1,"257 property IDs rejected without roots leaking");
    propertyArray.length=256;for(int32_t i=0;i<256;++i)propertyArray.data.ids[i]=i;
    Check(MaterialTextureIDs(O(&material),slots)&&slots.size()==256&&roots.size()==1,"256 property IDs accepted");
    slots.clear();headerSize=16;lengthReads=0;
    Check(!MaterialTextureIDs(O(&material),slots)&&lengthReads==0,"short array header rejected before length dereference");
    headerSize=32;propertyResult=reinterpret_cast<Il2CppObject*>(uintptr_t(0x1000));lengthReads=0;
    Check(!MaterialTextureIDs(O(&material),slots)&&lengthReads==0&&roots.size()==1,"unreadable array rejected before length dereference");
    mach_vm_address_t guarded=0;const mach_vm_size_t page=getpagesize();
    Check(mach_vm_allocate(mach_task_self(),&guarded,2*page,VM_FLAGS_ANYWHERE)==KERN_SUCCESS,"allocate guarded array fixture");
    Check(mach_vm_protect(mach_task_self(),guarded+page,page,false,VM_PROT_NONE)==KERN_SUCCESS,"protect array payload guard page");
    propertyResult=reinterpret_cast<Il2CppObject*>(guarded+page-32);uintptr_t one=1;
    memcpy(reinterpret_cast<uint8_t*>(propertyResult)+24,&one,sizeof(one));
    Check(!MaterialTextureIDs(O(&material),slots)&&roots.size()==1,"readable header with unreadable ID payload rejected without copying");
    Check(mach_vm_deallocate(mach_task_self(),guarded,2*page)==KERN_SUCCESS,"release guarded array fixture");
    Setup(device);for(uintptr_t i=0;i<12;++i)materialArray.data.objects[i]=O(&material);materialArray.length=12;
    RefreshMaterialTextureIndex();
    Check(materialScanInProgress&&materialScanCursor<=8,"material index scan retains object-count slice bound");
    ContinueMaterialTextureIndexScan();
    Check(materialIndexReady&&materialIndexMatches==1&&materialTextureNames.count("T_actor_endminf_cloth_04_D")&&roots.size()==1,
          "incremental material index discovers actual IDs outside fallback strings");
    Setup(device);propertyArray.length=256;for(int32_t i=0;i<256;++i)propertyArray.data.ids[i]=i;
    material.slots[255]=&original;delayReads=true;RefreshMaterialTextureIndex();
    Check(materialScanInProgress&&idReads<16,"256-ID material yields within wall-clock slice budget");
    for(unsigned slice=0;materialScanInProgress&&slice<300;++slice)ContinueMaterialTextureIndexScan();
    Check(materialIndexReady&&materialIndexMatches==1&&enumerations==1&&roots.size()==1,
          "partial ID walk resumes without repeated metadata enumeration or leaked roots");
    Setup(device);setenv("UFR_PC_TEXTURE_DRAW_AUDIT","1",1);Bind(items.front());
    Check(UFRPCTextureDrawV1::Lookup(original.texture)!=nullptr&&UFRPCTextureDrawV1::Lookup(replacement.texture)!=nullptr,
          "binding observes both original and replacement to distinguish rendering overrides");
    Check(Restore(items.front())&&!UFRPCTextureDrawV1::Lookup(original.texture),"restore unregisters original observer without retaining native texture");
    fprintf(stdout,"PC property IDs: actual binding, identity/ambiguity gates, reversible lifetime, bounds and index: PASS\n");return 0;
}}
