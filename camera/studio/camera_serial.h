#pragma once

#include <QSerialPort>
#include <QTimer>

namespace studio {

class CameraSerial final : public QObject {
    Q_OBJECT
public:
    explicit CameraSerial(QObject *parent = nullptr);
    bool connected() const { return port_.isOpen(); }
    void open(const QString &name);
    void close();
    void setExposure(double milliseconds);
    void configure(int gain, bool vertical, bool cds);
    void cool(bool on);

    static QByteArray exposurePacket(double milliseconds);
    static QByteArray settingsPacket(int gain, bool vertical, bool cds);
    static QByteArray coolerPacket(bool on);

signals:
    void connectionChanged(bool connected);
    void temperatureChanged(QString text);
    void message(QString text);
    void coolerReady(bool ready);

private:
    bool write(const QByteArray &data, const QString &label);
    void readTemperature();
    QSerialPort port_;
    QTimer stale_;
    QTimer coolerDelay_;
    QByteArray pending_;
};
} // namespace studio
