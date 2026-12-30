#pragma once
#include "../moteur3d_v17_render.h"
namespace cse::telemetry {
template<class Metrics>
inline cse::v17render::EscargotTelemetry projectedMetrics(const Metrics& m){
    cse::v17render::EscargotTelemetry out;
        out.available=true;
        out.catalogue=m.catalogue;
        out.patches=m.patches;
        out.visible=m.visible;
        out.water=m.water;
        out.waterVisible=m.waterVisible;
        out.rays=m.rays;
        out.receivers=m.receivers;
        out.curved=m.curved;
        out.deferred=m.deferred;
        out.sources=m.sources;
        out.triangles=m.triangles;
        out.submittedTriangles=m.submittedTriangles;
        out.omitted=m.omitted;
        out.mini=m.mini;
        out.lightingSamples=m.lightingSamples;
        out.reused=m.reused;
        out.totalMs=m.totalMs;
        out.receiverMs=m.receiverMs;
        out.discoverMs=m.discoverMs;
        out.rankMs=m.rankMs;
        out.cullMs=m.cullMs;
        out.sortMs=m.sortMs;
        out.emitMs=m.emitMs;
        out.testedObjects=m.testedObjects;
        out.testedTriangles=m.testedTriangles;
        out.lockedKept=m.lockedKept;
        out.lockedLost=m.lockedLost;
        out.indexVisits=m.indexVisits;
        out.distanceExcluded=m.distanceExcluded;
        out.budgetCutoffs=m.budgetCutoffs;
        out.residentPlanSignature=m.residentPlanSignature;
        out.triangleLimit=m.triangleLimit;
        out.geodeCandidates=m.geodeCandidates;
        out.geodeSelected=m.geodeSelected;
        out.geodeNotSelected=m.geodeNotSelected;
        out.geodeReceivers=m.geodeReceivers;
        out.geodeSceneFacets=m.geodeSceneFacets;
        out.planKey=m.planKey;out.geodeProtection=m.geodeProtection;
    return out;
}
}
