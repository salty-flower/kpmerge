#include "MergePlan.h"

#include <QSet>

namespace kpmerge
{
    QString actionLabel(Action action)
    {
        switch (action) {
        case Action::EntryAdded:
            return QStringLiteral("New entry");
        case Action::EntryModified:
            return QStringLiteral("Changed entry");
        case Action::EntryMoved:
            return QStringLiteral("Moved entry");
        case Action::EntryDeleted:
            return QStringLiteral("Deleted entry");
        case Action::GroupAdded:
            return QStringLiteral("New group");
        case Action::GroupModified:
            return QStringLiteral("Changed group");
        case Action::GroupMoved:
            return QStringLiteral("Moved group");
        case Action::GroupDeleted:
            return QStringLiteral("Deleted group");
        case Action::IconAdded:
            return QStringLiteral("New custom icon");
        case Action::CustomDataSet:
            return QStringLiteral("Database setting changed");
        case Action::CustomDataRemoved:
            return QStringLiteral("Database setting removed");
        case Action::DeletedObjectsChanged:
            return QStringLiteral("Deletion records");
        case Action::ConflictSameTime:
            return QStringLiteral("Conflict (kept current)");
        case Action::HistoryConflict:
            return QStringLiteral("History conflict");
        case Action::OnlyInTarget:
            return QStringLiteral("Only in target");
        case Action::Unclassified:
            return QStringLiteral("Other change");
        }
        return {};
    }

    bool isInformational(Action action)
    {
        return action == Action::ConflictSameTime || action == Action::HistoryConflict || action == Action::OnlyInTarget;
    }

    PlanItem* MergePlan::find(int id)
    {
        for (auto& item : items) {
            if (item.id == id) {
                return &item;
            }
        }
        return nullptr;
    }

    const PlanItem* MergePlan::find(int id) const
    {
        return const_cast<MergePlan*>(this)->find(id);
    }

    QList<int> MergePlan::setSelected(int id, bool selected)
    {
        QList<int> changed;
        QList<int> work{id};
        QSet<int> seen;
        while (!work.isEmpty()) {
            const int current = work.takeFirst();
            if (seen.contains(current)) {
                continue;
            }
            seen.insert(current);
            auto* item = find(current);
            if (!item || !item->selectable) {
                continue;
            }
            if (item->selected != selected) {
                item->selected = selected;
                changed << current;
            }
            if (selected) {
                work << item->dependsOn;
            } else {
                for (const auto& other : items) {
                    if (other.dependsOn.contains(current)) {
                        work << other.id;
                    }
                }
            }
        }
        refreshLinked();
        return changed;
    }

    void MergePlan::setAllSelected(bool selected)
    {
        for (auto& item : items) {
            if (item.selectable) {
                item.selected = selected;
            }
        }
        refreshLinked();
    }

    void MergePlan::refreshLinked()
    {
        for (auto& item : items) {
            if (item.linkedId < 0) {
                continue;
            }
            const auto* linked = find(item.linkedId);
            const bool on = linked && linked->selected;
            item.summary = on ? item.summaryIfLinkedSelected : item.summaryIfLinkedDropped;
            item.explanation = on ? item.explanationIfLinkedSelected : item.explanationIfLinkedDropped;
        }
    }

    int MergePlan::selectableCount() const
    {
        int n = 0;
        for (const auto& item : items) {
            n += item.selectable ? 1 : 0;
        }
        return n;
    }

    int MergePlan::selectedCount() const
    {
        int n = 0;
        for (const auto& item : items) {
            n += (item.selectable && item.selected) ? 1 : 0;
        }
        return n;
    }

    QList<const PlanItem*> MergePlan::dropped() const
    {
        QList<const PlanItem*> out;
        for (const auto& item : items) {
            if (item.selectable && !item.selected) {
                out << &item;
            }
        }
        return out;
    }
} // namespace kpmerge
