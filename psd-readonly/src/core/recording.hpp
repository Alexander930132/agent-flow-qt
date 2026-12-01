#pragma once

#include "core/acquisition.hpp"

#include <QFile>
#include <QJsonObject>

namespace psd {

class LogWriter {
public:
    bool open(const QString& path, const Session& session, QString* error);
    bool append(const Event& event, QString* error);
    bool finish(QString* error, const QString& interruption = {});
    bool isOpen() const { return file_.isOpen(); }

private:
    bool write(const QJsonObject& object, QString* error);
    QFile file_;
    Id count_{};
};

class LogReader {
public:
    enum class Read { EventReady, End, Error };

    bool open(const QString& path, Session& session, QString* error);
    Read next(Event& event, QString* error);
    void close() { file_.close(); }

private:
    std::optional<QJsonObject> read(QString* error);
    QFile file_;
    Id line_{};
    Id count_{};
};

}  // namespace psd
