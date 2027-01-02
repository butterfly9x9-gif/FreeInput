#pragma once
#include "config/workspace/model.h"
#include <functional>

namespace mapper::config::workspace {
// The active profile is not the editor selection. Scope is an explicit part
// of a command and never persisted as a global switch.
inline string library_key(View layer) {
    return required(layer["libraryKey"].p?layer["libraryKey"]:layer["name"]);
}
void assign_actions(Workspace&,View,Result&);
Value& editable(Profile&,const string&);
void prune_instances(Profile&);
View find_layer(const Profile&,const string&);
Profile layer_profile(View document,View layer,const orbit::SourceLayout* source);
void commit_rows(Profile&,const string&,const Profile&,const Profile&,bool dictionaries=true);
void in_layer(Workspace&,const string&,Result&,const std::function<void()>&);
void scoped_command(Workspace&,View,Result&);
void defer_library_output(Profile&,const string&,const string&);
void stage_layers(Workspace&,View);
}
