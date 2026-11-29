// Human-readable, field-level comparison of KeePassXC entries and groups.
#pragma once

#include <QDateTime>
#include <QList>
#include <QString>

class Entry;
class Group;
class Database;

namespace kpmerge
{
    struct FieldDiff
    {
        QString field;
        // Value in the database being written to (before the merge). Empty when absent.
        QString current;
        // Value in the database being merged from. Empty when absent.
        QString incoming;
        // Password or protected attribute: the UI masks it unless asked to reveal.
        bool secret = false;
    };

    // Every field of `entry`, for an entry that only exists on one side.
    QList<FieldDiff> describeEntry(const Entry* entry, bool asIncoming);
    // Fields that differ between the two versions of the same entry.
    QList<FieldDiff> diffEntries(const Entry* current, const Entry* incoming);
    QList<FieldDiff> describeGroup(const Group* group, bool asIncoming);
    QList<FieldDiff> diffGroups(const Group* current, const Group* incoming);

    // "Email/Work" for a group, "(top level)" for the root group.
    QString groupPath(const Group* group);
    // Location of an entry: the path of the group it is in.
    QString entryLocation(const Entry* entry);
    QString formatTime(const QDateTime& time);
} // namespace kpmerge
