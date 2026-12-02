#include "awgProtocolConfig.h"

#include <QRegularExpression>
#include <array>
#include <initializer_list>
#include <limits>

#include <QByteArray>
#include <QJsonDocument>
#include <QJsonArray>
#include <QObject>
#include <QRandomGenerator>

#include <algorithm>

#include "../../../core/utils/protocolEnum.h"
#include "../../../core/protocols/protocolUtils.h"
#include "../../../core/utils/constants/configKeys.h"
#include "../../../core/utils/constants/protocolConstants.h"

using namespace amnezia;
using namespace ProtocolUtils;
namespace amnezia
{

namespace
{
    template <typename T>
    bool hasAwg3Markers(const T &config)
    {
        auto hasValue = [](const QString &value) { return !value.trimmed().isEmpty(); };

        const QStringList awg3Params = { config.headerProtectionKey, config.contentPaddingAddition,
                                         config.rekeyAfterTime,      config.rekeyTimeout,
                                         config.rejectAfterTime,     config.keepaliveTimeout,
                                         config.maxHandshakeAttempts };
        if (std::any_of(awg3Params.begin(), awg3Params.end(), hasValue)) {
            return true;
        }

        return AwgProtocolConfig::isToggleEnabled(config.randomTrailers)
                || AwgProtocolConfig::isToggleEnabled(config.disableCookies);
    }

    template <typename T>
    QString awgVersionOf(const T &config)
    {
        auto hasValue = [](const QString &value) { return !value.trimmed().isEmpty(); };

        if (hasAwg3Markers(config)) {
            return protocols::awg::awgV3;
        }

        const QStringList junkSizes = { config.cookieReplyPacketJunkSize, config.transportPacketJunkSize };
        const QStringList magicHeaders = { config.initPacketMagicHeader, config.responsePacketMagicHeader,
                                           config.underloadPacketMagicHeader, config.transportPacketMagicHeader };
        bool hasJunkSizes = std::any_of(junkSizes.begin(), junkSizes.end(), hasValue);
        bool hasHeaderRanges = std::any_of(magicHeaders.begin(), magicHeaders.end(),
                                           [](const QString &header) { return header.contains('-'); });
        if (hasJunkSizes || hasHeaderRanges) {
            return protocols::awg::awgV2;
        }

        const QStringList specialJunk = { config.specialJunk1, config.specialJunk2, config.specialJunk3,
                                          config.specialJunk4, config.specialJunk5 };
        if (std::any_of(specialJunk.begin(), specialJunk.end(), hasValue)) {
            return protocols::awg::awgV1_5;
        }

        return QString();
    }
} // namespace

namespace
{
    struct NumericRange {
        quint32 minimum;
        quint32 maximum;
    };

    std::optional<NumericRange> parseNumericRange(const QString &value)
    {
        static const QRegularExpression pattern(QStringLiteral(R"(\A([0-9]+)(?:\s*-\s*([0-9]+))?\z)"));
        const auto match = pattern.match(value.trimmed());
        if (!match.hasMatch()) {
            return std::nullopt;
        }

        bool lowOk, highOk = true;
        const auto low = match.captured(1).toUInt(&lowOk);
        const auto high = match.captured(2).isEmpty() ? low : match.captured(2).toUInt(&highOk);
        if (!lowOk || !highOk || low > high) {
            return std::nullopt;
        }

        return NumericRange{low, high};
    }

    bool validKey(const QString &value)
    {
        const auto decoded = QByteArray::fromBase64Encoding(value.toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
        return decoded && decoded.decoded.size() == 32 && decoded.decoded != QByteArray(32, '\0');
    }

    bool validTp2WireSettings(const QStringList &headers, const QStringList &paddings, const QString &headerKey,
                              const QString &contentPadding, const QString &disableCookies)
    {
        if (!validKey(headerKey)
            || AwgProtocolConfig::isToggleEnabled(disableCookies)
            || !AwgProtocolConfig::hasValidHeaderRanges(headers[0], headers[1], headers[2], headers[3])) {
            return false;
        }

        for (const auto &padding : paddings) {
            const auto parsed = parseNumericRange(padding);
            if (!parsed || parsed->minimum != parsed->maximum || parsed->minimum < 12
                || parsed->maximum > std::numeric_limits<quint16>::max()) {
                return false;
            }
        }

        const auto paddingRange = parseNumericRange(contentPadding);
        return contentPadding.isEmpty() || (paddingRange && paddingRange->maximum <= std::numeric_limits<quint16>::max());
    }

    QString cpsBytes(const QByteArray &bytes)
    {
        return QStringLiteral("<b 0x") + QString::fromLatin1(bytes.toHex()) + QLatin1Char('>');
    }

    QString cpsRandom(int length)
    {
        QString packet;
        for (int left = length; left > 0; left -= 1000) {
            packet += QStringLiteral("<r %1>").arg(std::min(left, 1000));
        }
        return packet;
    }

    // QUIC Initial long header. Fields that a fixed template would pin down are chosen per call.
    // Payload is random, not a decryptable QUIC crypto frame. Size stays within the IPv6 minimum.
    QString quicInitial(QRandomGenerator *rng)
    {
        const int pnLen = 1 + rng->bounded(4);
        const int dcidLen = 8 + rng->bounded(13);
        const int scidLen = rng->bounded(2) == 0 ? 0 : 8;
        const int target = 1200 + rng->bounded(33);
        const int payload = target - (10 + dcidLen + scidLen + pnLen);
        const int lengthValue = pnLen + payload;
        if (payload <= 0 || lengthValue >= 16384) {
            return QString::fromLatin1(protocols::awg::tp3HandshakeCamouflage);
        }

        QByteArray prefix;
        prefix.append(char(0xC0 | (pnLen - 1)));
        prefix.append(char(0x00));
        prefix.append(char(0x00));
        prefix.append(char(0x00));
        prefix.append(char(0x01));
        prefix.append(char(dcidLen));

        QString packet = cpsBytes(prefix) + cpsRandom(dcidLen);
        packet += QStringLiteral("<b 0x%1>").arg(scidLen, 2, 16, QLatin1Char('0'));
        if (scidLen > 0) {
            packet += cpsRandom(scidLen);
        }
        packet += QStringLiteral("<b 0x00>");
        packet += QStringLiteral("<b 0x%1>").arg(0x4000 | lengthValue, 4, 16, QLatin1Char('0'));
        packet += cpsRandom(pnLen);
        packet += cpsRandom(payload);
        return packet;
    }

    QString variedDatagram(QRandomGenerator *rng)
    {
        const int size = 24 + rng->bounded(400);
        switch (rng->bounded(3)) {
        case 0:
            return cpsRandom(size);
        case 1:
            return QStringLiteral("<t>") + cpsRandom(size);
        default:
            return QStringLiteral("<rc %1>").arg(8 + rng->bounded(17)) + cpsRandom(size);
        }
    }

    bool validTp3WireSettings(const QStringList &headers, const QStringList &paddings, const QString &headerKey,
                              const QString &contentPadding, const QString &disableCookies)
    {
        const auto paddingRange = parseNumericRange(contentPadding);
        return validTp2WireSettings(headers, paddings, headerKey, contentPadding, disableCookies)
                && paddingRange && paddingRange->maximum <= std::numeric_limits<quint16>::max();
    }
}

QJsonObject AwgServerConfig::toJson() const
{
    QJsonObject obj;
    
    if (!port.isEmpty()) {
        obj[configKey::port] = this->port;
    }
    if (!cascadeEndpoint.isEmpty()) {
        obj[configKey::cascadeEndpoint] = cascadeEndpoint;
    }
    if (!cascadePort.isEmpty()) {
        obj[configKey::cascadePort] = cascadePort;
    }
    if (!transportProto.isEmpty()) {
        obj[configKey::transportProto] = transportProto;
    }
    if (!tracelessProfile.isEmpty()) {
        obj[QStringLiteral("tracelessProfile")] = tracelessProfile;
    }
    if (!protocolVersion.isEmpty()) {
        obj[configKey::protocolVersion] = protocolVersion;
    }
    if (!subnetAddress.isEmpty()) {
        obj[configKey::subnetAddress] = subnetAddress;
    }
    if (!subnetCidr.isEmpty()) {
        obj[configKey::subnetCidr] = subnetCidr;
    }
    
    if (!junkPacketCount.isEmpty()) {
        obj[configKey::junkPacketCount] = junkPacketCount;
    }
    if (!junkPacketMinSize.isEmpty()) {
        obj[configKey::junkPacketMinSize] = junkPacketMinSize;
    }
    if (!junkPacketMaxSize.isEmpty()) {
        obj[configKey::junkPacketMaxSize] = junkPacketMaxSize;
    }
    if (!initPacketJunkSize.isEmpty()) {
        obj[configKey::initPacketJunkSize] = initPacketJunkSize;
    }
    if (!responsePacketJunkSize.isEmpty()) {
        obj[configKey::responsePacketJunkSize] = responsePacketJunkSize;
    }
    if (!cookieReplyPacketJunkSize.isEmpty()) {
        obj[configKey::cookieReplyPacketJunkSize] = cookieReplyPacketJunkSize;
    }
    if (!transportPacketJunkSize.isEmpty()) {
        obj[configKey::transportPacketJunkSize] = transportPacketJunkSize;
    }
    
    if (!initPacketMagicHeader.isEmpty()) {
        obj[configKey::initPacketMagicHeader] = initPacketMagicHeader;
    }
    if (!responsePacketMagicHeader.isEmpty()) {
        obj[configKey::responsePacketMagicHeader] = responsePacketMagicHeader;
    }
    if (!underloadPacketMagicHeader.isEmpty()) {
        obj[configKey::underloadPacketMagicHeader] = underloadPacketMagicHeader;
    }
    if (!transportPacketMagicHeader.isEmpty()) {
        obj[configKey::transportPacketMagicHeader] = transportPacketMagicHeader;
    }
    
    obj[configKey::specialJunk1] = specialJunk1;
    obj[configKey::specialJunk2] = specialJunk2;
    obj[configKey::specialJunk3] = specialJunk3;
    obj[configKey::specialJunk4] = specialJunk4;
    obj[configKey::specialJunk5] = specialJunk5;
    
    if (!headerProtectionKey.isEmpty()) {
        obj[configKey::headerProtectionKey] = headerProtectionKey;
    }
    if (!contentPaddingAddition.isEmpty()) {
        obj[configKey::contentPaddingAddition] = contentPaddingAddition;
    }
    if (!rekeyAfterTime.isEmpty()) {
        obj[configKey::rekeyAfterTime] = rekeyAfterTime;
    }
    if (!rekeyTimeout.isEmpty()) {
        obj[configKey::rekeyTimeout] = rekeyTimeout;
    }
    if (!rejectAfterTime.isEmpty()) {
        obj[configKey::rejectAfterTime] = rejectAfterTime;
    }
    if (!keepaliveTimeout.isEmpty()) {
        obj[configKey::keepaliveTimeout] = keepaliveTimeout;
    }
    if (!maxHandshakeAttempts.isEmpty()) {
        obj[configKey::maxHandshakeAttempts] = maxHandshakeAttempts;
    }
    if (!randomTrailers.isEmpty()) {
        obj[configKey::randomTrailers] = randomTrailers;
    }
    if (!disableCookies.isEmpty()) {
        obj[configKey::disableCookies] = disableCookies;
    }

    if (isThirdPartyConfig) {
        obj[configKey::isThirdPartyConfig] = isThirdPartyConfig;
    }
    
    return obj;
}

AwgServerConfig AwgServerConfig::fromJson(const QJsonObject& json)
{
    AwgServerConfig config;
    
    config.port = json.value(configKey::port).toString();
    config.cascadeEndpoint = json.value(configKey::cascadeEndpoint).toString();
    config.cascadePort = json.value(configKey::cascadePort).toString();
    config.transportProto = json.value(configKey::transportProto).toString();
    config.protocolVersion = json.value(configKey::protocolVersion).toString();
    config.tracelessProfile = json.value(QStringLiteral("tracelessProfile")).toString();
    config.subnetAddress = json.value(configKey::subnetAddress).toString();
    config.subnetCidr = json.value(configKey::subnetCidr).toString();
    
    config.junkPacketCount = json.value(configKey::junkPacketCount).toString();
    config.junkPacketMinSize = json.value(configKey::junkPacketMinSize).toString();
    config.junkPacketMaxSize = json.value(configKey::junkPacketMaxSize).toString();
    config.initPacketJunkSize = json.value(configKey::initPacketJunkSize).toString();
    config.responsePacketJunkSize = json.value(configKey::responsePacketJunkSize).toString();
    config.cookieReplyPacketJunkSize = json.value(configKey::cookieReplyPacketJunkSize).toString();
    config.transportPacketJunkSize = json.value(configKey::transportPacketJunkSize).toString();
    
    config.initPacketMagicHeader = json.value(configKey::initPacketMagicHeader).toString();
    config.responsePacketMagicHeader = json.value(configKey::responsePacketMagicHeader).toString();
    config.underloadPacketMagicHeader = json.value(configKey::underloadPacketMagicHeader).toString();
    config.transportPacketMagicHeader = json.value(configKey::transportPacketMagicHeader).toString();
    
    config.specialJunk1 = json.value(configKey::specialJunk1).toString();
    config.specialJunk2 = json.value(configKey::specialJunk2).toString();
    config.specialJunk3 = json.value(configKey::specialJunk3).toString();
    config.specialJunk4 = json.value(configKey::specialJunk4).toString();
    config.specialJunk5 = json.value(configKey::specialJunk5).toString();

    config.headerProtectionKey = json.value(configKey::headerProtectionKey).toString();
    config.contentPaddingAddition = json.value(configKey::contentPaddingAddition).toString();
    config.rekeyAfterTime = json.value(configKey::rekeyAfterTime).toString();
    config.rekeyTimeout = json.value(configKey::rekeyTimeout).toString();
    config.rejectAfterTime = json.value(configKey::rejectAfterTime).toString();
    config.keepaliveTimeout = json.value(configKey::keepaliveTimeout).toString();
    config.maxHandshakeAttempts = json.value(configKey::maxHandshakeAttempts).toString();
    config.randomTrailers = json.value(configKey::randomTrailers).toString();
    config.disableCookies = json.value(configKey::disableCookies).toString();

    config.isThirdPartyConfig = json.value(configKey::isThirdPartyConfig).toBool(false);
    
    return config;
}

QJsonObject AwgClientConfig::toJson() const
{
    QJsonObject obj;
    
    if (!nativeConfig.isEmpty()) {
        obj[configKey::config] = nativeConfig;
    }
    if (!hostName.isEmpty()) {
        obj[configKey::hostName] = hostName;
    }
    if (port > 0) {
        obj[configKey::port] = port;
    }
    if (!cascadeEndpoint.isEmpty()) {
        obj[configKey::cascadeEndpoint] = cascadeEndpoint;
    }
    if (!cascadePort.isEmpty()) {
        obj[configKey::cascadePort] = cascadePort;
    }
    if (!clientIp.isEmpty()) {
        obj[configKey::clientIp] = clientIp;
    }
    if (!clientPrivateKey.isEmpty()) {
        obj[configKey::clientPrivKey] = clientPrivateKey;
    }
    if (!clientPublicKey.isEmpty()) {
        obj[configKey::clientPubKey] = clientPublicKey;
    }
    if (!serverPublicKey.isEmpty()) {
        obj[configKey::serverPubKey] = serverPublicKey;
    }
    if (!presharedKey.isEmpty()) {
        obj[configKey::pskKey] = presharedKey;
    }
    if (!clientId.isEmpty()) {
        obj[configKey::clientId] = clientId;
    }
    
    if (!allowedIps.isEmpty()) {
        QJsonArray arr;
        for (const QString& ip : allowedIps) {
            arr.append(ip);
        }
        obj[configKey::allowedIps] = arr;
    }
    if (!persistentKeepAlive.isEmpty()) {
        obj[configKey::persistentKeepAlive] = persistentKeepAlive;
    }
    if (!mtu.isEmpty()) {
        obj[configKey::mtu] = mtu;
    }
    
    if (!junkPacketCount.isEmpty()) {
        obj[configKey::junkPacketCount] = junkPacketCount;
    }
    if (!junkPacketMinSize.isEmpty()) {
        obj[configKey::junkPacketMinSize] = junkPacketMinSize;
    }
    if (!junkPacketMaxSize.isEmpty()) {
        obj[configKey::junkPacketMaxSize] = junkPacketMaxSize;
    }
    if (!initPacketJunkSize.isEmpty()) {
        obj[configKey::initPacketJunkSize] = initPacketJunkSize;
    }
    if (!responsePacketJunkSize.isEmpty()) {
        obj[configKey::responsePacketJunkSize] = responsePacketJunkSize;
    }
    if (!cookieReplyPacketJunkSize.isEmpty()) {
        obj[configKey::cookieReplyPacketJunkSize] = cookieReplyPacketJunkSize;
    }
    if (!transportPacketJunkSize.isEmpty()) {
        obj[configKey::transportPacketJunkSize] = transportPacketJunkSize;
    }
    
    if (!initPacketMagicHeader.isEmpty()) {
        obj[configKey::initPacketMagicHeader] = initPacketMagicHeader;
    }
    if (!responsePacketMagicHeader.isEmpty()) {
        obj[configKey::responsePacketMagicHeader] = responsePacketMagicHeader;
    }
    if (!underloadPacketMagicHeader.isEmpty()) {
        obj[configKey::underloadPacketMagicHeader] = underloadPacketMagicHeader;
    }
    if (!transportPacketMagicHeader.isEmpty()) {
        obj[configKey::transportPacketMagicHeader] = transportPacketMagicHeader;
    }
    
    if (!specialJunk1.isEmpty()) {
        obj[configKey::specialJunk1] = specialJunk1;
    }
    if (!specialJunk2.isEmpty()) {
        obj[configKey::specialJunk2] = specialJunk2;
    }
    if (!specialJunk3.isEmpty()) {
        obj[configKey::specialJunk3] = specialJunk3;
    }
    if (!specialJunk4.isEmpty()) {
        obj[configKey::specialJunk4] = specialJunk4;
    }
    if (!specialJunk5.isEmpty()) {
        obj[configKey::specialJunk5] = specialJunk5;
    }

    if (!headerProtectionKey.isEmpty()) {
        obj[configKey::headerProtectionKey] = headerProtectionKey;
    }
    if (!contentPaddingAddition.isEmpty()) {
        obj[configKey::contentPaddingAddition] = contentPaddingAddition;
    }
    if (!rekeyAfterTime.isEmpty()) {
        obj[configKey::rekeyAfterTime] = rekeyAfterTime;
    }
    if (!rekeyTimeout.isEmpty()) {
        obj[configKey::rekeyTimeout] = rekeyTimeout;
    }
    if (!rejectAfterTime.isEmpty()) {
        obj[configKey::rejectAfterTime] = rejectAfterTime;
    }
    if (!keepaliveTimeout.isEmpty()) {
        obj[configKey::keepaliveTimeout] = keepaliveTimeout;
    }
    if (!maxHandshakeAttempts.isEmpty()) {
        obj[configKey::maxHandshakeAttempts] = maxHandshakeAttempts;
    }
    if (!randomTrailers.isEmpty()) {
        obj[configKey::randomTrailers] = randomTrailers;
    }
    if (!disableCookies.isEmpty()) {
        obj[configKey::disableCookies] = disableCookies;
    }

    return obj;
}

void AwgClientConfig::setCascade(const QString &newEndpoint, const QString &newPort)
{
    cascadeEndpoint = newEndpoint;
    cascadePort = newPort;
    nativeConfig = replaceWireGuardEndpoint(nativeConfig, newEndpoint.isEmpty() ? hostName : newEndpoint,
                                            newPort.isEmpty() ? port : newPort.toInt());
}

AwgClientConfig AwgClientConfig::fromJson(const QJsonObject& json)
{
    AwgClientConfig config;
    
    config.nativeConfig = json.value(configKey::config).toString();
    config.hostName = json.value(configKey::hostName).toString();
    config.port = json.value(configKey::port).toInt(0);
    config.cascadeEndpoint = json.value(configKey::cascadeEndpoint).toString();
    config.cascadePort = json.value(configKey::cascadePort).toString();
    config.clientIp = json.value(configKey::clientIp).toString();
    config.clientPrivateKey = json.value(configKey::clientPrivKey).toString();
    config.clientPublicKey = json.value(configKey::clientPubKey).toString();
    config.serverPublicKey = json.value(configKey::serverPubKey).toString();
    config.presharedKey = json.value(configKey::pskKey).toString();
    config.clientId = json.value(configKey::clientId).toString();
    
    QJsonArray allowedIpsArr = json.value(configKey::allowedIps).toArray();
    for (const QJsonValue& val : allowedIpsArr) {
        config.allowedIps.append(val.toString());
    }
    config.persistentKeepAlive = json.value(configKey::persistentKeepAlive).toString();
    config.mtu = json.value(configKey::mtu).toString();
    
    config.junkPacketCount = json.value(configKey::junkPacketCount).toString();
    config.junkPacketMinSize = json.value(configKey::junkPacketMinSize).toString();
    config.junkPacketMaxSize = json.value(configKey::junkPacketMaxSize).toString();
    config.initPacketJunkSize = json.value(configKey::initPacketJunkSize).toString();
    config.responsePacketJunkSize = json.value(configKey::responsePacketJunkSize).toString();
    config.cookieReplyPacketJunkSize = json.value(configKey::cookieReplyPacketJunkSize).toString();
    config.transportPacketJunkSize = json.value(configKey::transportPacketJunkSize).toString();
    
    config.initPacketMagicHeader = json.value(configKey::initPacketMagicHeader).toString();
    config.responsePacketMagicHeader = json.value(configKey::responsePacketMagicHeader).toString();
    config.underloadPacketMagicHeader = json.value(configKey::underloadPacketMagicHeader).toString();
    config.transportPacketMagicHeader = json.value(configKey::transportPacketMagicHeader).toString();
    
    config.specialJunk1 = json.value(configKey::specialJunk1).toString();
    config.specialJunk2 = json.value(configKey::specialJunk2).toString();
    config.specialJunk3 = json.value(configKey::specialJunk3).toString();
    config.specialJunk4 = json.value(configKey::specialJunk4).toString();
    config.specialJunk5 = json.value(configKey::specialJunk5).toString();

    config.headerProtectionKey = json.value(configKey::headerProtectionKey).toString();
    config.contentPaddingAddition = json.value(configKey::contentPaddingAddition).toString();
    config.rekeyAfterTime = json.value(configKey::rekeyAfterTime).toString();
    config.rekeyTimeout = json.value(configKey::rekeyTimeout).toString();
    config.rejectAfterTime = json.value(configKey::rejectAfterTime).toString();
    config.keepaliveTimeout = json.value(configKey::keepaliveTimeout).toString();
    config.maxHandshakeAttempts = json.value(configKey::maxHandshakeAttempts).toString();
    config.randomTrailers = json.value(configKey::randomTrailers).toString();
    config.disableCookies = json.value(configKey::disableCookies).toString();
    return config;
}

QJsonObject AwgProtocolConfig::toJson() const
{
    QJsonObject obj = serverConfig.toJson();

    if (clientConfig.has_value()) {
        QJsonObject clientJson = clientConfig->toJson();
        obj[configKey::lastConfig] = QString::fromUtf8(QJsonDocument(clientJson).toJson(QJsonDocument::Compact));
    }

    return obj;
}

AwgProtocolConfig AwgProtocolConfig::fromJson(const QJsonObject& json)
{
    AwgProtocolConfig config;
    
    config.serverConfig = AwgServerConfig::fromJson(json);
    
    QString lastConfigStr = json.value(configKey::lastConfig).toString();
    if (!lastConfigStr.isEmpty()) {
        QJsonDocument doc = QJsonDocument::fromJson(lastConfigStr.toUtf8());
        if (doc.isObject()) {
            config.clientConfig = AwgClientConfig::fromJson(doc.object());
        }
    }
    
    return config;
}

QString AwgProtocolConfig::serverProtocolVersion() const
{
    return awgVersionOf(serverConfig);
}

QString AwgProtocolConfig::clientProtocolVersion() const
{
    return clientConfig.has_value() ? awgVersionOf(clientConfig.value()) : QString();
}

bool AwgProtocolConfig::isToggleEnabled(const QString &value)
{
    const QString toggle = value.trimmed().toLower();
    return toggle == QLatin1String("on") || toggle == QLatin1String("1")
           || toggle == QLatin1String("true") || toggle == QLatin1String("yes") || toggle == QLatin1String("t");
}

int AwgProtocolConfig::tp1TunnelMtu(int linkMtu, int requestedMtu, bool ipv6Endpoint)
{
    constexpr int minIpv6Mtu = 1280;
    constexpr int udpHeader = 8;
    constexpr int awgTransportOverhead = AwgConstant::messageTransportSize + 12 + 8;
    const int ipHeader = ipv6Endpoint ? 40 : 20;
    const int budget = std::max(minIpv6Mtu, linkMtu - ipHeader - udpHeader - awgTransportOverhead);
    return requestedMtu > 0 ? std::min(requestedMtu, budget) : budget;
}

int AwgProtocolConfig::tp2TunnelMtu(int linkMtu, int requestedMtu, bool ipv6Endpoint, const QString &s4,
                                    const QString &contentPadding)
{
    const auto prefix = parseNumericRange(s4);
    const auto addition = parseNumericRange(contentPadding);
    if (!prefix || prefix->maximum > std::numeric_limits<quint16>::max()
        || (addition && addition->maximum > std::numeric_limits<quint16>::max())) {
        return 0;
    }

    constexpr int fallbackLinkMtu = 1380;
    constexpr int minimumIpv4Mtu = 68;
    const int encapsulation = (ipv6Endpoint ? 40 : 20) + 8 + AwgConstant::messageTransportSize
            + static_cast<int>(prefix->maximum) + static_cast<int>(addition ? addition->maximum : 15);
    const int budget = (linkMtu > 0 ? linkMtu : fallbackLinkMtu) - encapsulation;
    const int mtu = requestedMtu > 0 ? std::min(requestedMtu, budget) : budget;
    return mtu >= minimumIpv4Mtu ? mtu : 0;
}

int AwgProtocolConfig::tp3TunnelMtu(int linkMtu, int requestedMtu, bool ipv6Endpoint, const QString &s4,
                                    const QString &contentPadding)
{
    return tp2TunnelMtu(linkMtu, requestedMtu, ipv6Endpoint, s4, contentPadding);
}

void AwgProtocolConfig::tuneTp1Session(QJsonObject &client)
{
    const auto text = [&client](QLatin1String key) {
        return client.value(key).toString().trimmed();
    };
    const auto leading = [](const QString &value) {
        const int dash = value.indexOf(QLatin1Char('-'));
        bool ok = false;
        const int number = (dash > 0 ? value.left(dash) : value).trimmed().toInt(&ok);
        return ok ? number : -1;
    };

    if (leading(text(configKey::junkPacketCount)) < 4) {
        client[configKey::junkPacketCount] = QLatin1String(protocols::awg::tp1JunkPacketCount);
    }
    if (text(configKey::junkPacketMinSize).isEmpty()) {
        client[configKey::junkPacketMinSize] = QStringLiteral("16");
    }
    if (text(configKey::junkPacketMaxSize).isEmpty()) {
        client[configKey::junkPacketMaxSize] = QStringLiteral("50");
    }

    const bool noSignature = text(configKey::specialJunk1).isEmpty() && text(configKey::specialJunk2).isEmpty()
            && text(configKey::specialJunk3).isEmpty() && text(configKey::specialJunk4).isEmpty()
            && text(configKey::specialJunk5).isEmpty();
    if (noSignature) {
        client[configKey::specialJunk1] = QLatin1String(protocols::awg::tp1HandshakeCamouflage);
    }

    client[configKey::rekeyTimeout] = QLatin1String(protocols::awg::tp1RekeyTimeout);
    client[configKey::maxHandshakeAttempts] = QLatin1String(protocols::awg::tp1MaxHandshakeAttempts);
    client[configKey::persistentKeepAlive] = QLatin1String(protocols::awg::tp1PersistentKeepAlive);
    if (text(configKey::contentPaddingAddition).isEmpty()) {
        client[configKey::contentPaddingAddition] = QLatin1String(protocols::awg::tp1ContentPadding);
    }
}

void AwgProtocolConfig::tuneTp2Session(QJsonObject &client)
{
    if (client.value(configKey::maxHandshakeAttempts).toString().isEmpty()
        || client.value(configKey::maxHandshakeAttempts).toString() == QLatin1String(protocols::awg::tp1MaxHandshakeAttempts)) {
        client[configKey::maxHandshakeAttempts] = QLatin1String(protocols::awg::tp2MaxHandshakeAttempts);
    }
}

void AwgProtocolConfig::tuneTp3Session(QJsonObject &client)
{
    const auto value = [&client](QLatin1String key) { return client.value(key).toString().trimmed(); };
    const auto replaceIf = [&client](QLatin1String key, std::initializer_list<const char *> oldValues, const char *newValue) {
        const QString current = client.value(key).toString().trimmed();
        bool matches = current.isEmpty();
        for (const char *oldValue : oldValues) {
            matches = matches || current == QLatin1String(oldValue);
        }
        if (matches) {
            client[key] = QLatin1String(newValue);
        }
    };

    replaceIf(configKey::junkPacketCount,
              { protocols::awg::defaultJunkPacketCount, protocols::awg::tp1JunkPacketCount },
              protocols::awg::tp3JunkPacketCount);
    replaceIf(configKey::junkPacketMinSize, { protocols::awg::defaultJunkPacketMinSize },
              protocols::awg::tp3JunkPacketMinSize);
    replaceIf(configKey::junkPacketMaxSize, { protocols::awg::defaultJunkPacketMaxSize },
              protocols::awg::tp3JunkPacketMaxSize);
    replaceIf(configKey::contentPaddingAddition,
              { protocols::awg::tp1ContentPadding, protocols::awg::defaultContentPaddingAddition },
              protocols::awg::tp3ContentPaddingAddition);
    replaceIf(configKey::rekeyAfterTime, { protocols::awg::defaultRekeyAfterTime },
              protocols::awg::tp3RekeyAfterTime);
    replaceIf(configKey::rekeyTimeout,
              { protocols::awg::defaultRekeyTimeout, protocols::awg::tp1RekeyTimeout },
              protocols::awg::tp3RekeyTimeout);
    replaceIf(configKey::rejectAfterTime, { protocols::awg::defaultRejectAfterTime },
              protocols::awg::tp3RejectAfterTime);
    replaceIf(configKey::keepaliveTimeout, { protocols::awg::defaultKeepaliveTimeout },
              protocols::awg::tp3KeepaliveTimeout);
    replaceIf(configKey::maxHandshakeAttempts,
              { protocols::awg::defaultMaxHandshakeAttempts, protocols::awg::tp1MaxHandshakeAttempts,
                protocols::awg::tp2MaxHandshakeAttempts },
              protocols::awg::tp3MaxHandshakeAttempts);
    replaceIf(configKey::persistentKeepAlive,
              { protocols::awg::defaultPersistentKeepAlive, protocols::awg::tp1PersistentKeepAlive },
              protocols::awg::tp3PersistentKeepAlive);

    // I1-I5 and the junk train are not checked by the server. A stored chain would be the same for every session.
    const auto packets = makeTp3Camouflage();
    const QLatin1String junkKeys[] = {
        configKey::specialJunk1, configKey::specialJunk2, configKey::specialJunk3,
        configKey::specialJunk4, configKey::specialJunk5
    };
    for (int i = 0; i < 5; ++i) {
        client[junkKeys[i]] = packets.value(i);
    }

    const bool stockJunk = value(configKey::junkPacketCount) == QLatin1String(protocols::awg::tp3JunkPacketCount)
            && value(configKey::junkPacketMinSize) == QLatin1String(protocols::awg::tp3JunkPacketMinSize)
            && value(configKey::junkPacketMaxSize) == QLatin1String(protocols::awg::tp3JunkPacketMaxSize);
    if (stockJunk) {
        auto *rng = QRandomGenerator::global();
        const int junkMin = 16 + rng->bounded(33);
        const int junkMax = junkMin + 32 + rng->bounded(101);
        client[configKey::junkPacketCount] = QString::number(4 + rng->bounded(9));
        client[configKey::junkPacketMinSize] = QString::number(junkMin);
        client[configKey::junkPacketMaxSize] = QString::number(junkMax);
    }
}

QStringList AwgProtocolConfig::makeTp3Camouflage(QRandomGenerator *rng)
{
    if (!rng) {
        rng = QRandomGenerator::global();
    }

    const int extra = rng->bounded(4);
    const int quicAt = rng->bounded(extra + 1);
    QStringList packets;
    packets.reserve(5);
    for (int i = 0; i <= extra && packets.size() < 5; ++i) {
        packets.append(i == quicAt ? quicInitial(rng) : variedDatagram(rng));
    }
    while (packets.size() < 5) {
        packets.append(QString());
    }
    return packets;
}

bool AwgProtocolConfig::isTp2() const
{
    return serverConfig.isTp2();
}

bool AwgProtocolConfig::isTp3() const
{
    return serverConfig.isTp3();
}

bool AwgProtocolConfig::isTraceless() const
{
    return serverConfig.isTraceless() || isTp1();
}

bool AwgProtocolConfig::hasValidTp2ClientSettings() const
{
    if (!clientConfig) {
        return false;
    }

    const auto &client = *clientConfig;
    return validKey(client.presharedKey) && validTp2WireSettings({client.initPacketMagicHeader, client.responsePacketMagicHeader,
                                 client.underloadPacketMagicHeader, client.transportPacketMagicHeader},
                                {client.initPacketJunkSize, client.responsePacketJunkSize,
                                 client.cookieReplyPacketJunkSize, client.transportPacketJunkSize},
                                client.headerProtectionKey, client.contentPaddingAddition, client.disableCookies);
}

bool AwgProtocolConfig::hasValidTp3ClientSettings() const
{
    if (!clientConfig) {
        return false;
    }

    const auto &client = *clientConfig;
    return validKey(client.presharedKey) && validTp3WireSettings({client.initPacketMagicHeader, client.responsePacketMagicHeader,
                                 client.underloadPacketMagicHeader, client.transportPacketMagicHeader},
                                {client.initPacketJunkSize, client.responsePacketJunkSize,
                                 client.cookieReplyPacketJunkSize, client.transportPacketJunkSize},
                                client.headerProtectionKey, client.contentPaddingAddition, client.disableCookies);
}

bool AwgProtocolConfig::isTp1() const
{
    if (serverConfig.isThirdPartyConfig || !serverConfig.tracelessProfile.isEmpty()) {
        return false;
    }
    return serverConfig.isTp1() || (clientConfig
            && clientConfig->transportPacketJunkSize == QLatin1String(protocols::awg::defaultPadding)
            && clientConfig->contentPaddingAddition == QLatin1String(protocols::awg::tp1ContentPadding)
            && !clientConfig->headerProtectionKey.isEmpty() && !isToggleEnabled(clientConfig->disableCookies));
}

QString AwgProtocolConfig::protocolVersionString(const QString &version)
{
    if (version == protocols::awg::awgV3) return QObject::tr(" (version 3.1)");
    if (version == protocols::awg::awgV2) return QObject::tr(" (version 2)");
    if (version == protocols::awg::awgV1_5) return QObject::tr(" (version 1.5)");
    return "";
}

bool AwgProtocolConfig::hasClientConfig() const
{
    return clientConfig.has_value();
}

void AwgProtocolConfig::setClientConfig(const AwgClientConfig& config)
{
    clientConfig = config;
}

void AwgProtocolConfig::clearClientConfig()
{
    clientConfig.reset();
}

bool AwgServerConfig::hasEqualServerSettings(const AwgServerConfig& other) const
{
    if (subnetAddress != other.subnetAddress || port != other.port || protocolVersion != other.protocolVersion
        || tracelessProfile != other.tracelessProfile ||
        junkPacketCount != other.junkPacketCount ||
        junkPacketMinSize != other.junkPacketMinSize || junkPacketMaxSize != other.junkPacketMaxSize ||
        initPacketJunkSize != other.initPacketJunkSize || responsePacketJunkSize != other.responsePacketJunkSize ||
        initPacketMagicHeader != other.initPacketMagicHeader ||
        responsePacketMagicHeader != other.responsePacketMagicHeader ||
        underloadPacketMagicHeader != other.underloadPacketMagicHeader ||
        transportPacketMagicHeader != other.transportPacketMagicHeader ||
        specialJunk1 != other.specialJunk1 || specialJunk2 != other.specialJunk2 ||
        specialJunk3 != other.specialJunk3 || specialJunk4 != other.specialJunk4 ||
        specialJunk5 != other.specialJunk5 ||
        cookieReplyPacketJunkSize != other.cookieReplyPacketJunkSize ||
        transportPacketJunkSize != other.transportPacketJunkSize ||
        headerProtectionKey != other.headerProtectionKey ||
        contentPaddingAddition != other.contentPaddingAddition ||
        rekeyAfterTime != other.rekeyAfterTime || rekeyTimeout != other.rekeyTimeout ||
        rejectAfterTime != other.rejectAfterTime || keepaliveTimeout != other.keepaliveTimeout ||
        maxHandshakeAttempts != other.maxHandshakeAttempts ||
        randomTrailers != other.randomTrailers || disableCookies != other.disableCookies) {
        return false;
    }

    return true;
}

bool AwgServerConfig::hasAwg3Params() const
{
    return hasAwg3Markers(*this);
}

bool AwgServerConfig::isTp1() const
{
    namespace awg = protocols::awg;
    return !isThirdPartyConfig && tracelessProfile.isEmpty()
           && transportPacketJunkSize == QLatin1String(awg::defaultPadding)
           && contentPaddingAddition == QLatin1String(awg::tp1ContentPadding)
           && !headerProtectionKey.isEmpty()
           && !AwgProtocolConfig::isToggleEnabled(disableCookies);
}

bool AwgServerConfig::isTp2() const
{
    return !isThirdPartyConfig && tracelessProfile == QLatin1String(protocols::awg::tp2Profile);
}

bool AwgServerConfig::isTp3() const
{
    return !isThirdPartyConfig && tracelessProfile == QLatin1String(protocols::awg::tp3Profile);
}

bool AwgServerConfig::isTraceless() const
{
    return isTp1() || isTp2() || isTp3();
}

bool AwgServerConfig::hasValidTp2Settings() const
{
    return validTp2WireSettings({initPacketMagicHeader, responsePacketMagicHeader,
                                 underloadPacketMagicHeader, transportPacketMagicHeader},
                                {initPacketJunkSize, responsePacketJunkSize,
                                 cookieReplyPacketJunkSize, transportPacketJunkSize},
                                headerProtectionKey, contentPaddingAddition, disableCookies);
}

bool AwgServerConfig::hasValidTp3Settings() const
{
    return validTp3WireSettings({initPacketMagicHeader, responsePacketMagicHeader,
                                 underloadPacketMagicHeader, transportPacketMagicHeader},
                                {initPacketJunkSize, responsePacketJunkSize,
                                 cookieReplyPacketJunkSize, transportPacketJunkSize},
                                headerProtectionKey, contentPaddingAddition, disableCookies);
}

bool AwgProtocolConfig::hasValidHeaderRanges(const QString &h1, const QString &h2, const QString &h3, const QString &h4)
{
    const std::array ranges{parseNumericRange(h1), parseNumericRange(h2), parseNumericRange(h3), parseNumericRange(h4)};
    for (std::size_t i = 0; i < ranges.size(); ++i) {
        if (!ranges[i]) {
            return false;
        }
        for (std::size_t j = 0; j < i; ++j) {
            if (ranges[i]->minimum <= ranges[j]->maximum && ranges[j]->minimum <= ranges[i]->maximum) {
                return false;
            }
        }
    }
    return true;
}

bool AwgProtocolConfig::isHeadersEqual(const QString &h1, const QString &h2, const QString &h3, const QString &h4)
{
    const QStringList headers{h1, h2, h3, h4};
    for (qsizetype i = 0; i < headers.size(); ++i) {
        if (headers[i].trimmed().isEmpty()) {
            continue;
        }
        const auto first = parseNumericRange(headers[i]);
        if (!first) {
            return true;
        }
        for (qsizetype j = 0; j < i; ++j) {
            const auto second = parseNumericRange(headers[j]);
            if (second && first->minimum <= second->maximum && second->minimum <= first->maximum) {
                return true;
            }
        }
    }
    return false;
}

bool AwgProtocolConfig::isPacketSizeEqual(int s1, int s2, int s3, int s4)
{
    int initSize = AwgConstant::messageInitiationSize + s1;
    int responseSize = AwgConstant::messageResponseSize + s2;
    int cookieSize = AwgConstant::messageCookieReplySize + s3;
    int transportSize = AwgConstant::messageTransportSize + s4;

    return (initSize == responseSize || initSize == cookieSize || initSize == transportSize || responseSize == cookieSize
            || responseSize == transportSize || cookieSize == transportSize);
}

} // namespace amnezia

