#pragma once
#include <QObject>
#include <QStringList>
#include <functional>

// The system's file picker, through xdg-desktop-portal.
class FilePicker : public QObject
{
    Q_OBJECT
public:
    // then gets the chosen path, or nothing. Without a portal, unavailable is called instead.
    static void open(const QString &title, bool folder, const QString &filterName, const QStringList &globs,
                     const std::function<void(const QString &path)> &then, const std::function<void()> &unavailable);
private slots:
    void response(uint code, const QVariantMap &results);
private:
    using QObject::QObject;
    std::function<void(const QString &)> m_then;
};
