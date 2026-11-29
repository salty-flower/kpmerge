#include "MainWindow.h"

#include "UnlockPanel.h"

#include "keys/CompositeKey.h"

#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QCloseEvent>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QSplitter>
#include <QStatusBar>
#include <QTextBrowser>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QtConcurrent>

namespace kpmerge
{
    namespace
    {
        constexpr int IdRole = Qt::UserRole + 1;

        struct Category
        {
            QString title;
            QList<Action> actions;
            bool expanded = true;
        };

        QList<Category> categories()
        {
            return {
                {QObject::tr("Entries — new"), {Action::EntryAdded}},
                {QObject::tr("Entries — changed"), {Action::EntryModified}},
                {QObject::tr("Entries — moved"), {Action::EntryMoved}},
                {QObject::tr("Entries — deleted"), {Action::EntryDeleted}},
                {QObject::tr("Groups — new"), {Action::GroupAdded}},
                {QObject::tr("Groups — changed"), {Action::GroupModified}},
                {QObject::tr("Groups — moved"), {Action::GroupMoved}},
                {QObject::tr("Groups — deleted"), {Action::GroupDeleted}},
                {QObject::tr("Database metadata"),
                 {Action::IconAdded, Action::CustomDataSet, Action::CustomDataRemoved, Action::DeletedObjectsChanged,
                  Action::Unclassified}},
                {QObject::tr("Conflicts — KeePassXC keeps one version, nothing to choose"),
                 {Action::ConflictSameTime, Action::HistoryConflict}},
                {QObject::tr("Only in the file being written — left as is"), {Action::OnlyInTarget}, false},
            };
        }

        QString esc(const QString& text)
        {
            return text.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>"));
        }

        QString shown(const FieldDiff& field, const QString& value, const QString& other, bool reveal)
        {
            if (value.isEmpty()) {
                return QStringLiteral("<span style='color:gray'>—</span>");
            }
            if (field.secret && !reveal) {
                const bool differs = !other.isEmpty() && other != value;
                return differs ? QStringLiteral("••••••••  <i>(differs)</i>") : QStringLiteral("••••••••");
            }
            return esc(value);
        }
    } // namespace

    MainWindow::MainWindow(QWidget* parent)
        : QMainWindow(parent)
        , m_panelA(new UnlockPanel(tr("Database A"), this))
        , m_panelB(new UnlockPanel(tr("Database B"), this))
        , m_sameCredentials(new QCheckBox(tr("B uses the same password and key file as A"), this))
        , m_unlockButton(new QPushButton(QIcon::fromTheme(QStringLiteral("unlock")), tr("Unlock and compare"), this))
        , m_review(new QWidget(this))
        , m_bIntoA(new QRadioButton(m_review))
        , m_aIntoB(new QRadioButton(m_review))
        , m_notes(new QLabel(m_review))
        , m_tree(new QTreeWidget(m_review))
        , m_details(new QTextBrowser(m_review))
        , m_showSecrets(new QCheckBox(tr("Show passwords and protected fields"), m_review))
        , m_status(new QLabel(m_review))
        , m_backup(new QCheckBox(tr("Keep a backup copy of the file before writing"), m_review))
        , m_selectAll(new QPushButton(tr("Select all"), m_review))
        , m_dropAll(new QPushButton(tr("Drop all"), m_review))
        , m_writeButton(new QPushButton(QIcon::fromTheme(QStringLiteral("document-save")), tr("Write merged file…"), m_review))
    {
        setWindowTitle(tr("kpmerge — review a KeePassXC merge"));
        m_engine.setMaxThreadCount(1);
        m_engine.setExpiryTimeout(-1); // keep the same thread alive for the whole session
        m_panelA->setObjectName(QStringLiteral("panelA"));
        m_panelB->setObjectName(QStringLiteral("panelB"));
        m_sameCredentials->setObjectName(QStringLiteral("sameCredentials"));
        m_unlockButton->setObjectName(QStringLiteral("unlock"));
        m_aIntoB->setObjectName(QStringLiteral("aIntoB"));
        m_tree->setObjectName(QStringLiteral("changes"));
        m_details->setObjectName(QStringLiteral("details"));
        m_notes->setObjectName(QStringLiteral("notes"));
        m_bIntoA->setObjectName(QStringLiteral("bIntoA"));
        m_showSecrets->setObjectName(QStringLiteral("showSecrets"));
        m_writeButton->setObjectName(QStringLiteral("write"));
        resize(1200, 800);

        auto* central = new QWidget(this);
        auto* layout = new QVBoxLayout(central);

        auto* panels = new QHBoxLayout;
        panels->addWidget(m_panelA);
        panels->addWidget(m_panelB);
        layout->addLayout(panels);
        auto* unlockRow = new QHBoxLayout;
        unlockRow->addWidget(m_sameCredentials);
        unlockRow->addStretch();
        unlockRow->addWidget(m_unlockButton);
        layout->addLayout(unlockRow);

        // ---- review area ----
        auto* reviewLayout = new QVBoxLayout(m_review);
        reviewLayout->setContentsMargins(0, 0, 0, 0);
        auto* directionRow = new QHBoxLayout;
        auto* directionGroup = new QButtonGroup(this);
        directionGroup->addButton(m_bIntoA);
        directionGroup->addButton(m_aIntoB);
        m_bIntoA->setChecked(true);
        directionRow->addWidget(new QLabel(tr("Direction:"), m_review));
        directionRow->addWidget(m_bIntoA);
        directionRow->addWidget(m_aIntoB);
        directionRow->addStretch();
        reviewLayout->addLayout(directionRow);
        m_notes->setWordWrap(true);
        m_notes->setTextFormat(Qt::RichText);
        reviewLayout->addWidget(m_notes);

        m_tree->setColumnCount(3);
        m_tree->setHeaderLabels({tr("Item"), tr("Where"), tr("What happens")});
        m_tree->header()->setSectionResizeMode(QHeaderView::Interactive);
        m_tree->setUniformRowHeights(true);
        m_tree->setAlternatingRowColors(true);

        auto* detailBox = new QWidget(m_review);
        auto* detailLayout = new QVBoxLayout(detailBox);
        detailLayout->setContentsMargins(0, 0, 0, 0);
        m_details->setOpenLinks(false);
        m_details->setOpenExternalLinks(false);
        detailLayout->addWidget(m_details, 1);
        detailLayout->addWidget(m_showSecrets);

        auto* splitter = new QSplitter(Qt::Horizontal, m_review);
        splitter->addWidget(m_tree);
        splitter->addWidget(detailBox);
        splitter->setStretchFactor(0, 3);
        splitter->setStretchFactor(1, 2);
        reviewLayout->addWidget(splitter, 1);

        auto* bottom = new QHBoxLayout;
        bottom->addWidget(m_selectAll);
        bottom->addWidget(m_dropAll);
        bottom->addWidget(m_status, 1);
        m_backup->setChecked(true);
        bottom->addWidget(m_backup);
        bottom->addWidget(m_writeButton);
        reviewLayout->addLayout(bottom);

        layout->addWidget(m_review, 1);
        m_review->setEnabled(false);
        setCentralWidget(central);
        statusBar()->showMessage(tr("Choose two databases and unlock them. Nothing is written until you press “Write merged file”."));

        connect(m_sameCredentials, &QCheckBox::toggled, this, [this](bool same) { m_panelB->setCredentialsVisible(!same); });
        connect(m_unlockButton, &QPushButton::clicked, this, &MainWindow::unlock);
        connect(m_bIntoA, &QRadioButton::toggled, this, [this](bool) {
            if (m_session.isLoaded()) {
                replan();
            }
        });
        connect(m_tree, &QTreeWidget::itemChanged, this, &MainWindow::onItemChanged);
        connect(m_tree, &QTreeWidget::currentItemChanged, this, &MainWindow::showDetails);
        connect(m_showSecrets, &QCheckBox::toggled, this, &MainWindow::showDetails);
        connect(m_selectAll, &QPushButton::clicked, this, [this] {
            m_plan.setAllSelected(true);
            refreshChecks();
        });
        connect(m_dropAll, &QPushButton::clicked, this, [this] {
            m_plan.setAllSelected(false);
            refreshChecks();
        });
        connect(m_writeButton, &QPushButton::clicked, this, &MainWindow::writeMerged);
    }

    MainWindow::~MainWindow()
    {
        // QFuture::waitForFinished() may run a queued task on the calling thread; the databases
        // must be destroyed on the engine thread, so queue the cleanup and wait for the pool.
        m_engine.start([this] { m_session.clear(); });
        m_engine.waitForDone();
    }

    void MainWindow::setPaths(const QString& a, const QString& b)
    {
        m_panelA->setPath(a);
        m_panelB->setPath(b);
    }

    void MainWindow::closeEvent(QCloseEvent* event)
    {
        // Never leave a half-written file behind: let the running step finish.
        m_engine.waitForDone();
        event->accept();
    }

    Direction MainWindow::direction() const
    {
        return m_bIntoA->isChecked() ? Direction::BIntoA : Direction::AIntoB;
    }

    void MainWindow::setBusy(bool busy, const QString& message)
    {
        m_unlockButton->setEnabled(!busy);
        m_panelA->setEnabled(!busy);
        m_panelB->setEnabled(!busy);
        m_sameCredentials->setEnabled(!busy);
        m_review->setEnabled(!busy && m_session.isLoaded());
        if (busy) {
            QApplication::setOverrideCursor(Qt::BusyCursor);
            statusBar()->showMessage(message);
        } else {
            QApplication::restoreOverrideCursor();
            statusBar()->showMessage(message, 8000);
        }
    }

    void MainWindow::unlock()
    {
        const QString pathA = m_panelA->path();
        const QString pathB = m_panelB->path();
        if (pathA.isEmpty() || pathB.isEmpty()) {
            QMessageBox::warning(this, tr("kpmerge"), tr("Choose both database files first."));
            return;
        }
        QString error;
        auto keyA = MergeSession::makeKey(m_panelA->password(), m_panelA->keyFile(), &error);
        QSharedPointer<CompositeKey> keyB;
        if (keyA && !m_sameCredentials->isChecked()) {
            keyB = MergeSession::makeKey(m_panelB->password(), m_panelB->keyFile(), &error);
        }
        // The keys only hold hashes; the plain passwords are not needed any more.
        m_panelA->clearSecrets();
        m_panelB->clearSecrets();
        if (!keyA || (!m_sameCredentials->isChecked() && !keyB)) {
            QMessageBox::critical(this, tr("kpmerge"), error);
            return;
        }

        // From here on the previous pair is gone: a failed unlock must not leave its plan and
        // write button active under the new file names.
        m_plan = MergePlan();
        showPlan();
        m_review->setEnabled(false);
        setBusy(true, tr("Unlocking both databases (key derivation can take a few seconds)…"));
        auto errorOut = QSharedPointer<QString>::create();
        auto plan = QSharedPointer<MergePlan>::create();
        const auto dir = direction();
        m_watcher.disconnect(this);
        connect(&m_watcher, &QFutureWatcher<void>::finished, this, [this, errorOut, plan] {
            setBusy(false);
            if (!errorOut->isEmpty()) {
                QMessageBox::critical(this, tr("kpmerge"), *errorOut);
                return;
            }
            m_bIntoA->setText(tr("Merge B into A — writes %1").arg(QFileInfo(m_session.a().path).fileName()));
            m_aIntoB->setText(tr("Merge A into B — writes %1").arg(QFileInfo(m_session.b().path).fileName()));
            m_plan = *plan;
            m_review->setEnabled(true);
            showPlan();
        });
        m_watcher.setFuture(QtConcurrent::run(&m_engine, [this, pathA, pathB, keyA, keyB, errorOut, plan, dir] {
            QString err;
            m_session.clear();
            if (!m_session.load(pathA, keyA, pathB, keyB, &err)) {
                *errorOut = err;
                return;
            }
            *plan = m_session.plan(dir, &err);
            if (plan->items.isEmpty() && !err.isEmpty()) {
                *errorOut = err;
            }
        }));
    }

    void MainWindow::replan()
    {
        setBusy(true, tr("Comparing…"));
        auto errorOut = QSharedPointer<QString>::create();
        auto plan = QSharedPointer<MergePlan>::create();
        const auto dir = direction();
        m_watcher.disconnect(this);
        connect(&m_watcher, &QFutureWatcher<void>::finished, this, [this, errorOut, plan] {
            setBusy(false);
            if (!errorOut->isEmpty()) {
                QMessageBox::critical(this, tr("kpmerge"), *errorOut);
                return;
            }
            m_plan = *plan;
            showPlan();
        });
        m_watcher.setFuture(QtConcurrent::run(&m_engine, [this, errorOut, plan, dir] {
            QString err;
            *plan = m_session.plan(dir, &err);
            if (!err.isEmpty()) {
                *errorOut = err;
            }
        }));
    }

    void MainWindow::showPlan()
    {
        m_updatingTree = true;
        m_tree->clear();
        for (const auto& category : categories()) {
            QList<const PlanItem*> members;
            for (const auto& item : m_plan.items) {
                if (category.actions.contains(item.action)) {
                    members << &item;
                }
            }
            if (members.isEmpty()) {
                continue;
            }
            auto* head = new QTreeWidgetItem(m_tree, {QStringLiteral("%1 (%2)").arg(category.title).arg(members.size())});
            head->setData(0, IdRole, -1);
            auto font = head->font(0);
            font.setBold(true);
            head->setFont(0, font);
            bool anySelectable = false;
            for (const auto* item : members) {
                auto* row = new QTreeWidgetItem(head, {item->title, item->location, item->summary});
                row->setData(0, IdRole, item->id);
                row->setToolTip(2, item->summary);
                if (item->selectable) {
                    anySelectable = true;
                    row->setFlags(row->flags() | Qt::ItemIsUserCheckable);
                    row->setCheckState(0, item->selected ? Qt::Checked : Qt::Unchecked);
                } else if (!isInformational(item->action)) {
                    row->setText(2, tr("always applied · %1").arg(item->summary));
                }
            }
            if (anySelectable) {
                head->setFlags(head->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsAutoTristate);
            }
            head->setExpanded(category.expanded);
            head->setFirstColumnSpanned(false);
        }
        m_tree->resizeColumnToContents(0);
        m_tree->resizeColumnToContents(1);
        m_updatingTree = false;

        QStringList notes;
        for (const auto& note : m_plan.notes) {
            notes << esc(note);
        }
        for (const auto& warning : m_plan.warnings) {
            notes << QStringLiteral("<span style='color:#c0392b'>⚠ %1</span>").arg(esc(warning));
        }
        if (m_plan.selectableCount() == 0) {
            notes << tr("<b>%1 already contains everything from %2. There is nothing to merge in this direction.</b>")
                         .arg(esc(m_plan.targetName), esc(m_plan.sourceName));
        }
        m_notes->setText(notes.join(QStringLiteral("<br>")));
        m_writeButton->setText(tr("Write merged file to %1…").arg(m_plan.targetName));
        updateStatus();
        showDetails();
    }

    void MainWindow::onItemChanged(QTreeWidgetItem* row, int column)
    {
        if (m_updatingTree || column != 0) {
            return;
        }
        const int id = row->data(0, IdRole).toInt();
        if (id < 0) {
            return; // category rows: Qt forwards the toggle to their children
        }
        m_plan.setSelected(id, row->checkState(0) == Qt::Checked);
        refreshChecks();
    }

    void MainWindow::refreshChecks()
    {
        const bool wasUpdating = m_updatingTree;
        m_updatingTree = true;
        for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
            auto* head = m_tree->topLevelItem(i);
            for (int j = 0; j < head->childCount(); ++j) {
                auto* row = head->child(j);
                const auto* item = m_plan.find(row->data(0, IdRole).toInt());
                if (item && item->selectable) {
                    const auto state = item->selected ? Qt::Checked : Qt::Unchecked;
                    if (row->checkState(0) != state) {
                        row->setCheckState(0, state);
                    }
                }
                if (item && item->linkedId >= 0) {
                    // Text that depends on another item's checkbox (history conflicts).
                    row->setText(2, item->summary);
                    row->setToolTip(2, item->summary);
                }
            }
        }
        m_updatingTree = wasUpdating;
        updateStatus();
        showDetails();
    }

    void MainWindow::updateStatus()
    {
        m_status->setText(tr("%1 of %2 changes selected · %3 entries identical")
                              .arg(m_plan.selectedCount())
                              .arg(m_plan.selectableCount())
                              .arg(m_plan.identicalEntries));
        bool anyApplied = m_plan.selectedCount() > 0;
        for (const auto& item : m_plan.items) {
            anyApplied = anyApplied || (!item.selectable && !isInformational(item.action));
        }
        m_writeButton->setEnabled(anyApplied);
    }

    void MainWindow::showDetails()
    {
        auto* row = m_tree->currentItem();
        const auto* item = row ? m_plan.find(row->data(0, IdRole).toInt()) : nullptr;
        if (!item) {
            m_details->setHtml(tr("<p>Select an item to see exactly what changes.</p>"));
            return;
        }
        const bool reveal = m_showSecrets->isChecked();
        QString html = QStringLiteral("<h3>%1: %2</h3>").arg(esc(actionLabel(item->action)), esc(item->title));
        if (!item->fromPath.isEmpty()) {
            html += QStringLiteral("<p><b>%1</b> %2 <b>→</b> %3</p>").arg(tr("Moves from"), esc(item->fromPath), esc(item->toPath));
        } else if (!item->location.isEmpty()) {
            html += QStringLiteral("<p><b>%1</b> %2</p>").arg(tr("In:"), esc(item->location));
        }
        html += QStringLiteral("<p>%1</p>").arg(esc(item->explanation));
        if (!item->selectable && !isInformational(item->action)) {
            html += tr("<p><i>Always applied: this change cannot be dropped on its own.</i></p>");
        } else if (item->selectable && !item->selected) {
            html += tr("<p><b>Dropped</b>: %1 will stay as it is for this item.</p>").arg(esc(m_plan.targetName));
        }
        if (!item->fields.isEmpty()) {
            html += QStringLiteral("<table border='1' cellspacing='0' cellpadding='4' width='100%'>"
                                   "<tr><th align='left'>%1</th><th align='left'>%2</th><th align='left'>%3</th></tr>")
                        .arg(tr("Field"), tr("In %1 (now)").arg(esc(m_plan.targetName)), tr("In %1 (incoming)").arg(esc(m_plan.sourceName)));
            for (const auto& field : item->fields) {
                html += QStringLiteral("<tr><td><b>%1</b></td><td>%2</td><td>%3</td></tr>")
                            .arg(esc(field.field),
                                 shown(field, field.current, field.incoming, reveal),
                                 shown(field, field.incoming, field.current, reveal));
            }
            html += QStringLiteral("</table>");
        }
        QStringList needs;
        for (int dep : item->dependsOn) {
            if (const auto* other = m_plan.find(dep)) {
                needs << QStringLiteral("%1 “%2”").arg(esc(actionLabel(other->action)), esc(other->title));
            }
        }
        if (!needs.isEmpty()) {
            html += tr("<p><b>Needs:</b> %1 (selected automatically along with this item)</p>").arg(needs.join(QStringLiteral(", ")));
        }
        QStringList neededBy;
        for (const auto& other : m_plan.items) {
            if (other.dependsOn.contains(item->id)) {
                neededBy << QStringLiteral("%1 “%2”").arg(esc(actionLabel(other.action)), esc(other.title));
            }
        }
        if (!neededBy.isEmpty()) {
            html += tr("<p><b>Needed by:</b> %1 (dropped automatically if you drop this item)</p>").arg(neededBy.join(QStringLiteral(", ")));
        }
        m_details->setHtml(html);
    }

    void MainWindow::writeMerged()
    {
        const auto dir = direction();
        const auto& target = m_session.target(dir);
        const int selected = m_plan.selectedCount();
        const int dropped = m_plan.selectableCount() - selected;
        QString text = tr("Write %1 selected change(s) into\n%2 ?\n\n%3 change(s) are dropped and will not be written.")
                           .arg(selected)
                           .arg(target.path)
                           .arg(dropped);
        if (m_backup->isChecked()) {
            text += tr("\n\nA backup copy of the current file is written next to it first.");
        } else {
            text += tr("\n\nNo backup copy will be made.");
        }
        if (QMessageBox::question(this, tr("Write merged file"), text) != QMessageBox::Yes) {
            return;
        }

        setBusy(true, tr("Merging, verifying and writing…"));
        auto result = QSharedPointer<ApplyResult>::create();
        const auto plan = m_plan;
        const bool backup = m_backup->isChecked();
        m_watcher.disconnect(this);
        connect(&m_watcher, &QFutureWatcher<void>::finished, this, [this, result] {
            setBusy(false);
            if (!result->ok) {
                QString text = result->error;
                if (!result->verificationProblems.isEmpty()) {
                    text += QStringLiteral("\n\n") + result->verificationProblems.join(QLatin1Char('\n'));
                }
                QMessageBox::critical(this, tr("Nothing was written"), text);
                return;
            }
            QString text = tr("Saved. The written file was read back and checked: it contains exactly the selected changes.");
            if (!result->backupPath.isEmpty()) {
                text += tr("\n\nBackup of the previous version:\n%1").arg(result->backupPath);
            }
            QMessageBox::information(this, tr("Merged"), text);
            replan();
        });
        m_watcher.setFuture(QtConcurrent::run(&m_engine, [this, result, plan, dir, backup] { *result = m_session.apply(plan, dir, backup); }));
    }
} // namespace kpmerge
