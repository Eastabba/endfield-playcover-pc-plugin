#pragma once
#import <Foundation/Foundation.h>

// Report transport policy only. Never infer GPU or presentation success here.
namespace UFRGameFGReportV1 {
constexpr NSUInteger kByteLimit=1024*1024;
static NSData* Serialize(NSDictionary* report,NSJSONWritingOptions options) {
    @try { return [NSJSONSerialization dataWithJSONObject:report options:options error:nullptr]; }
    @catch(NSException*) { return nil; }
}
static void Sample(NSMutableDictionary* parent,NSString* key,NSString* path,NSMutableDictionary* samples) {
    id value=parent[key];if(![value isKindOfClass:[NSArray class]])return;
    NSArray* original=value;constexpr NSUInteger head=128,tail=16;
    if(original.count<=head+tail)return;
    NSMutableArray* selected=[[original subarrayWithRange:NSMakeRange(0,head)] mutableCopy];
    [selected addObjectsFromArray:[original subarrayWithRange:NSMakeRange(original.count-tail,tail)]];
    parent[key]=selected;
    samples[path]=@{@"originalCount":@(original.count),@"retainedCount":@(selected.count),
        @"omittedCount":@(original.count-selected.count),@"policy":@"first-128-and-last-16; aggregate metrics retain all observations"};
}
static NSData* Encode(NSDictionary* original) {
    NSMutableDictionary* report=[original mutableCopy];
    report[@"reportByteLimit"]=@(kByteLimit);report[@"reportCompleteness"]=@"complete";
    report[@"reportEncoding"]=@"pretty";
    NSData* data=Serialize(report,NSJSONWritingPrettyPrinted);
    if(data&&data.length<=kByteLimit)return data;
    report[@"reportEncoding"]=@"compact";data=Serialize(report,0);
    if(data&&data.length<=kByteLimit)return data;
    const NSUInteger fullBytes=data.length;
    NSMutableDictionary* samples=[NSMutableDictionary dictionary];
    Sample(report,@"frames",@"frames",samples);
    Sample(report,@"gameDrawableAcquisitions",@"gameDrawableAcquisitions",samples);
    if([report[@"presentation"] isKindOfClass:[NSDictionary class]]) {
        NSMutableDictionary* presentation=[report[@"presentation"] mutableCopy];
        Sample(presentation,@"observations",@"presentation.observations",samples);
        Sample(presentation,@"pairs",@"presentation.pairs",samples);
        report[@"presentation"]=presentation;
    }
    report[@"reportCompleteness"]=@"sampled-details-complete-aggregates";
    report[@"reportArraySamples"]=samples;report[@"originalCompactEncodedBytes"]=@(fullBytes);
    data=Serialize(report,0);if(data&&data.length<=kByteLimit)return data;

    // A schema violation or unexpectedly huge non-sample field is observable,
    // rather than silently leaving a stale ACTIVE/old-PID report on disk.
    NSMutableDictionary* fallback=[NSMutableDictionary dictionary];
    for(NSString* key in @[@"schema",@"pid",@"tag",@"status",@"failure",@"selected",@"completed",@"rejected"]) {
        id value=original[key];
        if([value isKindOfClass:[NSNumber class]]||value==[NSNull null]||
            ([value isKindOfClass:[NSString class]]&&[(NSString*)value length]<=1024))fallback[key]=value;
    }
    fallback[@"qualityAccepted"]=@NO;fallback[@"sustained120Verified"]=@NO;
    fallback[@"reportByteLimit"]=@(kByteLimit);fallback[@"reportEncoding"]=@"compact";
    fallback[@"reportCompleteness"]=@"serialization-fallback";
    fallback[@"reportWriteFailure"]=@"Report exceeded the byte cap after detail sampling, or contained a non-JSON value; detailed evidence is unavailable";
    fallback[@"originalCompactEncodedBytes"]=@(fullBytes);
    return Serialize(fallback,0);
}
}
