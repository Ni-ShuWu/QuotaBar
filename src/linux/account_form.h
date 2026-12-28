#pragma once
#include "panel_ui.h"
#include "data.h"
#include <QtWidgets/QButtonGroup>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QLabel>
#include <QtWidgets/QVBoxLayout>

namespace linux_ui {
class AccountForm final:public QWidget {
    QLabel *title,*host,*mark,*note,*error;
    QButtonGroup modes;
    QPushButton *local,*manual,*environment,*submit;
    QLineEdit *alias,*secret;
    const qb::ServiceSpec* service=nullptr;
    void choose(QPushButton* choice) {
        choice->setChecked(true);
        error->hide();
        if (choice!=manual) secret->clear();
        secret->setVisible(choice==manual);
        if (choice==manual) note->setText("密钥仅用于本次运行，退出后需重新添加");
        else if (choice==local) note->setText("使用 Claude Code 当前账号，由本机客户端续期");
        else note->setText(QString::fromUtf8(service->env)+"\n修改环境变量后请重启 QuotaBar");
        if (relayout) relayout();
    }
    void confirm() {
        if (!service || !submit->isEnabled()) return;
        Source source{QString::fromUtf8(service->id),{},alias->text().trimmed()};
        if (source.alias.isEmpty()) return warn("请输入账号名称");
        QByteArray key;
        if (manual->isChecked()) {
            source.path="session";
            key=secret->text().toUtf8();
            if (!qb::headerSafe(view(key))) return warn("请输入有效密钥，不含空格、换行或 Bearer 前缀");
        } else if (local->isChecked()) source.path="local";
        if (save) save(source,key);
    }
public:
    std::function<void()> back,relayout;
    std::function<void(Source,QByteArray)> save;
    void warn(const QString& message) {
        error->setText(message);
        error->show();
        if (relayout) relayout();
    }
    AccountForm() {
        auto stack=new QVBoxLayout(this);
        stack->setContentsMargins(16,15,16,16);
        stack->setSpacing(6);
        auto label=[](QString s,QString role){
            auto item=new QLabel(s);
            item->setTextFormat(Qt::PlainText);
            item->setProperty("role",role);
            return item;
        };
        auto header=new QHBoxLayout;
        header->setSpacing(10);
        mark=new QLabel;
        mark->setObjectName("providerMark");
        mark->setFixedSize(36,36);
        mark->setAlignment(Qt::AlignCenter);
        header->addWidget(mark);
        auto caption=new QVBoxLayout;
        caption->setSpacing(1);
        caption->addWidget(title=label({},"title"));
        caption->addWidget(host=label({},"note"));
        header->addLayout(caption,1);
        stack->addLayout(header);
        stack->addSpacing(3);
        stack->addWidget(label("账号名称","body"));
        alias=new QLineEdit;
        alias->setAccessibleName("账号名称");
        alias->setMaxLength(36);
        alias->setFixedHeight(34);
        stack->addWidget(alias);
        stack->addSpacing(3);
        stack->addWidget(label("授权方式","body"));
        auto segments=new QFrame;
        segments->setObjectName("segments");
        auto row=new QHBoxLayout(segments);
        row->setContentsMargins(3,3,3,3);
        row->setSpacing(0);
        auto method=[&](const char* text) {
            auto button=new QPushButton(text);
            button->setProperty("role","method");
            button->setFixedHeight(30);
            button->setCheckable(true);
            modes.addButton(button);
            row->addWidget(button,1);
            connect(button,&QPushButton::clicked,this,[this,button]{choose(button);});
            return button;
        };
        local=method("本机登录");
        manual=method("密钥");
        environment=method("环境变量");
        stack->addWidget(segments);
        stack->addSpacing(3);
        secret=new QLineEdit;
        secret->setEchoMode(QLineEdit::Password);
        secret->setMaxLength(16384);
        secret->setPlaceholderText("粘贴密钥或令牌");
        secret->setAccessibleName("密钥或令牌");
        secret->setFixedHeight(34);
        stack->addWidget(secret);
        stack->addWidget(note=label({},"note"));
        note->setWordWrap(true);
        stack->addWidget(error=label({},"error"));
        error->setWordWrap(true);
        stack->addSpacing(8);
        auto actions=new QHBoxLayout;
        auto cancel=new QPushButton("取消");
        cancel->setObjectName("cancel");
        submit=new QPushButton("添加账号");
        submit->setObjectName("confirm");
        for (auto button:{cancel,submit}) {
            button->setProperty("role","action");
            button->setFixedHeight(35);
            actions->addWidget(button,button==cancel?3:5);
        }
        stack->addLayout(actions);
        stack->addStretch();
        connect(cancel,&QPushButton::clicked,this,[this]{if (back) back();});
        connect(submit,&QPushButton::clicked,this,[this]{confirm();});
        for (auto field:{alias,secret}) {
            connect(field,&QLineEdit::returnPressed,this,[this]{confirm();});
            connect(field,&QLineEdit::textEdited,this,[this]{error->hide();});
        }
    }
    void clearKey() { secret->clear(); }
    void refreshMark(bool dark) {
        if (service) mark->setPixmap(symbol(QString::fromUtf8(service->id),dark?Qt::white:Qt::black,22));
    }
    void begin(const qb::ServiceSpec& spec,bool dark,bool demo,const QString& name) {
        service=&spec;
        auto id=QString::fromUtf8(spec.id);
        title->setText("添加 "+QString::fromUtf8(spec.name)+" 账号");
        host->setText("https://"+QString::fromUtf8(spec.host));
        refreshMark(dark);
        alias->setText(name);
        local->setVisible(id=="claude");
        submit->setEnabled(!demo);
        submit->setText(demo?"离线预览":"添加账号");
        secret->setEnabled(!demo);
        choose(id=="claude"?local:environment);
    }
};
}
