#pragma once
#include "service_data.h"
#include <cstdio>

namespace qb {
inline std::string codexBarName(std::string_view id) {
    // Built-ins from CodexBar docs/provider-ids.md and README.md.
    static constexpr struct { std::string_view id; const char* name; } names[]={
        {"codex", "Codex"}, {"openai", "OpenAI"}, {"azureopenai", "Azure OpenAI"},
        {"claude", "Claude"}, {"clinepass", "ClinePass"}, {"cursor", "Grok Build"},
        {"opencode", "OpenCode"}, {"opencodego", "OpenCode Go"},
        {"alibaba", "Alibaba Coding Plan"}, {"alibabatokenplan", "Alibaba Token Plan"},
        {"qwencloud", "Qwen Cloud"}, {"factory", "Droid"}, {"fireworks", "Fireworks"},
        {"gemini", "Gemini"}, {"antigravity", "Antigravity"}, {"copilot", "Copilot"},
        {"devin", "Devin"}, {"zai", "z.ai"}, {"minimax", "MiniMax"}, {"manus", "Manus"},
        {"kimi", "Kimi"}, {"kilo", "Kilo"}, {"kiro", "Kiro"}, {"vertexai", "Vertex AI"},
        {"augment", "Augment"}, {"jetbrains", "JetBrains AI"},
        {"moonshot", "Moonshot / Kimi API"}, {"amp", "Amp"}, {"t3chat", "T3 Chat"},
        {"langdock", "Langdock"}, {"ollama", "Ollama"}, {"synthetic", "Synthetic"},
        {"openrouter", "OpenRouter"}, {"elevenlabs", "ElevenLabs"}, {"warp", "Warp"},
        {"windsurf", "Windsurf"}, {"zed", "Zed"}, {"perplexity", "Perplexity"},
        {"mimo", "Xiaomi MiMo"}, {"doubao", "Doubao"}, {"sakana", "Sakana AI"},
        {"abacus", "Abacus AI"}, {"mistral", "Mistral"}, {"deepseek", "DeepSeek"},
        {"deepinfra", "DeepInfra"}, {"codebuff", "Codebuff"}, {"venice", "Venice"},
        {"commandcode", "Command Code"}, {"qoder", "Qoder"}, {"stepfun", "StepFun"},
        {"bedrock", "AWS Bedrock"}, {"grok", "Grok"}, {"groq", "Groq"},
        {"llmproxy", "LLM Proxy"}, {"litellm", "LiteLLM"}, {"bifrost", "Bifrost"},
        {"aixy", "Aixy"}, {"deepgram", "Deepgram"}, {"soniox", "Soniox"}, {"poe", "Poe"},
        {"chutes", "Chutes"}, {"neuralwatt", "Neuralwatt"}, {"helmcode", "Helmcode"},
        {"clawrouter", "ClawRouter"}, {"longcat", "LongCat"}, {"sub2api", "sub2api"},
        {"wayfinder", "Wayfinder"}, {"zenmux", "ZenMux"}, {"aiand", "ai&"},
        {"zoommate", "ZoomMate"}, {"xai", "xAI"}, {"xapi", "X API"}, {"notion", "Notion AI"},
        {"ibmbob", "IBM Bob"}, {"nous", "Nous Portal"}, {"muse", "Muse Code"},
        {"coderabbit", "CodeRabbit"}, {"replicate", "Replicate"},
        {"huggingface", "Hugging Face"}, {"raycast", "Raycast"}, {"pi", "Pi"}, {"v0", "v0"},
        {"typesafe", "TypeSafe"}, {"hyper", "Charm Hyper"}, {"gitkraken", "GitKraken AI"},
        {"futureagi", "Future AGI"}, {"devpass", "DevPass"}, {"atlascloud", "Atlas Cloud"},
        {"vercel", "Vercel AI Gateway"}, {"llmman", "llmman"}, {"xkiro", "xKiro"},
        {"museai", "Muse (muse.ai)"}, {"lithosai", "LithosAI"}, {"workbuddy", "WorkBuddy"},
        {"tavily", "Tavily"}, {"linkup", "Linkup"}, {"tinyapi", "TinyApi"}, {"exa", "Exa"},
        {"cosmic", "Cosmic AI"}, {"aerostack", "Aerostack"}, {"sailresearch", "Sail Research"},
        {"sofya", "Sofya"}, {"fal", "fal"}, {"flora", "FLORA"}, {"parallel", "Parallel"},
        {"claudeplatform", "Claude Platform"}, {"munito", "Munito"}, {"traecn", "Trae CN"},
        {"chatbox", "Chatbox AI"}, {"abliteration", "abliteration.ai"},
        {"opendesign", "OpenDesign"}, {"siliconflow", "SiliconFlow"}, {"tripo", "Tripo"},
        {"googledeveloper", "Google Developer Program"}, {"trustedrouter", "TrustedRouter"},
        {"morse", "Morse"}, {"meshy", "Meshy"}, {"higgsfield", "Higgsfield"},
        {"googleaiultra", "Google AI Ultra"}, {"lumo", "Proton Lumo"},
    };
    for (auto& item:names) if (item.id==id) return item.name;
    return std::string(id);
}

namespace cbjson {
inline std::string str(yyjson_val* obj,const char* key,size_t maxBytes=64) {
    auto v=yyjson_obj_get(obj,key);
    return yyjson_is_str(v) && yyjson_get_len(v)<=maxBytes ? field(obj,key) : "";
}

inline std::string title(yyjson_val* obj,const char* key) {
    auto s=trimmed(str(obj,key));
    auto t=lower(s);
    if (s.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 ._+%/-()&$")!=s.npos)
        return {};
    for (auto marker:{"sk-","key","token-","token_","secret","bearer","auth","cookie","password","//","ghp_","eyj"})
        if (t.find(marker)!=t.npos) return {};
    if (t=="token" || t.starts_with("token ")) return {};
    size_t run=0;
    for (char c:s) {
        if (c==' ' || c=='/' || c=='-') run=0;
        else if (++run>20) return {};
    }
    return s;
}

inline std::string accountTag(yyjson_val* entry,yyjson_val* usage,yyjson_val* identity) {
    auto value=str(identity,"accountEmail",320);
    if (value.empty()) value=str(usage,"accountEmail",320);
    if (value.empty()) value=str(entry,"account",320);
    if (value.empty()) value=str(identity,"accountID",320);
    if (value.empty()) return {};
    // Stable, non-secret UI discriminator. Never copy arbitrary account aliases.
    uint32_t hash=2166136261u;
    for (unsigned char c:value) hash=(hash^c)*16777619u;
    char suffix[9];
    std::snprintf(suffix,sizeof suffix,"%06x",unsigned(hash & 0xffffff));
    auto at=value.find('@');
    if (at>=3 && at<value.size() && value.find_first_not_of(
            "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz._+-")==at)
        return value.substr(0,1)+"***"+value[at-1]+" · "+suffix;
    return std::string("账号 ")+suffix;
}

inline std::string period(int m) {
    if (m==10080) return "每周";
    if (m==1440) return "每日";
    if (m%1440==0) return std::to_string(m/1440)+" 天";
    if (m%60==0) return std::to_string(m/60)+" 小时";
    return std::to_string(m)+" 分钟";
}

inline bool measured(yyjson_val* w) {
    return !yyjson_is_true(yyjson_obj_get(w,"isSyntheticPlaceholder")) &&
           !yyjson_is_false(yyjson_obj_get(w,"usageKnown")) &&
           number(yyjson_obj_get(w,"usedPercent"))>=0;
}

inline Metric gauge(yyjson_val* w,std::string label) {
    auto duration=number(yyjson_obj_get(w,"windowMinutes"));
    int m=duration>=1 && duration<=5256000 && std::floor(duration)==duration ? int(duration) : 0;
    if (m>0 && label.empty()) label=period(m);
    auto used=number(yyjson_obj_get(w,"usedPercent"));
    return {label,used<100?100-used:0,isoTime(str(w,"resetsAt")),{},m};
}

inline bool matchesPool(yyjson_val* extra,yyjson_val* w,int index) {
    auto id=lower(str(extra,"id",128));
    if (!id.starts_with("antigravity-quota-summary-")) return false;
    auto name=lower(title(extra,"title"));
    bool gemini=id.find("gemini")!=id.npos || name.find("gemini")!=name.npos;
    bool third=id.find("3p")!=id.npos || id.find("third-party")!=id.npos ||
               name.find("claude")!=name.npos || name.find("gpt")!=name.npos;
    if (index==0 ? !gemini : !third) return false;
    auto pool=yyjson_obj_get(extra,"window");
    return number(yyjson_obj_get(pool,"usedPercent"))==number(yyjson_obj_get(w,"usedPercent")) &&
           number(yyjson_obj_get(pool,"windowMinutes"))==number(yyjson_obj_get(w,"windowMinutes")) &&
           str(pool,"resetsAt")==str(w,"resetsAt");
}

inline void windows(ImportedService& service,yyjson_val* usage,yyjson_val* labels) {
    auto& metrics=service.data.metrics;
    auto more=yyjson_obj_get(usage,"extraRateWindows");
    std::vector<yyjson_val*> extras;
    size_t i,count;
    yyjson_val* e;
    yyjson_arr_foreach(more,i,count,e) {
        if (i>=256) break;
        if (!trimmed(str(e,"id",128)).empty() && !yyjson_is_false(yyjson_obj_get(e,"usageKnown")) &&
            measured(yyjson_obj_get(e,"window"))) extras.push_back(e);
    }
    const char* keys[]={"primary","secondary","tertiary"};
    const char* fallback[]={"主额度","次额度","附加额度"};
    for (int n=0;n<3;++n) {
        auto w=yyjson_obj_get(usage,keys[n]);
        if (!measured(w)) continue;
        auto row=gauge(w,{});
        auto label=title(labels,keys[n]);
        if (!label.empty() && (row.label.empty() || (label!="Session" && label!="Weekly" && label!="Monthly")))
            row.label=label;
        if (row.label.empty()) row.label=fallback[n];
        // Antigravity copies one pool per model family into its positional windows.
        if (service.id=="antigravity" && n<2) {
            auto it=std::find_if(extras.begin(),extras.end(),[&](auto p){return matchesPool(p,w,n);});
            if (it!=extras.end()) {
                auto name=title(*it,"title");
                if (!name.empty()) row.label=name;
                extras.erase(it);
            }
        }
        metrics.push_back(row);
    }
    for (auto extra:extras) {
        if (metrics.size()>=24) break;
        auto row=gauge(yyjson_obj_get(extra,"window"),title(extra,"title"));
        if (row.label.empty()) row.label="附加额度";
        metrics.push_back(row);
    }
}

inline std::string amount(double n) {
    char buf[48];
    std::snprintf(buf,sizeof buf,"%.9g",n);
    return buf;
}

inline void balances(ServiceData& data,yyjson_val* entry,yyjson_val* usage) {
    auto credits=yyjson_obj_get(entry,"credits");
    auto cost=yyjson_obj_get(usage,"providerCost");
    if (!data.captured) data.captured=isoTime(str(credits,"updatedAt"));
    if (!data.captured) data.captured=isoTime(str(cost,"updatedAt"));
    auto left=yyjson_is_false(yyjson_obj_get(credits,"balanceReadSucceeded")) ?
        -1 : number(yyjson_obj_get(credits,"remaining"));
    auto cap=number(yyjson_obj_get(yyjson_obj_get(credits,"codexCreditLimit"),"remaining"));
    if (cap>=0 && (left<0 || !yyjson_is_true(yyjson_obj_get(credits,"balanceIsWorkspace")))) left=cap;
    if (left>=0) data.metrics.push_back({"剩余积分",-1,0,amount(left)});
    auto available=number(yyjson_obj_get(yyjson_obj_get(entry,"resetCredits"),"available"));
    if (available>=0) data.metrics.push_back({"可用重置次数",-1,0,amount(available)});

    auto currency=str(cost,"currencyCode",3);
    if (currency.size()!=3 || currency.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ")!=currency.npos)
        currency.clear();
    auto unit=currency.empty()?"":" "+currency;
    auto used=number(yyjson_obj_get(cost,"used"));
    auto limit=number(yyjson_obj_get(cost,"limit"));
    auto balance=number(yyjson_obj_get(cost,"balance"));
    auto label=title(cost,"period");
    if (limit>0 && used>=0) {
        data.metrics.push_back({label.empty()?"预算":label,used>=limit?0:100*(1-used/limit),
            isoTime(str(cost,"resetsAt")),amount(used)+" / "+amount(limit)+unit});
    } else if (balance<0 && used>=0) {
        // Some providers put prepaid funds in 'used' when no limit is reported.
        data.metrics.push_back({label.empty()?"金额":label,-1,0,amount(used)+unit});
    }
    if (balance>=0) data.metrics.push_back({"余额",-1,0,amount(balance)+unit});
}

// Detail rows are formatted strings. Retain numeric measurements only, without
// interpreting a provider's arbitrary percentage as either used or remaining.
inline std::string detailValue(yyjson_val* row,const char* key) {
    auto value=trimmed(str(row,key,32));
    if (value.find_first_of("0123456789")==value.npos) return {};
    auto p=value.find_first_not_of("0123456789.,-+%$ /");
    if (p==value.npos) return value;
    auto unit=lower(value.substr(p));
    for (auto allowed:{"k","m","b","usd","cny","eur","credits","tokens","requests","calls","gb","mb"})
        if (unit==allowed) return value;
    return {};
}

inline void details(ServiceData& data,yyjson_val* usage) {
    auto sections=yyjson_obj_get(usage,"details");
    size_t i,count,j,size;
    yyjson_val *section,*row;
    yyjson_arr_foreach(sections,i,count,section) {
        if (i>=8) break;
        auto heading=title(section,"title");
        auto rows=yyjson_obj_get(section,"rows");
        yyjson_arr_foreach(rows,j,size,row) {
            if (data.metrics.size()>=32) return;
            if (j>=24) break;
            auto label=title(row,"label");
            auto value=detailValue(row,"value");
            if (label.empty() || value.empty()) continue;
            auto extra=detailValue(row,"secondaryValue");
            if (!extra.empty()) value+=" · "+extra;
            if (!heading.empty() && heading!=label) label=heading+" · "+label;
            data.metrics.push_back({label,-1,0,value});
        }
    }
}

inline void append(std::vector<ImportedService>& out,yyjson_val* entry) {
    auto id=lower(str(entry,"provider",32));
    auto name=codexBarName(id);
    if (id.empty() || id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-")!=id.npos ||
        (name==id && title(entry,"provider").empty())) return;
    auto usage=yyjson_obj_get(entry,"usage");
    auto identity=yyjson_obj_get(usage,"identity");
    ImportedService s{id,name,accountTag(entry,usage,identity),{}};
    auto& data=s.data;
    auto plan=lower(str(identity,"loginMethod"));
    if (plan.empty()) plan=lower(str(usage,"loginMethod"));
    for (auto p:{"Free","Pro","Plus","Team","Max","Max 5x","Max 20x","Business","Enterprise","Ultra","Pro+"})
        if (lower(p)==plan) data.plan=p;
    data.captured=isoTime(str(usage,"updatedAt"));
    data.subscription=reportSubscription(usage);
    if (!data.subscription && id=="codex") {
        auto dashboard=yyjson_obj_get(entry,"openaiDashboard");
        auto account=lower(str(identity,"accountID")), owner=lower(str(dashboard,"accountID"));
        auto email=lower(str(identity,"accountEmail",320)), signedIn=lower(str(dashboard,"signedInEmail",320));
        if ((account.empty() || owner.empty() || account==owner) &&
            (email.empty() || signedIn.empty() || email==signedIn))
            data.subscription=reportSubscription(dashboard);
    }
    windows(s,usage,yyjson_obj_get(entry,"rateWindowLabels"));
    balances(data,entry,usage);
    details(data,usage);
    auto error=yyjson_obj_get(entry,"error");
    if (error && !yyjson_is_null(error)) data.error="上游读取失败";
    else if (data.metrics.empty()) data.error="暂无可用额度";
    out.push_back(std::move(s));
}
} // namespace cbjson

inline std::vector<ImportedService> decodeCodexBar(std::string_view raw) {
    if (raw.empty() || raw.size()>16*1024*1024) return {};
    Doc doc(yyjson_read(raw.data(),raw.size(),YYJSON_READ_ALLOW_BOM),yyjson_doc_free);
    if (!doc) return {};
    auto root=yyjson_doc_get_root(doc.get());
    std::vector<ImportedService> out;
    if (yyjson_is_obj(root)) cbjson::append(out,root);
    else if (yyjson_is_arr(root) && yyjson_arr_size(root)<=256) {
        size_t i,count;
        yyjson_val* entry;
        yyjson_arr_foreach(root,i,count,entry) cbjson::append(out,entry);
    }
    return out;
}
} // namespace qb
