#pragma once
#include "config/workspace/model.h"
#include <functional>

namespace mapper::config::workspace {
// The active profile is not the editor selection. Scope is an explicit part
// of a command and never persisted as a global switch.
View find_layer(const Profile&,const string&);
Profile layer_profile(View document,View layer,const orbit::SourceLayout* source);
void in_layer(Workspace&,const string&,Result&,const std::function<void()>&);
void scoped_command(Workspace&,View,Result&);
void defer_library_output(Profile&,const string&);
void stage_layers(Workspace&,View);
}
