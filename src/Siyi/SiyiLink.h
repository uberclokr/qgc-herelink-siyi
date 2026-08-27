/****************************************************************************
 *
 * (c) 2026 uberclokr / QGC-SIYI project
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#pragma once

#include <QtCore/QElapsedTimer>
#include <QtCore/QHash>
#include <QtCore/QLoggingCategory>
#include <QtCore/QObject>
#include <QtCore/QTimer>
#include <QtNetwork/QAbstractSocket>

#include <functional>
#include <optional>

#include "SiyiProtocol.h"

Q_DECLARE_LOGGING_CATEGORY(SiyiLinkLog)

class QUdpSocket;
class QTcpSocket;

/// One SDK link to one SIYI device (UDP or TCP on port 37260).
///
/// - Requests are correlated to acks by CMD_ID (devices do not echo SEQ reliably on every firmware),
///   one in-flight request per CMD_ID; a newer request for the same CMD_ID supersedes the older one.
/// - Unsolicited frames (attitude stream 0x0D, AI coordinate stream 0x0A, function feedback 0x0B) and
///   every ack are emitted through frameReceived().
/// - TCP links send the 1 Hz heartbeat the devices require.
/// - alive() is true while something was received within kAliveTimeoutMs.
class SiyiLink : public QObject
{
    Q_OBJECT

public:
    enum class Protocol { Udp, Tcp };

    /// Callback for request(): payload of the ack, or nullopt on timeout / link close / superseded.
    using AckHandler = std::function<void(std::optional<QByteArray>)>;

    static constexpr int kDefaultPort       = 37260;
    static constexpr int kAckTimeoutMs      = 1000;
    static constexpr int kAliveTimeoutMs    = 3000;
    static constexpr int kHeartbeatMs       = 1000;
    static constexpr int kTcpConnectMs      = 3000;

    explicit SiyiLink(const QString &name, QObject *parent = nullptr);
    ~SiyiLink() override;

    QString  name()     const { return _name; }
    QString  host()     const { return _host; }
    int      port()     const { return _port; }
    Protocol protocol() const { return _protocol; }

    /// Change the endpoint. Closes the link if open; the caller decides when to reopen.
    void setEndpoint(const QString &host, int port, Protocol protocol);

    void open();
    void close();
    bool isOpen() const;
    bool alive()  const { return _alive; }
    double rttMs() const { return _rttMs; }
    QString lastError() const { return _lastError; }

    /// Fire-and-forget (high-rate joystick, no-ack commands such as 0x0C).
    void send(uint8_t cmd, const QByteArray &data = {});
    void send(Siyi::GimbalCmd cmd, const QByteArray &data = {}) { send(static_cast<uint8_t>(cmd), data); }
    void send(Siyi::AiCmd cmd, const QByteArray &data = {})     { send(static_cast<uint8_t>(cmd), data); }

    /// Send and await the ack for this CMD_ID.
    void request(uint8_t cmd, const QByteArray &data, AckHandler handler, int timeoutMs = kAckTimeoutMs);
    void request(Siyi::GimbalCmd cmd, const QByteArray &data, AckHandler handler, int timeoutMs = kAckTimeoutMs) { request(static_cast<uint8_t>(cmd), data, std::move(handler), timeoutMs); }
    void request(Siyi::AiCmd cmd, const QByteArray &data, AckHandler handler, int timeoutMs = kAckTimeoutMs)     { request(static_cast<uint8_t>(cmd), data, std::move(handler), timeoutMs); }

    struct Stats { quint64 tx = 0, rx = 0, timeouts = 0, unsolicited = 0; };
    Stats stats() const { return _stats; }
    int crcErrors() const { return _parser.crcErrors(); }

signals:
    void frameReceived(const Siyi::Frame &frame);
    void openChanged(bool open);
    void aliveChanged(bool alive);
    void errorOccurred(const QString &message);
    /// Mirrors every TX/RX frame for a packet console. Direction "tx"/"rx".
    void trace(const QString &direction, const Siyi::Frame &frame);

private slots:
    void _onReadyRead();
    void _onSocketError(QAbstractSocket::SocketError err);
    void _onTcpConnected();
    void _onTcpDisconnected();
    void _onHeartbeat();
    void _onAliveCheck();

private:
    struct Pending {
        AckHandler handler;
        QTimer *timer = nullptr;
        qint64 sentAtNs = 0;
    };

    void _rx(const QByteArray &data);
    bool _write(const Siyi::Frame &frame, bool traceIt = true);
    void _failPending(uint8_t cmd);
    void _failAllPending();
    void _setAlive(bool alive);
    void _setError(const QString &message);

    QString  _name;
    QString  _host;
    int      _port = kDefaultPort;
    Protocol _protocol = Protocol::Udp;

    QUdpSocket *_udp = nullptr;
    QTcpSocket *_tcp = nullptr;
    bool _tcpConnected = false;

    Siyi::FrameParser _parser;
    QHash<uint8_t, Pending> _pending;
    uint16_t _seq = 0;
    Stats _stats;
    double _rttMs = 0;
    bool _alive = false;
    QString _lastError;
    QElapsedTimer _clock;
    qint64 _lastRxNs = 0;
    QTimer _heartbeatTimer;
    QTimer _aliveTimer;
};
