#include "Installations.h"
#include <QSharedMemory>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QEventLoop>
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <cstdio>
#include <windows.h>
#include <wincred.h>

using namespace Ubisoft;
namespace {
using Json=QJsonObject;
const QByteArray appId("94145723-2736-4afe-9862-3de89184ee32");
// Match the existing GameBOX Windows Credential Manager entry.
#ifndef GAMEBOX_UBISOFT_FIXTURE
QString credentialName() {
    return QStringLiteral("GameBOX/GameBOX/Ubisoft");
}
void saveLogin(const QString &account, const QByteArray &token) {
    if (token.isEmpty() || token.size()>CRED_MAX_CREDENTIAL_BLOB_SIZE) return;
    auto name=credentialName().toStdWString(), user=account.toStdWString();
    CREDENTIALW entry{};
    entry.Type=CRED_TYPE_GENERIC;
    entry.TargetName=name.data();
    entry.UserName=user.data();
    entry.CredentialBlobSize=DWORD(token.size());
    entry.CredentialBlob=reinterpret_cast<LPBYTE>(const_cast<char *>(token.constData()));
    entry.Persist=CRED_PERSIST_LOCAL_MACHINE;
    CredWriteW(&entry,0);
}

void forget() {
    CredDeleteW(credentialName().toStdWString().c_str(),CRED_TYPE_GENERIC,0);
}
void restore(QString &account,QByteArray &token) {
    PCREDENTIALW entry=nullptr;
    if (!CredReadW(credentialName().toStdWString().c_str(),CRED_TYPE_GENERIC,0,&entry)) return;
    token=QByteArray(reinterpret_cast<const char *>(entry->CredentialBlob),entry->CredentialBlobSize);
    account=QString::fromWCharArray(entry->UserName);
    CredFree(entry);
}

#else
void restore(QString &,QByteArray &) {}
void forget() {}
void saveLogin(const QString &,const QByteArray &) {}
#endif
QNetworkRequest ubiRequest(const QString &url) {
    QNetworkRequest request{QUrl(url)};
    request.setTransferTimeout(30000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setRawHeader("Ubi-AppId", appId);
    request.setRawHeader("Ubi-RequestedPlatformType", "uplay");
    return request;
}
void authorize(QNetworkRequest &request, const QByteArray &ticket, const QByteArray &session) {
    request.setRawHeader("Authorization", "Ubi_v1 t=" + ticket);
    request.setRawHeader("Ubi-SessionId", session);
}

class Service {
    QNetworkAccessManager network;
public:
    int status=0;
    QJsonDocument request(QNetworkRequest req,const QByteArray &body={}) {
#ifdef GAMEBOX_UBISOFT_FIXTURE
        status=200;
        if (req.url().path().endsWith("sessions")) {
            if (req.rawHeader("Authorization").startsWith("Basic "))
                return QJsonDocument(Json{{"twoFactorAuthenticationTicket","test-challenge"}});
            if (req.rawHeader("ubi-2facode")!="123456") { status=401; return {}; }
            return QJsonDocument(Json{{"ticket","test-ticket"},{"sessionId","test-session"},{"userId","fixture"}});
        }
        if (req.rawHeader("Authorization")!="Ubi_v1 t=test-ticket") {status=401;return {};}
        if (req.url().path().endsWith("entitlements"))
            return QJsonDocument::fromJson(R"([{"spaceId":"a","productId":"123"},{"spaceId":"a","productId":"123"},{"spaceId":"b","productId":"234","type":"DLC"},{"spaceId":"c","productId":"456"}])");
        return QJsonDocument::fromJson(R"({"data":{"games":[{"spaceId":"a","name":"Game","viewer":{"meta":{"ownedPlatformGroups":[[{"type":"PC"}]]}}},{"spaceId":"c","name":"Console","viewer":{"meta":{"ownedPlatformGroups":[{"type":"PS"}]}}}]}})");
#else
        auto *response=body.isEmpty()?network.get(req):network.post(req,body);
        QEventLoop loop;
        QObject::connect(response,&QNetworkReply::finished,&loop,&QEventLoop::quit);
        loop.exec();
        status=response->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        response->deleteLater();
        if (status<200 || status>=300 || response->error()!=QNetworkReply::NoError) return {};
        return QJsonDocument::fromJson(response->readAll());
#endif
    }
    Json library(const QByteArray &ticket,const QByteArray &session) {
        auto req=ubiRequest("https://api-ubiservices.ubi.com/v1/profiles/me/global/ubiconnect/entitlement/api/entitlements");
        authorize(req,ticket,session);
        auto doc=request(req);
        const QJsonValue entries=doc.isArray()?QJsonValue(doc.array()):doc.object().value("entitlements");
        if (!entries.isArray()) return {{"failure","entitlements"}};
        QMultiMap<QString,QString> products;
        for (const auto &value : entries.toArray()) {
            const auto entry=value.toObject();
            const auto type=entry.value("type").toString(entry.value("productType").toString()).toLower();
            if (type.contains("bundle") || type.contains("dlc") || type.contains("addon")) continue;
            const auto id=entry.value("productId").toVariant().toString();
            const auto space=entry.value("spaceId").toString();
            if (productId(id) && !space.isEmpty() && !products.contains(space,id)) products.insert(space,id);
        }
        if (products.isEmpty() && !entries.toArray().isEmpty()) return {{"failure","products"}};
        auto spaces=products.uniqueKeys();
        QVariantList games;
        while (!spaces.isEmpty()) {
            QJsonArray batch;
            while (!spaces.isEmpty() && batch.size()<40) batch.append(spaces.takeFirst());
            const QJsonObject query{{"query","query GameBoxTitles($spaces: [String!]) { games(spaceIds: $spaces) { spaceId name viewer { meta { ownedPlatformGroups { type } } } } }"},
                                    {"variables",QJsonObject{{"spaces",batch}}}};
            auto titlesRequest=ubiRequest("https://public-ubiservices.ubi.com/v1/profiles/me/uplay/graphql");
            authorize(titlesRequest,ticket,session);
            doc=request(titlesRequest,QJsonDocument(query).toJson(QJsonDocument::Compact));
            const auto titles=doc.object().value("data").toObject().value("games");
            QSet<QString> resolved;
            if (!doc.object().contains("errors") && titles.isArray()) {
                for (const auto &value : titles.toArray()) {
                    const auto title=value.toObject();
                    const auto space=title.value("spaceId").toString();
                    const auto name=title.value("name").toString().trimmed();
                    const auto groups=title.value("viewer").toObject().value("meta").toObject().value("ownedPlatformGroups");
                    if (!batch.contains(space) || resolved.contains(space) || name.isEmpty() || !groups.isArray()) continue;
                    resolved.insert(space);
                    bool pc=false;
                    for (const auto &group : groups.toArray()) {
                        const auto platforms=group.isArray() ? group.toArray() : QJsonArray{group};
                        for (const auto &platform : platforms)
                            if (platform.toObject().value("type").toString()=="PC") pc=true;
                    }
                    if (pc) for (const auto &id : products.values(space))
                        games.append(QVariantMap{{"app_id",id},{"name",name},{"installed_path",ubisoftInstallPath(id)}});
                }
            }
            if (resolved.size()!=batch.size()) return {{"failure","titles"}};
        }
        return {{"games",QJsonArray::fromVariantList(games)}};
    }
};

void send(Json message) {
    message["jsonrpc"]="2.0";
    const auto line=QJsonDocument(message).toJson(QJsonDocument::Compact)+'\n';
    fwrite(line.constData(),1,line.size(),stdout);
    fflush(stdout);
}
}

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    setvbuf(stdin,nullptr,_IONBF,0);
    char line[65536];
    if (!fgets(line,sizeof(line),stdin)) return 1;
    const auto rpc=QJsonDocument::fromJson(line).object();
    const auto id=rpc.value("id");
    const auto method=rpc["method"].toString();
    const auto params=rpc["params"].toObject();
    auto reply=[id](Json result) { send({{"id",id},{"result",result}}); return 0; };
    auto error=[id](int code,QString message) {
        send({{"id",id},{"error",Json{{"code",code},{"message",message}}}});
        return 1;
    };
    if (rpc["jsonrpc"]!="2.0" || !id.isDouble()) return error(-32600,"Invalid request");
    if (method=="install" || method=="launch") {
        const auto game=params["gameId"].toString();
        if (!productId(game)) return error(-32602,"Invalid game");
        return reply({{"url",method=="launch"?"uplay://launch/"+game+"/0":"uplay://install/"+game}});
    }
    if (method=="getInstalledGames") {
        const auto games=scan();
        Json installed;
        for (const auto &item:games) {
            const auto game=item.toMap();
            installed[game["app_id"].toString()]=Json{{"path",game["installed_path"].toString()}};
        }
        return reply({{"games",QJsonArray::fromVariantList(games)},{"installed",installed}});
    }
    if (method=="logout") {forget();return reply({{"account",""}});}
    if (method!="initialize" && method!="getAccount" && method!="authenticate" && method!="getLibrary")
        return error(-32601,"Unknown method");
    QString account;
    QByteArray remember;
    restore(account,remember);
    if (method=="initialize" || method=="getAccount")
        return reply({{"apiVersion",1},{"account",remember.isEmpty()?QString():account}});
    // Only temporary login state uses a host-owned anonymous session. Never put tickets on stdout.
    const auto key=params["session"].toString();
    if (!QRegularExpression("^gamebox-ubi-[0-9a-f]{32}$").match(key).hasMatch())
        return error(-32602,"Missing session");
    QSharedMemory memory(key);
    if (!memory.attach() || memory.size()<65536) return error(-32002,"Session unavailable");
    const auto bytes=static_cast<const char*>(memory.constData());
    const auto state=QJsonDocument::fromJson(QByteArray(bytes,strnlen(bytes,65536))).object();
    auto save=[&](Json obj) {
        const auto data=QJsonDocument(obj).toJson(QJsonDocument::Compact);
        if (data.size()>=65536) return false;
        memset(memory.data(),0,65536);
        memcpy(memory.data(),data.constData(),data.size());
        return true;
    };
    QCoreApplication::addLibraryPath(QDir(app.applicationDirPath()+"/../..").absolutePath());
    Service service;
    auto req=ubiRequest("https://public-ubiservices.ubi.com/v3/profiles/sessions");
    if (method=="authenticate") {
        const auto code=params["code"].toString();
        if (code.isEmpty()) {
            const auto email=params["email"].toString(),password=params["password"].toString();
            if (email.isEmpty() || password.isEmpty()) return error(-32602,"Missing login");
            req.setRawHeader("Authorization","Basic "+(email+":"+password).toUtf8().toBase64());
        } else {
            const auto challenge=state["challenge"].toString().toUtf8();
            if (challenge.isEmpty() || !QRegularExpression("^[0-9]{6}$").match(code).hasMatch())
                return error(-32602,"Invalid challenge");
            req.setRawHeader("Authorization","Ubi_2fa_v1 t="+challenge);
            req.setRawHeader("ubi-2facode",code.toLatin1());
        }
        const auto login=service.request(req,R"({"rememberMe":true,"trustedDevice":null})").object();
        const auto challenge=login["twoFactorAuthenticationTicket"].toString();
        if (login["ticket"].toString().isEmpty() && !challenge.isEmpty()) {
            if (!save({{"challenge",challenge}})) return error(-32003,"Challenge unavailable");
            return reply({{"needsCode",true}});
        }
        account=login["userId"].toString();
        if (account.isEmpty() || login["ticket"].toString().isEmpty() || login["sessionId"].toString().isEmpty())
            return reply({{"failure","login"},{"status",service.status}});
        if (!save({{"account",account},{"ticket",login["ticket"]},{"sessionId",login["sessionId"]}}))
            return error(-32003,"Session too large");
        forget();
        saveLogin(account,login["rememberMeTicket"].toString().toUtf8());
        return reply({{"account",account}});
    }
    const auto expected=params["account"].toString();
    if (expected.isEmpty()) return error(-32602,"Missing account");
    Json login=state;
    if (!remember.isEmpty() && account==expected) {
        req.setRawHeader("Authorization","rm_v1 t="+remember);
        login=service.request(req,R"({"rememberMe":true})").object();
        if (service.status==401) {
            forget();
            return reply({{"failure","expired"},{"expired",true}});
        }
        if (login["userId"]!=expected || login["ticket"].toString().isEmpty() || login["sessionId"].toString().isEmpty())
            return reply({{"failure","login"},{"status",service.status}});
        saveLogin(expected,login["rememberMeTicket"].toString().toUtf8());
    } else if (login["account"]!=expected || login["ticket"].toString().isEmpty()) {
        return reply({{"failure","expired"},{"expired",true}});
    }
    auto result=service.library(login["ticket"].toString().toUtf8(),login["sessionId"].toString().toUtf8());
    if (service.status==401 && remember.isEmpty()) result["expired"]=true;
    result["status"]=service.status;
    result["account"]=expected;
    return reply(result);
}
