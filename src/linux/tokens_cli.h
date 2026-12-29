#pragma once
#include <QtCore/QDir>
#include <QtCore/QProcess>
#include <QtCore/QStandardPaths>
#include <QtCore/QTimer>
#include <functional>
#include <signal.h>
#include <unistd.h>

namespace linux_ui {
inline QString findTokens() {
    QStringList dirs;
    for (const auto& dir:qEnvironmentVariable("PATH").split(':'))
        if (dir.startsWith('/')) dirs.append(dir);
    // Desktop launchers often omit the user's shell-specific PATH entries.
    for (auto dir:{".bun/bin",".local/bin",".cargo/bin",".local/share/pnpm",".npm-global/bin"})
        dirs.append(QDir::home().filePath(dir));
    return QStandardPaths::findExecutable("tokens",dirs);
}

class TokensSubmission final:public QObject {
    QProcess process;
    QTimer timeout;
    std::function<void(bool)> done;

    void stop() {
        // The npm/Bun launcher may have started a separate native CLI.
        auto pid=process.processId();
        if (pid>1) ::kill(-pid,SIGKILL);
        process.kill();
    }
    void finish(bool success) {
        timeout.stop();
        auto callback=std::move(done);
        done={};
        if (callback) callback(success);
    }
public:
    TokensSubmission() {
        process.setStandardInputFile(QProcess::nullDevice());
        process.setStandardOutputFile(QProcess::nullDevice());
        process.setStandardErrorFile(QProcess::nullDevice());
        process.setChildProcessModifier([]{::setpgid(0,0);});
        connect(&process,&QProcess::errorOccurred,this,[this](auto error){
            if (error==QProcess::FailedToStart) finish(false);
        });
        connect(&process,&QProcess::finished,this,[this](int code,QProcess::ExitStatus status){
            finish(status==QProcess::NormalExit && code==0);
        });
        timeout.setSingleShot(true);
        connect(&timeout,&QTimer::timeout,this,[this]{stop();});
    }
    ~TokensSubmission() override {
        process.disconnect(this);
        if (busy()) stop();
    }
    bool busy() const { return bool(done); }
    void start(const QString& path,std::function<void(bool)> callback) {
        if (busy()) return;
        done=std::move(callback);
        process.setWorkingDirectory(QDir::homePath());
        timeout.start(300000);
        process.start(path,{"submit"});
    }
};
}
