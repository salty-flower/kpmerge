// Two unlocked databases, the merge plan between them, and the safe apply/save path.
//
// Threading: KeePassXC's Database objects own timers and a file watcher, so they must be
// created and destroyed on one thread. The GUI runs every MergeSession call (including
// clear()) on a single dedicated worker thread and only reads the returned plain data.
//
// All merging is done by KeePassXC's own Merger (the code behind `keepassxc-cli merge`).
// kpmerge never re-implements merge rules; to honour a dropped item it edits a private,
// in-memory copy of the *source* database so Merger has nothing to do for that item.
#pragma once

#include "MergePlan.h"

#include <QByteArray>
#include <QSharedPointer>
#include <QString>

class CompositeKey;
class Database;

namespace kpmerge
{
    enum class Direction
    {
        BIntoA, // write A
        AIntoB, // write B
    };

    struct Side
    {
        QString path;
        QString canonicalPath; // symlinks resolved at unlock time; writes go only here
        QByteArray bytes;  // encrypted file contents as read at unlock time
        QByteArray sha256; // of `bytes`, to detect the file changing underneath us
        QSharedPointer<const CompositeKey> key;
        QSharedPointer<Database> db; // pristine, never modified
    };

    struct ApplyResult
    {
        bool ok = false;
        QString error;
        QString backupPath;
        int appliedChanges = 0;
        // Differences between what was dropped and what is still left after the merge.
        // Empty means the saved file is exactly "target + accepted items".
        QStringList verificationProblems;
    };

    class MergeSession
    {
    public:
        MergeSession();
        ~MergeSession();

        // Password and/or key file -> composite key. Empty password with no key file
        // means "empty password", like KeePassXC.
        static QSharedPointer<CompositeKey> makeKey(QString password, const QString& keyFilePath, QString* error);
        static QSharedPointer<Database> readDatabase(const QByteArray& bytes, QSharedPointer<const CompositeKey> key, QString* error);

        // keyB == nullptr: reuse A's key for B (like `keepassxc-cli merge --same-credentials`).
        bool load(const QString& pathA,
                  QSharedPointer<const CompositeKey> keyA,
                  const QString& pathB,
                  QSharedPointer<const CompositeKey> keyB,
                  QString* error);
        bool isLoaded() const;
        // Drop both databases (call on the thread that loaded them).
        void clear();

        const Side& a() const;
        const Side& b() const;
        const Side& target(Direction dir) const;
        const Side& source(Direction dir) const;

        MergePlan plan(Direction dir, QString* error) const;

        // Merged database in memory: target + selected items. Not saved.
        QSharedPointer<Database> buildResult(const MergePlan& plan, Direction dir, int* applied, QString* error) const;
        // What the merge would still change in `result`, compared against the dropped items.
        QStringList verify(const MergePlan& plan, Direction dir, Database* result) const;

        // Build, verify, back up and atomically write the target file.
        ApplyResult apply(const MergePlan& plan, Direction dir, bool makeBackup);

    private:
        Side& targetMut(Direction dir);
        QSharedPointer<Database> filteredSource(const MergePlan& plan, Direction dir, QString* error) const;

        Side m_a;
        Side m_b;
    };
} // namespace kpmerge
