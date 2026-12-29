#include "freeinput/mapping.h"
#include "app/gesture_visibility.h"
#include "core/execution/session.h"
#include "app/mapping_trace.h"
#include "app/filters/library.h"
#include "config/button_document.h"
#include "config/orbit/import.h"
#include "config/workspace/transaction.h"
#include <algorithm>
#include <cstring>
#include <exception>
#include <stdexcept>
#include <utility>

struct fi_review_v1 {std::string report;};
struct fi_preview_v1 { mapper::app::Recorder recorder; };

struct fi_mapping_v1 {
    mapper::config::ButtonProgram program;
};

struct fi_replay_v1 {
    std::vector<unsigned> usages;
    std::vector<int> keys;
    mapper::app::GestureHolds holds;
    mapper::core::execution::Session session;
    uint64_t last{};
    bool stopped{},failed{};

    explicit fi_replay_v1(const mapper::config::ButtonProgram& program)
        :usages(program.usages),keys(program.buttons.size()),session(program.plan,&holds){}
};

namespace {
static_assert(sizeof(fi_key_event_v1)==24);

template<class Handle,class Create>
Handle* create(char* error,uint32_t capacity,Create make) noexcept {
    auto report=[&](const char* message){
        if(!error||!capacity)return;
        size_t n=std::min<size_t>(std::strlen(message),capacity-1);
        while(n&&(static_cast<unsigned char>(message[n])&0xc0)==0x80)--n;
        std::memcpy(error,message,n);
        error[n]='\0';
    };
    try{
        report("");
        return make();
    }catch(const std::exception& e){report(e.what());}
    catch(...){report("internal mapping error");}
    return nullptr;
}
}

extern "C" {
fi_preview_v1* fi_preview_open_v1(const char* data,uint32_t size,char* error,uint32_t capacity){
    return create<fi_preview_v1>(error,capacity,[&]{
        if(!data||!size||size>32*1024*1024)throw std::invalid_argument("invalid preview length");
        return new fi_preview_v1{mapper::app::Recorder({data,size})};
    });
}
const char* fi_preview_description_v1(const fi_preview_v1* p){
    return p?p->recorder.description().c_str():nullptr;
}
fi_review_v1* fi_preview_step_v1(fi_preview_v1* p,const char* data,uint32_t size,char* error,uint32_t capacity){
    return create<fi_review_v1>(error,capacity,[&]{
        if(!p||!data||!size||size>1024*1024)throw std::invalid_argument("invalid preview step");
        return new fi_review_v1{p->recorder.step({data,size})};
    });
}
void fi_preview_close_v1(fi_preview_v1* p){delete p;}

fi_review_v1* fi_filters_v1(const char* request,uint32_t bytes,const char* directory,char* error,uint32_t capacity){
    return create<fi_review_v1>(error,capacity,[&]{
        if(!request||!bytes||bytes>512*1024)throw std::invalid_argument("invalid filter request");
        return new fi_review_v1{mapper::app::filters::command({request,bytes},directory)};
    });
}
fi_review_v1* fi_workspace_edit_v1(const char* request,uint32_t bytes,const char* directory,
                                   char* error,uint32_t capacity){
    return create<fi_review_v1>(error,capacity,[&]{
        if(!request||!bytes||bytes>32*1024*1024)throw std::invalid_argument("invalid request length");
        auto store=directory?mapper::core::workspace::open_directory(directory):nullptr;
        return new fi_review_v1{mapper::config::workspace::transact({request,bytes},store.get())};
    });
}

fi_review_v1* fi_orbit_trace_v1(const char* request,uint32_t bytes,char* error,uint32_t capacity){
    return create<fi_review_v1>(error,capacity,[&]{
        if(!request||!bytes||bytes>4*1024*1024)throw std::invalid_argument("invalid trace length");
        return new fi_review_v1{mapper::app::trace_mapping({request,bytes})};
    });
}

fi_review_v1* fi_orbit_inspect_v1(const char* json,uint32_t bytes,char* error,uint32_t capacity){
    return create<fi_review_v1>(error,capacity,[&]{
        if(!json||!bytes||bytes>4*1024*1024)throw std::invalid_argument("invalid document length");
        const auto review=mapper::config::orbit::inspect({json,bytes});
        return new fi_review_v1{mapper::config::orbit::explain(review)};
    });
}
const char* fi_review_json_v1(const fi_review_v1* review){return review?review->report.c_str():nullptr;}
void fi_review_close_v1(fi_review_v1* review){delete review;}

fi_mapping_v1* fi_mapping_open_v1(const char* json,uint32_t bytes,char* error,uint32_t capacity){
    return create<fi_mapping_v1>(error,capacity,[&]{
        if(!json||!bytes||bytes>4*1024*1024)throw std::invalid_argument("invalid document length");
        return new fi_mapping_v1{mapper::config::compile_buttons({json,bytes})};
    });
}
void fi_mapping_close_v1(fi_mapping_v1* h){delete h;}
const char* fi_mapping_document_v1(const fi_mapping_v1* h){
    return h?h->program.document.c_str():nullptr;
}
const char* fi_mapping_explain_v1(const fi_mapping_v1* h){
    return h?h->program.explanation.c_str():nullptr;
}
uint32_t fi_mapping_button_count_v1(const fi_mapping_v1* h){
    return h?static_cast<uint32_t>(h->program.buttons.size()):0;
}
const char* fi_mapping_button_id_v1(const fi_mapping_v1* h,uint32_t index){
    return h&&index<h->program.buttons.size()?h->program.buttons[index].c_str():nullptr;
}
fi_replay_v1* fi_replay_start_v1(const fi_mapping_v1* h,char* error,uint32_t capacity){
    return create<fi_replay_v1>(error,capacity,[&]{
        if(!h)throw std::invalid_argument("missing mapping");
        return new fi_replay_v1(h->program);
    });
}
void fi_replay_close_v1(fi_replay_v1* r){delete r;}
uint64_t fi_replay_deadline_v1(const fi_replay_v1* r){
    if(!r||r->stopped||r->failed)return 0;
    auto a=r->session.deadline(),b=r->holds.deadline();
    return !a?b:!b?a:std::min(a,b);
}
int32_t fi_replay_step_v1(fi_replay_v1* r,uint64_t ns,uint32_t kind,
    const uint8_t* buttons,uint32_t count,fi_record_v1 record,void* context){
    if(!r||!record||kind<FI_FRAME_V1||kind>FI_STOP_V1)return FI_ARGUMENT_V1;
    if(r->failed)return FI_FAILED_V1;
    if(r->stopped)return FI_STOPPED_V1;
    if(ns<r->last)return FI_CLOCK_V1;

    mapper::core::behavior::Observation frame{};
    if(kind==FI_FRAME_V1){
        if(!buttons||count!=r->keys.size()||
           std::any_of(buttons,buttons+count,[](uint8_t v){return v>1;}))return FI_ARGUMENT_V1;
        std::copy_n(buttons,count,r->keys.begin());
        frame.keys=r->keys;
        frame.measurement=ns;
        frame.motion=false;
    }else if(buttons||count)return FI_ARGUMENT_V1;

    try{
        if(kind==FI_STOP_V1)r->holds.clear(ns);
        else r->holds.expire(ns);
        auto events=kind==FI_STOP_V1?r->session.stop(ns):r->session.step(ns,kind==FI_FRAME_V1?&frame:nullptr);
        for(const auto& change:events){
            const fi_key_event_v1 event{1,sizeof(fi_key_event_v1),change.at,
                r->usages.at(change.port),change.down?1u:0u};
            record(context,&event);
        }
        r->holds.delivered(ns);
        r->last=ns;
        r->stopped=kind==FI_STOP_V1;
        return FI_OK_V1;
    }catch(...){
        r->failed=true;
        return FI_FAILED_V1;
    }
}
}
