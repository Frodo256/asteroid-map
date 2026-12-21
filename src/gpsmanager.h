/*
 * Copyright (C) 2026 - AsteroidOS Project
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * Client of the gpscore D-Bus service (with a Geoclue Hybris fallback),
 * shared in spirit with asteroidgps but started on demand by the map app.
 */

#ifndef GPSMANAGER_H
#define GPSMANAGER_H

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

class QDBusMessage;
class QDBusPendingCall;
class QDBusPendingCallWatcher;
class QDBusServiceWatcher;

class GpsManager : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY availableChanged)
    Q_PROPERTY(bool active READ active NOTIFY activeChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(int satellitesInUse READ satellitesInUse NOTIFY satellitesChanged)
    Q_PROPERTY(int satellitesInView READ satellitesInView NOTIFY satellitesChanged)
    Q_PROPERTY(QVariantList satellites READ satellites NOTIFY satellitesChanged)
    Q_PROPERTY(bool hasFix READ hasFix NOTIFY hasFixChanged)
    Q_PROPERTY(double latitude READ latitude NOTIFY positionChanged)
    Q_PROPERTY(double longitude READ longitude NOTIFY positionChanged)
    Q_PROPERTY(double altitude READ altitude NOTIFY positionChanged)
    Q_PROPERTY(double speed READ speed NOTIFY positionChanged)
    Q_PROPERTY(bool hasAltitude READ hasAltitude NOTIFY positionChanged)
    Q_PROPERTY(bool hasSpeed READ hasSpeed NOTIFY positionChanged)
    Q_PROPERTY(bool hasAccuracy READ hasAccuracy NOTIFY positionChanged)
    Q_PROPERTY(double horizontalAccuracy READ horizontalAccuracy NOTIFY positionChanged)
    Q_PROPERTY(double verticalAccuracy READ verticalAccuracy NOTIFY positionChanged)
    Q_PROPERTY(QString errorString READ errorString NOTIFY errorStringChanged)
    Q_PROPERTY(QString backendName READ backendName NOTIFY backendChanged)

public:
    explicit GpsManager(QObject *parent = nullptr);
    ~GpsManager() override;

    bool available() const { return m_available; }
    bool active() const { return m_active; }
    QString status() const { return m_status; }
    int satellitesInUse() const { return m_satellitesInUse; }
    int satellitesInView() const { return m_satellitesInView; }
    QVariantList satellites() const { return m_satellites; }
    bool hasFix() const { return m_hasFix; }
    double latitude() const { return m_latitude; }
    double longitude() const { return m_longitude; }
    double altitude() const { return m_altitude; }
    double speed() const { return m_speed; }
    bool hasAltitude() const { return m_hasAltitude; }
    bool hasSpeed() const { return m_hasSpeed; }
    bool hasAccuracy() const { return m_hasAccuracy; }
    double horizontalAccuracy() const { return m_horizontalAccuracy; }
    double verticalAccuracy() const { return m_verticalAccuracy; }
    QString errorString() const { return m_errorString; }
    QString backendName() const;

    Q_INVOKABLE void start();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void shutdown();
    Q_INVOKABLE void refresh();

signals:
    void availableChanged();
    void activeChanged();
    void statusChanged();
    void satellitesChanged();
    void hasFixChanged();
    void positionChanged();
    void errorStringChanged();
    void backendChanged();

private slots:
    void onPositionMessage(const QDBusMessage &message);
    void onVelocityMessage(const QDBusMessage &message);
    void onSatelliteMessage(const QDBusMessage &message);
    void onStatusMessage(const QDBusMessage &message);
    void onCorePositionMessage(const QDBusMessage &message);
    void onCoreSatellitesMessage(const QDBusMessage &message);
    void onCoreStatusMessage(const QDBusMessage &message);
    void pollProvider();
    void refreshBlankingPause();

    void onServiceRegistered(const QString &service);
    void onServiceUnregistered(const QString &service);
    void onCoreServiceRegistered(const QString &service);
    void onCoreServiceUnregistered(const QString &service);
    void onAddReferenceFinished(QDBusPendingCallWatcher *watcher);
    void onGetStatusFinished(QDBusPendingCallWatcher *watcher);
    void onGetPositionFinished(QDBusPendingCallWatcher *watcher);
    void onGetVelocityFinished(QDBusPendingCallWatcher *watcher);
    void onGetSatelliteFinished(QDBusPendingCallWatcher *watcher);
    void onCoreStartFinished(QDBusPendingCallWatcher *watcher);
    void onCoreGetStatusFinished(QDBusPendingCallWatcher *watcher);
    void onCoreGetPositionFinished(QDBusPendingCallWatcher *watcher);
    void onCoreGetSatellitesFinished(QDBusPendingCallWatcher *watcher);

private:
    enum Backend {
        GeoclueBackend,
        GpsCoreBackend
    };

    void setStatus(const QString &status);
    void setErrorString(const QString &error);
    void setAvailable(bool available);
    void setActive(bool active);
    void updateHasFix();
    void updateStatusFromState();

    void switchBackend(Backend backend);
    void attachBackend();
    void detachBackend();
    void connectProviderSignals();
    void disconnectProviderSignals();
    void connectCoreSignals();
    void disconnectCoreSignals();
    void requestProviderState();
    void applyPositionMessage(const QList<QVariant> &arguments);
    void applyVelocityMessage(const QList<QVariant> &arguments);
    void applySatelliteMessage(const QList<QVariant> &arguments);
    void applyProviderStatus(int status);
    void applyCorePosition(const QVariantMap &position);
    void applyCoreSatellites(const QVariantList &satellites);

    void beginBlankingPause();
    void cancelBlankingPause();

    QDBusPendingCall callCore(const QString &method,
                              const QList<QVariant> &arguments = QList<QVariant>());
    QDBusPendingCallWatcher *watchCall(const QDBusPendingCall &call,
                                       void (GpsManager::*handler)(QDBusPendingCallWatcher *));

    QDBusServiceWatcher *m_serviceWatcher = nullptr;
    QDBusServiceWatcher *m_coreWatcher = nullptr;

    Backend m_backend = GeoclueBackend;
    bool m_coreStartPending = false;

    bool m_available = false;
    bool m_active = false;
    bool m_registered = false;
    int m_providerStatus = 1; // GeoclueStatus: unavailable

    double m_latitude = 0.0;
    double m_longitude = 0.0;
    double m_altitude = 0.0;
    double m_speed = 0.0;
    double m_horizontalAccuracy = 0.0;
    double m_verticalAccuracy = 0.0;
    bool m_hasCoordinate = false;
    bool m_hasAltitude = false;
    bool m_hasSpeed = false;
    bool m_hasAccuracy = false;
    bool m_hasFix = false;
    qint64 m_fixTimestampMs = 0;

    int m_satellitesInUse = 0;
    int m_satellitesInView = 0;
    QVariantList m_satellites;

    QString m_status;
    QString m_errorString;

    QTimer m_blankingTimer;
    QTimer m_pollTimer;
};

#endif // GPSMANAGER_H
