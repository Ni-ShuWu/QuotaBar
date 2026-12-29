#include "linux/tokens_cli.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>
#include <cstdio>
#include <cstdlib>

#define CHECK(x) do { if (!(x)) { std::printf("Failed at line %d\n",__LINE__); return 1; } } while (0)
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    QTemporaryDir home;
    CHECK(home.isValid());
    auto bin=home.filePath("测试 & bin");
    CHECK(QDir().mkpath(bin));
    qputenv("HOME",home.path().toUtf8());
    qputenv("PATH",(".:relative:"+bin).toUtf8());
    CHECK(linux_ui::findTokens().isEmpty());
    QFile script(bin+"/tokens");
    CHECK(script.open(QIODevice::WriteOnly));
    script.write("#!/bin/sh\n[ \"$#\" = 1 ] && [ \"$1\" = submit ] && [ \"$CODEX_HOME\" = fixture ]\n");
    script.close();
    CHECK(linux_ui::findTokens().isEmpty());
    CHECK(script.setPermissions(QFile::ReadOwner|QFile::ExeOwner));
    CHECK(linux_ui::findTokens()==script.fileName());

    linux_ui::TokensSubmission job;
    auto run=[&](bool expected) {
        QEventLoop loop;
        bool called=false,ok=false;
        job.start(script.fileName(),[&](bool success){called=true; ok=success; loop.quit();});
        if (!called) {
            if (!job.busy()) return false;
            job.start(script.fileName(),[](bool){std::abort();});
            loop.exec();
        }
        return called && ok==expected && !job.busy();
    };
    qputenv("CODEX_HOME","fixture");
    CHECK(run(true));
    qunsetenv("CODEX_HOME");
    CHECK(run(false));
    CHECK(script.remove());
    CHECK(run(false));
}
