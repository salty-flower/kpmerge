// Tests for kpmerge's merge engine.
//
// The reference for "correct" is always KeePassXC itself: either its Merger class run
// directly (what `keepassxc-cli merge` calls) or, when available, the keepassxc-cli binary.
#include "Fixtures.h"

#include "core/AutoTypeAssociations.h"
#include "core/Config.h"
#include "core/Merger.h"
#include "crypto/Crypto.h"

#include <QProcess>
#include <QStandardPaths>
#include <QTest>
#include <algorithm>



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

    void acceptedNewEntryKeepsItsHistoryIcon()
    {
        Scenario s;
        QString error;
        auto b = MergeSession::readDatabase(readFile(s.pathB), testKey(), &error);
        auto* entry = findEntry(b.data(), "new-in-B");
        const auto icon = entry->iconUuid();
        modifyEntry(entry, at(3), [](Entry* e) { e->setIcon(0); });
        writeFile(s.pathB, serialize(b.data()));

        MergeSession session;
        auto plan = planFor(session, s);
        const auto* iconItem = item(plan, Action::IconAdded, "Plane");
        QVERIFY(iconItem);
        plan.setSelected(iconItem->id, false);
        const auto* entryItem = item(plan, Action::EntryAdded, "new-in-B");
        QVERIFY(entryItem);
        const auto applied = session.apply(plan, Direction::BIntoA, false);
        QVERIFY2(applied.ok, qPrintable(applied.error + applied.verificationProblems.join('\n')));
        if (!entryItem->selected) {
            QVERIFY(!findEntry(session.a().db.data(), "new-in-B"));
            return;
        }
        auto* saved = findEntry(session.a().db.data(), "new-in-B");
        QVERIFY(saved);
        QCOMPARE(saved->historyItems().size(), 1);
        QCOMPARE(saved->historyItems().first()->iconUuid(), icon);
        QVERIFY(session.a().db->metadata()->hasCustomIcon(icon));
    }

    void droppingEditPreservesSameSecondTargetHistory()
    {
        Scenario s;
        QString error;
        auto a = MergeSession::readDatabase(readFile(s.pathA), testKey(), &error);
        auto* entry = findEntry(a.data(), "gmail");
        modifyEntry(entry, at(1), [](Entry* e) { e->setPassword("second"); });
        modifyEntry(entry, at(1, 2), [](Entry* e) { e->setPassword("third"); });
        writeFile(s.pathA, serialize(a.data()));

        MergeSession session;
        auto plan = planFor(session, s);
        const auto* edit = item(plan, Action::EntryModified, "gmail");
        QVERIFY(edit);
        plan.setSelected(edit->id, false);
        QCOMPARE(findEntry(session.a().db.data(), "gmail")->historyItems().size(), 2);
        const auto applied = session.apply(plan, Direction::BIntoA, false);
        QVERIFY2(applied.ok, qPrintable(applied.error + applied.verificationProblems.join('\n')));
        QCOMPARE(findEntry(session.a().db.data(), "gmail")->historyItems().size(), 2);
    }

    // KeePassXC's Merger moves entries without copying the source's "location changed" time
    // (it does copy it for groups). kpmerge matches keepassxc-cli and says so in the plan.
    void acceptedMoveKeepsKeePassXCLocationTimestamp()
    {
        Scenario s;
        MergeSession session;
        const auto plan = planFor(session, s);
        QVERIFY(item(plan, Action::EntryMoved, "fb")->explanation.contains("old \"moved on\" date"));
        const auto movedAt = findEntry(session.a().db.data(), "fb")->timeInfo().locationChanged();
        const auto applied = session.apply(plan, Direction::BIntoA, false);
        QVERIFY2(applied.ok, qPrintable(applied.error + applied.verificationProblems.join('\n')));
        const auto* entry = findEntry(session.a().db.data(), "fb");
        QCOMPARE(entry->group()->name(), QString("Email"));
        QCOMPARE(entry->timeInfo().locationChanged(), movedAt);
    }

    void olderHistoryThatCannotFitDoesNotBlockOtherChanges()
    {
        Scenario s;
        QString error;
        auto a = MergeSession::readDatabase(readFile(s.pathA), testKey(), &error);
        a->metadata()->setHistoryMaxSize(1);
        writeFile(s.pathA, serialize(a.data()));

        MergeSession session;
        const auto plan = planFor(session, s);
        QVERIFY(item(plan, Action::EntryAdded, "new-in-B"));
        const auto applied = session.apply(plan, Direction::BIntoA, false);
        QVERIFY2(applied.ok, qPrintable(applied.error + applied.verificationProblems.join('\n')));
    }

    void autoTypeAssociationSequenceIsVisible()
    {
        Scenario s;
        QString error;
        auto a = MergeSession::readDatabase(readFile(s.pathA), testKey(), &error);
        auto b = MergeSession::readDatabase(readFile(s.pathB), testKey(), &error);
        auto* target = findEntry(a.data(), "gmail");
        auto* source = findEntry(b.data(), "gmail");
        target->autoTypeAssociations()->add({"Terminal", "{USERNAME}{ENTER}"});
        source->autoTypeAssociations()->add({"Terminal", "{PASSWORD}{ENTER}"});
        const auto fields = diffEntries(target, source);
        QVERIFY(std::any_of(fields.cbegin(), fields.cend(), [](const auto& field) {
            return field.field == "Auto-Type";
        }));
    }

    // fb moves into Email; if Email is renamed by B too, the shown path depends on that item.
    void movePathThatDependsOnARenameIsMarked()
    {
        Scenario s;
        QString error;
        auto b = MergeSession::readDatabase(readFile(s.pathB), testKey(), &error);
        auto* email = findGroup(b.data(), "Email");
        email->setUpdateTimeinfo(false);
        email->setName("Mail");
        TimeInfo info = email->timeInfo();
        info.setLastModificationTime(at(5));
        email->setTimeInfo(info);
        writeFile(s.pathB, serialize(b.data()));
        MergeSession session;
        const auto plan = planFor(session, s);
        const auto* fb = item(plan, Action::EntryMoved, "fb");
        QCOMPARE(fb->toPath, QString("Mail *"));
        QVERIFY(fb->explanation.contains("current name"));
        const auto* toplevel = item(plan, Action::EntryMoved, "toplevel");
        QCOMPARE(toplevel->toPath, QString("Travel"));
    }

    void moveUnderNewDescendantRequiresAncestorMove()
    {
        Scenario s;
        QString error;
        auto a = MergeSession::readDatabase(readFile(s.pathA), testKey(), &error);
        auto* x = addGroup(a->rootGroup(), "X", at(1));
        auto* p = addGroup(x, "P", at(1));
        const auto xId = x->uuid();
        const auto pId = p->uuid();
        writeFile(s.pathA, serialize(a.data()));
        auto b = MergeSession::readDatabase(readFile(s.pathA), testKey(), &error);
        auto* bp = b->rootGroup()->findGroupByUuid(pId);
        bp->setParent(b->rootGroup());
        auto info = bp->timeInfo();
        info.setLocationChanged(at(3));
        bp->setTimeInfo(info);
        auto* n = addGroup(bp, "N", at(3));
        auto* bx = b->rootGroup()->findGroupByUuid(xId);
        bx->setParent(n);
        info = bx->timeInfo();
        info.setLocationChanged(at(3));
        bx->setTimeInfo(info);
        writeFile(s.pathB, serialize(b.data()));
        MergeSession session;
        auto plan = planFor(session, s);
        const auto* moveP = item(plan, Action::GroupMoved, "P");
        const auto* moveX = item(plan, Action::GroupMoved, "X");
        QVERIFY(moveP && moveX);
        QVERIFY(moveX->dependsOn.contains(moveP->id));
        plan.setSelected(moveP->id, false);
        QVERIFY(!plan.find(moveX->id)->selected);
    }

    // Two files whose history holds a version with the same timestamp but different content.
    void historyConflictsAreItemsInBothDirections()
    {
        Scenario s;
        QString error;
        auto a = MergeSession::readDatabase(readFile(s.pathA), testKey(), &error);
        auto b = MergeSession::readDatabase(readFile(s.pathB), testKey(), &error);
        for (auto [db, pw] : {std::pair{a.data(), "hist-A"}, std::pair{b.data(), "hist-B"}}) {
            auto* e = findEntry(db, "fb");
            auto* h = e->clone(Entry::CloneNoFlags);
            h->setUpdateTimeinfo(false);
            h->setPassword(pw);
            TimeInfo ti = h->timeInfo();
            ti.setLastModificationTime(at(1, 10));
            h->setTimeInfo(ti);
            e->addHistoryItem(h);
        }
        writeFile(s.pathA, serialize(a.data()));
        writeFile(s.pathB, serialize(b.data()));
        MergeSession session;
        QVERIFY(session.load(s.pathA, testKey(), s.pathB, nullptr, &error));
        for (auto dir : {Direction::BIntoA, Direction::AIntoB, Direction::BIntoA}) {
            const auto plan = session.plan(dir, &error);
            QVERIFY2(plan.warnings.isEmpty(), qPrintable(plan.warnings.join('\n')));
            const auto* conflict = item(plan, Action::HistoryConflict, "fb");
            QVERIFY(conflict);
            QVERIFY(!conflict->selectable);
            QCOMPARE(conflict->fields.size(), 1);
            QCOMPARE(conflict->fields[0].field, QString("Password"));
            const QString targetPw = dir == Direction::BIntoA ? "hist-A" : "hist-B";
            QCOMPARE(conflict->fields[0].current, targetPw);
            // fb's current version is newer in B (moved there at at(2)? no: only location) -> equal
            // modification times, so the file being written keeps its copy.
            QVERIFY(conflict->summary.contains(dir == Direction::BIntoA ? "A.kdbx's copy is kept" : "B.kdbx's copy is kept"));
        }
    }

    // Third review round (GPT): reproductions from the report.
    void acceptedMoveWithDroppedEditPreservesDuplicateHistory()
    {
        Scenario s;
        QString error;
        auto a = MergeSession::readDatabase(readFile(s.pathA), testKey(), &error);
        auto b = MergeSession::readDatabase(readFile(s.pathB), testKey(), &error);
        auto* target = findEntry(a.data(), "fb");
        modifyEntry(target, at(1), [](Entry* e) { e->setPassword("second"); });
        modifyEntry(target, at(1, 2), [](Entry* e) { e->setPassword("third"); });
        modifyEntry(findEntry(b.data(), "fb"), at(3), [](Entry* e) { e->setPassword("incoming"); });
        writeFile(s.pathA, serialize(a.data()));
        writeFile(s.pathB, serialize(b.data()));
        MergeSession session;
        auto plan = planFor(session, s);
        const auto* edit = item(plan, Action::EntryModified, "fb");
        QVERIFY(edit);
        plan.setSelected(edit->id, false);
        QVERIFY(item(plan, Action::EntryMoved, "fb")->selected);
        const auto applied = session.apply(plan, Direction::BIntoA, false);
        QVERIFY2(applied.ok, qPrintable(applied.error + applied.verificationProblems.join('\n')));
        const auto* saved = findEntry(session.a().db.data(), "fb");
        QCOMPARE(saved->group()->name(), QString("Email"));
        QCOMPARE(saved->password(), QString("third"));
        QCOMPARE(saved->historyItems().size(), 2);
    }

    void droppedNoOpHistoryDoesNotBlockMerge()
    {
        Scenario s;
        QString error;
        auto a = MergeSession::readDatabase(readFile(s.pathA), testKey(), &error);
        a->metadata()->setHistoryMaxSize(1);
        auto* bank = findEntry(a.data(), "bank");
        bank->removeHistoryItems(bank->historyItems());
        writeFile(s.pathA, serialize(a.data()));
        MergeSession session;
        auto plan = planFor(session, s);
        const auto* edit = item(plan, Action::EntryModified, "bank");
        QVERIFY(edit);
        plan.setSelected(edit->id, false);
        const auto applied = session.apply(plan, Direction::BIntoA, false);
        QVERIFY2(applied.ok, qPrintable(applied.error + applied.verificationProblems.join('\n')));
    }

    void historyConflictWinnerMatchesDroppedEdit()
    {
        Scenario s;
        QString error;
        auto a = MergeSession::readDatabase(readFile(s.pathA), testKey(), &error);
        auto b = MergeSession::readDatabase(readFile(s.pathB), testKey(), &error);
        // gmail is newer in B, and both sides have conflicting history from at(1).
        modifyEntry(findEntry(a.data(), "gmail"), at(1, 20), [](Entry* e) { e->setPassword("target-current"); });
        findEntry(a.data(), "gmail")->historyItems().first()->setUpdateTimeinfo(false);
        findEntry(b.data(), "gmail")->historyItems().first()->setUpdateTimeinfo(false);
        findEntry(a.data(), "gmail")->historyItems().first()->setPassword("target-history");
        findEntry(b.data(), "gmail")->historyItems().first()->setPassword("source-history");
        writeFile(s.pathA, serialize(a.data()));
        writeFile(s.pathB, serialize(b.data()));
        MergeSession session;
        auto plan = planFor(session, s);
        QVERIFY(item(plan, Action::HistoryConflict, "gmail"));
        plan.setSelected(item(plan, Action::EntryModified, "gmail")->id, false);
        const auto applied = session.apply(plan, Direction::BIntoA, false);
        QVERIFY2(applied.ok, qPrintable(applied.error + applied.verificationProblems.join('\n')));
        QCOMPARE(findEntry(session.a().db.data(), "gmail")->historyItems().first()->password(), QString("target-history"));
        QVERIFY2(item(plan, Action::HistoryConflict, "gmail")->summary.contains("A.kdbx's copy is kept"),
                 qPrintable(item(plan, Action::HistoryConflict, "gmail")->summary));
    }

    void sameSideHistoryConflictIsDisclosed()
    {
        Scenario s;
        QString error;
        auto a = MergeSession::readDatabase(readFile(s.pathA), testKey(), &error);
        auto b = MergeSession::readDatabase(readFile(s.pathB), testKey(), &error);
        auto* target = findEntry(a.data(), "fb");
        modifyEntry(target, at(1), [](Entry* e) { e->setPassword("second"); });
        modifyEntry(target, at(2), [](Entry* e) { e->setPassword("third"); });
        auto* source = findEntry(b.data(), "fb");
        source->setPassword("incoming");
        auto ti = source->timeInfo();
        ti.setLastModificationTime(at(3));
        source->setTimeInfo(ti);
        QVERIFY(source->historyItems().isEmpty());
        writeFile(s.pathA, serialize(a.data()));
        writeFile(s.pathB, serialize(b.data()));
        MergeSession session;
        const auto plan = planFor(session, s);
        const auto applied = session.apply(plan, Direction::BIntoA, false);
        QVERIFY2(applied.ok, qPrintable(applied.error + applied.verificationProblems.join('\n')));
        const auto* saved = findEntry(session.a().db.data(), "fb");
        QCOMPARE(saved->historyItems().size(), 2); // one at(1) version + old current at(2)
        QCOMPARE(saved->historyItems().first()->password(), QString("f4ce"));
        QVERIFY2(item(plan, Action::HistoryConflict, "fb") || !plan.warnings.isEmpty(),
                 "The merge discarded the target's 'second' history version without any conflict row or warning");
    }

    // Found by GPT review probes; kept as regression tests.
    void droppedMoveKeepsAcceptedChange()
    {
        Scenario s;
        QString error;
        auto b = MergeSession::readDatabase(readFile(s.pathB), testKey(), &error);
        modifyEntry(findEntry(b.data(), "fb"), at(3), [](Entry* e) { e->setPassword("updated"); });
        writeFile(s.pathB, serialize(b.data()));
        MergeSession session;
        auto plan = planFor(session, s);
        QVERIFY(item(plan, Action::EntryModified, "fb"));
        plan.setSelected(item(plan, Action::EntryMoved, "fb")->id, false);
        auto preview = session.buildResult(plan, Direction::BIntoA, nullptr, &error);
        auto* entry = findEntry(preview.data(), "fb");
        QCOMPARE(entry->group()->name(), QString("Social"));
        QCOMPARE(entry->password(), QString("updated"));
        auto applied = session.apply(plan, Direction::BIntoA, false);
        QVERIFY2(applied.ok, qPrintable(applied.error + applied.verificationProblems.join('\n')));
    }

    void droppedNewGroupKeepsChangesToEntriesInside()
    {
        Scenario s;
        QString error;
        auto b = MergeSession::readDatabase(readFile(s.pathB), testKey(), &error);
        modifyEntry(findEntry(b.data(), "toplevel"), at(3), [](Entry* e) { e->setPassword("updated"); });
        writeFile(s.pathB, serialize(b.data()));
        MergeSession session;
        auto plan = planFor(session, s);
        plan.setSelected(item(plan, Action::GroupAdded, "Travel")->id, false);
        QVERIFY(item(plan, Action::EntryModified, "toplevel")->selected);
        auto preview = session.buildResult(plan, Direction::BIntoA, nullptr, &error);
        auto* entry = findEntry(preview.data(), "toplevel");
        QCOMPARE(entry->group(), preview->rootGroup());
        QCOMPARE(entry->password(), QString("updated"));
        auto applied = session.apply(plan, Direction::BIntoA, false);
        QVERIFY2(applied.ok, qPrintable(applied.error + applied.verificationProblems.join('\n')));
    }

    // KeePassXC merges database custom data as one unit, so the items move together.
    void customDataIsAcceptedOrDroppedTogether()
    {
        Scenario s;
        QString error;
        auto b = MergeSession::readDatabase(readFile(s.pathB), testKey(), &error);
        b->metadata()->customData()->set("shared", "new");
        writeFile(s.pathB, serialize(b.data()));
        MergeSession session;
        auto plan = planFor(session, s);
        plan.setSelected(item(plan, Action::CustomDataSet, "shared")->id, false);
        QVERIFY(!item(plan, Action::CustomDataSet, "kpmerge-test")->selected);
        const auto applied = session.apply(plan, Direction::BIntoA, false);
        QVERIFY2(applied.ok, qPrintable(applied.error + applied.verificationProblems.join('\n')));
        auto written = MergeSession::readDatabase(readFile(s.pathA), testKey(), &error);
        QVERIFY(!written->metadata()->customData()->contains("shared"));
        QVERIFY(!written->metadata()->customData()->contains("kpmerge-test"));
    }

    // With unlimited history KeePassXC's merge drops the replaced version; kpmerge must say so.
    void unlimitedHistoryIsFlagged()
    {
        Scenario s;
        QString error;
        auto a = MergeSession::readDatabase(readFile(s.pathA), testKey(), &error);
        a->metadata()->setHistoryMaxItems(-1);
        writeFile(s.pathA, serialize(a.data()));
        MergeSession session;
        auto plan = planFor(session, s);
        QVERIFY(plan.warnings.join(' ').contains("unlimited history"));
        QVERIFY(item(plan, Action::EntryModified, "gmail")->explanation.contains("unlimited history"));
    }

    void refusesWhenSymlinkRetargeted()
    {
        Scenario s;
        const auto copy = s.dir.filePath("copy.kdbx");
        const auto alias = s.dir.filePath("alias.kdbx");
        QVERIFY(QFile::copy(s.pathA, copy));
        QVERIFY(QFile::link(s.pathA, alias));
        const auto original = readFile(s.pathA);
        MergeSession session;
        QString error;
        QVERIFY(session.load(alias, testKey(), s.pathB, nullptr, &error));
        auto plan = session.plan(Direction::BIntoA, &error);
        QVERIFY(QFile::remove(alias));
        QVERIFY(QFile::link(copy, alias));
        const auto applied = session.apply(plan, Direction::BIntoA, false);
        QVERIFY(!applied.ok);
        QCOMPARE(readFile(copy), original);
        QCOMPARE(readFile(s.pathA), original);
    }

    // Merger copies the expiry time but not the "expires" flag, and ignores a switch to icon #0.
    void groupFieldsKeePassXCDoesNotMergeAreLabelled()
    {
        Scenario s;
        QString error;
        auto a = MergeSession::readDatabase(readFile(s.pathA), testKey(), &error);
        auto b = MergeSession::readDatabase(readFile(s.pathB), testKey(), &error);
        auto* oldGroup = findGroup(a.data(), "Banking");
        auto* newGroup = findGroup(b.data(), "Finance");
        oldGroup->setUpdateTimeinfo(false);
        newGroup->setUpdateTimeinfo(false);
        oldGroup->setIcon(12);
        newGroup->setIcon(0);
        oldGroup->setExpires(false);
        newGroup->setExpires(true);
        writeFile(s.pathA, serialize(a.data()));
        writeFile(s.pathB, serialize(b.data()));
        MergeSession session;
        auto plan = planFor(session, s);
        const auto* banking = item(plan, Action::GroupModified, "Banking");
        QVERIFY(banking);
        QStringList notMerged;
        for (const auto& field : banking->fields) {
            if (field.field.contains("does not merge")) {
                notMerged << field.field.section(' ', 0, 0);
            }
        }
        QCOMPARE(notMerged, (QStringList{"Icon", "Expires"}));
        QVERIFY(!banking->summary.contains("Icon"));
        const auto applied = session.apply(plan, Direction::BIntoA, false);
        QVERIFY2(applied.ok, qPrintable(applied.error + applied.verificationProblems.join('\n')));
    }

    void oneSidedProtectedAttributeIsMasked()
    {
        Scenario s;
        QString error;
        auto b = MergeSession::readDatabase(readFile(s.pathB), testKey(), &error);
        findEntry(b.data(), "gmail")->attributes()->set("API token", "token value", true);
        writeFile(s.pathB, serialize(b.data()));
        MergeSession session;
        const auto plan = planFor(session, s);
        for (const auto& field : item(plan, Action::EntryModified, "gmail")->fields) {
            if (field.field.contains("API token")) {
                QVERIFY(field.secret);
                QVERIFY(field.current.isEmpty());
                return;
            }
        }
        QFAIL("Expected a custom attribute diff");
    }

    // {REF:P@I:uuid} to another new entry: dropping the referenced entry drops the referrer.
    void fieldReferencesAreDependencies()
    {
        Scenario s;
        QString error;
        auto b = MergeSession::readDatabase(readFile(s.pathB), testKey(), &error);
        const auto* owner = addEntry(b->rootGroup(), "owner", "", "linked password", at(3));
        findEntry(b.data(), "new-in-B")->setPassword(QString("{REF:P@I:%1}").arg(owner->uuidToHex().toUpper()));
        writeFile(s.pathB, serialize(b.data()));
        MergeSession session;
        auto plan = planFor(session, s);
        plan.setSelected(item(plan, Action::EntryAdded, "owner")->id, false);
        QVERIFY(!item(plan, Action::EntryAdded, "new-in-B")->selected);
        plan.setSelected(item(plan, Action::EntryAdded, "new-in-B")->id, true);
        QVERIFY(item(plan, Action::EntryAdded, "owner")->selected);
    }

    // Accepting "move Banking under Social" while dropping "move Social out of Banking" would
    // make a cycle, which crashes KeePassXC's Merger. The dependency prevents that selection.
    void groupMoveThatWouldCycleIsDroppedTogether()
    {
        Scenario s;
        QString error;
        auto a = MergeSession::readDatabase(readFile(s.pathA), testKey(), &error);
        auto b = MergeSession::readDatabase(readFile(s.pathB), testKey(), &error);
        auto* oldChild = findGroup(a.data(), "Social");
        oldChild->setParent(findGroup(a.data(), "Banking"));
        oldChild->setTimeInfo(timesAt(at(1)));
        auto* newParent = findGroup(b.data(), "Social");
        auto* newChild = findGroup(b.data(), "Finance");
        newParent->setTimeInfo(timesAt(at(4)));
        newChild->setParent(newParent);
        newChild->setTimeInfo(timesAt(at(4)));
        writeFile(s.pathA, serialize(a.data()));
        writeFile(s.pathB, serialize(b.data()));
        MergeSession session;
        auto plan = planFor(session, s);
        const int moveParent = item(plan, Action::GroupMoved, "Banking")->id;
        const int moveChild = item(plan, Action::GroupMoved, "Social")->id;
        plan.setSelected(moveChild, false);
        QVERIFY(!plan.find(moveParent)->selected);
        const auto applied = session.apply(plan, Direction::BIntoA, false);
        QVERIFY2(applied.ok, qPrintable(applied.error + applied.verificationProblems.join('\n')));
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
