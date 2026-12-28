#pragma once
#include "codexbar.h"
#include "services.h"
#include <QtCore/QCryptographicHash>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QProcess>
#include <QtCore/QStandardPaths>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimer>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <functional>

namespace linux_ui {
using Rows=std::vector<qb::ImportedService>;
using Done=std::function<void(Rows)>;
inline constexpr int bodyLimit=1024*1024;

struct Source {
    QString key,path,alias;
    bool operator==(const Source& other) const {
        return key==other.key && path==other.path && (path!="session" || alias==other.alias);
    }
    QString title() const {
        if (key=="report") return "CodexBar · "+QFileInfo(path).fileName();
        if (key=="codex") return path.isEmpty()?"Codex":"Codex · "+QDir(path).dirName();
        if (key=="antigravity") return "Antigravity";
        if (auto s=spec()) {
            auto label=QString::fromUtf8(s->name);
            if (!alias.isEmpty()) return label+" · "+alias;
            if (key=="claude" && path=="local") return "Claude Code · 当前登录";
            return label;
        }
        return key;
    }
    const qb::ServiceSpec* spec() const {
        for (auto& s:qb::services) if (key==s.id) return &s;
        return nullptr;
    }
};

inline QByteArray limitedFile(const QString& path,int limit) {
    QFile input(path);
    if (!QFileInfo(path).isFile() || !input.open(QFile::ReadOnly)) return {};
    auto bytes=input.read(limit+1);
    return bytes.size()<=limit && input.atEnd()?bytes:QByteArray{};
}

inline std::string_view view(const QByteArray& bytes) {
    return {bytes.constData(),size_t(bytes.size())};
}

inline QString codexHome(QString home) {
    if (home.isEmpty()) home=qEnvironmentVariable("CODEX_HOME");
    if (home.isEmpty()) home=QDir::home().filePath(".codex");
    return home;
}

inline bool codexAuth(QString home,QNetworkRequest& req,qb::Subscription* fallback=nullptr) {
    auto bytes=limitedFile(QDir(codexHome(home)).filePath("auth.json"),bodyLimit);
    auto doc=qb::parse(view(bytes));
    auto tokens=yyjson_obj_get(yyjson_doc_get_root(doc.get()),"tokens");
    auto token=qb::field(tokens,"access_token"),id=qb::field(tokens,"account_id");
    if (!qb::headerSafe(token) || (!id.empty() && !qb::headerSafe(id))) return false;
    if (fallback) *fallback=qb::codexTokenSubscription(tokens);
    req.setRawHeader("Authorization","Bearer "+QByteArray::fromStdString(token));
    if (!id.empty()) req.setRawHeader("ChatGPT-Account-Id",QByteArray::fromStdString(id));
    return true;
}

inline QByteArray claudeCodeToken(QString home) {
    if (home.isEmpty()) home=QDir::home().filePath(".claude");
    auto path=QDir(home).filePath(".credentials.json");
    if (QFileInfo(path).isSymLink()) return {};
    auto doc=qb::parse(view(limitedFile(path,bodyLimit)));
    auto oauth=yyjson_obj_get(yyjson_doc_get_root(doc.get()),"claudeAiOauth");
    return QByteArray::fromStdString(qb::field(oauth,"accessToken"));
}

inline qb::ServiceData usageData(const qb::Groups& groups,bool hideClaude) {
    qb::ServiceData data;
    if (groups.empty()) data.error="未识别到额度数据";
    for (auto& group:groups) {
        if (!qb::visibleGroup(group,hideClaude)) continue;
        auto& usage=group.usage;
        if (usage.subscription) data.subscription=usage.subscription;
        if (usage.error) data.error=QString::fromWCharArray(usage.error).toStdString();
        data.plan=QString::fromWCharArray(usage.plan).toStdString();
        usage.eachWindow([&](qb::Period period,qb::WindowData w) {
            auto label=group.name.empty()?std::string{}:group.name+" · ";
            label+=period.weekly?"每周":"5 小时";
            data.metrics.push_back({label,w.remaining,w.reset,{},period.weekly?10080:300});
        });
        for (auto& d:group.details) {
            auto text=d.amount?QString::number(d.value,'g',10).toStdString():std::string{};
            data.metrics.push_back({group.name+" · "+d.label,d.amount?-1:d.value,d.reset,text});
        }
        if (group.weeklyBlocked)
            data.metrics.push_back({"5 小时",-1,0,"周额度已用尽，暂停使用"});
    }
    if (data.metrics.empty() && data.error.empty()) data.error="Claude 额度已隐藏";
    return data;
}

inline Rows single(const Source& source,qb::ServiceData data) {
    return {{source.key.toStdString(),source.title().toStdString(),{},std::move(data)}};
}
inline Rows failed(const Source& source,const std::string& error) {
    qb::ServiceData data;
    data.error=error;
    return single(source,std::move(data));
}

inline void request(QNetworkAccessManager& api,QNetworkRequest req,int timeout,
                    std::function<void(int,QByteArray)> receive) {
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
    req.setRawHeader("Accept","application/json");
    if (!req.hasRawHeader("User-Agent")) req.setRawHeader("User-Agent","QuotaBar/Linux");
    req.setTransferTimeout(timeout);
    auto reply=api.get(req);
    reply->setReadBufferSize(bodyLimit+1);
    QTimer::singleShot(timeout,reply,[reply]{if (reply->isRunning()) reply->abort();});
    QObject::connect(reply,&QIODevice::readyRead,reply,[reply]{
        if (reply->bytesAvailable()>bodyLimit) reply->abort();
    });
    QObject::connect(reply,&QNetworkReply::finished,reply,[reply,receive] {
        reply->deleteLater();
        int code=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (code!=200) return receive(code,{});
        if (reply->error()!=QNetworkReply::NoError || reply->bytesAvailable()>bodyLimit) return receive(0,{});
        receive(code,reply->readAll());
    });
}

inline void fetchHttp(QNetworkAccessManager& api,const Source& source,const QByteArray& sessionKey,Done done,
                      const std::function<void(QByteArray)>& identify) {
    auto spec=source.spec();
    QNetworkRequest req;
    qb::Subscription fallback;
    if (source.key=="codex") {
        req.setUrl(QUrl("https://chatgpt.com/backend-api/wham/usage"));
        if (!codexAuth(source.path,req,&fallback)) return done(failed(source,"请先运行 codex login"));
        auto id=req.rawHeader("ChatGPT-Account-Id");
        identify(id.isEmpty()?QByteArray{}:QCryptographicHash::hash(id,QCryptographicHash::Sha256).toHex());
    } else if (spec) {
        bool local=source.key=="claude" && source.path=="local";
        auto value=local?claudeCodeToken(qEnvironmentVariable("CLAUDE_CONFIG_DIR")):
                   source.path=="session"?sessionKey:qgetenv(spec->env);
        if (local && !qb::headerSafe(view(value)))
            return done(failed(source,"未找到有效的 Claude Code 登录，请登录后刷新"));
        if (!qb::headerSafe(view(value)))
            return done(failed(source,std::string("请设置环境变量 ")+spec->env+" 后重启"));
        req.setUrl(QUrl("https://"+QString::fromUtf8(spec->host)+spec->path));
        auto add=[&](const QByteArray& header) {
            auto colon=header.indexOf(':');
            if (colon>0) req.setRawHeader(header.left(colon),header.mid(colon+1).trimmed());
        };
        add(QByteArray(spec->authPrefix)+value);
        for (auto& h:QByteArray(spec->extraHeaders).split('\n')) add(h);
    } else return done(failed(source,"未知服务"));

    request(api,req,20000,[&api,req,source,done,fallback](int code,QByteArray raw) mutable {
        if (code==401 || code==403) return done(failed(source,"登录已过期或访问受限"));
        if (code==429) return done(failed(source,"请求过于频繁，请稍后重试"));
        if (code!=200)
            return done(failed(source,code?"查询失败 (HTTP "+std::to_string(code)+")":"连接失败或超时"));
        auto now=QDateTime::currentSecsSinceEpoch();
        auto id=qb::canonicalAccountId(view(req.rawHeader("ChatGPT-Account-Id")));
        auto data=source.key=="codex"
            ?usageData({{"",qb::decode(view(raw),now,id),{}}},false)
            :qb::decodeService(source.key.toStdString(),view(raw));
        if (source.key=="codex" && data.error.empty() && !data.subscription && data.plan!="Free") {
            if (fallback.activeUntil>now) data.subscription=fallback;
            auto path=qb::subscriptionPath(id);
            if (!path.empty()) {
                req.setUrl(QUrl("https://chatgpt.com"+QString::fromStdString(path)));
                return request(api,req,3000,[source,done,id,data=std::move(data)](int status,QByteArray result) mutable {
                    if (status==200) {
                        auto subscription=qb::decodeSubscription(view(result),id);
                        if (subscription) data.subscription=subscription;
                    }
                    done(single(source,std::move(data)));
                });
            }
        }
        done(single(source,std::move(data)));
    });
}

// Isolate every invocation from the folder the GUI was launched in. agy
// keeps the user's normal HOME and owns all Google authentication itself.
class AgyJob final:public QObject {
    QTemporaryDir cwd;
    QProcess process;
    QByteArray output;
    std::function<void(qb::Groups)> done;
    void finish(qb::Groups groups) {
        if (!done) return;
        auto callback=std::move(done);
        done={};
        deleteLater();
        callback(std::move(groups));
    }
    void fail() { finish({}); }
public:
    AgyJob(QObject* owner,std::function<void(qb::Groups)> callback)
        :QObject(owner),done(std::move(callback)) {}
    ~AgyJob() override { process.disconnect(this); }
    void start() {
        auto exe=qEnvironmentVariable("ANTIGRAVITY_CLI_PATH");
        if (exe.isEmpty()) exe=QStandardPaths::findExecutable("agy");
        if (!cwd.isValid() || !QDir::isAbsolutePath(exe) || !QFileInfo(exe).isExecutable()) return fail();
        process.setWorkingDirectory(cwd.path());
        auto env=QProcessEnvironment::systemEnvironment();
        for (auto& spec:qb::services) env.remove(spec.env);
        env.insert("AGY_CLI_DISABLE_AUTO_UPDATE","true");
        process.setProcessEnvironment(env);
        process.setStandardErrorFile(QProcess::nullDevice());
        process.setStandardInputFile(QProcess::nullDevice());
        connect(&process,&QProcess::readyReadStandardOutput,this,[this] {
            output+=process.readAllStandardOutput();
            if (output.size()>bodyLimit) process.kill();
        });
        connect(&process,&QProcess::errorOccurred,this,[this](auto error) {
            if (error==QProcess::FailedToStart) fail();
        });
        connect(&process,&QProcess::finished,this,[this](int code,QProcess::ExitStatus status) {
            output+=process.readAllStandardOutput();
            if (code || status!=QProcess::NormalExit || output.size()>bodyLimit) return fail();
            finish(qb::decodeAgy(view(output)));
        });
        QTimer::singleShot(90000,this,[this]{process.kill();});
        process.start(exe,{"usage","--json"});
    }
};
}
