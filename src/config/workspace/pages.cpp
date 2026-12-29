#include "config/workspace/pages.h"
#include "config/workspace/model.h"

namespace mapper::config::workspace {
namespace {
Value combine(View cells,double split) {
    if (!(split>0)) return *cells.p;
    std::array<string,2> text;
    std::array<double,2> confidence{1,1};
    for (View cell:cells.list()) {
        int i=cell["x"].num()+cell["w"].num()/2<split?0:1;
        text[i]+=cell["text"].str();
        confidence[i]=std::min(confidence[i],cell["score"].num(1));
    }
    Array parts;
    for (size_t i=0;i<2;++i)
        parts.push_back(Value{Object{{"text",Value{text[i]}},
            {"score",Value{json::Number{std::to_string(confidence[i])}}}}});
    return Value{std::move(parts)};
}
string token(View line) {
    Strings cells{line["group"].str()};
    for (View item:line["cells"].list()) cells.push_back(item["text"].str());
    return json::write(strings(cells));
}
}

Value table_rows(View command) {
    if (!command["pages"].p) {
        check(command["rows"].get<Array>(),"rows required");
        return *command["rows"].p;
    }
    check(!command["rows"].p && command["pages"].get<Array>(),"invalid table source");
    static const Resources headings{"行为","游戏动作","操作名称","动作名称","操作","动作",
                                     "按键设置","绑定","功能","action","control","controls"};
    Array rows;
    Strings previous;
    string group;
    for (View page:command["pages"].list()) {
        check(page["rows"].get<Array>(),"missing OCR rows");
        Array lines;
        Strings tokens;
        for (View cells:page["rows"].list()) {
            if (cells.list().empty()) continue;
            auto first=cells.at(0);
            auto heading=normalize(first["text"].str());
            if (headings.contains(heading)) continue;
            auto split=page["split"].num();
            if (cells.list().size()==1 && !split && first["x"].num()<page["width"].num()*.46 &&
                !heading.starts_with("长按") && !heading.starts_with("按住")) group=first["text"].str();
            auto line=Value{Object{{"cells",combine(cells,split)},{"group",Value{group}}}};
            tokens.push_back(token(line));
            lines.push_back(std::move(line));
        }
        size_t overlap=std::min(previous.size(),tokens.size());
        while (overlap && !std::equal(previous.end()-overlap,previous.end(),tokens.begin())) --overlap;
        for (size_t i=overlap;i<tokens.size();++i) {
            rows.push_back(std::move(lines[i]));
            previous.push_back(std::move(tokens[i]));
        }
    }
    return Value{std::move(rows)};
}
}
