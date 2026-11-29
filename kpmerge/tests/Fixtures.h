// Shared test fixture: two forks of one database with every kind of change kpmerge shows.
#pragma once

#include "MergePlan.h"
#include "MergeSession.h"

#include "core/CustomData.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "crypto/kdf/AesKdf.h"
#include "format/KeePass2Writer.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QBuffer>
#include <QFile>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>

using namespace kpmerge;

namespace fixture
{
    const QString kPassword = QStringLiteral("correct horse battery staple");

    QSharedPointer<CompositeKey> testKey()
    {
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create(kPassword));
        return key;
    }

    QDateTime at(int month, int day = 1)
    {
        return QDateTime(QDate(2026, month, day), QTime(12, 0), QTimeZone::UTC);
    }

    TimeInfo timesAt(const QDateTime& t)
    {
        TimeInfo info;
        info.setCreationTime(t);
        info.setLastModificationTime(t);
        info.setLastAccessTime(t);
        info.setLocationChanged(t);
        return info;
    }

    Group* addGroup(Group* parent, const QString& name, const QDateTime& t)
    {
        auto* g = new Group();
        g->setUpdateTimeinfo(false);
        g->setUuid(QUuid::createUuid());
        g->setName(name);
        g->setTimeInfo(timesAt(t));
        g->setParent(parent, -1, false);
        return g;
    }

    Entry* addEntry(Group* group, const QString& title, const QString& user, const QString& password, const QDateTime& t)
    {
        auto* e = new Entry();
        e->setUpdateTimeinfo(false);
        e->setUuid(QUuid::createUuid());
        e->setTitle(title);
        e->setUsername(user);
        e->setPassword(password);
        e->setTimeInfo(timesAt(t));
        e->setGroup(group, false);
        return e;
    }

    Entry* findEntry(Database* db, const QString& title)
    {
        for (auto* e : db->rootGroup()->entriesRecursive(false)) {
            if (e->title() == title) {
                return e;
            }
        }
        return nullptr;
    }

    Group* findGroup(Database* db, const QString& name)
    {
        for (auto* g : db->rootGroup()->groupsRecursive(true)) {
            if (g->name() == name) {
                return g;
            }
        }
        return nullptr;
    }

    // Edit an entry the way KeePassXC does: old version into history, new modification time.
    template <typename F> void modifyEntry(Entry* e, const QDateTime& t, F&& edit)
    {
        e->setUpdateTimeinfo(false);
        e->addHistoryItem(e->clone(Entry::CloneNoFlags));
        edit(e);
        TimeInfo info = e->timeInfo();
        info.setLastModificationTime(t);
        e->setTimeInfo(info);
    }

    void moveEntry(Entry* e, Group* to, const QDateTime& t)
    {
        e->setUpdateTimeinfo(false);
        e->setGroup(to); // tracks the previous parent group, like a move in KeePassXC
        TimeInfo info = e->timeInfo();
        info.setLocationChanged(t);
        e->setTimeInfo(info);
    }

    QByteArray serialize(Database* db)
    {
        QBuffer buffer;
        buffer.open(QIODevice::WriteOnly);
        KeePass2Writer writer;
        if (!writer.writeDatabase(&buffer, db)) {
            qFatal("cannot serialize test database: %s", qPrintable(writer.errorString()));
        }
        return buffer.data();
    }

    void writeFile(const QString& path, const QByteArray& bytes)
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(file.write(bytes), bytes.size());
    }

    QByteArray readFile(const QString& path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            return {};
        }
        return file.readAll();
    }

    // Plaintext XML of a database, with the values that legitimately differ between two runs
    // of the same merge removed: database custom data (KeePassXC stamps it with "now" and the
    // random save padding), and the header hash.
    QString comparableXml(Database* db)
    {
        QByteArray xml;
        if (!db->extract(xml)) {
            qFatal("extract failed");
        }
        QString text = QString::fromUtf8(xml);
        static const QRegularExpression metaCustomData(QStringLiteral("(<Meta>.*?)<CustomData>.*?</CustomData>"),
                                                       QRegularExpression::DotMatchesEverythingOption);
        text.replace(metaCustomData, QStringLiteral("\\1"));
        static const QRegularExpression headerHash(QStringLiteral("<HeaderHash>[^<]*</HeaderHash>"));
        text.replace(headerHash, QString());
        return text;
    }

    QMap<QString, QString> userCustomData(Database* db)
    {
        QMap<QString, QString> out;
        const auto* cd = db->metadata()->customData();
        for (const auto& key : cd->keys()) {
            if (key != CustomData::RandomSlug && key != CustomData::LastModified) {
                out.insert(key, cd->value(key));
            }
        }
        return out;
    }

    const PlanItem* item(const MergePlan& plan, Action action, const QString& title)
    {
        for (const auto& it : plan.items) {
            if (it.action == action && it.title == title) {
                return &it;
            }
        }
        return nullptr;
    }

    // Two forks of one base database with every kind of change kpmerge has to show.
    struct Scenario
    {
        QTemporaryDir dir;
        QString pathA;
        QString pathB;

        Scenario()
        {
            auto base = QSharedPointer<Database>::create();
            auto kdf = QSharedPointer<AesKdf>::create();
            kdf->setRounds(4); // keep tests fast
            base->setKdf(kdf);
            base->setKey(testKey());
            Group* root = base->rootGroup();
            root->setUpdateTimeinfo(false);
            root->setTimeInfo(timesAt(at(1)));
            Group* email = addGroup(root, QStringLiteral("Email"), at(1));
            Group* banking = addGroup(root, QStringLiteral("Banking"), at(1));
            Group* social = addGroup(root, QStringLiteral("Social"), at(1));
            addEntry(email, QStringLiteral("gmail"), QStringLiteral("me@gmail.com"), QStringLiteral("old-gmail-pw"), at(1));
            addEntry(email, QStringLiteral("work-mail"), QStringLiteral("me@work"), QStringLiteral("w0rk"), at(1));
            addEntry(banking, QStringLiteral("bank"), QStringLiteral("acct-1"), QStringLiteral("b4nk"), at(1));
            addEntry(social, QStringLiteral("fb"), QStringLiteral("me"), QStringLiteral("f4ce"), at(1));
            addEntry(root, QStringLiteral("toplevel"), QStringLiteral("x"), QStringLiteral("y"), at(1));
            const QByteArray baseBytes = serialize(base.data());

            QString error;
            auto a = MergeSession::readDatabase(baseBytes, testKey(), &error);
            auto b = MergeSession::readDatabase(baseBytes, testKey(), &error);
            if (!a || !b) {
                qFatal("cannot fork test database: %s", qPrintable(error));
            }

            // ---- changes in B (merged into A) ----
            const QUuid iconUuid = QUuid::createUuid();
            b->metadata()->addCustomIcon(iconUuid, Metadata::CustomIconData{QByteArray("not-really-a-png"), QStringLiteral("Plane"), at(2)});
            auto* added = addEntry(findGroup(b.data(), QStringLiteral("Email")), QStringLiteral("new-in-B"),
                                   QStringLiteral("newbie"), QStringLiteral("n3w"), at(2));
            added->setIcon(iconUuid);
            added->setUpdateTimeinfo(false);
            added->setTimeInfo(timesAt(at(2)));
            modifyEntry(findEntry(b.data(), QStringLiteral("gmail")), at(2),
                        [](Entry* e) { e->setPassword(QStringLiteral("new-gmail-pw")); });
            modifyEntry(findEntry(b.data(), QStringLiteral("bank")), at(2),
                        [](Entry* e) { e->setNotes(QStringLiteral("changed in B")); });
            moveEntry(findEntry(b.data(), QStringLiteral("fb")), findGroup(b.data(), QStringLiteral("Email")), at(2));
            Group* travel = addGroup(b->rootGroup(), QStringLiteral("Travel"), at(2));
            addEntry(travel, QStringLiteral("airline"), QStringLiteral("flyer"), QStringLiteral("pl4ne"), at(2));
            moveEntry(findEntry(b.data(), QStringLiteral("toplevel")), travel, at(2));
            Group* bBanking = findGroup(b.data(), QStringLiteral("Banking"));
            bBanking->setUpdateTimeinfo(false);
            bBanking->setName(QStringLiteral("Finance"));
            TimeInfo bankingTimes = bBanking->timeInfo();
            bankingTimes.setLastModificationTime(at(2));
            bBanking->setTimeInfo(bankingTimes);
            modifyEntry(findEntry(b.data(), QStringLiteral("work-mail")), at(3),
                        [](Entry* e) { e->setUsername(QStringLiteral("from-B")); });
            b->metadata()->customData()->set(QStringLiteral("kpmerge-test"), QStringLiteral("on"));

            // ---- changes in A ----
            modifyEntry(findEntry(a.data(), QStringLiteral("bank")), at(4),
                        [](Entry* e) { e->setNotes(QStringLiteral("changed in A, later")); });
            // Same timestamp as B's edit, different content: KeePassXC silently keeps A's.
            modifyEntry(findEntry(a.data(), QStringLiteral("work-mail")), at(3),
                        [](Entry* e) { e->setUsername(QStringLiteral("from-A")); });
            addEntry(a->rootGroup(), QStringLiteral("only-in-A"), QStringLiteral("a"), QStringLiteral("a"), at(2));

            pathA = dir.filePath(QStringLiteral("A.kdbx"));
            pathB = dir.filePath(QStringLiteral("B.kdbx"));
            writeFile(pathA, serialize(a.data()));
            writeFile(pathB, serialize(b.data()));
        }
    };

    MergePlan planFor(MergeSession& session, const Scenario& s)
    {
        QString error;
        if (!session.load(s.pathA, testKey(), s.pathB, nullptr, &error)) {
            qFatal("load failed: %s", qPrintable(error));
        }
        auto plan = session.plan(Direction::BIntoA, &error);
        if (plan.items.isEmpty()) {
            qFatal("plan failed: %s", qPrintable(error));
        }
        return plan;
    }
} // namespace fixture

using namespace fixture;
