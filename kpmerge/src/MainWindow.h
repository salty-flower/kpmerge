#pragma once

#include "MergePlan.h"
#include "MergeSession.h"

#include <QFutureWatcher>
#include <QMainWindow>
#include <QThreadPool>

class QButtonGroup;
class QCheckBox;
class QLabel;
class QPushButton;
class QRadioButton;
class QTextBrowser;
class QTreeWidget;
class QTreeWidgetItem;

namespace kpmerge
{
    class UnlockPanel;

    class MainWindow : public QMainWindow
    {
        Q_OBJECT
    public:
        explicit MainWindow(QWidget* parent = nullptr);
        ~MainWindow() override;

        // Pre-fill the file fields (from the command line).
        void setPaths(const QString& a, const QString& b);

    protected:
        void closeEvent(QCloseEvent* event) override;

    private:
        void unlock();
        void replan();
        void showPlan();
        void showDetails();
        void onItemChanged(QTreeWidgetItem* item, int column);
        void refreshChecks();
        void updateStatus();
        void writeMerged();
        void setBusy(bool busy, const QString& message = {});
        Direction direction() const;

        MergeSession m_session;
        MergePlan m_plan;
        bool m_updatingTree = false;
        QFutureWatcher<void> m_watcher;
        // One persistent thread that owns every KeePassXC Database object (see MergeSession.h).
        QThreadPool m_engine;

        UnlockPanel* m_panelA;
        UnlockPanel* m_panelB;
        QCheckBox* m_sameCredentials;
        QPushButton* m_unlockButton;

        QWidget* m_review;
        QRadioButton* m_bIntoA;
        QRadioButton* m_aIntoB;
        QLabel* m_notes;
        QTreeWidget* m_tree;
        QTextBrowser* m_details;
        QCheckBox* m_showSecrets;
        QLabel* m_status;
        QCheckBox* m_backup;
        QPushButton* m_selectAll;
        QPushButton* m_dropAll;
        QPushButton* m_writeButton;
    };
} // namespace kpmerge
