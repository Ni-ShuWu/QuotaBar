#pragma once
#include "cost.h"
#include "quota_presentation.h"
#include "service_data.h"
#include <optional>
#include <QtCore/QDateTime>
#include <QtCore/QLocale>
#include <QtCore/QSet>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtWidgets/QFrame>
#include <QtWidgets/QGridLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QProgressBar>
#include <QtWidgets/QToolTip>
#include <QtWidgets/QVBoxLayout>

namespace linux_ui {
inline QString pct(double n) {
    return QString::number(n,'f',std::round(n)==n?0:1)+"%";
}
struct OverviewLines {
    QStringList lines;
    std::optional<QString> lastGroup;
    void add(const qb::Metric& m,bool used,bool privacy=false) {
        auto line=QString::fromStdString(m.label);
        auto period=line.section(" · ",-1);
        auto group=line.section(" · ",0,-2);
        bool window=period=="5 小时" || period=="每周";
        auto entry=window?(period=="每周"?QString("7d"):QString("5h")):line;
        if (m.remaining>=0 && m.remaining<=100) entry+="  "+pct(used?100-m.remaining:m.remaining);
        if (!m.text.empty()) entry+="  "+(privacy && qb::privateAmount(m.text)?QString("•••"):QString::fromStdString(m.text));
        if (window && lastGroup==group) lines.last()+="     "+entry;
        else lines.append(window && !group.isEmpty()?group+"   ·   "+entry:entry);
        if (window) lastGroup=group;
        else lastGroup.reset();
    }
};
inline QString duration(int64_t seconds) {
    auto d=seconds/86400,h=seconds/3600%24,m=seconds/60%60;
    if (d) return QString("%1 天 %2 小时").arg(d).arg(h);
    if (h) return QString("%1 小时 %2 分钟").arg(h).arg(m);
    return m?QString("%1 分钟").arg(m):QString("不到 1 分钟");
}
inline QString money(const qb::CostDay& day,bool incomplete=false) {
    if (day.unknown && day.usd==0) return "未知";
    return QString(incomplete || day.unknown?"≥ $":"$")+QLocale(QLocale::English).toString(day.usd,'f',2);
}
inline QString tokens(int64_t n) {
    for (auto unit:{"B","M","K"}) {
        auto divisor=*unit=='B'?1e9:*unit=='M'?1e6:1e3;
        if (n>=divisor) return QString::number(n/divisor,'f',n>=100*divisor?0:1).replace(".0","")+unit;
    }
    return QString::number(n);
}

class PaceMeter final:public QProgressBar {
    double marker;
    qb::QuotaTone tone;
    void paintEvent(QPaintEvent*) override {
        bool selected=parentWidget()->property("highlighted").toBool();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(selected?QColor(255,255,255,66):QColor(130,135,160,74));
        p.drawRoundedRect(QRectF(rect()),3,3);
        p.setBrush(selected?Qt::white:tone==qb::QuotaTone::Critical?QColor("#e6595d"):
                   tone==qb::QuotaTone::Tight?QColor("#dc9134"):QColor("#49a3b0"));
        if (value()>0) p.drawRoundedRect(QRectF(0,0,width()*double(value())/maximum(),height()),3,3);
        if (marker>=0 && marker<=100) {
            int x=std::clamp(qRound(width()*marker/100),1,std::max(1,width()-1));
            p.fillRect(x-3,0,6,height(),selected?QColor("#1464cf"):palette().window().color());
            p.fillRect(x-1,0,2,height(),selected?Qt::white:palette().windowText().color());
        }
    }
public:
    PaceMeter(double amount,double position,const QString& name,qb::QuotaTone level,const QString& tip)
        :marker(position),tone(level) {
        setRange(0,1000);
        setValue(qRound(amount*10));
        setFixedHeight(6);
        setTextVisible(false);
        setAccessibleName(name);
        setToolTip(tip);
        setAccessibleDescription(tip);
    }
};

class ResetLabel final:public QLabel {
    QString id,absolute,relative;
    QSet<QString>* overrides;
    bool clockDefault,inverted;
    void showTime() {
        bool clock=clockDefault!=inverted;
        setText(clock?absolute+" 重置":relative);
        setToolTip(clock?relative:"点击切换显示 · "+absolute);
        setAccessibleDescription("点击或按空格切换具体时间与倒计时");
    }
    void toggle() {
        inverted=!inverted;
        if (overrides) {
            if (inverted) overrides->insert(id);
            else overrides->remove(id);
        }
        showTime();
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if (e->button()==Qt::LeftButton && rect().contains(e->position().toPoint())) toggle();
        else QLabel::mouseReleaseEvent(e);
    }
    void keyPressEvent(QKeyEvent* e) override {
        if (e->key()==Qt::Key_Space || e->key()==Qt::Key_Return || e->key()==Qt::Key_Enter) toggle();
        else QLabel::keyPressEvent(e);
    }
public:
    ResetLabel(QString key,QString when,QString left,bool clock,QSet<QString>* state)
        :id(std::move(key)),absolute(std::move(when)),relative(std::move(left)),overrides(state),
         clockDefault(clock),inverted(state && state->contains(id)) {
        setObjectName("resetTime");
        setProperty("role","metric");
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setTextFormat(Qt::PlainText);
        setAlignment(Qt::AlignRight|Qt::AlignVCenter);
        showTime();
    }
};

class DailyPlot final:public QWidget {
    std::vector<qb::CostDay> days;
    int focus=-1;
    void mouseMoveEvent(QMouseEvent* event) override {
        if (days.empty()) return;
        int index=std::clamp(int(event->position().x()*days.size()/width()),0,int(days.size()-1));
        if (index==focus && QToolTip::isVisible()) return;
        focus=index;
        auto& d=days[index];
        QString tip=QString::fromStdString(d.date)+"\n"+money(d)+"  ·  "+tokens(d.tokens())+" tokens"+
                    "\n输入 "+tokens(d.input)+"   缓存 "+tokens(d.cached)+"   输出 "+tokens(d.output);
        QToolTip::showText(event->globalPosition().toPoint(),tip,this);
        update();
    }
    void leaveEvent(QEvent*) override {
        QToolTip::hideText();
        focus=-1;
        update();
    }
    void paintEvent(QPaintEvent*) override {
        if (days.empty()) return;
        bool selected=parentWidget()->property("highlighted").toBool();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QColor color=selected?Qt::white:palette().windowText().color();
        p.setPen(color);
        double peak=0;
        for (auto& d:days) peak=std::max(peak,d.usd);
        auto top=peak<1?QString::number(peak,'f',2):QString::number(std::ceil(peak),'f',0);
        p.drawText(0,0,width(),18,Qt::AlignRight|Qt::AlignVCenter,"$"+top);
        p.drawText(0,0,width(),18,Qt::AlignLeft|Qt::AlignVCenter,"近 30 天费用");
        p.drawText(0,height()-17,width(),17,Qt::AlignLeft|Qt::AlignVCenter,"30 天前");
        p.drawText(0,height()-17,width(),17,Qt::AlignRight|Qt::AlignVCenter,"今天");
        color.setAlpha(62);
        int bottom=height()-20;
        p.fillRect(0,bottom,width(),1,color);
        p.fillRect(0,21,width(),1,color);
        p.fillRect(0,(bottom+21)/2,width(),1,color);
        p.setPen(Qt::NoPen);
        double step=double(width())/days.size();
        for (int i=0;i<int(days.size());++i) {
            auto& d=days[i];
            double h=peak>0 && d.usd>0?std::max(2.,(bottom-21)*d.usd/peak):0;
            QColor bar=selected?Qt::white:QColor("#49a3b0");
            bar.setAlpha(focus==i?255:focus<0?210:118);
            p.setBrush(bar);
            p.drawRoundedRect(QRectF(i*step+1,bottom-h,std::max(1.,step-2),h),1.5,1.5);
        }
    }
public:
    explicit DailyPlot(const std::vector<qb::CostDay>& data):days(data) {
        setObjectName("dailyCost");
        setAccessibleName("近 30 天每日预估费用（美元）");
        setMouseTracking(true);
        setFixedHeight(99);
    }
};

class QuotaCard final:public QFrame {
    QVBoxLayout* box;
    bool hoverEnabled,compact,privacy;
    QSet<QString>* resetOverrides;
    int ordinal=0;
    void select(bool state) {
        if (property("highlighted").isValid() && property("highlighted").toBool()==state) return;
        setProperty("highlighted",state);
        setStyleSheet(state?
            "QFrame#quota { background:#0759cd; border-radius:6px; }"
            "QFrame#quota QLabel { background:transparent; color:white; }":
            "QFrame#quota { background:transparent; } QFrame#quota QLabel { background:transparent; }");
        update();
    }
    void enterEvent(QEnterEvent*) override { if (hoverEnabled) select(true); }
    void leaveEvent(QEvent*) override { select(false); }
    static QLabel* text(const QString& content,const char* role="metric") {
        auto value=new QLabel;
        value->setTextFormat(Qt::PlainText);
        value->setText(content);
        value->setProperty("role",role);
        value->setWordWrap(true);
        return value;
    }
public:
    explicit QuotaCard(bool hover,bool small=false,bool hide=false,QSet<QString>* state=nullptr)
        :hoverEnabled(hover),compact(small),privacy(hide),resetOverrides(state) {
        setObjectName("quota");
        box=new QVBoxLayout(this);
        box->setContentsMargins(14,compact?4:8,14,compact?6:10);
        box->setSpacing(compact?4:6);
        select(false);
    }
    void addMetric(const qb::Metric& m,bool used,int workdays,const qb::PaceHistory* history,int64_t now,bool clockTime) {
        if (box->count()) box->addSpacing(5);
        bool valid=m.remaining>=0 && m.remaining<=100;
        double value=used?100-m.remaining:m.remaining;
        auto title=QString::fromStdString(m.label);
        auto resetKey=QString::number(ordinal++)+"/"+title;
        if (valid) title+=QString(used?" 已用 ":" 剩余 ")+pct(value);
        auto line=new QHBoxLayout;
        line->addWidget(text(title,"title"),1);
        auto date=QDateTime::fromSecsSinceEpoch(m.reset);
        if (m.reset>now)
            line->addWidget(new ResetLabel(resetKey,date.toString("MM/dd HH:mm"),duration(m.reset-now)+"后重置",
                                           clockTime,resetOverrides));
        else if (m.reset>0) line->addWidget(text("等待重置"));
        box->addLayout(line);
        if (valid) {
            auto pace=qb::pace({m.remaining,m.reset},m.paceMinutes(),now,workdays,history);
            double marker=pace?(used?pace->expectedUsed:100-pace->expectedUsed):-1;
            auto tone=qb::quotaTone(m.remaining,pace);
            QString tip="实际剩余  "+pct(m.remaining),note;
            if (pace) {
                auto expected=100-pace->expectedUsed,diff=m.remaining-expected;
                tip+="\n按进度应剩  "+pct(expected);
                tip+=QString("\n剩余差值  %1%2 个百分点").arg(diff>=0?"+":"").arg(diff,0,'f',1);
                if (tone==qb::QuotaTone::Critical) note=m.remaining?"即将用尽":"额度已用尽";
                else if (tone==qb::QuotaTone::Tight) note="用量紧张";
                else if (pace->deficit==0) note="进度正常";
                else note=QString("节余 %1 个百分点").arg(-pace->deficit);
                if (!m.remaining) tip+="\n额度已用尽";
                else if (pace->runsOutIn>0) {
                    note+=" · 预计 "+duration(pace->runsOutIn)+"后用尽";
                    tip+="\n预计用尽  "+QDateTime::fromSecsSinceEpoch(now+pace->runsOutIn).toString("MM/dd HH:mm");
                } else {
                    note+=" · 可用至重置";
                    tip+="\n预计可用至重置";
                }
                if (pace->risk>=0) tip+="\n历史耗尽概率  "+pct(std::round(pace->risk*100));
            } else if (!m.remaining) note="额度已用尽";
            else if (tone==qb::QuotaTone::Tight) note="剩余额度较低";
            if (m.reset>0) tip+="\n重置时间  "+date.toString("yyyy-MM-dd HH:mm");
            if (m.reset>now) tip+="\n点击重置时间切换显示";
            if (!pace && !note.isEmpty()) tip+="\n"+note;
            box->addWidget(new PaceMeter(value,marker,title,tone,tip));
            if (!compact && !note.isEmpty()) box->addWidget(text(note));
        }
        if (!m.text.empty() && (!compact || !valid || m.blocked))
            box->addWidget(text(privacy && qb::privateAmount(m.text)?QString("•••"):QString::fromStdString(m.text)));
    }
    void subscription(const qb::Subscription& s) {
        if (!s || compact) return;
        auto when=s.expiresAt?s.expiresAt:s.renewsAt?s.renewsAt:s.activeUntil;
        auto date=QDateTime::fromSecsSinceEpoch(when,s.dateOnly?Qt::UTC:Qt::LocalTime);
        QString caption=s.expiresAt?"套餐到期":s.renewsAt?"下次续订":"套餐有效期至";
        box->addSpacing(7);
        auto value=text(caption+"   "+date.toString("yyyy 年 M 月 d 日"));
        value->setObjectName("subscriptionDate");
        box->addWidget(value);
    }
    void costs(const qb::CostSummary& costs,bool expanded=false) {
        if ((compact && !expanded) || privacy || costs.latest.date.empty()) return;
        box->addSpacing(6);
        auto grid=new QGridLayout;
        grid->setHorizontalSpacing(10);
        grid->setVerticalSpacing(12);
        for (int col=0;col<2;++col) grid->setColumnStretch(col,1);
        auto item=[&](int y,int x,const QString& key,const QString& amount,const QString& tip) {
            auto stack=new QVBoxLayout;
            stack->setSpacing(1);
            auto k=text(key),v=text(amount,"figure");
            k->setToolTip(tip);
            v->setToolTip(tip);
            v->setObjectName("costFigure");
            stack->addWidget(k);
            stack->addWidget(v);
            grid->addLayout(stack,y,x);
        };
        auto latest=QString::fromStdString(costs.latest.date);
        QString window=costs.weekEstimated?"按本周一开始统计":"按 Codex 每周额度周期统计";
        bool lower=costs.weekIncomplete || costs.partial;
        if (lower) window+="，仅含已读取的记录";
        QString range=costs.weekEstimated?"当前周期":"本周期";
        item(0,0,"今天",money(costs.today,costs.partial),"按本地日期估算的美元费用");
        item(0,1,"预估 · "+range,money(costs.week,lower),window);
        item(1,0,"最近一天 tokens",tokens(costs.latest.tokens()),latest);
        item(1,1,"预估 · "+range+" tokens",(lower?QString("≥ "):QString{})+tokens(costs.week.tokens()),window);
        item(2,0,"近 30 天",money(costs.month,costs.partial),"根据本地会话估算");
        item(2,1,"近 30 天 tokens",tokens(costs.month.tokens()),"包含缓存输入");
        box->addLayout(grid);
        if (!costs.days.empty()) box->addWidget(new DailyPlot(costs.days));
        if (costs.partial || costs.month.unknown) box->addWidget(text("部分会话或模型未计费，金额仅供参考。","note"));
    }
};
}
