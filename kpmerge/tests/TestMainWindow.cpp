// GUI smoke test: unlock two databases through the real widgets and review the plan.
// Set KPMERGE_SCREENSHOT_DIR to also save screenshots of the window.
#include "Fixtures.h"
#include "MainWindow.h"

#include "core/Config.h"
#include "crypto/Crypto.h"

#include <QApplication>
#include <QCheckBox>
#include <QDir>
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

private:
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
