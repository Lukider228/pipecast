#pragma once

#include <QObject>
#include <QString>

namespace sp {

/// Присмотр за виртуальным микрофоном.
///
/// Сами устройства создаёт PipeWire по конфигу из
/// ~/.config/pipewire/pipewire.conf.d/99-pipecast.conf — приложение их
/// не создаёт и не удаляет. Этот класс только смотрит, всё ли на месте,
/// и умеет поставить конфиг, если его ещё нет.
///
/// Разделение важное: пока Pipecast ничего не создаёт на лету, ему нечего
/// и ломать. Микрофон в Discord не может исчезнуть из-за перезапуска
/// приложения, потому что приложение к его существованию не причастно.
class VirtualMic : public QObject {
    Q_OBJECT

public:
    enum class Status {
        Ready,           ///< и микрофон, и проброс голоса на месте
        NoPassthrough,   ///< микрофон есть, но живой голос в него не идёт
        Missing,         ///< виртуального микрофона нет вообще
        NoPipeWire,      ///< не удалось опросить звуковой сервер
    };
    Q_ENUM(Status)

    explicit VirtualMic(QObject *parent = nullptr);

    /// Опросить текущее состояние. Дешёвая операция, дёргается по таймеру.
    Status check();
    Status lastStatus() const { return m_status; }

    /// Человеческое описание того, что сейчас не так.
    static QString describe(Status status);

    /// Установлен ли конфиг PipeWire.
    static bool configInstalled();
    static QString configPath();

    /// Поставить конфиг и перезапустить PipeWire. Возвращает false и
    /// заполняет error, если что-то пошло не так.
    ///
    /// `realMicSource` — имя настоящего источника (по умолчанию берётся
    /// текущий по умолчанию, у тебя это easyeffects_source, чтобы
    /// сохранилась вся обработка).
    bool install(const QString &realMicSource, QString *error);

    /// Имя источника по умолчанию прямо сейчас.
    static QString defaultSource();

Q_SIGNALS:
    void statusChanged(Status status);

private:
    static QStringList sourceNames();
    static bool passthroughLinked();

    Status m_status = Status::Missing;
};

} // namespace sp
