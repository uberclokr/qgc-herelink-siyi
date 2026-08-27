/****************************************************************************
 *
 * (c) 2026 uberclokr / QGC-SIYI project
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#include "SiyiLink.h"

#include "QGCLoggingCategory.h"

#include <QtNetwork/QHostAddress>
#include <QtNetwork/QTcpSocket>
#include <QtNetwork/QUdpSocket>

QGC_LOGGING_CATEGORY(SiyiLinkLog, "qgc.siyi.link")

using namespace Siyi;

SiyiLink::SiyiLink(const QString &name, QObject *parent)
    : QObject(parent)
    , _name(name)
{
    _clock.start();

    _heartbeatTimer.setInterval(kHeartbeatMs);
    connect(&_heartbeatTimer, &QTimer::timeout, this, &SiyiLink::_onHeartbeat);

    _aliveTimer.setInterval(500);
    connect(&_aliveTimer, &QTimer::timeout, this, &SiyiLink::_onAliveCheck);
}

SiyiLink::~SiyiLink()
{
    close();
}

void SiyiLink::setEndpoint(const QString &host, int port, Protocol protocol)
{
    if (host == _host && port == _port && protocol == _protocol) {
        return;
    }
    close();
    _host = host;
    _port = port;
    _protocol = protocol;
}

bool SiyiLink::isOpen() const
{
    return _udp != nullptr || _tcp != nullptr;
}

void SiyiLink::open()
{
    close();
    _parser.reset();
    _lastError.clear();

    if (_protocol == Protocol::Udp) {
        _udp = new QUdpSocket(this);
        connect(_udp, &QUdpSocket::readyRead, this, &SiyiLink::_onReadyRead);
        connect(_udp, &QUdpSocket::errorOccurred, this, &SiyiLink::_onSocketError);
        // Connected UDP: filters datagrams to this peer and lets us use write()/read() like a stream.
        _udp->connectToHost(QHostAddress(_host), static_cast<quint16>(_port));
        qCDebug(SiyiLinkLog) << _name << "UDP link to" << _host << _port;
    } else {
        _tcp = new QTcpSocket(this);
        _tcpConnected = false;
        connect(_tcp, &QTcpSocket::readyRead, this, &SiyiLink::_onReadyRead);
        connect(_tcp, &QTcpSocket::errorOccurred, this, &SiyiLink::_onSocketError);
        connect(_tcp, &QTcpSocket::connected, this, &SiyiLink::_onTcpConnected);
        connect(_tcp, &QTcpSocket::disconnected, this, &SiyiLink::_onTcpDisconnected);
        _tcp->connectToHost(_host, static_cast<quint16>(_port));
        qCDebug(SiyiLinkLog) << _name << "TCP connecting to" << _host << _port;
    }
    _aliveTimer.start();
    emit openChanged(true);
}

void SiyiLink::close()
{
    const bool wasOpen = isOpen();
    _heartbeatTimer.stop();
    _aliveTimer.stop();
    _failAllPending();
    if (_udp) {
        _udp->disconnect(this);
        _udp->close();
        _udp->deleteLater();
        _udp = nullptr;
    }
    if (_tcp) {
        _tcp->disconnect(this);
        _tcp->abort();
        _tcp->deleteLater();
        _tcp = nullptr;
        _tcpConnected = false;
    }
    _setAlive(false);
    if (wasOpen) {
        emit openChanged(false);
    }
}

// ------------------------------------------------------------------------------------------ IO
bool SiyiLink::_write(const Frame &frame, bool traceIt)
{
    const QByteArray raw = frame.encode();
    qint64 n = -1;
    if (_udp) {
        n = _udp->write(raw);
    } else if (_tcp && _tcpConnected) {
        n = _tcp->write(raw);
    } else if (_tcp) {
        // still connecting: drop silently, the caller's timeout will report it
        return false;
    } else {
        _setError(QStringLiteral("link not open"));
        return false;
    }
    if (n != raw.size()) {
        _setError(QStringLiteral("short write"));
        return false;
    }
    ++_stats.tx;
    if (traceIt) {
        emit trace(QStringLiteral("tx"), frame);
    }
    return true;
}

void SiyiLink::send(uint8_t cmd, const QByteArray &data)
{
    _seq = static_cast<uint16_t>(_seq + 1);
    _write(Frame::build(cmd, data, _seq));
}

void SiyiLink::request(uint8_t cmd, const QByteArray &data, AckHandler handler, int timeoutMs)
{
    // A newer request for the same CMD_ID supersedes the older one.
    _failPending(cmd);

    _seq = static_cast<uint16_t>(_seq + 1);
    Pending p;
    p.handler = std::move(handler);
    p.sentAtNs = _clock.nsecsElapsed();
    p.timer = new QTimer(this);
    p.timer->setSingleShot(true);
    p.timer->setInterval(timeoutMs);
    connect(p.timer, &QTimer::timeout, this, [this, cmd]() {
        ++_stats.timeouts;
        qCDebug(SiyiLinkLog) << _name << "timeout waiting for ack" << Qt::hex << cmd;
        _failPending(cmd);
    });
    _pending.insert(cmd, p);
    p.timer->start();

    if (!_write(Frame::build(cmd, data, _seq))) {
        // fail asynchronously so callers never re-enter from inside request()
        QTimer::singleShot(0, this, [this, cmd]() { _failPending(cmd); });
    }
}

void SiyiLink::_failPending(uint8_t cmd)
{
    auto it = _pending.find(cmd);
    if (it == _pending.end()) {
        return;
    }
    Pending p = it.value();
    _pending.erase(it);
    if (p.timer) {
        p.timer->stop();
        p.timer->deleteLater();
    }
    if (p.handler) {
        p.handler(std::nullopt);
    }
}

void SiyiLink::_failAllPending()
{
    const QList<uint8_t> cmds = _pending.keys();
    for (const uint8_t cmd : cmds) {
        _failPending(cmd);
    }
}

void SiyiLink::_onReadyRead()
{
    if (_udp) {
        while (_udp->hasPendingDatagrams()) {
            QByteArray dg;
            dg.resize(static_cast<int>(_udp->pendingDatagramSize()));
            _udp->readDatagram(dg.data(), dg.size());
            _rx(dg);
        }
    } else if (_tcp) {
        _rx(_tcp->readAll());
    }
}

void SiyiLink::_rx(const QByteArray &data)
{
    _lastRxNs = _clock.nsecsElapsed();
    _setAlive(true);
    _lastError.clear();

    const QVector<Frame> frames = _parser.feed(data);
    for (const Frame &fr : frames) {
        ++_stats.rx;
        emit trace(QStringLiteral("rx"), fr);

        auto it = _pending.find(fr.cmd);
        if (it != _pending.end()) {
            Pending p = it.value();
            _pending.erase(it);
            if (p.timer) {
                p.timer->stop();
                p.timer->deleteLater();
            }
            _rttMs = (_lastRxNs - p.sentAtNs) / 1e6;
            if (p.handler) {
                p.handler(fr.data);
            }
        } else {
            ++_stats.unsolicited;
        }
        emit frameReceived(fr);
    }
}

void SiyiLink::_onSocketError(QAbstractSocket::SocketError err)
{
    Q_UNUSED(err);
    QString msg;
    if (_udp) msg = _udp->errorString();
    else if (_tcp) msg = _tcp->errorString();
    _setError(msg);
    if (_tcp) {
        _tcpConnected = false;
        _heartbeatTimer.stop();
        _failAllPending();
        _setAlive(false);
    }
}

void SiyiLink::_onTcpConnected()
{
    qCDebug(SiyiLinkLog) << _name << "TCP connected";
    _tcpConnected = true;
    _heartbeatTimer.start();
    _onHeartbeat();
}

void SiyiLink::_onTcpDisconnected()
{
    qCDebug(SiyiLinkLog) << _name << "TCP disconnected";
    _tcpConnected = false;
    _heartbeatTimer.stop();
    _failAllPending();
    _setAlive(false);
    _setError(QStringLiteral("peer closed"));
}

void SiyiLink::_onHeartbeat()
{
    // 55 66 01 01 00 00 00 00 00 59 8B
    _write(Frame::build(static_cast<uint8_t>(0x00), QByteArray(1, '\0'), 0), false);
}

void SiyiLink::_onAliveCheck()
{
    if (_alive && (_clock.nsecsElapsed() - _lastRxNs) > static_cast<qint64>(kAliveTimeoutMs) * 1000000LL) {
        _setAlive(false);
    }
}

void SiyiLink::_setAlive(bool alive)
{
    if (_alive != alive) {
        _alive = alive;
        qCDebug(SiyiLinkLog) << _name << (alive ? "alive" : "silent");
        emit aliveChanged(alive);
    }
}

void SiyiLink::_setError(const QString &message)
{
    if (message.isEmpty()) {
        return;
    }
    _lastError = message;
    qCDebug(SiyiLinkLog) << _name << "error:" << message;
    emit errorOccurred(message);
}
