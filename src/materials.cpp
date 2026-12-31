#include "materials.h"
#include "instances.h"
#include "stats.h"
#include "util.h"
#include "worlds.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QPointer>
#include <QRegularExpression>
#include <QSet>
#include <QThreadPool>
#include <QtEndian>
#include <algorithm>
#include <cmath>

static QString store() { return Util::path(QStringLiteral("materials.json")); }

void Materials::item(const QString &block, const QMap<QString, QString> &state, qint64 times, Counts &into)
{
    const bool own = block.startsWith(QLatin1String("minecraft:")) || !block.contains(u':');
    QString b = own ? block.section(u':', -1) : block;
    // Things in two blocks are placed once: doors and tall plants from below, beds from the foot.
    if (state.value(QStringLiteral("half")) == QLatin1String("upper") || (b.endsWith(QLatin1String("_bed")) && state.value(QStringLiteral("part")) == QLatin1String("head"))) return;
    if (!own) { into[b] += times * (state.value(QStringLiteral("type")) == QLatin1String("double") && b.endsWith(QLatin1String("_slab")) ? 2 : 1); return; }
    static const QSet<QString> nothing{ "air", "cave_air", "void_air", "structure_void", "piston_head", "moving_piston", "nether_portal", "end_portal", "end_gateway", "bubble_column", "fire", "soul_fire",
                                        "frosted_ice", "big_dripleaf_stem", "cave_vines_plant" };
    static const QHash<QString, QString> other{ { "redstone_wire", "redstone" }, { "tripwire", "string" }, { "cocoa", "cocoa_beans" }, { "carrots", "carrot" }, { "potatoes", "potato" }, { "beetroots", "beetroot_seeds" }, { "wheat", "wheat_seeds" },
        { "melon_stem", "melon_seeds" }, { "attached_melon_stem", "melon_seeds" }, { "pumpkin_stem", "pumpkin_seeds" }, { "attached_pumpkin_stem", "pumpkin_seeds" }, { "sweet_berry_bush", "sweet_berries" }, { "cave_vines", "glow_berries" },
        { "bamboo_sapling", "bamboo" }, { "torchflower_crop", "torchflower_seeds" }, { "pitcher_crop", "pitcher_pod" }, { "powder_snow", "powder_snow_bucket" }, { "farmland", "dirt" }, { "dirt_path", "dirt" },
        { "water_cauldron", "cauldron" }, { "lava_cauldron", "cauldron" }, { "powder_snow_cauldron", "cauldron" }, { "wall_torch", "torch" },
        { "kelp_plant", "kelp" }, { "twisting_vines_plant", "twisting_vines" }, { "weeping_vines_plant", "weeping_vines" } };
    if (other.contains(b)) b = other.value(b);
    else if (nothing.contains(b)) return;
    if (b == QLatin1String("water") || b == QLatin1String("lava")) {
        if (state.value(QStringLiteral("level"), QStringLiteral("0")) != QLatin1String("0")) return; // it flows there by itself
        into[b + QStringLiteral("_bucket")] += times;
        return;
    }
    if (b.startsWith(QLatin1String("potted_"))) {
        into[QStringLiteral("flower_pot")] += times;
        b = b.mid(7);
        if (b == QLatin1String("azalea_bush")) b = QStringLiteral("azalea");
        else if (b == QLatin1String("flowering_azalea_bush")) b = QStringLiteral("flowering_azalea");
    } else if (b.endsWith(QLatin1String("candle_cake"))) {
        into[QStringLiteral("cake")] += times;
        b.chop(5);
    }
    static const QRegularExpression wall(QStringLiteral("_wall_(torch|sign|hanging_sign|banner|head|skull|fan)$"));
    b.replace(wall, QStringLiteral("_\\1"));
    // Several of one thing in the same block
    if (b.endsWith(QLatin1String("_slab")) && state.value(QStringLiteral("type")) == QLatin1String("double")) times *= 2;
    for (const char *k : { "layers", "candles", "pickles", "eggs", "flower_amount", "segment_amount" })
        if (const int n = state.value(QLatin1String(k)).toInt(); n > 1) times *= n;
    into[b] += times;
}

int Materials::stack(const QString &i)
{
    if (i.endsWith(QLatin1String("_bed")) || i == QLatin1String("cake") || i.endsWith(QLatin1String("shulker_box")) || i.endsWith(QLatin1String("_bucket"))) return 1;
    return i.endsWith(QLatin1String("_sign")) || i.endsWith(QLatin1String("_banner")) ? 16 : 64;
}

QString Materials::amount(qint64 n, int per)
{
    if (per <= 1 || n < per) return QString::number(n);
    const qint64 box = 27 * per, boxes = n / box, stacks = n % box / per, rest = n % per;
    QStringList out;
    if (boxes) out << (boxes == 1 ? tr("1 shulker box") : tr("%1 shulker boxes").arg(boxes));
    if (stacks) out << (stacks == 1 ? tr("1 stack") : tr("%1 stacks").arg(stacks));
    if (rest) out << QString::number(rest);
    return out.join(QStringLiteral(" + "));
}

// "minecraft:oak_door[half=lower,open=false]"
static void split(const QString &s, QString &name, QMap<QString, QString> &state)
{
    name = s.section(u'[', 0, 0);
    for (const QString &p : s.section(u'[', 1).chopped(s.contains(u'[') ? 1 : 0).split(u',', Qt::SkipEmptyParts)) state.insert(p.section(u'=', 0, 0), p.section(u'=', 1));
}

Materials::Counts Materials::read(const QString &path, QString *error)
{
    Counts out;
    const QString tooOdd = tr("This file couldn't be read.");
    if (path.endsWith(QLatin1String(".schematic"), Qt::CaseInsensitive)) { *error = tr("Schematics from before Minecraft 1.13 have numbers instead of block names, which Louhos can't read."); return out; }
    constexpr qsizetype most = 512 * 1024 * 1024;
    const QByteArray data = Worlds::gunzip(path, most); // the lists below point into it
    if (data.size() >= most) { *error = tr("This schematic is too big to count."); return out; }
    bool ok = false;
    QVariantMap n = Worlds::readNbtRaw(data, &ok, { QStringLiteral("TileEntities"), QStringLiteral("BlockEntities"), QStringLiteral("Entities"), QStringLiteral("entities"), QStringLiteral("PendingBlockTicks"), QStringLiteral("PendingFluidTicks"), QStringLiteral("PreviewImageData"), QStringLiteral("Biomes"), QStringLiteral("BiomeData") });
    if (!ok) { *error = tooOdd; return out; }
    struct Kind { QString name; QMap<QString, QString> state; qint64 count = 0; };
    const auto kind = [](const QVariantMap &m) {
        Kind k{ m.value(QStringLiteral("Name")).toString(), {}, 0 };
        const QVariantMap p = m.value(QStringLiteral("Properties")).toMap();
        for (auto it = p.cbegin(); it != p.cend(); ++it) k.state.insert(it.key(), it.value().toString());
        return k;
    };
    const auto add = [&out](const QVector<Kind> &kinds) { for (const Kind &k : kinds) if (k.count > 0 && !k.name.isEmpty()) item(k.name, k.state, k.count, out); };

    if (n.contains(QStringLiteral("Regions"))) { // Litematica
        const QVariantMap regions = n.value(QStringLiteral("Regions")).toMap();
        for (const QVariant &v : regions) {
            const QVariantMap r = v.toMap(), size = r.value(QStringLiteral("Size")).toMap();
            QVector<Kind> kinds;
            for (const QVariant &p : r.value(QStringLiteral("BlockStatePalette")).toList()) kinds << kind(p.toMap());
            const QByteArray longs = r.value(QStringLiteral("BlockStates")).toByteArray();
            quint64 blocks = 1;
            for (const char *k : { "x", "y", "z" }) blocks *= quint64(qAbs(size.value(QLatin1String(k)).toLongLong())); // sizes can go backwards
            int bits = 2;
            while ((1 << bits) < kinds.size()) ++bits;
            if (kinds.isEmpty() || blocks > quint64(longs.size()) * 8 / quint64(bits)) { *error = tooOdd; return {}; }
            const char *d = longs.constData();
            const quint64 mask = (1ULL << bits) - 1;
            for (quint64 i = 0; i < blocks; ++i) { // packed without gaps, so one can be in two numbers
                const quint64 bit = i * quint64(bits), at = bit / 64;
                const int from = int(bit % 64);
                quint64 id = qFromBigEndian<quint64>(d + at * 8) >> from;
                if (from + bits > 64) id |= qFromBigEndian<quint64>(d + (at + 1) * 8) << (64 - from);
                id &= mask;
                if (id < quint64(kinds.size())) ++kinds[qsizetype(id)].count;
            }
            add(kinds);
        }
    } else if (n.contains(QStringLiteral("blocks")) && (n.contains(QStringLiteral("palette")) || n.contains(QStringLiteral("palettes")))) { // Minecraft's structures, and Create
        QVector<Kind> kinds;
        const QVariantList names = n.contains(QStringLiteral("palette")) ? n.value(QStringLiteral("palette")).toList() : n.value(QStringLiteral("palettes")).toList().value(0).toList();
        for (const QVariant &p : names) kinds << kind(p.toMap());
        for (const QVariant &b : n.value(QStringLiteral("blocks")).toList())
            if (const int id = b.toMap().value(QStringLiteral("state"), -1).toInt(); id >= 0 && id < kinds.size()) ++kinds[id].count;
        add(kinds);
    } else { // Sponge's, from WorldEdit
        if (n.contains(QStringLiteral("Schematic"))) n = n.value(QStringLiteral("Schematic")).toMap();
        const QVariantMap third = n.value(QStringLiteral("Blocks")).toMap(), palette = (third.isEmpty() ? n : third).value(QStringLiteral("Palette")).toMap();
        const QByteArray d = third.isEmpty() ? n.value(QStringLiteral("BlockData")).toByteArray() : third.value(QStringLiteral("Data")).toByteArray();
        if (palette.isEmpty() || d.isEmpty()) { *error = tooOdd; return {}; }
        QHash<quint32, Kind> kinds;
        for (auto it = palette.cbegin(); it != palette.cend(); ++it) { Kind k; split(it.key(), k.name, k.state); kinds.insert(quint32(it.value().toInt()), k); }
        QVector<qint64> counts;
        quint32 id = 0;
        int shift = 0;
        for (const char c : d) {
            id |= quint32(quint8(c) & 0x7f) << shift;
            if (quint8(c) & 0x80) { shift += 7; if (shift > 28) { *error = tooOdd; return {}; } continue; }
            if (id < 1000000) { if (counts.size() <= qsizetype(id)) counts.resize(qsizetype(id) + 1); ++counts[qsizetype(id)]; }
            id = 0;
            shift = 0;
        }
        for (qsizetype i = 0; i < counts.size(); ++i) if (counts.at(i) > 0 && kinds.contains(quint32(i))) kinds[quint32(i)].count = counts.at(i);
        add(kinds.values().toVector());
    }
    return out;
}

int Materials::gathered() const { return int(std::count_if(m_rows.cbegin(), m_rows.cend(), [](const QVariant &r) { return r.toMap().value(QStringLiteral("done")).toBool(); })); }

void Materials::close()
{
    ++m_gen;
    m_busy = false;
    m_rows.clear();
    m_error.clear();
    m_key.clear();
    emit changed();
}

void Materials::look(const QString &instance, const QString &file)
{
    close();
    const Instance *i = m_store->find(instance);
    const QString path = i ? Util::safeJoin(i->gameDir() + QStringLiteral("/schematics"), file) : QString();
    if (path.isEmpty()) return;
    m_name = QFileInfo(path).completeBaseName();
    m_busy = true;
    emit changed();
    QPointer<Materials> self(this);
    QThreadPool::globalInstance()->start([self, path, gen = m_gen] {
        QString error;
        const Counts c = read(path, &error);
        const QString key = Util::sha1OfFile(path);
        QMetaObject::invokeMethod(qApp, [self, gen, c, error, key] {
            if (!self || self->m_gen != gen) return;
            self->m_busy = false;
            self->m_error = error;
            self->m_key = key;
            QSet<QString> done;
            for (const QJsonValue &v : Util::readJson(store()).value(key).toArray()) done.insert(v.toString());
            QStringList ids = c.keys();
            std::stable_sort(ids.begin(), ids.end(), [&c](const QString &a, const QString &b) { return c.value(a) > c.value(b); });
            for (const QString &id : std::as_const(ids))
                self->m_rows << QVariantMap{ { "id", id }, { "name", Stats::title(id) }, { "count", c.value(id) }, { "stack", amount(c.value(id), stack(id)) }, { "done", done.contains(id) } };
            emit self->changed();
        }, Qt::QueuedConnection);
    });
}

void Materials::keep()
{
    QJsonObject all = Util::readJson(store());
    QJsonArray done;
    for (const QVariant &r : std::as_const(m_rows)) if (r.toMap().value(QStringLiteral("done")).toBool()) done << r.toMap().value(QStringLiteral("id")).toString();
    if (done.isEmpty()) all.remove(m_key);
    else all.insert(m_key, done);
    Util::writeJson(store(), all);
    emit changed();
}

void Materials::setDone(const QString &id, bool done)
{
    for (QVariant &r : m_rows) {
        QVariantMap m = r.toMap();
        if (m.value(QStringLiteral("id")) != id) continue;
        m.insert(QStringLiteral("done"), done);
        r = m;
    }
    keep();
}

void Materials::clear()
{
    for (QVariant &r : m_rows) { QVariantMap m = r.toMap(); m.insert(QStringLiteral("done"), false); r = m; }
    keep();
}

QString Materials::text() const
{
    QString out = m_name + QStringLiteral("\n\n");
    for (const QVariant &r : m_rows) {
        const QVariantMap m = r.toMap();
        const QString n = QString::number(m.value(QStringLiteral("count")).toLongLong()), s = m.value(QStringLiteral("stack")).toString();
        out += (m.value(QStringLiteral("done")).toBool() ? QStringLiteral("[x] ") : QStringLiteral("[ ] ")) + n + u' ' + m.value(QStringLiteral("name")).toString() + (s == n ? QString() : QStringLiteral(" (%1)").arg(s)) + u'\n';
    }
    return out;
}
