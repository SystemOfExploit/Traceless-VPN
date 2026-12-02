#ifndef AWGPROTOCOLCONFIG_H
#define AWGPROTOCOLCONFIG_H

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <optional>

class QRandomGenerator;

namespace amnezia
{

namespace AwgConstant
{
    const int messageInitiationSize = 148;
    const int messageResponseSize = 92;
    const int messageCookieReplySize = 64;
    const int messageTransportSize = 32;
}

struct AwgServerConfig {
    QString port;
    QString cascadeEndpoint;
    QString cascadePort;
    QString transportProto;
    QString protocolVersion;
    QString tracelessProfile;
    QString subnetAddress;
    QString subnetCidr;
    QString junkPacketCount;
    QString junkPacketMinSize;
    QString junkPacketMaxSize;
    QString initPacketJunkSize;
    QString responsePacketJunkSize;
    QString cookieReplyPacketJunkSize;
    QString transportPacketJunkSize;
    QString initPacketMagicHeader;
    QString responsePacketMagicHeader;
    QString underloadPacketMagicHeader;
    QString transportPacketMagicHeader;
    QString specialJunk1;
    QString specialJunk2;
    QString specialJunk3;
    QString specialJunk4;
    QString specialJunk5;
    QString headerProtectionKey;
    QString contentPaddingAddition;
    QString rekeyAfterTime;
    QString rekeyTimeout;
    QString rejectAfterTime;
    QString keepaliveTimeout;
    QString maxHandshakeAttempts;
    QString randomTrailers;
    QString disableCookies;
    bool isThirdPartyConfig = false;
    
    QJsonObject toJson() const;
    static AwgServerConfig fromJson(const QJsonObject& json);

    bool hasEqualServerSettings(const AwgServerConfig& other) const;
    bool hasAwg3Params() const;
    bool isTp1() const;
    bool isTp2() const;
    bool isTp3() const;
    bool isTraceless() const;
    bool hasValidTp2Settings() const;
    bool hasValidTp3Settings() const;
};

struct AwgClientConfig {
    QString nativeConfig;
    QString hostName;
    int port;
    QString cascadeEndpoint;
    QString cascadePort;
    QString clientIp;
    QString clientPrivateKey;
    QString clientPublicKey;
    QString serverPublicKey;
    QString presharedKey;
    QString clientId;
    QStringList allowedIps;
    QString persistentKeepAlive;
    QString mtu;
    QString junkPacketCount;
    QString junkPacketMinSize;
    QString junkPacketMaxSize;
    QString initPacketJunkSize;
    QString responsePacketJunkSize;
    QString cookieReplyPacketJunkSize;
    QString transportPacketJunkSize;
    QString initPacketMagicHeader;
    QString responsePacketMagicHeader;
    QString underloadPacketMagicHeader;
    QString transportPacketMagicHeader;
    QString specialJunk1;
    QString specialJunk2;
    QString specialJunk3;
    QString specialJunk4;
    QString specialJunk5;
    QString headerProtectionKey;
    QString contentPaddingAddition;
    QString rekeyAfterTime;
    QString rekeyTimeout;
    QString rejectAfterTime;
    QString keepaliveTimeout;
    QString maxHandshakeAttempts;
    QString randomTrailers;
    QString disableCookies;

    void setCascade(const QString &newEndpoint, const QString &newPort);

    QJsonObject toJson() const;
    static AwgClientConfig fromJson(const QJsonObject& json);
};

struct AwgProtocolConfig {
    AwgServerConfig serverConfig;
    std::optional<AwgClientConfig> clientConfig;
    
    QJsonObject toJson() const;
    static AwgProtocolConfig fromJson(const QJsonObject& json);
    
    QString serverProtocolVersion() const;
    QString clientProtocolVersion() const;
    static QString protocolVersionString(const QString &version);
    static bool isToggleEnabled(const QString &value);
    static int tp1TunnelMtu(int linkMtu, int requestedMtu, bool ipv6Endpoint);
    static int tp2TunnelMtu(int linkMtu, int requestedMtu, bool ipv6Endpoint, const QString &s4, const QString &contentPadding);
    static int tp3TunnelMtu(int linkMtu, int requestedMtu, bool ipv6Endpoint, const QString &s4, const QString &contentPadding);
    static void tuneTp1Session(QJsonObject &client);
    static void tuneTp2Session(QJsonObject &client);
    static void tuneTp3Session(QJsonObject &client);
    // Five CPS packets. Empty entries are not sent. I1-I5 do not have to match the server.
    static QStringList makeTp3Camouflage(QRandomGenerator *rng = nullptr);
    bool isTp1() const;
    bool isTp2() const;
    bool isTp3() const;
    bool isTraceless() const;
    bool hasValidTp2ClientSettings() const;
    bool hasValidTp3ClientSettings() const;

    bool hasClientConfig() const;
    void setClientConfig(const AwgClientConfig& config);
    void clearClientConfig();
    
    static bool hasValidHeaderRanges(const QString &h1, const QString &h2, const QString &h3, const QString &h4);
    static bool isHeadersEqual(const QString &h1, const QString &h2, const QString &h3, const QString &h4);
    static bool isPacketSizeEqual(int s1, int s2, int s3, int s4);
};

} // namespace amnezia

#endif // AWGPROTOCOLCONFIG_H

