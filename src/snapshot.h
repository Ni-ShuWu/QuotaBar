#pragma once
#include "agy.h"
#include <map>
namespace qb {
struct Bucket {
    double fraction=-1, amount=-1;
    int64_t reset=0;
    bool operator==(const Bucket&) const=default;
};
struct Snapshot {
    int64_t captured=0;
    std::map<std::string,Bucket> quota;

    Groups groups() const {
        Groups result;
        for (auto& [id,b]:quota) {
            std::string name;
            auto period=cadence(id,&name);
            if (name=="gemini") name="Gemini";
            else if (name=="3p" || name=="third-party" || name=="claude-gpt") name="Claude/GPT";
            else {
                std::replace(name.begin(),name.end(),'-',' ');
                for (size_t i=0;i<name.size();i++)
                    if ((!i || name[i-1]==' ') && name[i]>='a' && name[i]<='z') name[i]-=32;
            }
            auto g=std::find_if(result.begin(),result.end(),[&](auto& v){return v.name==name;});
            if (g==result.end()) {
                result.push_back({name,{}});
                g=result.end()-1;
            }
            addQuota(*g,period,id,b.fraction,b.amount,b.reset);
        }
        orderGroups(result);
        return result;
    }
};
using Mutable=std::unique_ptr<yyjson_mut_doc,decltype(&yyjson_mut_doc_free)>;
inline std::string serialize(yyjson_mut_doc* doc,yyjson_write_flag flags=0) {
    std::unique_ptr<char,decltype(&std::free)> data(yyjson_mut_write(doc,flags,nullptr),std::free);
    return data?data.get():"";
}
inline std::string encodeSnapshot(const Snapshot& s) {
    Mutable doc(yyjson_mut_doc_new(nullptr),yyjson_mut_doc_free);
    auto d=doc.get();
    auto root=yyjson_mut_obj(d);
    yyjson_mut_doc_set_root(d,root);
    yyjson_mut_obj_add_sint(d,root,"capturedAt",s.captured);
    auto quota=yyjson_mut_obj_add_obj(d,root,"quota");
    for (auto& [id,b]:s.quota) {
        auto obj=yyjson_mut_obj_add_obj(d,quota,id.c_str());
        if (b.fraction>=0) yyjson_mut_obj_add_real(d,obj,"fraction",b.fraction);
        if (b.amount>=0) yyjson_mut_obj_add_real(d,obj,"amount",b.amount);
        if (b.reset>0) yyjson_mut_obj_add_sint(d,obj,"reset",b.reset);
    }
    return serialize(d);
}
// Only the collector supplies the observation time. Events cannot set their own timestamps.
inline Snapshot readQuota(yyjson_val* root,int64_t observed=0) {
    Snapshot s;
    s.captured=observed?observed:yyjson_get_sint(yyjson_obj_get(root,"capturedAt"));
    if (s.captured<=0 || s.captured>32503680000LL) return {};
    size_t i,n;
    yyjson_val *key,*value;
    yyjson_obj_foreach(yyjson_obj_get(root,"quota"),i,n,key,value) {
        if (s.quota.size()>=128) break;
        if (!yyjson_get_len(key) || yyjson_get_len(key)>100 || yyjson_is_true(yyjson_obj_get(value,"disabled"))) continue;
        std::string id(yyjson_get_str(key),yyjson_get_len(key));
        if (std::any_of(id.begin(),id.end(),[](unsigned char c){return c<32;})) continue;
        Bucket b;
        if (observed) {
            b.fraction=fraction(value);
            b.amount=number(prop(value,"remaining_amount","remainingAmount"));
            b.reset=resetAt(value,observed);
        } else {
            b.fraction=number(yyjson_obj_get(value,"fraction"));
            b.amount=number(yyjson_obj_get(value,"amount"));
            b.reset=yyjson_get_sint(yyjson_obj_get(value,"reset"));
        }
        if (b.fraction>1) b.fraction=-1;
        if (b.fraction>=0 || b.amount>=0) s.quota[id]=b;
    }
    return s;
}
}
