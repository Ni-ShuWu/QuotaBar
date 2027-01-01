#pragma once
#include "menu_ui.h"
#include "cost.h"

namespace menu_ui {
inline Str subscriptionText(qb::Subscription sub) {
    std::time_t time=sub.renewsAt?sub.renewsAt:sub.expiresAt?sub.expiresAt:sub.activeUntil;
    if (time<=0 || time>32503680000LL) return {};
    tm date{};
    if (sub.dateOnly?gmtime_s(&date,&time):localtime_s(&date,&time)) return {};
    wchar_t text[50];
    swprintf(text,50,L"%ls  %d 年 %d 月 %d 日",sub.renewsAt?L"套餐续订":sub.expiresAt?L"套餐到期":L"套餐有效至",
             date.tm_year+1900,date.tm_mon+1,date.tm_mday);
    return text;
}
inline Str money(double usd) {
    wchar_t buf[64]{};
    swprintf(buf,64,L"%.2f",usd);
    Str result=buf;
    auto dot=result.find(L'.');
    if (dot!=Str::npos) while (dot>3) result.insert(dot-=3,L",");
    return L"$"+result;
}
inline Str tokens(int64_t n) {
    if (n<1000) return std::to_wstring(n);
    double f=double(n);
    int unit=0;
    while (f>=1000 && unit<4) { f/=1000; ++unit; }
    wchar_t text[36];
    swprintf(text,36,f<100?L"%.1f":L"%.0f",f);
    Str result=text;
    if (result.ends_with(L".0")) result.resize(result.size()-2);
    return result+L" KMBT"[unit];
}
inline Str costValue(const qb::CostDay& d,bool lower=false) {
    if ((lower || d.unknown) && !d.usd) return L"—";
    return (lower || d.unknown?L"≥ ":L"")+money(d.usd);
}

struct Dashboard : Widget {
    const QuotaCard& card;
    qb::CostSummary data;
    Str titles[6],values[6];
    int selected=-1;
    bool chartTokens=false;
    Dashboard(const QuotaCard& c,const qb::CostSummary& source):card(c),data(source) {
        const auto& d=data;
        const Str estimate=d.weekEstimated?L"估算 · ":L"";
        titles[0]=L"今日"; titles[1]=estimate+L"当前周期";
        titles[2]=L"最新 Token"; titles[3]=estimate+L"当前周期 Token";
        titles[4]=L"30 天"; titles[5]=L"30 天 Token";
        values[0]=costValue(d.today,d.partial);
        values[1]=costValue(d.week,d.weekIncomplete);
        auto count=[](const qb::CostDay& day,bool partial)->Str{
            if (partial && !day.tokens()) return L"—";
            return (partial?L"≥ ":L"")+tokens(day.tokens());
        };
        values[2]=count(d.latest,d.partial);
        values[3]=count(d.week,d.weekIncomplete);
        values[4]=costValue(d.month,d.partial);
        values[5]=count(d.month,d.partial);
        Str hint;
        for (int i=0;i<6;i++) hint+=titles[i]+L" "+values[i]+L"\n";
        SetAccessibleName(hint);
        SetTips(L"根据本地 Codex 会话估算，非实际账单。≥ 为已知下限。点击图表切换费用和 Token。");
        chartTokens=d.month.unknown && d.month.usd<=0;
    }
    static constexpr float chartTop=161;
    micula::Want Measure(const Room&) const override {return {Axis::Fill(),Axis::Fixed(chartTop+107)};}
    void OnPointerMove(float x,float y) override {
        const float pos=(x-rect.left-14)/(Width(rect)-28);
        const int next=y>=rect.top+chartTop && pos>=0 && pos<1?int(pos*data.days.size()):-1;
        if (selected!=next) { selected=next; Invalidate(); }
    }
    void OnPress(float,float y) override {
        if (y>=rect.top+chartTop) { chartTokens=!chartTokens; Invalidate(); }
    }
    void Paint(const Painter& p) override {
        float x=rect.left+14,r=rect.right-14,y=rect.top+3;
        auto fg=card.ink(p),faint=card.ink(p,true);
        const float half=(r-x+16)/2;
        p.Line(x,y+3,r,y+3,Fade(fg,.09f));
        for (int i=0;i<6;i++) {
            float tx=x+(i%2)*half,ty=y+12+47*(i/2);
            float end=i%2?r:x+half-8;
            p.Text(titles[i],{tx,ty,end,ty+17},p.font->caption,faint);
            p.Text(values[i],{tx,ty+17,end,ty+40},i<2?p.font->subtitle:p.font->bodyStrong,fg);
        }
        p.Line(x,y+chartTop-9,r,y+chartTop-9,Fade(fg,.09f));
        if (data.days.empty()) return;
        auto amount=[&](const qb::CostDay& d){return chartTokens?double(d.tokens()):d.usd;};
        double peak=0;
        for (auto& day:data.days) peak=std::max(peak,amount(day));
        const int idx=hover && selected>=0 && selected<int(data.days.size())?selected:-1;
        const float bottom=y+chartTop+81,step=(r-x)/data.days.size();
        Str label=chartTokens?L"近 30 天 Token":L"近 30 天费用";
        Str value=chartTokens?tokens(int64_t(peak)):money(peak);
        if (!chartTokens && value.ends_with(L".00")) value.resize(value.size()-3);
        if (idx>=0) {
            const auto& d=data.days[idx];
            label=Str(d.date.begin(),d.date.end());
            value=costValue(d,data.partial)+L" · "+tokens(d.tokens())+L" Token";
        }
        p.Text(label,{x,y+chartTop,r,y+chartTop+19},p.font->bodyStrong,fg);
        aligned(p,value,{x,y+chartTop,r,y+chartTop+19},p.font->caption,faint);
        for (int j=0;j<3;j++) {
            float top=bottom-29*j;
            p.Line(x,top,r,top,Fade(fg,0.09f));
        }
        for (size_t i=0;i<data.days.size();++i) {
            float left=x+i*step;
            float h=peak>0?float(58*amount(data.days[i])/peak):0;
            if (int(i)==idx) p.FillRound({left,bottom-60,left+step-1,bottom},2,Fade(fg,0.19f));
            if (h<=0) continue;
            auto color=card.active?fg:p.pal->accent;
            p.FillRound({left,bottom-std::max(2.f,h),left+step-2.f,bottom},2.f,
                        Fade(color,idx<0 || idx==int(i)?1.f:0.55f));
        }
        p.Text(L"30 天前",{x,bottom+2,r,bottom+20},p.font->caption,faint);
        aligned(p,L"今天",{x,bottom+2,r,bottom+20},p.font->caption,faint);
    }
};
}
