#include "EntryDiff.h"

#include "core/AutoTypeAssociations.h"
#include "core/CustomData.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttachments.h"
#include "core/EntryAttributes.h"
#include "core/Group.h"
#include "core/Metadata.h"

#include <QCryptographicHash>
#include <QLocale>

namespace kpmerge
{
    namespace
    {
        QString iconText(const Database* db, int number, const QUuid& uuid)
        {
            if (uuid.isNull()) {
                return QStringLiteral("built-in icon #%1").arg(number);
            }
            if (db && db->metadata()->hasCustomIcon(uuid)) {
                const auto name = db->metadata()->customIcon(uuid).name;
                if (!name.isEmpty()) {
                    return QStringLiteral("custom icon \"%1\"").arg(name);
                }
            } else if (db) {
                return QStringLiteral("custom icon (missing in this database)");
            }
            return QStringLiteral("custom icon");
        }

        QString expiryText(const TimeInfo& info)
        {
            return info.expires() ? formatTime(info.expiryTime()) : QStringLiteral("never");
        }

        QString attachmentText(const QByteArray& data)
        {
            const auto hash = QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex().left(12);
            return QStringLiteral("%1, sha256 %2…").arg(QLocale().formattedDataSize(data.size()), QString::fromLatin1(hash));
        }

        QString autoTypeText(const Entry* e)
        {
            QStringList parts;
            parts << (e->autoTypeEnabled() ? QStringLiteral("enabled") : QStringLiteral("disabled"));
            if (!e->defaultAutoTypeSequence().isEmpty()) {
                parts << QStringLiteral("sequence %1").arg(e->defaultAutoTypeSequence());
            }
            const auto* assoc = e->autoTypeAssociations();
            QStringList windows;
            for (int i = 0; i < assoc->size(); ++i) {
                windows << assoc->get(i).window;
            }
            if (!windows.isEmpty()) {
                parts << QStringLiteral("windows: %1").arg(windows.join(QStringLiteral(", ")));
            }
            return parts.join(QStringLiteral("; "));
        }

        QString customDataText(const CustomData* data, const QString& key)
        {
            return data->contains(key) ? data->value(key) : QString();
        }

        void addIfDifferent(QList<FieldDiff>& out, const QString& field, const QString& current, const QString& incoming, bool secret = false)
        {
            if (current != incoming) {
                out.append({field, current, incoming, secret});
            }
        }

        // Union of keys in insertion order: current's first, then incoming-only.
        QStringList unionKeys(const QStringList& current, const QStringList& incoming)
        {
            QStringList keys = current;
            for (const auto& key : incoming) {
                if (!keys.contains(key)) {
                    keys << key;
                }
            }
            return keys;
        }

        // Entry fields as (field, value, secret) rows, comparable between two entries.
        struct Row
        {
            QString field;
            QString value;
            bool secret;
        };

        QList<Row> entryRows(const Entry* e)
        {
            QList<Row> rows;
            const auto* attrs = e->attributes();
            rows << Row{QStringLiteral("Title"), e->title(), false};
            rows << Row{QStringLiteral("Username"), e->username(), attrs->isProtected(EntryAttributes::UserNameKey)};
            rows << Row{QStringLiteral("Password"), e->password(), true};
            rows << Row{QStringLiteral("URL"), e->url(), false};
            rows << Row{QStringLiteral("Notes"), e->notes(), attrs->isProtected(EntryAttributes::NotesKey)};
            rows << Row{QStringLiteral("Tags"), e->tags(), false};
            return rows;
        }
    } // namespace

    QString formatTime(const QDateTime& time)
    {
        if (!time.isValid()) {
            return QStringLiteral("(unknown)");
        }
        return time.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    }

    QString groupPath(const Group* group)
    {
        if (!group) {
            return QStringLiteral("(no group)");
        }
        QStringList parts;
        for (auto* g = group; g && g->parentGroup(); g = g->parentGroup()) {
            parts.prepend(g->name());
        }
        return parts.isEmpty() ? QStringLiteral("(top level)") : parts.join(QStringLiteral("/"));
    }

    QString entryLocation(const Entry* entry)
    {
        return groupPath(entry->group());
    }

    QList<FieldDiff> diffEntries(const Entry* current, const Entry* incoming)
    {
        QList<FieldDiff> out;
        const auto rowsCurrent = entryRows(current);
        const auto rowsIncoming = entryRows(incoming);
        for (int i = 0; i < rowsCurrent.size(); ++i) {
            addIfDifferent(out, rowsCurrent[i].field, rowsCurrent[i].value, rowsIncoming[i].value,
                           rowsCurrent[i].secret || rowsIncoming[i].secret);
        }

        const auto* ca = current->attributes();
        const auto* ia = incoming->attributes();
        for (const auto& key : unionKeys(ca->customKeys(), ia->customKeys())) {
            const bool secret = ca->isProtected(key) || ia->isProtected(key);
            const auto cv = ca->contains(key) ? ca->value(key) : QString();
            const auto iv = ia->contains(key) ? ia->value(key) : QString();
            if (cv != iv || ca->contains(key) != ia->contains(key)) {
                out.append({QStringLiteral("Attribute \"%1\"").arg(key),
                            ca->contains(key) ? cv : QStringLiteral("(absent)"),
                            ia->contains(key) ? iv : QStringLiteral("(absent)"),
                            secret && ca->contains(key) && ia->contains(key)});
            }
        }

        const auto* cat = current->attachments();
        const auto* iat = incoming->attachments();
        for (const auto& name : unionKeys(cat->keys(), iat->keys())) {
            const bool inC = cat->hasKey(name);
            const bool inI = iat->hasKey(name);
            const auto cv = inC ? cat->value(name) : QByteArray();
            const auto iv = inI ? iat->value(name) : QByteArray();
            if (inC != inI || cv != iv) {
                out.append({QStringLiteral("Attachment \"%1\"").arg(name),
                            inC ? attachmentText(cv) : QStringLiteral("(absent)"),
                            inI ? attachmentText(iv) : QStringLiteral("(absent)"),
                            false});
            }
        }

        addIfDifferent(out, QStringLiteral("Icon"),
                       iconText(current->database(), current->iconNumber(), current->iconUuid()),
                       iconText(incoming->database(), incoming->iconNumber(), incoming->iconUuid()));
        addIfDifferent(out, QStringLiteral("Foreground color"), current->foregroundColor(), incoming->foregroundColor());
        addIfDifferent(out, QStringLiteral("Background color"), current->backgroundColor(), incoming->backgroundColor());
        addIfDifferent(out, QStringLiteral("Expires"), expiryText(current->timeInfo()), expiryText(incoming->timeInfo()));
        addIfDifferent(out, QStringLiteral("Auto-Type"), autoTypeText(current), autoTypeText(incoming));

        const auto* cd = current->customData();
        const auto* id = incoming->customData();
        for (const auto& key : unionKeys(cd->keys(), id->keys())) {
            if (key == CustomData::LastModified) {
                continue;
            }
            addIfDifferent(out, QStringLiteral("Custom data \"%1\"").arg(key), customDataText(cd, key), customDataText(id, key));
        }
        return out;
    }

    QList<FieldDiff> describeEntry(const Entry* entry, bool asIncoming)
    {
        QList<FieldDiff> out;
        auto add = [&](const QString& field, const QString& value, bool secret = false) {
            if (value.isEmpty()) {
                return;
            }
            out.append(asIncoming ? FieldDiff{field, QString(), value, secret} : FieldDiff{field, value, QString(), secret});
        };
        for (const auto& row : entryRows(entry)) {
            add(row.field, row.value, row.secret);
        }
        const auto* attrs = entry->attributes();
        for (const auto& key : attrs->customKeys()) {
            add(QStringLiteral("Attribute \"%1\"").arg(key), attrs->value(key), attrs->isProtected(key));
        }
        const auto* att = entry->attachments();
        for (const auto& name : att->keys()) {
            add(QStringLiteral("Attachment \"%1\"").arg(name), attachmentText(att->value(name)));
        }
        // Defaults (built-in key icon, never expires, no history) are left out.
        if (entry->iconNumber() != 0 || !entry->iconUuid().isNull()) {
            add(QStringLiteral("Icon"), iconText(entry->database(), entry->iconNumber(), entry->iconUuid()));
        }
        if (entry->timeInfo().expires()) {
            add(QStringLiteral("Expires"), expiryText(entry->timeInfo()));
        }
        add(QStringLiteral("Modified"), formatTime(entry->timeInfo().lastModificationTime()));
        if (!entry->historyItems().isEmpty()) {
            add(QStringLiteral("History"), QStringLiteral("%1 older version(s)").arg(entry->historyItems().size()));
        }
        return out;
    }

    QList<FieldDiff> diffGroups(const Group* current, const Group* incoming)
    {
        QList<FieldDiff> out;
        addIfDifferent(out, QStringLiteral("Name"), current->name(), incoming->name());
        addIfDifferent(out, QStringLiteral("Notes"), current->notes(), incoming->notes());
        addIfDifferent(out, QStringLiteral("Icon"),
                       iconText(current->database(), current->iconNumber(), current->iconUuid()),
                       iconText(incoming->database(), incoming->iconNumber(), incoming->iconUuid()));
        addIfDifferent(out, QStringLiteral("Expires"), expiryText(current->timeInfo()), expiryText(incoming->timeInfo()));
        addIfDifferent(out, QStringLiteral("Modified"),
                       formatTime(current->timeInfo().lastModificationTime()),
                       formatTime(incoming->timeInfo().lastModificationTime()));
        return out;
    }

    QList<FieldDiff> describeGroup(const Group* group, bool asIncoming)
    {
        QList<FieldDiff> out;
        auto add = [&](const QString& field, const QString& value) {
            if (!value.isEmpty()) {
                out.append(asIncoming ? FieldDiff{field, QString(), value, false} : FieldDiff{field, value, QString(), false});
            }
        };
        add(QStringLiteral("Name"), group->name());
        add(QStringLiteral("Notes"), group->notes());
        add(QStringLiteral("Entries"), QString::number(group->entriesRecursive().size()));
        add(QStringLiteral("Subgroups"), QString::number(const_cast<Group*>(group)->groupsRecursive(false).size()));
        return out;
    }
} // namespace kpmerge
