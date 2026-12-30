#include "shots.h"
#include "util.h"
#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QGuiApplication>
#include <QImage>
#include <QLocale>
#include <QMimeData>
#include <QUrl>

Shots::Shots(QObject *parent) : QAbstractListModel(parent)
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(400); // the game may still be writing it
    connect(&m_debounce, &QTimer::timeout, this, &Shots::refresh);
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, &m_debounce, qOverload<>(&QTimer::start));
}

QString Shots::dir() const { return Util::path(QStringLiteral("instances/%1/minecraft/screenshots").arg(m_instance)); }

QVariant Shots::data(const QModelIndex &i, int role) const
{
    return !i.isValid() ? QVariant() : role == Qt::UserRole ? path(i.row()) : role == Qt::UserRole + 1 ? date(i.row()) : QVariant();
}

void Shots::setInstance(const QString &id)
{
    if (id == m_instance) return;
    m_instance = id;
    refresh();
}

void Shots::refresh()
{
    if (!m_watch.directories().isEmpty()) m_watch.removePaths(m_watch.directories());
    QVector<Shot> files;
    if (!m_instance.isEmpty() && QFileInfo(dir()).isDir()) {
        m_watch.addPath(dir());
        for (const QFileInfo &f : QDir(dir()).entryInfoList({ QStringLiteral("*.png"), QStringLiteral("*.jpg") }, QDir::Files, QDir::Time))
            files << Shot{ f.absoluteFilePath(), QLocale(QLocale::English).toString(f.lastModified(), QStringLiteral("d MMM yyyy, HH:mm")) };
    }
    if (files != m_files) {
        beginResetModel();
        m_files = files;
        endResetModel();
    }
    emit loaded();
}

void Shots::copy(int row)
{
    const QImage img(path(row));
    if (img.isNull()) { emit message(tr("That picture couldn't be read."), true); return; }
    auto *m = new QMimeData;
    m->setImageData(img);
    m->setUrls({ QUrl::fromLocalFile(path(row)) }); // for apps that want the file
    QGuiApplication::clipboard()->setMimeData(m);
    emit message(tr("Copied."), false);
}

void Shots::open(int row) { QDesktopServices::openUrl(QUrl::fromLocalFile(path(row))); }

void Shots::trash(int row)
{
    if (path(row).isEmpty()) return;
    if (Util::trash(path(row))) emit message(tr("The screenshot is in the Trash."), false);
    else emit message(tr("Couldn't move it to the Trash."), true);
    refresh();
}

void Shots::openFolder()
{
    QDir().mkpath(dir());
    QDesktopServices::openUrl(QUrl::fromLocalFile(dir()));
}
