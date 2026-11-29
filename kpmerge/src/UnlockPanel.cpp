#include "UnlockPanel.h"

#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace kpmerge
{
    namespace
    {
        QWidget* withBrowse(QLineEdit* edit, QWidget* parent, const std::function<QString()>& pick)
        {
            auto* row = new QWidget(parent);
            auto* layout = new QHBoxLayout(row);
            layout->setContentsMargins(0, 0, 0, 0);
            auto* button = new QPushButton(QIcon::fromTheme(QStringLiteral("document-open")), QObject::tr("Browse…"), row);
            layout->addWidget(edit, 1);
            layout->addWidget(button);
            QObject::connect(button, &QPushButton::clicked, row, [edit, pick] {
                const auto chosen = pick();
                if (!chosen.isEmpty()) {
                    edit->setText(chosen);
                }
            });
            return row;
        }
    } // namespace

    UnlockPanel::UnlockPanel(const QString& title, QWidget* parent)
        : QGroupBox(title, parent)
        , m_path(new QLineEdit(this))
        , m_password(new QLineEdit(this))
        , m_keyFile(new QLineEdit(this))
        , m_credentials(new QWidget(this))
    {
        m_path->setObjectName(QStringLiteral("path"));
        m_password->setObjectName(QStringLiteral("password"));
        m_keyFile->setObjectName(QStringLiteral("keyFile"));
        m_path->setPlaceholderText(tr("Path to a .kdbx file"));
        m_password->setEchoMode(QLineEdit::Password);
        m_password->setPlaceholderText(tr("Password"));
        m_keyFile->setPlaceholderText(tr("Optional key file"));

        auto* form = new QFormLayout(this);
        form->addRow(tr("File:"), withBrowse(m_path, this, [this] {
                         return QFileDialog::getOpenFileName(this, tr("Open database"), m_path->text(),
                                                             tr("KeePass databases (*.kdbx);;All files (*)"));
                     }));

        auto* credForm = new QFormLayout(m_credentials);
        credForm->setContentsMargins(0, 0, 0, 0);
        credForm->addRow(tr("Password:"), m_password);
        credForm->addRow(tr("Key file:"), withBrowse(m_keyFile, m_credentials, [this] {
                             return QFileDialog::getOpenFileName(this, tr("Select key file"), m_keyFile->text());
                         }));
        form->addRow(m_credentials);

        for (auto* edit : {m_path, m_password, m_keyFile}) {
            connect(edit, &QLineEdit::textChanged, this, &UnlockPanel::changed);
        }
    }

    QString UnlockPanel::path() const
    {
        return m_path->text().trimmed();
    }

    void UnlockPanel::setPath(const QString& path)
    {
        m_path->setText(path);
    }

    QString UnlockPanel::password() const
    {
        return m_password->text();
    }

    QString UnlockPanel::keyFile() const
    {
        return m_keyFile->text().trimmed();
    }

    void UnlockPanel::clearSecrets()
    {
        m_password->clear();
    }

    void UnlockPanel::setCredentialsVisible(bool visible)
    {
        m_credentials->setVisible(visible);
    }
} // namespace kpmerge
