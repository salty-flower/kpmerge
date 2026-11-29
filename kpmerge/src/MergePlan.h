// The list of changes a merge would make, each one individually acceptable or droppable.
#pragma once

#include "EntryDiff.h"

#include <QList>
#include <QString>
#include <QUuid>

namespace kpmerge
{
    enum class Action
    {
        EntryAdded,
        EntryModified,
        EntryMoved,
        EntryDeleted,
        GroupAdded,
        GroupModified,
        GroupMoved,
        GroupDeleted,
        IconAdded,
        CustomDataSet,
        CustomDataRemoved,
        // Derived bookkeeping KeePassXC reports separately; follows the deletions above.
        DeletedObjectsChanged,
        // Informational, never applied by the merge:
        // same modification time but different content -> KeePassXC keeps the current version.
        ConflictSameTime,
        // Same for an older (history) version: both files hold a version with the same
        // timestamp but different content, and KeePassXC keeps only one of them.
        HistoryConflict,
        // Exists only in the database being written to; the merge leaves it alone.
        OnlyInTarget,
        // A change KeePassXC reported that kpmerge could not classify.
        Unclassified,
    };

    QString actionLabel(Action action);
    bool isInformational(Action action);

    struct PlanItem
    {
        int id = -1;
        Action action = Action::Unclassified;
        // Entry or group UUID; null for metadata items. Never shown in the UI.
        QUuid uuid;
        // Custom data key, or hex icon UUID for IconAdded.
        QString key;

        QString title;      // entry title / group name / metadata key
        QString location;   // group path the item is in (before the merge)
        QString fromPath;   // for moves: where it is now
        QString toPath;     // for moves: where it will be
        QString summary;    // one line for the list
        QString explanation; // a sentence or two for the detail pane
        QList<FieldDiff> fields;

        // KeePassXC's own description of the change (Merger::Change::toString()).
        QString upstreamText;
        // Identity of the underlying Merger change, used to check the saved result.
        QString verifyKey;

        // Informational items whose outcome depends on another item's checkbox (a history
        // conflict only happens if the entry's change is merged): summary/explanation switch
        // between the two variants below when that item is selected or dropped.
        int linkedId = -1;
        QString summaryIfLinkedSelected;
        QString explanationIfLinkedSelected;
        QString summaryIfLinkedDropped;
        QString explanationIfLinkedDropped;

        bool selectable = true;
        bool selected = true;
        // Items that must also be applied for this one to make sense (e.g. the new parent group).
        QList<int> dependsOn;
    };

    class MergePlan
    {
    public:
        QList<PlanItem> items;
        QString targetName; // file name being written to
        QString sourceName; // file name being merged from
        int identicalEntries = 0;
        // Warnings KeePassXC logged while computing the merge (e.g. conflicting history).
        QStringList warnings;
        // Facts about how this merge behaves (merge mode, deletions), shown above the list.
        QStringList notes;

        PlanItem* find(int id);
        const PlanItem* find(int id) const;
        // Select or drop an item and propagate along `dependsOn`:
        // selecting pulls in what it needs, dropping drops what depends on it.
        // Returns the ids whose state changed.
        QList<int> setSelected(int id, bool selected);
        void setAllSelected(bool selected);
        int selectableCount() const;
        int selectedCount() const;
        QList<const PlanItem*> dropped() const;
        // Update the text of items linked to another item's selection (see PlanItem::linkedId).
        void refreshLinked();
    };
} // namespace kpmerge
