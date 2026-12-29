// No config parser, GUI, platform, workspace or legacy session linked.
#include "core/execution/session.h"

using namespace mapper::core;
int main(){
    using behavior::ms;
    auto owner=std::make_shared<planning::Processor>();
    owner->owner="instance/physical";
    owner->operation=planning::Operation::Gestures;
    owner->channel.source.parts[0].field=behavior::Field::Button;
    planning::Action a;
    a.id="jump";
    planning::Input input{};
    input.processor=owner;
    input.binding="input";input.slot="release";
    input.rule.gesture=behavior::Gesture::Release;
    input.rule.duration=100*ms;
    a.inputs.push_back(input);
    planning::Output output{};
    output.binding="key";output.endpoint="keyboard/44";
    a.outputs.push_back(output);
    auto compiled=planning::compile("profile",{a});
    if(!compiled.rejected.empty())return 1;
    const auto program=execution::lower(compiled.graph);
    execution::Session live(program),preview(program);
    int key=1;
    behavior::Observation f;
    f.keys={&key,1};f.motion=false;
    if(!live.step(0,&f).empty())return 2;
    f.measurement=5*ms;
    key=0;
    auto press=live.step(5*ms,&f);
    if(press.size()!=1||!press[0].down||live.deadline()!=105*ms)return 3;
    if(!preview.step(5*ms,&f).empty()||preview.deadline())return 4;
    if(!preview.stop(6*ms).empty()||!live.inputs().values()[0].active)return 5;
    const auto release=live.step(200*ms);
    if(release.size()!=1||release[0].at!=105*ms||release[0].down)return 6;
    if(!live.stop(210*ms).empty())return 7;
    return 0;
}
