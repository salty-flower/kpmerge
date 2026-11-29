// GUI smoke test: unlock two databases through the real widgets and review the plan.
// Set KPMERGE_SCREENSHOT_DIR to also save screenshots of the window.
#include "Fixtures.h"
#include "MainWindow.h"

#include "core/Config.h"
#include "crypto/Crypto.h"

#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QLabel>
#include <QMessageBox>
#include <QTimer>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QTextBrowser>
#include <QTreeWidget>

class TestMainWindow : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(Crypto::init());
        m_configDir.reset(new QTemporaryDir());
        Config::createConfigFromFile(m_configDir->filePath(QStringLiteral("config.ini")));
    }

    void unlockAndReview()
    {
        Scenario s;
        kpmerge::MainWindow window;
        window.resize(1400, 900);
        window.setPaths(s.pathA, s.pathB);
        window.show();

        auto* panelA = window.findChild<QWidget*>(QStringLiteral("panelA"));
        auto* passwordA = panelA->findChild<QLineEdit*>(QStringLiteral("password"));
        passwordA->setText(kPassword);
        window.findChild<QCheckBox*>(QStringLiteral("sameCredentials"))->setChecked(true);
        window.findChild<QPushButton*>(QStringLiteral("unlock"))->click();

        auto* tree = window.findChild<QTreeWidget*>(QStringLiteral("changes"));
        QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() > 0, 20000);
        QVERIFY2(passwordA->text().isEmpty(), "password field must be wiped after unlocking");

        // Find the changed gmail entry and show its details.
        QTreeWidgetItem* gmail = nullptr;
        for (int i = 0; i < tree->topLevelItemCount() && !gmail; ++i) {
            auto* head = tree->topLevelItem(i);
            for (int j = 0; j < head->childCount(); ++j) {
                if (head->child(j)->text(0) == QStringLiteral("gmail")) {
                    gmail = head->child(j);
                    break;
                }
            }
        }
        QVERIFY(gmail);
        tree->setCurrentItem(gmail);
        auto* details = window.findChild<QTextBrowser*>(QStringLiteral("details"));
        QVERIFY(details->toPlainText().contains(QStringLiteral("Password")));
        QVERIFY2(!details->toPlainText().contains(QStringLiteral("new-gmail-pw")), "passwords are masked by default");
        screenshot(window, QStringLiteral("review-masked.png"));

        window.findChild<QCheckBox*>(QStringLiteral("showSecrets"))->setChecked(true);
        QVERIFY(details->toPlainText().contains(QStringLiteral("new-gmail-pw")));

        // Dropping a new group drops what depends on it in other categories.
        QTreeWidgetItem* travel = nullptr;
        QTreeWidgetItem* airline = nullptr;
        for (int i = 0; i < tree->topLevelItemCount(); ++i) {
            auto* head = tree->topLevelItem(i);
            for (int j = 0; j < head->childCount(); ++j) {
                if (head->child(j)->text(0) == QStringLiteral("Travel")) {
                    travel = head->child(j);
                } else if (head->child(j)->text(0) == QStringLiteral("airline")) {
                    airline = head->child(j);
                }
            }
        }
        QVERIFY(travel && airline);
        travel->setCheckState(0, Qt::Unchecked);
        QCOMPARE(airline->checkState(0), Qt::Unchecked);
        tree->setCurrentItem(airline);
        screenshot(window, QStringLiteral("review-dropped.png"));

        // Switching direction recomputes the plan for writing B.
        window.findChild<QRadioButton*>(QStringLiteral("aIntoB"))->setChecked(true);
        auto* write = window.findChild<QPushButton*>(QStringLiteral("write"));
        QTRY_VERIFY_WITH_TIMEOUT(write->text().contains(QStringLiteral("B.kdbx")), 20000);
        screenshot(window, QStringLiteral("review-a-into-b.png"));
    }

    void historyConflictsListedNotWarnedAcrossSwitches()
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

        kpmerge::MainWindow window;
        window.setPaths(s.pathA, s.pathB);
        window.show();
        window.findChild<QWidget*>(QStringLiteral("panelA"))->findChild<QLineEdit*>(QStringLiteral("password"))->setText(kPassword);
        window.findChild<QCheckBox*>(QStringLiteral("sameCredentials"))->setChecked(true);
        window.findChild<QPushButton*>(QStringLiteral("unlock"))->click();
        auto* tree = window.findChild<QTreeWidget*>(QStringLiteral("changes"));
        auto* notes = window.findChild<QLabel*>(QStringLiteral("notes"));
        auto* write = window.findChild<QPushButton*>(QStringLiteral("write"));
        QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() > 0, 20000);
        const QString initial = notes->text();
        QVERIFY2(!initial.contains(QStringLiteral("⚠")), qPrintable(initial));
        window.findChild<QRadioButton*>(QStringLiteral("aIntoB"))->setChecked(true);
        QTRY_VERIFY_WITH_TIMEOUT(write->text().contains(QStringLiteral("B.kdbx")), 20000);
        QVERIFY2(!notes->text().contains(QStringLiteral("⚠")), qPrintable(notes->text()));
        window.findChild<QRadioButton*>(QStringLiteral("bIntoA"))->setChecked(true);
        QTRY_VERIFY_WITH_TIMEOUT(write->text().contains(QStringLiteral("A.kdbx")), 20000);
        QCOMPARE(notes->text(), initial);
        bool listed = false;
        for (int i = 0; i < tree->topLevelItemCount(); ++i) {
            auto* head = tree->topLevelItem(i);
            for (int j = 0; j < head->childCount(); ++j) {
                listed = listed || (head->text(0).startsWith(QStringLiteral("Conflicts")) && head->child(j)->text(0) == QStringLiteral("fb"));
            }
        }
        QVERIFY2(listed, "the history conflict must be listed under Conflicts");
    }

    void failedUnlockClearsThePreviousPair()
    {
        Scenario s;
        kpmerge::MainWindow window;
        window.setPaths(s.pathA, s.pathB);
        window.show();
        auto* password = window.findChild<QWidget*>(QStringLiteral("panelA"))->findChild<QLineEdit*>(QStringLiteral("password"));
        auto* unlock = window.findChild<QPushButton*>(QStringLiteral("unlock"));
        auto* tree = window.findChild<QTreeWidget*>(QStringLiteral("changes"));
        auto* write = window.findChild<QPushButton*>(QStringLiteral("write"));
        window.findChild<QCheckBox*>(QStringLiteral("sameCredentials"))->setChecked(true);
        password->setText(kPassword);
        unlock->click();
        QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() > 0, 20000);

        // Second attempt with a wrong password: dismiss the error box as soon as it appears.
        QTimer::singleShot(0, this, [] { dismissMessageBoxes(); });
        password->setText(QStringLiteral("wrong"));
        unlock->click();
        QTRY_VERIFY_WITH_TIMEOUT(unlock->isEnabled(), 20000);
        QCOMPARE(tree->topLevelItemCount(), 0);
        QVERIFY(!write->isEnabled());
    }

private:
    // Close modal message boxes as they appear (QMessageBox::exec blocks the test otherwise).
    static void dismissMessageBoxes()
    {
        for (auto* w : QApplication::topLevelWidgets()) {
            if (auto* box = qobject_cast<QMessageBox*>(w); box && box->isVisible()) {
                box->accept();
                return;
            }
        }
        QTimer::singleShot(50, [] { dismissMessageBoxes(); });
    }

    static void screenshot(QWidget& window, const QString& name)
    {
        const auto dir = qEnvironmentVariable("KPMERGE_SCREENSHOT_DIR");
        if (!dir.isEmpty()) {
            QCoreApplication::processEvents();
            window.grab().save(QDir(dir).filePath(name));
        }
    }

    QScopedPointer<QTemporaryDir> m_configDir;
};

QTEST_MAIN(TestMainWindow)
#include "TestMainWindow.moc"
