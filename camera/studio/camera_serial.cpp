#include "camera_serial.h"
#include <QRegularExpression>
#include <array>
#include <cmath>

namespace studio {

CameraSerial::CameraSerial(QObject *parent) : QObject(parent)
{
    stale_.setSingleShot(true);
    coolerDelay_.setSingleShot(true);
    connect(&stale_, &QTimer::timeout, this, [this] { emit temperatureChanged("温度未更新"); });
    connect(&coolerDelay_, &QTimer::timeout, this, [this] { emit coolerReady(connected()); });
    connect(&port_, &QSerialPort::readyRead, this, &CameraSerial::readTemperature);
    connect(&port_, &QSerialPort::errorOccurred, this, [this](QSerialPort::SerialPortError error) {
        if (error == QSerialPort::NoError || !connected()) return;
        emit message("相机串口：" + port_.errorString());
        if (error == QSerialPort::ResourceError) close();
    });
}

void CameraSerial::open(const QString &name)
{
    if (connected()) close();
    if (name.isEmpty()) {
        emit message("请选择相机串口");
        return;
    }
    port_.setPortName(name);
    port_.setBaudRate(QSerialPort::Baud115200);
    port_.setDataBits(QSerialPort::Data8);
    port_.setParity(QSerialPort::NoParity);
    port_.setStopBits(QSerialPort::OneStop);
    port_.setReadBufferSize(1024);
    if (!port_.open(QIODevice::ReadWrite)) {
        emit message("串口打开失败：" + port_.errorString());
        return;
    }
    port_.setDataTerminalReady(true);
    port_.setRequestToSend(true);
    if (!connected()) return;
    emit connectionChanged(true);
    emit coolerReady(true);
    emit temperatureChanged("等待读数");
    emit message("相机串口已连接 · " + name);
}

void CameraSerial::close()
{
    stale_.stop();
    coolerDelay_.stop();
    pending_.clear();
    if (connected()) port_.close();
    emit connectionChanged(false);
    emit coolerReady(false);
    emit temperatureChanged("— °C");
}

QByteArray CameraSerial::exposurePacket(double milliseconds)
{
    if (!std::isfinite(milliseconds) || milliseconds < 0.020 || milliseconds > 300.0) return {};
    const quint32 value = qRound(milliseconds * 20000.0);
    QByteArray data(1, char(0xcc));
    for (int shift : {24, 16, 8, 0}) data.append(char(value >> shift));
    data.append(char(0xbb));
    return data;
}

QByteArray CameraSerial::settingsPacket(int gain, bool vertical, bool cds)
{
    constexpr std::array<int, 3> gainBits{0x0c, 0x04, 0x00};
    if (gain < 0 || gain >= int(gainBits.size())) return {};
    auto packet = QByteArray::fromHex("aa00c04ebbbb");
    packet[1] = char(gainBits[gain] | (vertical ? 3 : 0) | (cds ? 0x10 : 0));
    return packet;
}

QByteArray CameraSerial::coolerPacket(bool on)
{
    return QByteArray::fromHex(on ? "dd00000000ee" : "dd11111111ee");
}

bool CameraSerial::write(const QByteArray &data, const QString &label)
{
    if (data.isEmpty() || !connected() || port_.write(data) != data.size()) {
        emit message(label + "发送失败，请核对串口和参数");
        return false;
    }
    emit message(label + "命令已发送");
    return true;
}

void CameraSerial::setExposure(double milliseconds)
{
    write(exposurePacket(milliseconds), QString("曝光 %1 ms ").arg(milliseconds));
}

void CameraSerial::configure(int gain, bool vertical, bool cds)
{
    write(settingsPacket(gain, vertical, cds), "增益与读出配置");
}

void CameraSerial::cool(bool on)
{
    if (coolerDelay_.isActive()) return;
    if (write(coolerPacket(on), on ? "开启 TEC " : "关闭 TEC ")) {
        emit coolerReady(false);
        coolerDelay_.start(1000);
    }
}

void CameraSerial::readTemperature()
{
    pending_ = (pending_ + port_.readAll()).right(512);
    int cut = int(pending_.size());
    while (cut && QByteArrayLiteral("0123456789.+-").contains(pending_[cut - 1])) --cut;
    if (!cut) return;
    const QString text = QString::fromLatin1(pending_.left(cut));
    pending_.remove(0, cut);
    static const QRegularExpression number(R"([+-]?\d+(?:\.\d+)?)");
    auto matches = number.globalMatch(text);
    QString last;
    while (matches.hasNext()) last = matches.next().captured();
    if (!last.isEmpty()) {
        emit temperatureChanged(last + " °C");
        stale_.start(3000);
    }
}
} // namespace studio
