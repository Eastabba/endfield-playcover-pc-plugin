#define UFR_TESTING 1
#include "../UnityFPSResolutionUnlocker.mm"
#include <cstdio>
#include <cstdlib>
#include <map>
using namespace UFRPCTexturesV1;
struct Fixture {
 bool alive=true;int32_t flags=0;int32_t w=2,h=2,m=1,f=4;
 id<MTLTexture> native=nil;Fixture* current=nullptr;
};
static Fixture owned,original,material,second,external;
static std::map<uint32_t,Fixture*> roots;
static uint32_t nextRoot=1;
static int32_t box=0;
static void* nativeBox=nullptr;
static bool failRestore=false;
static int fakeName=1;
static void check(bool yes,const char* message){if(!yes){fprintf(stderr,"FAIL %s\n",message);exit(1);}}
static const MethodInfo* M(uintptr_t n){return (const MethodInfo*)n;}
static Il2CppObject* objectNew(Il2CppClass*){return (Il2CppObject*)&owned;}
static uint32_t hold(Il2CppObject* object,bool){uint32_t h=nextRoot++;roots[h]=(Fixture*)object;return h;}
static Il2CppObject* held(uint32_t h){auto i=roots.find(h);return i==roots.end()?nullptr:(Il2CppObject*)i->second;}
static void release(uint32_t h){roots.erase(h);}
static Il2CppObject* stringNew(const char*){return (Il2CppObject*)&fakeName;}
static int32_t stringLength(Il2CppObject*){return 8;}
static uint16_t* stringChars(Il2CppObject*){static uint16_t value[]={'m','a','t','e','r','i','a','l',0};return value;}
static Il2CppObject* invoke(const MethodInfo* method,void* self,void** args,Il2CppObject** ex){
 *ex=nullptr;auto* o=(Fixture*)self;
 if(method==M(20)){o=(Fixture*)args[0];o->alive=false;return nullptr;}
 if(!o||!o->alive){*ex=(Il2CppObject*)1;return nullptr;}
 if(method==M(1)||method==M(2)||method==M(3)||method==M(4))return nullptr;
 if(method==M(5))box=o->w;else if(method==M(6))box=o->h;else if(method==M(7))box=o->m;else if(method==M(8))box=o->f;
 else if(method==M(9)){nativeBox=(__bridge void*)o->native;return (Il2CppObject*)&nativeBox;}
 else if(method==M(10)){box=o->flags;}
 else if(method==M(11)){o->flags=*(int32_t*)args[0];return nullptr;}
 else if(method==M(21))return (Il2CppObject*)o->current;
 else if(method==M(22)){
  auto* next=(Fixture*)args[1];
  if(failRestore&&next==&original){*ex=(Il2CppObject*)1;return nullptr;}
  o->current=next;return nullptr;
 }
 else if(method==M(23))return (Il2CppObject*)&fakeName;
 else{*ex=(Il2CppObject*)1;return nullptr;}
 return (Il2CppObject*)&box;
}
static void* unbox(Il2CppObject* p){return p;}
static void BindFixture(Item& item,std::initializer_list<Fixture*> materials,bool introducedProtection=true){
 item.originalRoot=hold((Il2CppObject*)&original,false);item.originalProtected=introducedProtection;
 for(Fixture* m:materials)item.materialRoots.push_back(hold((Il2CppObject*)m,false));
 item.bindings=materials.size();original.flags|=32;
}
int main(){@autoreleasepool{
 NSDictionary* mapping=@{@"material":@"M_body",@"shader":@"HGRP/Skin",@"additional_materials":@[@{@"material":@"M_brow",@"shader":@"HGRP/Eye"}]};
 check([TargetShader(mapping,@"M_body") isEqual:@"HGRP/Skin"]&&[TargetShader(mapping,@"M_brow") isEqual:@"HGRP/Eye"],"target selects only each recorded material's exact shader");
 check(TargetShader(mapping,@"M_unrecorded")==nil,"unrecorded material cannot match replacement policy");
 id<MTLDevice> device=MTLCreateSystemDefaultDevice();check(device!=nil,"Metal device");
 auto desc=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:2 height:2 mipmapped:NO];
 owned.native=[device newTextureWithDescriptor:desc];original.native=[device newTextureWithDescriptor:desc];external.native=[device newTextureWithDescriptor:desc];
 api.objectNew=objectNew;api.hold=hold;api.held=held;api.release=release;api.stringNew=stringNew;
 api.ctor=M(1);api.setName=M(2);api.raw=M(3);api.apply=M(4);api.width=M(5);api.height=M(6);api.mips=M(7);api.format=M(8);api.native=M(9);api.destroy=M(20);
 api.getFlags=M(10);api.setFlags=M(11);api.getTexture=M(21);api.setTexture=M(22);api.name=M(23);
 f_runtime_invoke=invoke;f_object_unbox=unbox;f_string_length=stringLength;f_string_chars=stringChars;
 uint8_t data[16]={};pack.payload=data;pack.payloadBytes=16;
 Item item;item.entry=@{@"name":@"lifetime",@"width":@2,@"height":@2,@"mip_count":@1,@"format":@4,@"bytes":@16,@"offset":@0,@"linear":@YES,@"target":@{@"slot":@"_MainTex"}};
 Upload(item);
 // Managed handles preserve wrappers; native unused-asset scanning uses flag32.
 if(!(owned.flags&32))owned.alive=false;
 check(owned.alive,"plugin native texture survives Unity unused-asset sweep");
 check(item.handle&&roots.size()==1,"owned managed wrapper remains rooted");
 original.flags=4;material.current=&owned;second.current=&external;
 BindFixture(item,{&material,&second});
 Discard(item);check(item.handle&&owned.alive,"bound texture cannot be destroyed before restoration");
 check(Restore(item),"restore succeeds for surviving materials");
 check(material.current==&original,"original restored to the plugin-bound slot");
 check(second.current==&external,"game's subsequent replacement stays intact");
 check(original.flags==4,"restore clears only plugin-introduced flag32");
 check(roots.size()==1&&item.bindings==0&&item.materialRoots.empty(),"saved material/original roots released exactly once");
 original.flags=36;material.current=&owned;BindFixture(item,{&material},false);
 check(Restore(item)&&original.flags==36,"preexisting native protection is retained");
 original.flags=4;material.current=&owned;BindFixture(item,{&material});failRestore=true;
 check(!Restore(item)&&item.originalRoot&&roots.size()==3&&material.current==&owned,"failed restore retains valid roots for retry");
 failRestore=false;check(Restore(item)&&roots.size()==1,"retry completes original restore and releases saved roots");
 material.current=&owned;BindFixture(item,{&material});material.alive=false;original.alive=false;
 check(Restore(item)&&roots.size()==1,"scene-unloaded materials do not retain stale original roots");
 const uint64_t generation=item.generation;Discard(item);
 check(!owned.alive&&!item.handle&&!item.native&&roots.empty()&&item.generation>generation,"discard destroys owned resource, releases roots, invalidates stale readback");
 fprintf(stdout,"PC texture native lifetime, conditional restore, retry and cleanup: PASS\n");return 0;
}}
