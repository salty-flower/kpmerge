// Tests for kpmerge's merge engine.
//
// The reference for "correct" is always KeePassXC itself: either its Merger class run
// directly (what `keepassxc-cli merge` calls) or, when available, the keepassxc-cli binary.
#include "Fixtures.h"

#include "core/Config.h"
#include "core/Merger.h"
#include "crypto/Crypto.h"

#include <QProcess>
#include <QStandardPaths>
#include <QTest>



class TestMergePlan : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(Crypto::init());
        m_configDir.reset(new QTemporaryDir());
        Config::createConfigFromFile(m_configDir->filePath(QStringLiteral("config.ini")));
    }

    void planShowsEveryChange()
    {
        Scenario s;
        MergeSession session;
        const auto plan = planFor(session, s);

        const auto* added = item(plan, Action::EntryAdded, QStringLiteral("new-in-B"));
        QVERIFY(added);
        QCOMPARE(added->location, QStringLiteral("Email"));

        const auto* gmail = item(plan, Action::EntryModified, QStringLiteral("gmail"));
        QVERIFY(gmail);
        QVERIFY(gmail->summary.contains(QStringLiteral("newer version wins")));
        QCOMPARE(gmail->fields.size(), 1);
        QCOMPARE(gmail->fields[0].field, QStringLiteral("Password"));
        QCOMPARE(gmail->fields[0].current, QStringLiteral("old-gmail-pw"));
        QCOMPARE(gmail->fields[0].incoming, QStringLiteral("new-gmail-pw"));
        QVERIFY(gmail->fields[0].secret);

        const auto* bank = item(plan, Action::EntryModified, QStringLiteral("bank"));
        QVERIFY(bank);
        QVERIFY(bank->summary.contains(QStringLiteral("current values stay")));

        const auto* fb = item(plan, Action::EntryMoved, QStringLiteral("fb"));
        QVERIFY(fb);
        QCOMPARE(fb->fromPath, QStringLiteral("Social"));
        QCOMPARE(fb->toPath, QStringLiteral("Email"));

        const auto* travel = item(plan, Action::GroupAdded, QStringLiteral("Travel"));
        QVERIFY(travel);
        const auto* airline = item(plan, Action::EntryAdded, QStringLiteral("airline"));
        QVERIFY(airline);
        QVERIFY(airline->dependsOn.contains(travel->id));
        const auto* toplevel = item(plan, Action::EntryMoved, QStringLiteral("toplevel"));
        QVERIFY(toplevel);
        QCOMPARE(toplevel->fromPath, QStringLiteral("(top level)"));
        QCOMPARE(toplevel->toPath, QStringLiteral("Travel"));
        QVERIFY(toplevel->dependsOn.contains(travel->id));

        const auto* banking = item(plan, Action::GroupModified, QStringLiteral("Banking"));
        QVERIFY(banking);
        QCOMPARE(banking->fields[0].field, QStringLiteral("Name"));
        QCOMPARE(banking->fields[0].incoming, QStringLiteral("Finance"));

        const auto* icon = item(plan, Action::IconAdded, QStringLiteral("Plane"));
        QVERIFY(icon);
        QVERIFY(added->dependsOn.contains(icon->id));

        QVERIFY(item(plan, Action::CustomDataSet, QStringLiteral("kpmerge-test")));

        const auto* conflict = item(plan, Action::ConflictSameTime, QStringLiteral("work-mail"));
        QVERIFY(conflict);
        QVERIFY(!conflict->selectable);
        QCOMPARE(conflict->fields.size(), 1);
        QCOMPARE(conflict->fields[0].current, QStringLiteral("from-A"));
        QCOMPARE(conflict->fields[0].incoming, QStringLiteral("from-B"));
        // Moved-only entries are neither conflicts nor the subject of a data-loss warning.
        QVERIFY(!item(plan, Action::ConflictSameTime, QStringLiteral("fb")));
        QVERIFY(!item(plan, Action::ConflictSameTime, QStringLiteral("toplevel")));
        // KeePassXC's "Entry of x[uuid] contains conflicting changes" lines are replaced by items.
        QVERIFY2(plan.warnings.isEmpty(), qPrintable(plan.warnings.join(QLatin1Char('\n'))));
        for (const auto& it : plan.items) {
            QVERIFY2(!it.summary.contains(QRegularExpression(QStringLiteral("[0-9a-f]{32}"))), qPrintable(it.summary));
        }
        const auto* email = item(plan, Action::GroupModified, QStringLiteral("Email"));
        QVERIFY(email);
        QCOMPARE(email->summary, QStringLiteral("timestamp only, nothing visible changes"));
        QVERIFY(item(plan, Action::OnlyInTarget, QStringLiteral("only-in-A")));

        for (const auto& it : plan.items) {
            QVERIFY2(it.action != Action::Unclassified, qPrintable(it.upstreamText));
        }
    }

    void selectionFollowsDependencies()
    {
        Scenario s;
        MergeSession session;
        auto plan = planFor(session, s);
        const int travel = item(plan, Action::GroupAdded, QStringLiteral("Travel"))->id;
        const int airline = item(plan, Action::EntryAdded, QStringLiteral("airline"))->id;
        const int toplevel = item(plan, Action::EntryMoved, QStringLiteral("toplevel"))->id;

        plan.setSelected(travel, false);
        QVERIFY(!plan.find(airline)->selected);
        QVERIFY(!plan.find(toplevel)->selected);

        plan.setSelected(airline, true);
        QVERIFY(plan.find(travel)->selected);
        QVERIFY(!plan.find(toplevel)->selected);
    }

    // Accepting everything must be byte-for-byte what KeePassXC's Merger produces.
    void acceptAllEqualsKeePassXCMerger()
    {
        Scenario s;
        MergeSession session;
        const auto plan = planFor(session, s);
        QString error;
        auto ours = session.buildResult(plan, Direction::BIntoA, nullptr, &error);
        QVERIFY2(ours, qPrintable(error));

        auto reference = MergeSession::readDatabase(readFile(s.pathA), testKey(), &error);
        QVERIFY(reference);
        Merger merger(session.b().db.data(), reference.data());
        merger.merge();

        QCOMPARE(comparableXml(ours.data()), comparableXml(reference.data()));
        QCOMPARE(userCustomData(ours.data()), userCustomData(reference.data()));
        QVERIFY(session.verify(plan, Direction::BIntoA, ours.data()).isEmpty());
    }

    void droppedItemsStayOut()
    {
        Scenario s;
        MergeSession session;
        auto plan = planFor(session, s);
        plan.setSelected(item(plan, Action::EntryAdded, QStringLiteral("new-in-B"))->id, false);
        plan.setSelected(item(plan, Action::EntryModified, QStringLiteral("gmail"))->id, false);
        plan.setSelected(item(plan, Action::EntryMoved, QStringLiteral("fb"))->id, false);
        plan.setSelected(item(plan, Action::GroupAdded, QStringLiteral("Travel"))->id, false);
        plan.setSelected(item(plan, Action::CustomDataSet, QStringLiteral("kpmerge-test"))->id, false);

        QString error;
        auto result = session.buildResult(plan, Direction::BIntoA, nullptr, &error);
        QVERIFY2(result, qPrintable(error));

        QVERIFY(!findEntry(result.data(), QStringLiteral("new-in-B")));
        QCOMPARE(findEntry(result.data(), QStringLiteral("gmail"))->password(), QStringLiteral("old-gmail-pw"));
        QCOMPARE(findEntry(result.data(), QStringLiteral("gmail"))->historyItems().size(), 0);
        QCOMPARE(findEntry(result.data(), QStringLiteral("fb"))->group()->name(), QStringLiteral("Social"));
        QVERIFY(!findGroup(result.data(), QStringLiteral("Travel")));
        QVERIFY(!findEntry(result.data(), QStringLiteral("airline")));
        QCOMPARE(findEntry(result.data(), QStringLiteral("toplevel"))->group(), result->rootGroup());
        QVERIFY(!result->metadata()->customData()->contains(QStringLiteral("kpmerge-test")));
        // Kept items are still applied.
        QVERIFY(findGroup(result.data(), QStringLiteral("Finance")));
        QCOMPARE(findEntry(result.data(), QStringLiteral("bank"))->notes(), QStringLiteral("changed in A, later"));
        QCOMPARE(findEntry(result.data(), QStringLiteral("bank"))->historyItems().size(), 2);
        QCOMPARE(result->metadata()->customIconsOrder().size(), 1);
        // Nothing that was dropped was recorded as deleted.
        QVERIFY(result->deletedObjects().isEmpty());

        const auto problems = session.verify(plan, Direction::BIntoA, result.data());
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join(QLatin1Char('\n'))));
    }

    void applyWritesVerifiedFileAndBackup()
    {
        Scenario s;
        MergeSession session;
        auto plan = planFor(session, s);
        const QByteArray before = readFile(s.pathA);
        plan.setSelected(item(plan, Action::EntryModified, QStringLiteral("gmail"))->id, false);

        const auto result = session.apply(plan, Direction::BIntoA, true);
        QVERIFY2(result.ok, qPrintable(result.error + result.verificationProblems.join(QLatin1Char('\n'))));
        QCOMPARE(readFile(result.backupPath), before);
        QVERIFY(readFile(s.pathA) != before);

        QString error;
        auto written = MergeSession::readDatabase(readFile(s.pathA), testKey(), &error);
        QVERIFY2(written, qPrintable(error));
        QVERIFY(findEntry(written.data(), QStringLiteral("new-in-B")));
        QCOMPARE(findEntry(written.data(), QStringLiteral("gmail"))->password(), QStringLiteral("old-gmail-pw"));

        // The session now starts from the written file: only the dropped change is left.
        const auto again = session.plan(Direction::BIntoA, &error);
        QStringList left;
        for (const auto& it : again.items) {
            if (it.selectable) {
                left << QStringLiteral("%1 %2").arg(actionLabel(it.action), it.title);
            }
        }
        QCOMPARE(left, QStringList{QStringLiteral("Changed entry gmail")});
    }

    void refusesWhenFileChangedOnDisk()
    {
        Scenario s;
        MergeSession session;
        const auto plan = planFor(session, s);
        const QByteArray other = readFile(s.pathB);
        writeFile(s.pathA, other); // someone else saved A in the meantime

        const auto result = session.apply(plan, Direction::BIntoA, true);
        QVERIFY(!result.ok);
        QVERIFY(result.error.contains(QStringLiteral("changed on disk")));
        QCOMPARE(readFile(s.pathA), other);
        QVERIFY(result.backupPath.isEmpty());
    }

    void sameCredentialsAndWrongPassword()
    {
        Scenario s;
        MergeSession session;
        QString error;
        auto wrong = MergeSession::makeKey(QStringLiteral("nope"), QString(), &error);
        QVERIFY(!session.load(s.pathA, testKey(), s.pathB, wrong, &error));
        QVERIFY(error.contains(QStringLiteral("B.kdbx")));
        QVERIFY(session.load(s.pathA, testKey(), s.pathB, nullptr, &error));
        QVERIFY(!session.load(s.pathA, testKey(), s.pathA, nullptr, &error));
    }

    // Cross-check against the real keepassxc-cli binary when it is installed.
    void acceptAllEqualsKeePassXCCli()
    {
        const auto cli = QStandardPaths::findExecutable(QStringLiteral("keepassxc-cli"));
        if (cli.isEmpty()) {
            QSKIP("keepassxc-cli not on PATH");
        }
        Scenario s;
        MergeSession session;
        const auto plan = planFor(session, s);
        QString error;
        auto ours = session.buildResult(plan, Direction::BIntoA, nullptr, &error);
        QVERIFY2(ours, qPrintable(error));

        QProcess process;
        process.start(cli, {QStringLiteral("merge"), QStringLiteral("--same-credentials"), s.pathA, s.pathB});
        QVERIFY(process.waitForStarted());
        process.write((kPassword + QLatin1Char('\n')).toUtf8());
        process.closeWriteChannel();
        QVERIFY(process.waitForFinished(60000));
        QVERIFY2(process.exitCode() == 0, process.readAllStandardError().constData());

        auto cliResult = MergeSession::readDatabase(readFile(s.pathA), testKey(), &error);
        QVERIFY2(cliResult, qPrintable(error));
        QCOMPARE(comparableXml(ours.data()), comparableXml(cliResult.data()));
        QCOMPARE(userCustomData(ours.data()), userCustomData(cliResult.data()));
    }

private:
    QScopedPointer<QTemporaryDir> m_configDir;
};

QTEST_GUILESS_MAIN(TestMergePlan)
#include "TestMergePlan.moc"
