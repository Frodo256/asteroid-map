/*
 * Copyright (C) 2026 - AsteroidOS Project
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * Shared with asteroid-map: prefers the gpscore system service on D-Bus and
 * falls back to the Geoclue Hybris provider if gpscore is not running.
 * Unlike the asteroidgps instance, the map app starts positioning only when
 * the user enables it in the settings.
 */

#include "gpsmanager.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QDateTime>
#include <QDebug>
#include <QList>
#include <QVariantMap>
#include <QtGlobal>

namespace {

const char kService[] = "org.freedesktop.Geoclue.Providers.Hybris";
const char kPath[] = "/org/freedesktop/Geoclue/Providers/Hybris";
const char kGeoclueIface[] = "org.freedesktop.Geoclue";
const char kPositionIface[] = "org.freedesktop.Geoclue.Position";
const char kVelocityIface[] = "org.freedesktop.Geoclue.Velocity";
const char kSatelliteIface[] = "org.freedesktop.Geoclue.Satellite";

const char kCoreService[] = "org.asteroidos.GpsCore";
const char kCorePath[] = "/org/asteroidos/GpsCore";
const char kCoreIface[] = "org.asteroidos.GpsCore";

const char kMceService[] = "com.nokia.mce";
const char kMceRequestPath[] = "/com/nokia/mce/request";
const char kMceRequestIface[] = "com.nokia.mce.request";
const char kMcePreventBlank[] = "req_display_blanking_pause";
const char kMceCancelBlank[] = "req_display_cancel_blanking_pause";

const int kBlankingPauseRefreshMs = 30000;
const int kUpdateIntervalMs = 1000;
const int kPollIntervalMs = 5000;
const qint64 kFixStaleMs = 60000;
const qint64 kClockSkewToleranceMs = 5 * 60 * 1000;
const double KnotsToMetresPerSecond = 1852.0 / 3600.0;

enum PositionField {
    LatitudePresent = 0x01,
    LongitudePresent = 0x02,
    AltitudePresent = 0x04
};

enum VelocityField {
    SpeedPresent = 0x01,
    DirectionPresent = 0x02,
    ClimbPresent = 0x04
};

enum ProviderStatus {
    ProviderError = 0,
    ProviderUnavailable = 1,
    ProviderAcquiring = 2,
    ProviderAvailable = 3
};

struct Accuracy {
    double horizontal = qQNaN();
    double vertical = qQNaN();
};

struct SatelliteInfo {
    int prn = 0;
    int elevation = 0;
    int azimuth = 0;
    int snr = 0;
};

Accuracy readAccuracy(const QVariant &value)
{
    Accuracy accuracy;
    if (!value.canConvert<QDBusArgument>())
        return accuracy;

    QDBusArgument argument = value.value<QDBusArgument>();
    int level = 0;

    argument.beginStructure();
    argument >> level >> accuracy.horizontal >> accuracy.vertical;
    argument.endStructure();

    return accuracy;
}

QList<int> readIntArray(const QVariant &value)
{
    QList<int> result;

    if (value.canConvert<QList<int>>())
        return value.value<QList<int>>();

    if (!value.canConvert<QDBusArgument>())
        return result;

    QDBusArgument argument = value.value<QDBusArgument>();
    argument.beginArray();
    while (!argument.atEnd()) {
        int item = 0;
        argument >> item;
        result.append(item);
    }
    argument.endArray();

    return result;
}

QList<SatelliteInfo> readSatelliteArray(const QVariant &value)
{
    QList<SatelliteInfo> result;

    if (!value.canConvert<QDBusArgument>())
        return result;

    QDBusArgument argument = value.value<QDBusArgument>();
    argument.beginArray();
    while (!argument.atEnd()) {
        SatelliteInfo info;
        argument.beginStructure();
        argument >> info.prn >> info.elevation >> info.azimuth >> info.snr;
        argument.endStructure();
        result.append(info);
    }
    argument.endArray();

    return result;
}

QVariantMap toVariantMap(const QVariant &value)
{
    QVariantMap map = value.toMap();
    if (!map.isEmpty())
        return map;

    if (value.canConvert<QDBusArgument>()) {
        QDBusArgument argument = value.value<QDBusArgument>();
        argument >> map;
    }

    return map;
}

QVariantList toVariantList(const QVariant &value)
{
    QVariantList list = value.toList();
    if (!list.isEmpty())
        return list;

    if (value.canConvert<QDBusArgument>()) {
        QDBusArgument argument = value.value<QDBusArgument>();
        argument >> list;
    }

    return list;
}

QDBusPendingCall callProvider(const QString &interface, const QString &method,
                              const QList<QVariant> &arguments = QList<QVariant>())
{
    QDBusMessage message = QDBusMessage::createMethodCall(
        QString::fromLatin1(kService),
        QString::fromLatin1(kPath),
        interface,
        method);
    message.setArguments(arguments);
    return QDBusConnection::sessionBus().asyncCall(message);
}

} // namespace

GpsManager::GpsManager(QObject *parent)
    : QObject(parent)
{
    m_blankingTimer.setInterval(kBlankingPauseRefreshMs);
    m_blankingTimer.setSingleShot(false);
    connect(&m_blankingTimer, &QTimer::timeout, this, &GpsManager::refreshBlankingPause);

    m_pollTimer.setInterval(kPollIntervalMs);
    m_pollTimer.setSingleShot(false);
    connect(&m_pollTimer, &QTimer::timeout, this, &GpsManager::pollProvider);

    m_serviceWatcher = new QDBusServiceWatcher(
        QString::fromLatin1(kService),
        QDBusConnection::sessionBus(),
        QDBusServiceWatcher::WatchForOwnerChange,
        this);
    connect(m_serviceWatcher, &QDBusServiceWatcher::serviceRegistered,
            this, &GpsManager::onServiceRegistered);
    connect(m_serviceWatcher, &QDBusServiceWatcher::serviceUnregistered,
            this, &GpsManager::onServiceUnregistered);

    m_coreWatcher = new QDBusServiceWatcher(
        QString::fromLatin1(kCoreService),
        QDBusConnection::systemBus(),
        QDBusServiceWatcher::WatchForOwnerChange,
        this);
    connect(m_coreWatcher, &QDBusServiceWatcher::serviceRegistered,
            this, &GpsManager::onCoreServiceRegistered);
    connect(m_coreWatcher, &QDBusServiceWatcher::serviceUnregistered,
            this, &GpsManager::onCoreServiceUnregistered);

    const QDBusReply<bool> coreRegistered =
        QDBusConnection::systemBus().interface()->isServiceRegistered(
            QString::fromLatin1(kCoreService));
    if (coreRegistered.isValid() && coreRegistered.value())
        m_backend = GpsCoreBackend;

    setStatus(tr("GPS disabled"));
}

GpsManager::~GpsManager()
{
    shutdown();
}

QDBusPendingCall GpsManager::callCore(const QString &method,
                                      const QList<QVariant> &arguments)
{
    QDBusMessage message = QDBusMessage::createMethodCall(
        QString::fromLatin1(kCoreService),
        QString::fromLatin1(kCorePath),
        QString::fromLatin1(kCoreIface),
        method);
    message.setArguments(arguments);
    return QDBusConnection::systemBus().asyncCall(message);
}

QDBusPendingCallWatcher *GpsManager::watchCall(
    const QDBusPendingCall &call,
    void (GpsManager::*handler)(QDBusPendingCallWatcher *))
{
    QDBusPendingCallWatcher *watcher = new QDBusPendingCallWatcher(call, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, handler);
    return watcher;
}

void GpsManager::start()
{
    if (m_active && m_registered)
        return;

    setActive(true);
    beginBlankingPause();
    attachBackend();
}

void GpsManager::stop()
{
    if (!m_active && !m_registered)
        return;

    detachBackend();
    setActive(false);
    cancelBlankingPause();
    setStatus(tr("GPS disabled"));
    updateStatusFromState();
}

void GpsManager::refresh()
{
    if (m_active)
        requestProviderState();
}

QString GpsManager::backendName() const
{
    return m_backend == GpsCoreBackend
               ? QStringLiteral("gpscore")
               : QStringLiteral("Geoclue");
}

void GpsManager::shutdown()
{
    cancelBlankingPause();
    stop();
}

void GpsManager::switchBackend(Backend backend)
{
    if (m_backend == backend)
        return;

    const bool wasActive = m_active;
    detachBackend();
    m_backend = backend;
    m_providerStatus = ProviderUnavailable;

    if (wasActive)
        attachBackend();

    emit backendChanged();
    updateStatusFromState();
}

void GpsManager::attachBackend()
{
    disconnectProviderSignals();
    disconnectCoreSignals();

    if (m_backend == GpsCoreBackend) {
        connectCoreSignals();
        m_pollTimer.start();
        m_coreStartPending = true;
        watchCall(callCore(QStringLiteral("Start")),
                  &GpsManager::onCoreStartFinished);
        updateStatusFromState();
        return;
    }

    connectProviderSignals();
    m_pollTimer.start();
    watchCall(callProvider(QString::fromLatin1(kGeoclueIface), QStringLiteral("AddReference")),
              &GpsManager::onAddReferenceFinished);
    updateStatusFromState();
}

void GpsManager::detachBackend()
{
    disconnectProviderSignals();
    disconnectCoreSignals();
    m_pollTimer.stop();

    if (m_backend == GpsCoreBackend) {
        if (m_registered || m_coreStartPending)
            callCore(QStringLiteral("Stop"));
        m_coreStartPending = false;
    } else if (m_registered) {
        callProvider(QString::fromLatin1(kGeoclueIface), QStringLiteral("RemoveReference"));
    }

    m_registered = false;
}

void GpsManager::connectCoreSignals()
{
    disconnectCoreSignals();

    QDBusConnection bus = QDBusConnection::systemBus();
    const QString service = QString::fromLatin1(kCoreService);
    const QString path = QString::fromLatin1(kCorePath);
    const QString iface = QString::fromLatin1(kCoreIface);

    bus.connect(service, path, iface, QStringLiteral("StatusChanged"),
                this, SLOT(onCoreStatusMessage(const QDBusMessage&)));
    bus.connect(service, path, iface, QStringLiteral("PositionChanged"),
                this, SLOT(onCorePositionMessage(const QDBusMessage&)));
    bus.connect(service, path, iface, QStringLiteral("SatellitesChanged"),
                this, SLOT(onCoreSatellitesMessage(const QDBusMessage&)));
}

void GpsManager::disconnectCoreSignals()
{
    QDBusConnection bus = QDBusConnection::systemBus();
    const QString service = QString::fromLatin1(kCoreService);
    const QString path = QString::fromLatin1(kCorePath);
    const QString iface = QString::fromLatin1(kCoreIface);

    bus.disconnect(service, path, iface, QStringLiteral("StatusChanged"),
                   this, SLOT(onCoreStatusMessage(const QDBusMessage&)));
    bus.disconnect(service, path, iface, QStringLiteral("PositionChanged"),
                   this, SLOT(onCorePositionMessage(const QDBusMessage&)));
    bus.disconnect(service, path, iface, QStringLiteral("SatellitesChanged"),
                   this, SLOT(onCoreSatellitesMessage(const QDBusMessage&)));
}

void GpsManager::connectProviderSignals()
{
    disconnectProviderSignals();

    QDBusConnection bus = QDBusConnection::sessionBus();
    const QString service = QString::fromLatin1(kService);
    const QString path = QString::fromLatin1(kPath);

    bus.connect(service, path, QString::fromLatin1(kPositionIface),
                QStringLiteral("PositionChanged"),
                this, SLOT(onPositionMessage(const QDBusMessage&)));
    bus.connect(service, path, QString::fromLatin1(kVelocityIface),
                QStringLiteral("VelocityChanged"),
                this, SLOT(onVelocityMessage(const QDBusMessage&)));
    bus.connect(service, path, QString::fromLatin1(kSatelliteIface),
                QStringLiteral("SatelliteChanged"),
                this, SLOT(onSatelliteMessage(const QDBusMessage&)));
    bus.connect(service, path, QString::fromLatin1(kGeoclueIface),
                QStringLiteral("StatusChanged"),
                this, SLOT(onStatusMessage(const QDBusMessage&)));
}

void GpsManager::disconnectProviderSignals()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    const QString service = QString::fromLatin1(kService);
    const QString path = QString::fromLatin1(kPath);

    bus.disconnect(service, path, QString::fromLatin1(kPositionIface),
                   QStringLiteral("PositionChanged"),
                   this, SLOT(onPositionMessage(const QDBusMessage&)));
    bus.disconnect(service, path, QString::fromLatin1(kVelocityIface),
                   QStringLiteral("VelocityChanged"),
                   this, SLOT(onVelocityMessage(const QDBusMessage&)));
    bus.disconnect(service, path, QString::fromLatin1(kSatelliteIface),
                   QStringLiteral("SatelliteChanged"),
                   this, SLOT(onSatelliteMessage(const QDBusMessage&)));
    bus.disconnect(service, path, QString::fromLatin1(kGeoclueIface),
                   QStringLiteral("StatusChanged"),
                   this, SLOT(onStatusMessage(const QDBusMessage&)));
}

void GpsManager::requestProviderState()
{
    if (m_backend == GpsCoreBackend) {
        watchCall(callCore(QStringLiteral("GetStatus")),
                  &GpsManager::onCoreGetStatusFinished);
        watchCall(callCore(QStringLiteral("GetPosition")),
                  &GpsManager::onCoreGetPositionFinished);
        watchCall(callCore(QStringLiteral("GetSatellites")),
                  &GpsManager::onCoreGetSatellitesFinished);
        return;
    }

    watchCall(callProvider(QString::fromLatin1(kGeoclueIface), QStringLiteral("GetStatus")),
              &GpsManager::onGetStatusFinished);
    watchCall(callProvider(QString::fromLatin1(kPositionIface), QStringLiteral("GetPosition")),
              &GpsManager::onGetPositionFinished);
    watchCall(callProvider(QString::fromLatin1(kVelocityIface), QStringLiteral("GetVelocity")),
              &GpsManager::onGetVelocityFinished);
    watchCall(callProvider(QString::fromLatin1(kSatelliteIface), QStringLiteral("GetSatellite")),
              &GpsManager::onGetSatelliteFinished);
}

void GpsManager::pollProvider()
{
    if (!m_active || !m_registered)
        return;
    requestProviderState();
}

void GpsManager::onServiceRegistered(const QString &service)
{
    if (service != QLatin1String(kService) || m_backend != GeoclueBackend)
        return;

    qWarning() << "asteroid-map: Hybris GPS provider appeared";
    if (m_active)
        start();
}

void GpsManager::onServiceUnregistered(const QString &service)
{
    if (service != QLatin1String(kService) || m_backend != GeoclueBackend)
        return;

    qWarning() << "asteroid-map: Hybris GPS provider disappeared";
    m_registered = false;
    setAvailable(false);
    setErrorString(tr("GPS provider is not running"));
    updateStatusFromState();
}

void GpsManager::onCoreServiceRegistered(const QString &service)
{
    if (service != QLatin1String(kCoreService) || m_backend == GpsCoreBackend)
        return;

    qWarning() << "asteroid-map: gpscore service appeared; switching backend";
    switchBackend(GpsCoreBackend);
}

void GpsManager::onCoreServiceUnregistered(const QString &service)
{
    if (service != QLatin1String(kCoreService) || m_backend != GpsCoreBackend)
        return;

    qWarning() << "asteroid-map: gpscore service disappeared; falling back to Geoclue";
    setErrorString(tr("gpscore service is not running"));
    switchBackend(GeoclueBackend);
}

void GpsManager::onAddReferenceFinished(QDBusPendingCallWatcher *watcher)
{
    if (m_backend != GeoclueBackend)
        return;

    if (watcher->isError()) {
        qWarning() << "asteroid-map: AddReference failed:" << watcher->error().message();
        setAvailable(false);
        setErrorString(tr("GPS provider is not available"));
        updateStatusFromState();
        return;
    }

    m_registered = true;
    setAvailable(true);
    setErrorString(QString());

    QVariantMap options;
    options.insert(QStringLiteral("UpdateInterval"), kUpdateIntervalMs);
    callProvider(QString::fromLatin1(kGeoclueIface), QStringLiteral("SetOptions"),
                 QList<QVariant>() << QVariant(options));

    requestProviderState();
    updateStatusFromState();
}

void GpsManager::onGetStatusFinished(QDBusPendingCallWatcher *watcher)
{
    if (m_backend != GeoclueBackend || watcher->isError())
        return;

    const QVariantList arguments = watcher->reply().arguments();
    if (arguments.isEmpty())
        return;

    applyProviderStatus(arguments.first().toInt());
}

void GpsManager::onGetPositionFinished(QDBusPendingCallWatcher *watcher)
{
    if (m_backend != GeoclueBackend || watcher->isError())
        return;
    applyPositionMessage(watcher->reply().arguments());
}

void GpsManager::onGetVelocityFinished(QDBusPendingCallWatcher *watcher)
{
    if (m_backend != GeoclueBackend || watcher->isError())
        return;
    applyVelocityMessage(watcher->reply().arguments());
}

void GpsManager::onGetSatelliteFinished(QDBusPendingCallWatcher *watcher)
{
    if (m_backend != GeoclueBackend || watcher->isError())
        return;
    applySatelliteMessage(watcher->reply().arguments());
}

void GpsManager::onPositionMessage(const QDBusMessage &message)
{
    if (m_backend == GeoclueBackend)
        applyPositionMessage(message.arguments());
}

void GpsManager::onVelocityMessage(const QDBusMessage &message)
{
    if (m_backend == GeoclueBackend)
        applyVelocityMessage(message.arguments());
}

void GpsManager::onSatelliteMessage(const QDBusMessage &message)
{
    if (m_backend == GeoclueBackend)
        applySatelliteMessage(message.arguments());
}

void GpsManager::onStatusMessage(const QDBusMessage &message)
{
    if (m_backend != GeoclueBackend)
        return;

    const QVariantList arguments = message.arguments();
    if (arguments.isEmpty())
        return;
    applyProviderStatus(arguments.first().toInt());
}

void GpsManager::onCoreStartFinished(QDBusPendingCallWatcher *watcher)
{
    if (m_backend != GpsCoreBackend)
        return;

    m_coreStartPending = false;
    if (watcher->isError()) {
        qWarning() << "asteroid-map: gpscore Start failed:" << watcher->error().message();
        setAvailable(false);
        setErrorString(tr("GPS service failed to start"));
        updateStatusFromState();
        return;
    }

    m_registered = true;
    setAvailable(true);
    setErrorString(QString());
    requestProviderState();
    updateStatusFromState();
}

void GpsManager::onCoreGetStatusFinished(QDBusPendingCallWatcher *watcher)
{
    if (m_backend != GpsCoreBackend || watcher->isError())
        return;

    const QVariantList arguments = watcher->reply().arguments();
    if (arguments.isEmpty())
        return;
    applyProviderStatus(arguments.first().toInt());
}

void GpsManager::onCoreGetPositionFinished(QDBusPendingCallWatcher *watcher)
{
    if (m_backend != GpsCoreBackend || watcher->isError())
        return;

    const QVariantList arguments = watcher->reply().arguments();
    if (arguments.isEmpty())
        return;
    applyCorePosition(toVariantMap(arguments.first()));
}

void GpsManager::onCoreGetSatellitesFinished(QDBusPendingCallWatcher *watcher)
{
    if (m_backend != GpsCoreBackend || watcher->isError())
        return;

    const QVariantList arguments = watcher->reply().arguments();
    if (arguments.isEmpty())
        return;
    applyCoreSatellites(toVariantList(arguments.first()));
}

void GpsManager::onCoreStatusMessage(const QDBusMessage &message)
{
    if (m_backend != GpsCoreBackend)
        return;

    const QVariantList arguments = message.arguments();
    if (arguments.isEmpty())
        return;
    applyProviderStatus(arguments.first().toInt());
}

void GpsManager::onCorePositionMessage(const QDBusMessage &message)
{
    if (m_backend != GpsCoreBackend)
        return;

    const QVariantList arguments = message.arguments();
    if (arguments.isEmpty())
        return;
    applyCorePosition(toVariantMap(arguments.first()));
}

void GpsManager::onCoreSatellitesMessage(const QDBusMessage &message)
{
    if (m_backend != GpsCoreBackend)
        return;

    const QVariantList arguments = message.arguments();
    if (arguments.size() < 3)
        return;
    applyCoreSatellites(toVariantList(arguments.at(2)));
}

void GpsManager::applyProviderStatus(int status)
{
    m_providerStatus = status;

    switch (status) {
    case ProviderError:
        setAvailable(false);
        setErrorString(tr("GPS module error"));
        break;
    case ProviderUnavailable:
        setAvailable(false);
        setErrorString(tr("Location services are disabled"));
        break;
    case ProviderAcquiring:
        setAvailable(true);
        setErrorString(QString());
        break;
    case ProviderAvailable:
        setAvailable(true);
        setErrorString(QString());
        break;
    default:
        setAvailable(true);
        break;
    }

    updateStatusFromState();
}

void GpsManager::applyCorePosition(const QVariantMap &position)
{
    bool latitudeOk = false;
    bool longitudeOk = false;
    const double latitude = position.value(QStringLiteral("latitude")).toDouble(&latitudeOk);
    const double longitude = position.value(QStringLiteral("longitude")).toDouble(&longitudeOk);
    if (!latitudeOk || !longitudeOk || !qIsFinite(latitude) || !qIsFinite(longitude))
        return;

    m_latitude = latitude;
    m_longitude = longitude;
    m_hasCoordinate = true;

    const bool hasAltitude = position.value(QStringLiteral("hasAltitude")).toBool()
                             && position.contains(QStringLiteral("altitude"));
    const double altitude = position.value(QStringLiteral("altitude")).toDouble();
    m_hasAltitude = hasAltitude && qIsFinite(altitude);
    m_altitude = m_hasAltitude ? altitude : 0.0;

    const bool hasSpeed = position.value(QStringLiteral("hasSpeed")).toBool()
                          && position.contains(QStringLiteral("speed"));
    const double speed = position.value(QStringLiteral("speed")).toDouble();
    m_hasSpeed = hasSpeed && qIsFinite(speed);
    m_speed = m_hasSpeed ? speed : 0.0;

    const bool hasAccuracy = position.value(QStringLiteral("hasAccuracy")).toBool()
                             && position.contains(QStringLiteral("accuracy"));
    const double accuracy = position.value(QStringLiteral("accuracy")).toDouble();
    m_hasAccuracy = hasAccuracy && qIsFinite(accuracy) && accuracy > 0.0;
    m_horizontalAccuracy = m_hasAccuracy ? accuracy : 0.0;
    m_verticalAccuracy = 0.0;

    bool timestampOk = false;
    const qlonglong timestamp =
        position.value(QStringLiteral("timestamp")).toLongLong(&timestampOk);
    m_fixTimestampMs = timestampOk && timestamp > 0
                           ? timestamp
                           : QDateTime::currentMSecsSinceEpoch();

    setAvailable(true);
    setErrorString(QString());
    updateHasFix();
    emit positionChanged();
    updateStatusFromState();
}

void GpsManager::applyCoreSatellites(const QVariantList &satellites)
{
    QVariantList normalized;
    normalized.reserve(satellites.size());
    int inUse = 0;

    for (const QVariant &entry : satellites) {
        const QVariantMap source = toVariantMap(entry);
        if (source.isEmpty())
            continue;

        bool prnOk = false;
        const int prn = source.value(QStringLiteral("prn")).toInt(&prnOk);
        if (!prnOk)
            continue;

        const bool used = source.value(QStringLiteral("used"),
                                       source.value(QStringLiteral("inUse"))).toBool();
        QVariantMap satellite;
        satellite.insert(QStringLiteral("prn"), prn);
        satellite.insert(QStringLiteral("elevation"), source.value(QStringLiteral("elevation")).toInt());
        satellite.insert(QStringLiteral("azimuth"), source.value(QStringLiteral("azimuth")).toInt());
        satellite.insert(QStringLiteral("snr"), source.value(QStringLiteral("snr")).toInt());
        satellite.insert(QStringLiteral("inUse"), used);
        normalized.append(satellite);
        if (used)
            ++inUse;
    }

    if (m_satellitesInUse != inUse || m_satellitesInView != normalized.size()
        || m_satellites != normalized) {
        m_satellitesInUse = inUse;
        m_satellitesInView = normalized.size();
        m_satellites = normalized;
        emit satellitesChanged();
    }

    setAvailable(true);
    setErrorString(QString());
    updateStatusFromState();
}

void GpsManager::applyPositionMessage(const QList<QVariant> &arguments)
{
    if (arguments.size() < 6)
        return;

    const int fields = arguments.at(0).toInt();
    if (!(fields & LatitudePresent) || !(fields & LongitudePresent))
        return;

    const double latitude = arguments.at(2).toDouble();
    const double longitude = arguments.at(3).toDouble();
    if (!qIsFinite(latitude) || !qIsFinite(longitude))
        return;

    const int timestamp = arguments.at(1).toInt();
    const bool hasAltitude = (fields & AltitudePresent) != 0;
    const double altitude = arguments.at(4).toDouble();
    const Accuracy accuracy = readAccuracy(arguments.at(5));

    m_latitude = latitude;
    m_longitude = longitude;
    m_hasCoordinate = true;
    m_hasAltitude = hasAltitude && qIsFinite(altitude);
    m_altitude = m_hasAltitude ? altitude : 0.0;
    m_fixTimestampMs = qint64(timestamp) * 1000;

    m_hasAccuracy = qIsFinite(accuracy.horizontal) && accuracy.horizontal > 0.0;
    m_horizontalAccuracy = m_hasAccuracy ? accuracy.horizontal : 0.0;
    m_verticalAccuracy = qIsFinite(accuracy.vertical) && accuracy.vertical > 0.0
                             ? accuracy.vertical
                             : 0.0;

    setAvailable(true);
    setErrorString(QString());
    updateHasFix();
    emit positionChanged();
    updateStatusFromState();
}

void GpsManager::applyVelocityMessage(const QList<QVariant> &arguments)
{
    if (arguments.size() < 5)
        return;

    const int fields = arguments.at(0).toInt();
    bool changed = false;

    if (fields & SpeedPresent) {
        const double speedInKnots = arguments.at(2).toDouble();
        if (qIsFinite(speedInKnots)) {
            const double speed = speedInKnots * KnotsToMetresPerSecond;
            if (!qFuzzyCompare(m_speed, speed)) {
                m_speed = speed;
                changed = true;
            }
            m_hasSpeed = true;
        }
    }

    if (changed) {
        setAvailable(true);
        emit positionChanged();
        updateStatusFromState();
    }
}

void GpsManager::applySatelliteMessage(const QList<QVariant> &arguments)
{
    if (arguments.size() < 5)
        return;

    const int satellitesInUse = arguments.at(1).toInt();
    const int satellitesInView = arguments.at(2).toInt();
    const QList<int> usedPrns = readIntArray(arguments.at(3));
    const QList<SatelliteInfo> infos = readSatelliteArray(arguments.at(4));

    QVariantList satellites;
    satellites.reserve(infos.size());
    for (const SatelliteInfo &info : infos) {
        QVariantMap satellite;
        satellite.insert(QStringLiteral("prn"), info.prn);
        satellite.insert(QStringLiteral("elevation"), info.elevation);
        satellite.insert(QStringLiteral("azimuth"), info.azimuth);
        satellite.insert(QStringLiteral("snr"), info.snr);
        satellite.insert(QStringLiteral("inUse"), usedPrns.contains(info.prn));
        satellites.append(satellite);
    }

    if (m_satellitesInUse != satellitesInUse || m_satellitesInView != satellitesInView
        || m_satellites != satellites) {
        m_satellitesInUse = satellitesInUse;
        m_satellitesInView = satellitesInView;
        m_satellites = satellites;
        emit satellitesChanged();
    }

    setAvailable(true);
    updateStatusFromState();
}

void GpsManager::setStatus(const QString &status)
{
    if (m_status == status)
        return;
    m_status = status;
    emit statusChanged();
}

void GpsManager::setErrorString(const QString &error)
{
    if (m_errorString == error)
        return;
    m_errorString = error;
    emit errorStringChanged();
}

void GpsManager::setAvailable(bool available)
{
    if (m_available == available)
        return;
    m_available = available;
    emit availableChanged();
}

void GpsManager::setActive(bool active)
{
    if (m_active == active)
        return;
    m_active = active;
    emit activeChanged();
}

void GpsManager::updateHasFix()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 age = now - m_fixTimestampMs;
    const bool fresh = m_hasCoordinate && m_fixTimestampMs > 0
                       && age >= -kClockSkewToleranceMs && age <= kFixStaleMs;

    if (m_hasFix == fresh)
        return;

    m_hasFix = fresh;
    emit hasFixChanged();

    if (!fresh && m_errorString.isEmpty())
        setErrorString(tr("GPS signal lost"));
}

void GpsManager::updateStatusFromState()
{
    if (!m_active) {
        setStatus(tr("GPS disabled"));
        return;
    }

    if (!m_available) {
        setStatus(m_errorString.isEmpty() ? tr("GPS disabled") : m_errorString);
        return;
    }

    if (m_providerStatus == ProviderError) {
        setStatus(tr("GPS error"));
        return;
    }

    if (m_hasFix)
        setStatus(tr("Fix • %1 sat").arg(m_satellitesInUse));
    else if (m_active)
        setStatus(tr("Searching • %1 sat").arg(m_satellitesInUse));
    else
        setStatus(tr("GPS ready"));
}

void GpsManager::beginBlankingPause()
{
    refreshBlankingPause();
    if (!m_blankingTimer.isActive())
        m_blankingTimer.start();
}

void GpsManager::cancelBlankingPause()
{
    m_blankingTimer.stop();
    QDBusMessage message = QDBusMessage::createMethodCall(
        QString::fromLatin1(kMceService),
        QString::fromLatin1(kMceRequestPath),
        QString::fromLatin1(kMceRequestIface),
        QString::fromLatin1(kMceCancelBlank));
    QDBusConnection::systemBus().call(message, QDBus::NoBlock);
}

void GpsManager::refreshBlankingPause()
{
    QDBusMessage message = QDBusMessage::createMethodCall(
        QString::fromLatin1(kMceService),
        QString::fromLatin1(kMceRequestPath),
        QString::fromLatin1(kMceRequestIface),
        QString::fromLatin1(kMcePreventBlank));
    QDBusConnection::systemBus().call(message, QDBus::NoBlock);
}
