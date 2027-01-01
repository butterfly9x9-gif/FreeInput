#pragma once
#include "config/workspace/model.h"

namespace mapper::config::workspace {
// A candidate never mutates the profile until compatibility and reservations pass.
struct SurfaceRecall {
    Value board;
    Resources affected;
};
Resources surface_conflicts(const Profile&,const std::map<string,const Preset*>&);
SurfaceRecall recall_surface(const Profile&,const string& action,const string& port,Value& settings);
}
