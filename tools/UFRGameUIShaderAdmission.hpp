#pragma once
#import <Foundation/Foundation.h>
// Client1.6.3 exact CPU factory input pairs captured from actual PSOs. The
// archived AIR/MSL inspection establishes no destination-color input and no
// storage/atomic/texture writes for these entrypoints. Compiler framebuffer
// fetch ENABLE metadata is not an actual fetch instruction. This admission
// does not establish interpolation quality or admit other functions/hashes.
// Evidence: validation/.../self-audit-20261015/game-ui-alpha-shaders-23486/.
// Additional outdoor variant: game-ui-alpha-shaders-46144/offline-inspection.json.
// The current 1.6.3 outdoor scan also produced the exact e3bd/c142 pair. Its
// current-process metallib AIR inspection is archived at
// validation/20261018-pc-graphics/metal-framegen-relay-fix-20261022/
// ui-shader-admission-e3bd-c142-20261022/inspection.json. The pair is admitted
// only by exact source hashes and the runtime descriptor still has to pass the
// scan boundary; compiler framebuffer-fetch metadata is not treated as a read.
namespace UFRGameUIShaderAdmissionV1 {
struct Pair {const char* vertex; const char* fragment; bool scene;};
static constexpr Pair Pairs[]={
    {"0a65c9763f05abdbd9927b8f4d2420c5d8e2805ebea7f40fdada6c0f29836cf9","d15faec8bf74ddf9cf19e8644d3877e60f9ab5868628bd64506d39f8ce244fed",false},
    {"1a00c1097650a00d12885d9c2498b4c22b14cc1e8888a16d082ce36e371115c2","86c8142fef9868bbb19c864238e36465c0e08ddb2a1172faf6a554d4e798442b",false},
    {"40ef5e1226f3be59b97d62805612521ef6916d1a4ea56c8616904e64cb14ecb7","301e6ee578c1c37da4e55fb9f8fc96b7f133be6e0a1a6101b5e738caa68bec8e",false},
    {"40ef5e1226f3be59b97d62805612521ef6916d1a4ea56c8616904e64cb14ecb7","eb9e173b59fdef7cfc66bfbeae3f06b179e2972578c3a8b129141a36a468685e",false},
    {"6fde10cd50763dd9ccc0731e6ce398e96cc2852de1b85fe568dba13781b1de20","1852d640a6f8ae30d4b977dcc6830de4fd150e382615bbf06c8746d454be2bf1",true},
    {"76c8b530f17d47a593a363f240dfad081399303622334261ea03422b33f69089","63c3eb916018f7dc8c89dfc1d3db39acb6fab045b3c21e39a1f5ecf49581694a",false},
    {"92809403da42207db4e4cd8126f05d7f43322b41377e59940e3f1ccf4f6a41d5","f6618e8e326683d26a55d5c35c27c7691b3edbf8fadaf53b97bc49385a79b9cb",false},
    {"a002a6effeb456a53a29daee0d7f3236cdc3f028acaf34a9cae5d391d45de0e1","3cb8b738e8f3356aaffcc147f5555b65988007cea0a5656af6af1ed70affce07",false},
    {"e7e856817fbc511a267aeb39653dad9cbd8344d1e87d760d65870708c1f3b4d9","96736aa0ae4d2186844861796533eab082716e41d1c2b2d0c39efaa1efbdc1d2",false},
    {"f56e6a685356a1325ba7ae7885ce591ae76ec618f62f9c36c7be24475cd27438","25b5f1539543a8285b1d360413f9c922e45a1f52e12b44b22472aeef4f29b11e",false},
    {"e3bd87c4680a26c51b5eb1e6a16ac78fe05f986dafea408bb153191f96366a36","c142e21c4eb9c2d9a206ff9bb1e359dc4e8861660c52ec8a404bb6648fa49eea",false},
    {"72752ce18cc487942cef176bc12f7267f0f2e9adaf99c196ebf9c2151d923b9c","f7bae2c70d0e0fabe9483a548fd7b54af7db5c485c71398c07bf7bd2abb19bf2",false},
    // 1.6.3 live outdoor scan 2026-11-05: exact current-process metallib
    // hashes. AIR metadata shows sampled textures only (no storage/atomic
    // writes); framebuffer_fetch_enable is compiler metadata and is not
    // treated as a framebuffer read. Each pair also compiled as an owned
    // BGRA8/D32FS8 PSO on Apple M4 Pro with the captured UI vertex layout.
    {"92809403da42207db4e4cd8126f05d7f43322b41377e59940e3f1ccf4f6a41d5","856f9579124bd2b35a9b88262c8fb432e527faddd19b6f46bf975991351d3c58",false},
    {"7b2ec1f0b426527223262e1cf21b545bf3b21909dfe3aa11003ba809ac80f1a0","1f770451f7d58387289dd4556b9bd5e233b676ff10dd132e2b7aeca1837387e3",false},
    {"2a052c4be08c87b95fd57d8ac3d871faaefe8c72a9db23ab9d6dd1ec071687e7","99e696dcc1abae622fb611f99c60bf7852ed242aea5867647d4831372ae8c43a",false},
    // PID75367 g6-g12, inspected 2026-11-11: exact original metallib bytes,
    // one vertex/fragment entry each, constant-buffer reads and texture samples,
    // fragment output only at target0; no storage/atomic/framebuffer reads.
    // Evidence and compile-only GPU PSOs: docs/evidence/ui-shader-admission-20261111.json.
    {"21d4ba283e82a66a155e131003a064a18a8e9df9ba274ccdf3956bbf5dbafd56","28991ff36e0256ea5fe7a499ad75017ef235fbdf6ea4e9b5161c53dc67da4d4f",false},
    {"7f91e64fb167a671dcd785a536a040f3b44c29966928872c50d61183bca4196c","dd7646f3f613d1638f2eb45834db44b93778de3545b5747ce69c5f6f83733000",false},
    {"4e127b59da33ebbca2a3932163d0518b129f2599b85129404e00de0e03940ef1","b85a489381cb6569501c995b7aacd278713077dc407171bba916cdfd66c0661f",false},
    {"bd019df194a92d8fc6dadd3ee4474839d97b74b253d9a509bd7548910a38dc0e","b3a87310a922aaf7a24e7430ab193f2f844527101652ee7f5435dc1dec52419e",false},
};
static NSString* InputHash(NSDictionary* function) {
    NSDictionary* source=function[@"sourceIdentity"];
    id hash=source[@"binaryInputSHA256"]?:source[@"sourceSHA256"];
    return [function[@"name"] isEqual:@"xlatMtlMain"]&&[hash isKindOfClass:[NSString class]]?hash:nil;
}
static bool Admits(NSDictionary* metadata,bool scene) {
    if(![metadata isKindOfClass:[NSDictionary class]])return false;
    NSString* v=InputHash(metadata[@"vertexFunction"]),*f=InputHash(metadata[@"fragmentFunction"]);
    if(!v||!f)return false;
    for(const auto& pair:Pairs)if(pair.scene==scene&&[v isEqualToString:[NSString stringWithUTF8String:pair.vertex]]&&
        [f isEqualToString:[NSString stringWithUTF8String:pair.fragment]])return true;
    return false;
}
}
