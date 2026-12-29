#include "../app/pipeline_handoffs.h"

using namespace cse::warp::viewer;
int main() {
    if(captureFromRevision(10,20,false,18)!=10) return 1;
    if(captureFromRevision(10,20,true,9)!=10) return 2;
    if(captureFromRevision(10,20,true,21)!=10) return 3;
    if(captureFromRevision(10,20,true,18)!=18) return 4;
    if(captureFromRevision(10,20,true,20)!=20) return 5;
    PipelineHandoffs off;
    { HandoffScope scope(&off,Handoff::SceneCapture); scope.finish(); }
    if(off.stages[static_cast<std::size_t>(Handoff::SceneCapture)].calls) return 6;
    PipelineHandoffs on(true);
    { HandoffScope scope(&on,Handoff::SceneCapture); scope.finish(); scope.finish(); }
    const auto& sample=on.stages[static_cast<std::size_t>(Handoff::SceneCapture)];
    if(sample.calls!=1 || sample.ms<0) return 7;
    return 0;
}
